#include "commander.hpp"

#include <algorithm>
#include <cmath>

#include "muster/map.hpp"

namespace muster {
namespace {

constexpr double clickTolerance = 4;    // pixels; a longer movement is a drag
constexpr double doubleClickTime = 0.4;
constexpr double escapeTime = 1;
constexpr double messageTime = 4;
constexpr double wallGrid = 10;
constexpr double viewSpeed = 900;       // pixels of the window per second
constexpr double viewStep = 40;         // for a short press of an arrow key
constexpr double wheelFactor = 1.2;

bool isNear(Point a, Point b) { return distance(a, b) <= clickTolerance; }

Rect between(Point a, Point b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)}; }

int arrowOf(Key key) {
    return key >= Key::Left && key <= Key::Down ? static_cast<int>(key) - static_cast<int>(Key::Left) : -1;
}

}  // namespace

std::optional<Key> keyNamed(const std::string& name) {
    if (name.size() == 1) {
        const char c = name[0] >= 'a' && name[0] <= 'z' ? static_cast<char>(name[0] - 'a' + 'A') : name[0];
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return keyOf(c);
    }
    static const std::map<std::string, Key> names{
        {"Escape", Key::Escape}, {"Delete", Key::Delete}, {"F1", Key::Help}, {"Left", Key::Left}, {"Right", Key::Right},
        {"Up", Key::Up}, {"Down", Key::Down}, {"Shift", Key::Shift}, {"Ctrl", Key::Ctrl}, {"Alt", Key::Alt}};
    const auto found = names.find(name);
    if (found == names.end()) return std::nullopt;
    return found->second;
}

Commander::Commander(World& world, const Settings& settings)
    : world_(world),
      settings_(settings),
      camera_(world.width(), world.height(), settings.width, settings.height),
      pointer_{settings.width / 2.0, settings.height / 2.0} {}

// --- What the picture shows ---

Point Commander::shownPlace(const Unit& unit) const {
    return {unit.previous.x + (unit.position.x - unit.previous.x) * fraction_, unit.previous.y + (unit.position.y - unit.previous.y) * fraction_};
}

std::vector<Unit> Commander::unitsFromBelow() const {
    std::vector<Unit> units = world_.units();
    std::stable_partition(units.begin(), units.end(), [](const Unit& u) { return u.state == State::Resting; });
    return units;
}

std::optional<Unit> Commander::unitAt(Point place) const {
    const std::vector<Unit> units = unitsFromBelow();
    for (auto u = units.rbegin(); u != units.rend(); ++u) {
        const Point centre = shownPlace(*u);
        const double half = u->spec.size / 2;
        // The left and the upper edge belong to the unit, the others do not.
        if (place.x >= centre.x - half && place.x < centre.x + half && place.y >= centre.y - half && place.y < centre.y + half) return *u;
    }
    return std::nullopt;
}

std::vector<UnitId> Commander::unitsIn(const Rect& area) const {
    std::vector<UnitId> found;
    for (const Unit& u : world_.units()) {
        const Point centre = shownPlace(u);
        const double half = u.spec.size / 2;
        if (area.right >= centre.x - half && area.left < centre.x + half && area.bottom >= centre.y - half && area.top < centre.y + half)
            found.push_back(u.id);
    }
    return found;
}

std::optional<Rect> Commander::area() const {
    if (action_ != Action::Area) return std::nullopt;
    return between(pressWorld_, pointer());
}

Rect Commander::wallFrom(Point a, Point b) const {
    const Rect r = between(a, b);
    const auto down = [](double v) { return std::floor(v / wallGrid) * wallGrid; };
    const auto up = [](double v) { return std::ceil(v / wallGrid) * wallGrid; };
    return {std::clamp(down(r.left), 0.0, world_.width()), std::clamp(down(r.top), 0.0, world_.height()),
            std::clamp(up(r.right), 0.0, world_.width()), std::clamp(up(r.bottom), 0.0, world_.height())};
}

std::optional<Commander::Draft> Commander::draft() const {
    if (action_ != Action::DrawWall) return std::nullopt;
    const Rect wall = wallFrom(pressWorld_, pointer());
    return Draft{wall, world_.checkWall(wall) == Refusal::None};
}

bool Commander::isBusy(double now) const {
    const bool scrolls = std::find(arrows_.begin(), arrows_.end(), true) != arrows_.end();
    return scrolls || (mark_ && now < mark_->since + markTime) || (!message_.empty() && now < messageEnd_) || (!paused_ && !world_.atRest());
}

