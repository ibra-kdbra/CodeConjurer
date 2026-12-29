#include "core/protocol.h"

#include <gtest/gtest.h>

#include <random>

#include "core/bytes.h"

namespace vitefa {
namespace {

using Pairs = std::vector<std::pair<MessageKind, std::string>>;

// Decodes the bytes as the structure that belongs to the kind. A successful decoding must reproduce the bytes.
template <class T>
bool try_decode(std::string_view bytes) {
  T value;
  if (!decode(bytes, value)) return false;
  EXPECT_EQ(encode(value), bytes);
  return true;
}

bool try_decode_any(MessageKind kind, std::string_view bytes) {
  switch (kind) {
    case MessageKind::alive: return bytes.empty();
    case MessageKind::hello: return try_decode<Hello>(bytes);
    case MessageKind::welcome: return try_decode<Welcome>(bytes);
    case MessageKind::goodbye:
    case MessageKind::failure: return try_decode<Refusal>(bytes);
    case MessageKind::add_environment:
    case MessageKind::remove_environment:
    case MessageKind::list_environments:
    case MessageKind::show_environment:
    case MessageKind::get:
    case MessageKind::watch:
    case MessageKind::list_agents:
    case MessageKind::status:
    case MessageKind::list_keys:
    case MessageKind::remove_key: return try_decode<NameRequest>(bytes);
    case MessageKind::change: return try_decode<ChangeRequest>(bytes);
    case MessageKind::list: return try_decode<ListRequest>(bytes);
    case MessageKind::history: return try_decode<HistoryRequest>(bytes);
    case MessageKind::rollback: return try_decode<RollbackRequest>(bytes);
    case MessageKind::add_key: return try_decode<Key>(bytes);
    case MessageKind::done: return try_decode<Done>(bytes);
    case MessageKind::environments: return try_decode<EnvironmentList>(bytes);
    case MessageKind::environment: return try_decode<EnvironmentInfo>(bytes);
    case MessageKind::settings: return try_decode<SettingList>(bytes);
    case MessageKind::commits: return try_decode<CommitList>(bytes);
    case MessageKind::agents: return try_decode<AgentList>(bytes);
    case MessageKind::server_status: return try_decode<ServerStatus>(bytes);
    case MessageKind::keys: return try_decode<KeyList>(bytes);
    case MessageKind::follow: return try_decode<Follow>(bytes);
    case MessageKind::update: return try_decode<Update>(bytes);
    case MessageKind::lower_state:
    case MessageKind::no_environment: return try_decode<LowerState>(bytes);
    case MessageKind::confirm: return try_decode<Confirm>(bytes);
    case MessageKind::replicate: return try_decode<Replicate>(bytes);
    case MessageKind::record: return try_decode<RecordMessage>(bytes);
  }
  return false;
}

Pairs samples() {
  Setting setting{"ports", ValueType::json, "[443, 8443]", 7, 1000, -2000, "anna"};
  const Position position{{3, 0x1122334455667788}, 9, UINT64_MAX};
  ChangeLine line{"a", NewValue{ValueType::string, "x"}, std::nullopt};
  ServerStatus status;
  status.name = "main";
  status.environments = {{"shop", 4, 1, 2, 30, 5, 6}};
  return {
      {MessageKind::hello, encode(Hello{1, Purpose::follower})},
      {MessageKind::welcome, encode(Welcome{"main", ServerRole::follower, 15000})},
      {MessageKind::failure, encode(Refusal{Status::conflict, "text", true})},
      {MessageKind::get, encode(NameRequest{"shop", "ports", true})},
      {MessageKind::change, encode(ChangeRequest{"shop", "why", true, false, {{"a", true, ValueType::map, "", std::nullopt}, {"b", false, ValueType::list, "[]", 5}}})},
      {MessageKind::list, encode(ListRequest{"shop", "*", 3, true})},
      {MessageKind::history, encode(HistoryRequest{"shop", "a", 4})},
      {MessageKind::rollback, encode(RollbackRequest{"shop", 4, "c"})},
      {MessageKind::add_key, encode(Key{"k", Role::agent, {"shop", "dev"}, std::string(32, 's'), 5})},
      {MessageKind::done, encode(Done{5, true})},
      {MessageKind::environments, encode(EnvironmentList{{"a", "b"}})},
      {MessageKind::environment, encode(EnvironmentInfo{"shop", 4, 1, 2, 30, 5, 6})},
      {MessageKind::settings, encode(SettingList{7, {setting, setting}})},
      {MessageKind::commits, encode(CommitList{{{7, 5, "anna", "c", {line}}}})},
      {MessageKind::agents, encode(AgentList{{{"w", "1.2.3.4:5", "shop", 3, 5, AgentState::too_small, true}}})},
      {MessageKind::server_status, encode(status)},
      {MessageKind::keys, encode(KeyList{{{"k", Role::reader, {}, "", 5}}})},
      {MessageKind::follow, encode(Follow{"shop", "web-1", position, true})},
      {MessageKind::update, encode(Update{true, position, position, {{"a", false, ValueType::json, 3, "1"}, {"b", true, ValueType::string, 0, ""}}})},
      {MessageKind::lower_state, encode(LowerState{position})},
      {MessageKind::confirm, encode(Confirm{position, 4, AgentState::ok})},
      {MessageKind::replicate, encode(Replicate{1, 2, 3})},
      {MessageKind::record, encode(RecordMessage{RecordPhase::state_part, 9, "abc"})},
  };
}

TEST(Bytes, Crc32) {
  EXPECT_EQ(crc32("123456789"), 0xCBF43926U);  // the check value of the standard
  EXPECT_EQ(crc32(""), 0U);
  const std::string text = "The quick brown fox jumps over the lazy dog";
  EXPECT_EQ(crc32(text), 0x414FA339U);
  for (std::size_t cut = 0; cut <= text.size(); ++cut) EXPECT_EQ(crc32(text.substr(cut), crc32(text.substr(0, cut))), 0x414FA339U);
}

TEST(Bytes, FixedOrder) {
  EXPECT_EQ(encode(Position{{1, 2}, 0x0102, 3}).substr(16, 2), "\x02\x01");
  EXPECT_EQ(encode(std::string("ab")), std::string("\x02\0\0\0ab", 6));
}

TEST(Messages, DecodeIsTheInverseOfEncode) {
  for (const auto& [kind, bytes] : samples()) EXPECT_TRUE(try_decode_any(kind, bytes)) << static_cast<int>(kind);
}

TEST(Messages, EveryPrefixIsRefused) {
  for (const auto& [kind, bytes] : samples()) {
    for (std::size_t length = 0; length < bytes.size(); ++length) {
      EXPECT_FALSE(try_decode_any(kind, std::string_view(bytes).substr(0, length))) << static_cast<int>(kind) << " " << length;
    }
    EXPECT_FALSE(try_decode_any(kind, bytes + "x"));
  }
}

TEST(Messages, EveryChangedByteIsRefusedOrDecoded) {
  for (const auto& [kind, bytes] : samples()) {
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      for (const int value : {0, 1, 2, 7, 127, 128, 255}) {
        std::string changed = bytes;
        changed[i] = static_cast<char>(value);
        try_decode_any(kind, changed);
      }
    }
  }
}

TEST(Messages, HugeCountsReserveNothing) {
  Encoder encoder;
  encoder(std::uint64_t{1}, std::uint32_t{0xFFFFFFFF});
  SettingList list;
  EXPECT_FALSE(decode(encoder.out(), list));
  EXPECT_TRUE(list.settings.empty());
}

std::string framed(MessageKind kind, const std::string& content, std::size_t part) {
  std::string out;
  std::size_t at = 0;
  do {
    const std::size_t length = std::min(part, content.size() - at);
    out += frame_header(kind, at + length < content.size(), length) + content.substr(at, length);
    at += length;
    if (at < content.size()) out += frame_header(MessageKind::alive, false, 0);  // a heartbeat between the parts
  } while (at < content.size());
  return out;
}

TEST(Frames, AnyDivisionGivesTheSameMessages) {
  std::string stream;
  Pairs expected = samples();
  expected.emplace_back(MessageKind::settings, std::string(200000, 'x'));
  expected.emplace_back(MessageKind::goodbye, "");
  std::size_t part = 1;
  for (const auto& [kind, content] : expected) {
    stream += framed(kind, content, content.size() > 1000 ? kMaxFrame : part);
    part = part % 17 + 1;
  }
  for (const std::size_t step : {std::size_t{1}, std::size_t{2}, std::size_t{7}, std::size_t{8}, std::size_t{9}, std::size_t{4096}, stream.size()}) {
    FrameReader reader(1000000);
    Pairs received;
    for (std::size_t at = 0; at < stream.size(); at += step) {
      reader.feed(std::string_view(stream).substr(at, step), [&](MessageKind kind, std::string content) {
        if (kind != MessageKind::alive) received.emplace_back(kind, std::move(content));
      });
    }
    EXPECT_EQ(received, expected) << step;
  }
}

TEST(Frames, RefusesWhatIsNotAllowed) {
  const auto refused = [](const std::string& bytes, std::size_t limit = 100) {
    FrameReader reader(limit);
    try {
      reader.feed(bytes, [](MessageKind, std::string) {});
    } catch (const ProtocolError&) {
      return true;
    }
    return false;
  };
  EXPECT_FALSE(refused(frame_header(MessageKind::get, false, 100) + std::string(100, 'x')));
  EXPECT_TRUE(refused(frame_header(MessageKind::get, false, 101)));
  EXPECT_TRUE(refused(frame_header(MessageKind::get, true, 60) + std::string(60, 'x') + frame_header(MessageKind::get, false, 41)));
  EXPECT_TRUE(refused(frame_header(MessageKind::get, false, kMaxFrame + 1), std::size_t{1} << 30));
  EXPECT_TRUE(refused(frame_header(MessageKind::get, true, 1) + "x" + frame_header(MessageKind::list, false, 1)));
  EXPECT_TRUE(refused(frame_header(MessageKind::alive, false, 1)));
  EXPECT_TRUE(refused(frame_header(MessageKind::get, true, 0)));
  EXPECT_TRUE(refused(std::string("\xFF\0\0\0\0\0\0\0", 8)));  // unknown kind
  EXPECT_TRUE(refused(std::string("\x01\x02\0\0\0\0\0\0", 8)));  // unknown flag
  EXPECT_TRUE(refused(std::string("\x01\0\x01\0\0\0\0\0", 8)));  // not zero
  EXPECT_TRUE(refused("GET / HTTP/1.1\r\n\r\n"));
}

TEST(Frames, ListProducerEqualsPlainEncoding) {
  SettingList list;
  list.revision = 9;
  for (int i = 0; i < 3000; ++i) list.settings.push_back({"n" + std::to_string(i), ValueType::string, std::string(static_cast<std::size_t>(i % 300), 'v'), 1, 2, 3, "a"});
  Producer produce = list_producer(encode(list.revision), list.settings.size(), [&](std::size_t i) { return list.settings[i]; });
  std::string out;
  int parts = 1;
  while (produce(out)) ++parts;
  EXPECT_GT(parts, 3);
  EXPECT_EQ(out, encode(list));
  Producer empty = list_producer(encode(std::uint64_t{0}), 0, [&](std::size_t i) { return list.settings[i]; });
  out.clear();
  EXPECT_FALSE(empty(out));
  EXPECT_EQ(out, encode(SettingList{}));
}

TEST(Fuzz, RandomAndDamagedInput) {
  std::mt19937_64 random(20240611);
  const Pairs valid = samples();
  int decoded = 0;
  for (int round = 0; round < 120000; ++round) {
    const auto& [kind, content] = valid[random() % valid.size()];
    std::string bytes = content;
    const int changes = static_cast<int>(random() % 4);
    for (int i = 0; i < changes; ++i) {
      const std::size_t place = random() % (bytes.size() + 1);
      switch (random() % 4) {
        case 0: bytes.insert(place, 1, static_cast<char>(random())); break;
        case 1: bytes.resize(place); break;
        case 2: bytes.insert(place, bytes.substr(random() % (bytes.size() + 1), random() % 20)); break;
        default:
          if (place < bytes.size()) bytes[place] = static_cast<char>(random());
      }
    }
    if (try_decode_any(kind, bytes)) ++decoded;
    std::string stream = framed(kind, bytes, 1 + random() % 64);
    if (random() % 2 == 0) stream[random() % stream.size()] = static_cast<char>(random());
    FrameReader reader(4096);
    try {
      while (!stream.empty()) {
        const std::size_t part = std::min<std::size_t>(stream.size(), 1 + random() % 50);
        reader.feed(stream.substr(0, part), [](MessageKind received, const std::string& message) { try_decode_any(received, message); });
        stream.erase(0, part);
      }
    } catch (const ProtocolError&) {
      // The expected end for most of them.
    }
  }
  EXPECT_GT(decoded, 20000);
}

}  // namespace
}  // namespace vitefa
