#include "agent/agent.h"

#include <unistd.h>

#include <algorithm>

#include "core/limits.h"
#include "core/text.h"

namespace vitefa {
namespace {

constexpr std::int64_t kSaveDelay = 1000;
constexpr std::int64_t kSaveRetry = 30000;
constexpr std::int64_t kPublishRetry = 1000;
constexpr std::size_t kLargestUpdate = std::size_t{3} << 29;  // the largest environment and its names and lengths

std::string host_name() {
  char name[256] = {};
  if (::gethostname(name, sizeof name - 1) != 0 || name[0] == '\0') return "unnamed";
  return printable(name);
}

std::string server_text(const std::vector<Endpoint>& servers, std::size_t index) { return servers[index].text(); }

std::uint64_t bytes_of(const SettingSet& settings) {
  std::uint64_t sum = 0;
  for (const SettingPtr& setting : settings) sum += setting->bytes();
  return sum;
}

std::set<std::string> differing_names(const SettingSet& a, const SettingSet& b) {
  std::set<std::string> names;
  for (const SettingPtr& setting : a) {
    const SettingPtr other = find_setting(b, setting->name);
    if (!other || other->value != setting->value || other->type != setting->type) names.insert(setting->name);
  }
  for (const SettingPtr& setting : b) {
    if (!find_setting(a, setting->name)) names.insert(setting->name);
  }
  return names;
}

}  // namespace

Agent::Agent(Loop& loop, const AgentConfig& config, Log& log)
    : loop_(loop),
      config_(config),
      log_(log),
      name_(config.name.empty() ? host_name() : config.name),
      key_(read_key_file(config.key_file)),
      hook_(loop, log, config.environment),
      judge_(config.takeover_delay) {
  if (!config.on_change.empty() && ::access(config.on_change.c_str(), X_OK) != 0) {
    throw Error(Status::usage, "on_change: cannot use '" + config.on_change + "': " + error_text(errno));
  }
  hook_.configure(config.on_change, config.on_change_timeout);
  lock_ = lock_file(config.cache_file + ".lock");
  if (!lock_) throw Error(Status::refused, "cache file '" + config.cache_file + "' is in use by another agent");
  open_own_file(config.cache_file);
  try {
    publisher_ = std::make_unique<Publisher>(config.shm_file, config.shm_mode, config.shm_group, loop.clock());
    restore();
  } catch (const StorageError& problem) {
    throw Error(Status::refused, problem.what());
  }
  begin_round();
}

Agent::~Agent() {
  loop_.cancel(round_timer_);
  loop_.cancel(save_timer_);
  loop_.cancel(publish_timer_);
  dialer_.reset();
  if (channel_) channel_->finish(Status::ok, "the agent stops");
  drop_channel();
  save();
}

// The shared memory of an agent that was killed can be newer than its cache file; after a restart of the machine only
// the cache file is left.
void Agent::restore() {
  Position cached_position;
  SettingSet cached;
  ImageContact contact;
  const bool in_cache = read_image(config_.cache_file, config_.environment, cached_position, cached, contact);
  Position shared_position;
  SettingSet shared;
  const bool in_memory = publisher_->restore(config_.environment, shared_position, shared);
  const auto rank = [](const Position& p) { return std::make_pair(p.identity.sequence, p.revision); };
  if (in_memory && (!in_cache || rank(shared_position) >= rank(cached_position))) {
    position_ = shared_position;
    settings_ = std::move(shared);
    contact = publisher_->contact();
    saved_ = in_cache && shared_position == cached_position;
  } else if (in_cache) {
    position_ = cached_position;
    settings_ = std::move(cached);
  }
  contact.connected = false;
  // Published in every case, so that a directory without space or permission is noticed now.
  publisher_->publish(build_image(config_.environment, position_, settings_, contact));
  published_ = position_;
  if (in_memory || in_cache) {
    log_.info("starting with revision " + std::to_string(position_.revision) + " of " + config_.environment + " from " +
              (saved_ && !in_memory ? "the cache file" : "the shared memory"));
  } else {
    // Also a test whether the cache file can be written.
    replace_file(config_.cache_file, build_image(config_.environment, {}, {}, {}), {0600, static_cast<gid_t>(-1), false});
    log_.info("starting without a known state of " + config_.environment);
  }
  if (!saved_) save_later(kSaveDelay);
}

// ---- Connection ----

void Agent::begin_round() {
  tried_ = 0;
  first_server_ = takeover_ ? *takeover_ : static_cast<std::size_t>(random_number() % config_.servers.size());
  judge_.begin_round();
  dial_next();
}

void Agent::dial_next() {
  server_ = (first_server_ + tried_) % config_.servers.size();
  ++tried_;
  dialer_ = std::make_unique<Dialer>(
      loop_, config_.servers[server_], key_, Purpose::agent,
      [this](std::shared_ptr<Channel> channel, const Welcome&) { on_connected(std::move(channel)); },
      [this](Status, const std::string& reason) { leave(reason); });
}

void Agent::on_connected(std::shared_ptr<Channel> channel) {
  channel_ = std::move(channel);
  channel_->set_max_message(kLargestUpdate);
  Channel::Events events;
  events.alive = [this] { publisher_->set_contact(); };
  events.message = [this](MessageKind kind, const std::string& content) { on_message(kind, content); };
  events.closed = [this](Status, const std::string& reason) {
    channel_.reset();
    publisher_->set_connected(false);
    leave("server " + server_text(config_.servers, server_) + ": " + reason);
  };
  channel_->set_events(std::move(events));
  publisher_->set_contact();
  Follow request;
  request.environment = config_.environment;
  request.agent_name = name_;
  request.position = position_;
  request.accept_lower = takeover_ == server_;
  channel_->send(MessageKind::follow, request);
}

void Agent::drop_channel() {
  if (!channel_) return;
  publisher_->set_connected(false);
  channel_->set_events({});
  channel_.reset();
}

void Agent::report(const std::string& reason) {
  if (reason == last_problem_) return log_.debug(reason);
  last_problem_ = reason;
  log_.warning(reason);
}

// Goes on to the next server, or waits after all of them had their turn.
void Agent::leave(const std::string& reason) {
  report(reason);
  // Not from inside of a callback of the object that is replaced.
  loop_.cancel(round_timer_);
  if (tried_ < config_.servers.size()) {
    round_timer_ = loop_.after(0, [this] {
      round_timer_ = {};
      dial_next();
    });
    return;
  }
  const auto verdict = judge_.verdict(loop_.now());
  if (verdict && !takeover_) {
    log_.warning("all servers that answer have an older state of " + config_.environment + " since " + format_duration(config_.takeover_delay) +
                 "; the state of " + server_text(config_.servers, *verdict) + " is taken over");
  }
  takeover_ = verdict;
  round_timer_ = loop_.after(takeover_ ? 0 : backoff_.next(random_number()), [this] {
    round_timer_ = {};
    begin_round();
  });
}

void Agent::on_message(MessageKind kind, const std::string& content) {
  if (kind == MessageKind::update) {
    Update update;
    if (!decode(content, update)) throw ProtocolError("unknown message");
    on_update(update);
  } else if (kind == MessageKind::no_environment) {
    LowerState none;
    if (!decode(content, none)) throw ProtocolError("unknown message");
    if (position_.identity.sequence != 0) {
      log_.warning("environment " + config_.environment + " was deleted");
    } else {
      report("environment " + config_.environment + " does not exist");
    }
    take_state({}, {}, differing_names(settings_, {}));
  } else if (kind == MessageKind::lower_state) {
    LowerState lower;
    if (!decode(content, lower)) throw ProtocolError("unknown message");
    judge_.saw_lower(server_, lower.position.identity.sequence, lower.position.revision, loop_.now());
    const std::string server = server_text(config_.servers, server_);
    drop_channel();
    return leave("server " + server + " has only revision " + std::to_string(lower.position.revision) + " of " + config_.environment +
                 ", this agent has " + std::to_string(position_.revision));
  } else {
    throw ProtocolError("unknown message");
  }
  // This server is good enough to stay.
  judge_.saw_usable();
  takeover_.reset();
  backoff_.reset();
  tried_ = config_.servers.size();  // after a loss the waiting time applies
}

void Agent::on_update(const Update& update) {
  if (!update.complete && update.from != position_) throw ProtocolError("a change that does not follow the last one");
  if (update.target.identity.sequence == 0) throw ProtocolError("a state without an environment");
  SettingSet next = update.complete ? SettingSet{} : settings_;
  std::set<std::string> names;
  for (const UpdateItem& item : update.items) {
    if (!check_setting_name(item.name).empty() || item.value.size() > kMaxValue || (update.complete && item.removed)) {
      throw ProtocolError("a setting that is not valid");
    }
    names.insert(item.name);
    if (item.removed) {
      erase_setting(next, item.name);
      continue;
    }
    auto setting = std::make_shared<Setting>();
    setting->name = item.name;
    setting->value = item.value;
    setting->type = item.type;
    setting->revision = item.revision;
    put_setting(next, std::move(setting));
  }
  if (next.size() > kMaxSettings) throw ProtocolError("too many settings");
  if (update.complete) names = differing_names(settings_, next);
  if (update.target != position_ || !last_problem_.empty()) {
    log_.info("revision " + std::to_string(update.target.revision) + " of " + config_.environment + " from " +
              server_text(config_.servers, server_) + (update.complete ? ", complete: " : ", changed: ") + std::to_string(update.items.size()) + ", bytes in all: " +
              std::to_string(bytes_of(next)));
  }
  last_problem_.clear();
  take_state(update.target, std::move(next), names);
}

// ---- State ----

void Agent::take_state(const Position& position, SettingSet settings, const std::set<std::string>& names) {
  const bool same = position == position_ && names.empty();
  position_ = position;
  settings_ = std::move(settings);
  unpublished_names_.insert(names.begin(), names.end());
  publisher_->set_connected(true);
  const Publication result = same && published_ == position_ ? Publication::done : publish();
  if (channel_) {
    channel_->send(MessageKind::confirm,
                   Confirm{position_, published_.revision, result == Publication::done ? AgentState::ok : AgentState::too_small});
  }
}

Agent::Publication Agent::publish() {
  loop_.cancel(publish_timer_);
  const std::uint64_t bytes = bytes_of(settings_);
  if (config_.shm_size && bytes > *config_.shm_size) {
    report("revision " + std::to_string(position_.revision) + " of " + config_.environment + " has " + std::to_string(bytes) +
           " bytes, shm_size allows " + std::to_string(*config_.shm_size) + "; revision " + std::to_string(published_.revision) +
           " stays in the shared memory");
    return Publication::too_small;
  }
  try {
    ImageContact contact = publisher_->contact();
    contact.connected = channel_ != nullptr;
    publisher_->publish(build_image(config_.environment, position_, settings_, contact));
  } catch (const StorageError& problem) {
    report("revision " + std::to_string(position_.revision) + " can not be published: " + problem.what());
    publish_timer_ = loop_.after(kPublishRetry, [this] {
      publish_timer_ = {};
      const bool done = publish() == Publication::done;
      if (done && channel_) channel_->send(MessageKind::confirm, Confirm{position_, published_.revision, AgentState::ok});
    });
    return Publication::failed;
  }
  published_ = position_;
  saved_ = false;
  save_later(kSaveDelay);
  if (!unpublished_names_.empty()) hook_.changed(std::exchange(unpublished_names_, {}), position_.revision);
  return Publication::done;
}

void Agent::save_later(std::int64_t delay) {
  if (save_timer_.number != 0) return;  // several changes are saved together
  save_timer_ = loop_.after(delay, [this] {
    save_timer_ = {};
    save();
    if (!saved_ && published_ == position_) save_later(kSaveRetry);
  });
}

void Agent::save() {
  if (saved_ || published_ != position_) return;
  try {
    replace_file(config_.cache_file, build_image(config_.environment, position_, settings_, publisher_->contact()),
                 {0600, static_cast<gid_t>(-1), true});
    saved_ = true;
    save_problem_.clear();
  } catch (const StorageError& problem) {
    if (save_problem_ != problem.what()) log_.warning(std::string("the cache file is not up to date: ") + problem.what());
    save_problem_ = problem.what();
  }
}

std::vector<std::string> Agent::reconfigure(const AgentConfig& config) {
  std::vector<std::string> fixed;
  const auto compare = [&](const char* name, bool same) {
    if (!same) fixed.emplace_back(name);
  };
  compare("environment", config.environment == config_.environment);
  compare("name", config.name == config_.name);
  compare("shm_file", config.shm_file == config_.shm_file);
  compare("shm_mode", config.shm_mode == config_.shm_mode);
  compare("shm_group", config.shm_group == config_.shm_group);
  compare("cache_file", config.cache_file == config_.cache_file);
  const KeyFile key = read_key_file(config.key_file);
  const bool other_servers = config.servers != config_.servers || key.name != key_.name || key.secret != key_.secret;
  key_ = key;
  config_.servers = config.servers;
  config_.key_file = config.key_file;
  config_.takeover_delay = config.takeover_delay;
  config_.on_change = config.on_change;
  config_.shm_size = config.shm_size;
  judge_.set_patience(config.takeover_delay);
  hook_.configure(config.on_change, config.on_change_timeout);
  if (other_servers) {
    loop_.cancel(round_timer_);
    dialer_.reset();
    if (channel_) channel_->finish(Status::ok, "the agent uses other servers");
    drop_channel();
    takeover_.reset();
    backoff_.reset();
    begin_round();
  } else if (published_ != position_ && publish() == Publication::done && channel_) {
    channel_->send(MessageKind::confirm, Confirm{position_, published_.revision, AgentState::ok});
  }
  return fixed;
}

}  // namespace vitefa