const std::string& Commander::message(double now) const {
    static const std::string nothing;
    return now < messageEnd_ ? message_ : nothing;
}

void Commander::say(const std::string& text, double now) {
    message_ = text;
    messageEnd_ = now + messageTime;
}

// --- Inputs ---

void Commander::handle(const Input& input, double now) {
    if (input.type != Input::Type::MouseMove) forgetRemoved();
    switch (input.type) {
        case Input::Type::MouseMove: mouseMove(input.place); break;
        case Input::Type::MouseDown: mouseDown(input, now); break;
        case Input::Type::MouseUp: mouseUp(input, now); break;
        case Input::Type::Wheel:
            pointer_ = input.place;
            camera_.zoom(std::pow(wheelFactor, std::clamp(input.turns, -20.0, 20.0)), pointer_);
            mouseMove(input.place);
            break;
        case Input::Type::KeyDown:
            if (!input.repeated) keyDown(input.key, now);
            break;
        case Input::Type::KeyUp:
            if (input.key == Key::Shift) shift_ = false;
            if (input.key == Key::Ctrl) ctrl_ = false;
            if (input.key == Key::Alt) alt_ = false;
            if (arrowOf(input.key) >= 0) arrows_[static_cast<std::size_t>(arrowOf(input.key))] = false;
            break;
        case Input::Type::FocusLost:
            cancel();
            shift_ = ctrl_ = alt_ = false;
            arrows_.fill(false);
            break;
        case Input::Type::Resize: camera_.resize(input.width, input.height); break;
    }
}

void Commander::pass(double seconds) {
    const double dx = (arrows_[1] ? 1 : 0) - (arrows_[0] ? 1 : 0);
    const double dy = (arrows_[3] ? 1 : 0) - (arrows_[2] ? 1 : 0);
    if (dx == 0 && dy == 0) return;
    camera_.move(dx * viewSpeed * seconds, dy * viewSpeed * seconds);
    mouseMove(pointer_);
}

void Commander::mouseMove(Point place) {
    const Point before = pointer_;
    pointer_ = place;
    if (action_ == Action::Press && !isNear(place, pressPlace_)) startDragging();
    if (action_ == Action::MoveView) camera_.move(before.x - place.x, before.y - place.y);
    if (action_ == Action::DragUnit) world_.drag(pressedUnit_->id, {pointer().x + grip_.x, pointer().y + grip_.y});
}

void Commander::startDragging() {
    if (pressedUnit_ && (alt_ || editing_ || settings_.dragUnits)) {
        action_ = Action::None;
        const auto unit = world_.unit(pressedUnit_->id);
        if (!unit || !world_.grab(unit->id)) return;
        action_ = Action::DragUnit;
        grip_ = {unit->position.x - pressWorld_.x, unit->position.y - pressWorld_.y};
    } else {
        action_ = editing_ ? Action::DrawWall : Action::Area;
    }
}

void Commander::mouseDown(const Input& input, double now) {
    mouseMove(input.place);
    if (action_ != Action::None) return;  // the button that has started something must end it first
    actionButton_ = input.button;
    pressPlace_ = input.place;
    pressWorld_ = pointer();
    if (input.button == Button::Middle) {
        action_ = Action::MoveView;
    } else if (input.button == Button::Right) {
        order(pressWorld_, now);
    } else {
        action_ = Action::Press;
        pressedUnit_ = unitAt(pressWorld_);
        isDoubleClick_ = now - lastClick_ <= doubleClickTime && isNear(input.place, lastClickPlace_);
        lastClick_ = isDoubleClick_ ? -1e9 : now;
        lastClickPlace_ = input.place;
    }
}

void Commander::mouseUp(const Input& input, double now) {
    mouseMove(input.place);
    if (action_ == Action::None || input.button != actionButton_) return;
    const Action finished = action_;
    if (finished == Action::Press) {
        click();
    } else if (finished == Action::Area) {
        std::vector<UnitId> found = unitsIn(*area());
        if (shift_) {
            for (const UnitId id : found)
                if (std::find(selection_.begin(), selection_.end(), id) == selection_.end()) selection_.push_back(id);
        } else {
            selection_ = std::move(found);
        }
    } else if (finished == Action::DragUnit) {
        world_.release(pressedUnit_->id);
    } else if (finished == Action::DrawWall) {
        Refusal why = Refusal::None;
        if (!world_.addWall(draft()->wall, &why)) say(std::string("No wall here: ") + explain(why), now);
    }
    action_ = Action::None;
}

void Commander::click() {
    if (!pressedUnit_) {
        if (!shift_) selection_.clear();
        return;
    }
    const UnitId id = pressedUnit_->id;
    if (isDoubleClick_) {
        std::vector<UnitId> alike;
        const Rect window = camera_.visible();
        for (const UnitId other : unitsIn(window))
            if (world_.unit(other)->spec == pressedUnit_->spec) alike.push_back(other);
        selection_ = std::move(alike);
        return;
    }
    const auto at = std::find(selection_.begin(), selection_.end(), id);
    if (!shift_)
        selection_.assign(1, id);
    else if (at == selection_.end())
        selection_.push_back(id);
    else
        selection_.erase(at);
}

void Commander::cancel() {
    if (action_ == Action::DragUnit) world_.release(pressedUnit_->id);
    action_ = Action::None;
}

void Commander::order(Point place, double now) {
    if (editing_) {
        const auto& walls = world_.walls();
        const auto hit = std::find_if(walls.rbegin(), walls.rend(), [&](const Wall& w) {
            return place.x >= w.area.left && place.x < w.area.right && place.y >= w.area.top && place.y < w.area.bottom;
        });
        if (hit != walls.rend()) world_.removeWall(hit->id);
        return;
    }
    if (selection_.empty()) return;
    if (const auto unit = unitAt(place)) place = unit->position;
    if (shift_)
        world_.goAfterwards(selection_, place);
    else
        world_.go(selection_, place);
    mark_ = Mark{place, now};
}

void Commander::keyDown(Key key, double now) {
    if (key == Key::Shift) shift_ = true;
    if (key == Key::Ctrl) ctrl_ = true;
    if (key == Key::Alt) alt_ = true;
    if (const int arrow = arrowOf(key); arrow >= 0) {
        arrows_[static_cast<std::size_t>(arrow)] = true;
        camera_.move(arrow == 0 ? -viewStep : arrow == 1 ? viewStep : 0, arrow == 2 ? -viewStep : arrow == 3 ? viewStep : 0);
        mouseMove(pointer_);
        return;
    }
    const auto is = [&](char c) { return key == keyOf(c); };
    if (ctrl_) {
        if (is('A')) {
            selection_ = world_.unitIds();
        } else if (is('S')) {
            saveError_ = saveMap(world_, settings_.mapFile);
            say(saveError_ ? "Not saved: " + *saveError_ : "Saved: " + settings_.mapFile, now);
        } else if (key >= keyOf('1') && key <= keyOf('9')) {
            groups_[static_cast<std::size_t>(static_cast<int>(key) - '0')] = selection_;
        }
        return;
    }
    if (const auto own = bindings_.find(key); own != bindings_.end()) {
        own->second(*this, now);
        return;
    }
    if (key == Key::Escape) {
        if (action_ != Action::None) {
            cancel();
        } else if (helpIsOpen_) {
            helpIsOpen_ = false;
        } else if (now - lastEscape_ <= escapeTime) {
            wantsToEnd_ = true;
        } else {
            lastEscape_ = now;
            say("Press Escape again to end", now);
        }
    } else if (key == Key::Delete) {
        cancel();
        for (const UnitId id : selection_) world_.removeUnit(id);
        selection_.clear();
    } else if (key == Key::Help) {
        helpIsOpen_ = !helpIsOpen_;
    } else if (is('N')) {
        create({}, now);
    } else if (is('S')) {
        world_.stop(selection_);
    } else if (is('E')) {
        cancel();
        editing_ = !editing_;
    } else if (is('P')) {
        paused_ = !paused_;
    } else if (key >= keyOf('1') && key <= keyOf('9')) {
        selection_ = groups_[static_cast<std::size_t>(static_cast<int>(key) - '0')];
        forgetRemoved();
    }
}

std::optional<UnitId> Commander::create(const UnitSpec& spec, double now) {
    Refusal why = Refusal::None;
    const auto id = world_.addUnitNear(pointer(), spec, &why);
    if (!id) say(std::string("No new unit: ") + explain(why), now);
    return id;
}

void Commander::select(std::vector<UnitId> units) {
    selection_.clear();
    for (const UnitId id : units)
        if (std::find(selection_.begin(), selection_.end(), id) == selection_.end()) selection_.push_back(id);
    forgetRemoved();
}

// Units can also be removed without the commander.
void Commander::forgetRemoved() {
    const auto isGone = [&](UnitId id) { return !world_.unit(id); };
    std::erase_if(selection_, isGone);
    if (action_ == Action::DragUnit && isGone(pressedUnit_->id)) action_ = Action::None;
}

}  // namespace muster
