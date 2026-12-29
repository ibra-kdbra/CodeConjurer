// The rules of the simulation.
//
// What keeps units from ever resting on top of each other: every unit has a final place, the place where it rests or is
// going to rest, and no two final places overlap, whatever happens. A new final place is always chosen among those that no
// other unit has, and nothing is put on a final place unless its owner gets another one first.
#include "muster/world.hpp"

#include <deque>
#include <numeric>
#include <stdexcept>

#include "grid.hpp"
#include "ground.hpp"
#include "places.hpp"
#include "search.hpp"

namespace muster {
namespace {

constexpr double budgetPerStep = 25000;               // tests of a line of sight
constexpr int patience = 2 * World::stepsPerSecond;   // steps that a unit waits for its way to open
constexpr double unlimited = 1e18;

bool isFinite(Point p) { return std::isfinite(p.x) && std::isfinite(p.y); }

}  // namespace

const char* nameOf(State state) {
    switch (state) {
        case State::Resting: return "resting";
        case State::Moving: return "moving";
        case State::Waiting: return "waiting";
        case State::Held: return "held";
    }
    return "";
}

const char* explain(Refusal refusal) {
    switch (refusal) {
        case Refusal::None: return "nothing is wrong";
        case Refusal::BadNumber: return "a number is out of range";
        case Refusal::OutsideWorld: return "it does not lie inside the world";
        case Refusal::OnUnit: return "a unit is in the way";
        case Refusal::OnWall: return "a wall is in the way";
        case Refusal::NoRoom: return "there is no room";
        case Refusal::TooMany: return "the world is at its limit";
    }
    return "";
}

struct World::Impl {
    // A search that is going on.
    struct Quest {
        std::vector<Point> detour;  // the way out if something rests on top of the unit
        Point start;                // where the searched part begins
        long version = 0;           // of the ground
        std::unique_ptr<Search> search;
    };
    struct Body {
        UnitId id = 0;
        UnitSpec spec;
        double half = 0;
        Point position;
        Point previous;
        State state = State::Resting;
        Point place;   // the final place
        Point wanted;  // what the order said
        std::deque<Point> further;
        int rank = 0;  // when the place was given out among the places of a group
        long order = 0;    // the number of the order for a group, 0: another reason
        long settled = 0;  // the version of the ground when it came to rest

        std::vector<Point> way;
        std::size_t leg = 0;       // the corner that comes next
        std::size_t freeFrom = 0;  // the way up to this corner may cross resting units
        Point legStart;
        double legDone = 0;

        bool queued = false;   // waits for a search
        int patienceLeft = 0;  // greater than 0: there is no way
        long lookedAt = 0;     // the version of the ground at that time
        std::unique_ptr<Quest> quest;
        bool marked = false;  // belongs to the group that gets an order just now

        bool travels() const { return state == State::Moving || state == State::Waiting; }
        bool hasReservation() const { return travels(); }  // not in the hand: it was moved
    };
    struct Choice {
        Point place;
        bool acrossUnits;  // it can only be reached by crossing resting units
    };

    double width;
    double height;
    Ground ground;
    std::vector<Body> bodies;  // sorted by id
    std::vector<Wall> walls;
    UnitId lastUnit = 0;
    WallId lastWall = 0;
    long steps = 0;
    long lastOrder = 0;
    double budget = budgetPerStep;
    std::deque<UnitId> queue;
    struct Fresh {
        Rect area;
        bool isWall;
    };
    std::vector<Fresh> fresh;  // obstacles whose effect on the ways has not been looked at yet

    Impl(double w, double h) : width(w), height(h), ground(w, h) {}

    Body* find(UnitId id) {
        const auto at = std::lower_bound(bodies.begin(), bodies.end(), id, [](const Body& b, UnitId i) { return b.id < i; });
        return at != bodies.end() && at->id == id ? &*at : nullptr;
    }
    std::shared_ptr<Layer> layerOf(const Body& b) { return ground.layer(b.half, false); }
    std::shared_ptr<Layer> wallsOf(const Body& b) { return ground.layer(b.half, true); }

    // Any place, but not so far away that rounding would be a question.
    Point tidy(Point p) const {
        return snap({std::clamp(p.x, -1000.0, width + 1000), std::clamp(p.y, -1000.0, height + 1000)});
    }

    // --- Where to go ---

    std::optional<Point> nearestOf(PlaceFinder& finder) {
        const long before = finder.looks();
        const auto place = finder.nearest();
        budget -= 100 + (2 + 0.002 * static_cast<double>(bodies.size())) * static_cast<double>(finder.looks() - before);
        return place;
    }
    static std::vector<char> onlyPart(const Regions& regions, int part) {
        std::vector<char> allowed(static_cast<std::size_t>(regions.partCount()), 0);
        if (part >= 0) allowed[static_cast<std::size_t>(part)] = 1;
        return allowed;
    }
    // The parts of the free space that walls do not separate from the unit.
    std::vector<char> partsWithinWalls(const Body& b, const Regions& regions) {
        const std::shared_ptr<Layer> layer = wallsOf(b);
        const Regions& within = layer->regions();
        const int here = within.partAt(b.position);
        std::vector<char> allowed(static_cast<std::size_t>(regions.partCount()));
        for (int part = 0; part < regions.partCount(); ++part)
            allowed[static_cast<std::size_t>(part)] = here < 0 || within.partAt(regions.sampleOf(part)) == here;
        return allowed;
    }
    // The parts that the unit can reach. If something rests on top of it, it may leave to any side.
    std::vector<char> reachableParts(const Body& b, const Regions& regions) {
        const int part = regions.partAt(b.position);
        return part >= 0 ? onlyPart(regions, part) : partsWithinWalls(b, regions);
    }
    template <class Condition>
    void blockReservations(PlaceFinder& finder, double half, Condition&& condition) const {
        for (const Body& other : bodies)
            if (other.hasReservation() && condition(other)) finder.block(squareAround(other.place, half + other.half));
    }

    // The final place for a unit alone, as near to what is wanted as possible. Units in `lost` have none at the moment.
    std::optional<Choice> choosePlace(Body& b, const std::vector<UnitId>& lost) {
        const auto isLost = [&](UnitId id) { return std::find(lost.begin(), lost.end(), id) != lost.end(); };
        const auto others = [&](const Body& other) { return other.id != b.id && !isLost(other.id); };
        const std::shared_ptr<Layer> layer = layerOf(b);
        const Regions& regions = layer->regions();
        PlaceFinder reachable(regions, reachableParts(b, regions), b.wanted, b.position);
        blockReservations(reachable, b.half, others);
        if (const auto place = nearestOf(reachable)) return Choice{*place, false};
        if (!isLost(b.id)) return Choice{b.place, true};
        PlaceFinder any(regions, partsWithinWalls(b, regions), b.wanted, b.position);
        blockReservations(any, b.half, others);
        if (const auto place = nearestOf(any)) return Choice{*place, true};
        return std::nullopt;
    }

    // --- How to get there ---

    // Null if there is no way. The place must be free.
    std::unique_ptr<Quest> begin(Body& b, Point place) {
        const std::shared_ptr<Layer> layer = layerOf(b);
        const Regions& regions = layer->regions();
        const int goal = regions.partAt(place);
        const int here = regions.partAt(b.position);
        auto quest = std::make_unique<Quest>();
        quest->version = ground.version();
        quest->start = b.position;
        if (here < 0) {
            // Get out first: to the side where the place is, unless that is much farther than the nearest side.
            PlaceFinder nearest(regions, partsWithinWalls(b, regions), b.position, b.position);
            PlaceFinder better(regions, onlyPart(regions, goal), b.position, b.position);
            const auto out = nearestOf(nearest);
            const auto outThere = nearestOf(better);
            if (!out && !outThere) return nullptr;
            const bool useNearest = !outThere || (out && distance(*outThere, b.position) > distance(*out, b.position) + 2 * b.spec.size);
            quest->start = useNearest ? *out : *outThere;
            if (!(quest->start == b.position)) quest->detour = wayAcrossUnits(b, quest->start);
            if (useNearest && regions.partAt(quest->start) != goal) return quest;  // it looks again from there
        } else if (here != goal) {
            return nullptr;
        }
        quest->search = std::make_unique<Search>(layer, quest->start, place);
        return quest;
    }

    std::vector<Point> wayAcrossUnits(Body& b, Point to) {
        Search search(wallsOf(b), b.position, to);
        double enough = unlimited;
        if (search.run(enough) == Search::Result::Found) return search.way();
        return {to};
    }

    void setWay(Body& b, std::vector<Point> way, std::size_t freeFrom) {
        b.way = std::move(way);
        b.freeFrom = freeFrom;
        b.leg = 0;
        b.legStart = b.position;
        b.legDone = 0;
        b.state = State::Moving;
        b.patienceLeft = 0;
        b.quest.reset();
    }
    void follow(Body& b, const Quest& quest) {
        std::vector<Point> way = quest.detour;
        const std::size_t freeFrom = way.size();
        if (quest.search) way.insert(way.end(), quest.search->way().begin(), quest.search->way().end());
        setWay(b, std::move(way), freeFrom);
    }
    void enqueue(Body& b) {
        b.way.clear();
        b.quest.reset();
        b.state = State::Waiting;
        b.patienceLeft = 0;
        if (b.queued) return;
        b.queued = true;
        queue.push_back(b.id);
    }
    void waitForWay(Body& b) {
        b.quest.reset();
        b.way.clear();
        b.state = State::Waiting;
        b.patienceLeft = patience;
        b.lookedAt = ground.version();
    }
    // True when the question is settled, false if the budget was not enough.
    bool think(Body& b) {
        while (true) {
            if (!b.quest) {
                b.quest = begin(b, b.place);
                if (!b.quest) {
                    waitForWay(b);
                    return true;
                }
            }
            Quest& quest = *b.quest;
            if (quest.search) {
                const Search::Result result = quest.search->run(budget);
                if (result == Search::Result::Unfinished) return false;
                const bool changed = quest.version != ground.version();
                if (result == Search::Result::Impossible) {
                    b.quest.reset();
                    if (changed) continue;
                    waitForWay(b);
                    return true;
                }
                if (changed && !isOpen(b, quest)) {
                    b.quest.reset();
                    continue;
                }
            }
            follow(b, quest);
            return true;
        }
    }
    bool isOpen(Body& b, const Quest& quest) {
        const std::shared_ptr<Layer> layer = layerOf(b);
        if (quest.detour.empty() && layer->regions().partAt(b.position) < 0) return false;
        Point from = quest.start;
        for (const Point& corner : quest.search->way()) {
            if (!layer->sees(from, corner)) return false;
            from = corner;
        }
        return true;
    }
    void thinkInTurn() {
        while (!queue.empty() && budget > 0) {
            Body* b = find(queue.front());
            if (b && b->queued) {
                if (!think(*b)) return;
                b->queued = false;
            }
            queue.pop_front();
        }
    }

    // --- Coming to rest ---

    void rest(Body& b) {
        b.state = State::Resting;
        b.position = b.place;
        b.way.clear();
        b.quest.reset();
        b.queued = false;
        b.patienceLeft = 0;
        const Rect area = squareAround(b.place, b.half);
        ground.add(Ground::keyOfUnit(b.id), area);
        b.settled = ground.version();
        fresh.push_back({area, false});
    }
    // Goes on to the target after this one and chooses the place there. False if there is none.
    std::optional<bool> takeNextTarget(Body& b) {
        if (b.further.empty()) return std::nullopt;
        b.wanted = b.further.front();
        b.further.pop_front();
        b.order = 0;
        const Choice choice = *choosePlace(b, {});
        b.place = choice.place;
        return choice.acrossUnits;
    }
    void setOut(Body& b, bool acrossUnits) {
        // Where it already is, there is nothing to do: the next target, if there is one.
        while (b.place == b.position && ground.isFree(b.position, b.half)) {
            const std::optional<bool> next = takeNextTarget(b);
            if (!next) {
                rest(b);
                return;
            }
            acrossUnits = *next;
        }
        if (acrossUnits) {
            std::vector<Point> way = wayAcrossUnits(b, b.place);
            const std::size_t length = way.size();
            b.queued = false;
            setWay(b, std::move(way), length);
        } else {
            enqueue(b);
        }
    }
    void setOut(Body& b, const Choice& choice) {
        b.place = choice.place;
        setOut(b, choice.acrossUnits);
    }

    // Does the new obstacle disturb the unit on its way?
    bool disturbs(const Fresh& obstacle, const Body& b) const {
        const Rect area = grown(obstacle.area, b.half);
        const bool onTop = holdsInside(area, b.position);
        if (b.state == State::Waiting) return onTop && !b.queued;
        std::size_t leg = b.leg;
        Point from = b.position;
        if (!obstacle.isWall && b.leg < b.freeFrom) {
            leg = b.freeFrom;
            from = b.way[b.freeFrom - 1];
        } else if (onTop) {
            return true;
        }
        for (; leg < b.way.size(); ++leg) {
            if (enters(area, from, b.way[leg])) return true;
            from = b.way[leg];
        }
        return false;
    }
    void lookAtFresh() {
        while (!fresh.empty()) {
            const std::vector<Fresh> now = std::move(fresh);
            fresh.clear();
            for (Body& b : bodies) {
                if (b.state == State::Held) {
                    if (!ground.isFree(b.position, b.half)) stepAside(b);
                    continue;
                }
                if (!b.travels()) continue;
                for (const Fresh& obstacle : now) {
                    if (!disturbs(obstacle, b)) continue;
                    enqueue(b);
                    break;
                }
            }
            thinkInTurn();
        }
    }
    // For a unit in the hand on which something has come to rest.
    void stepAside(Body& b) {
        const std::shared_ptr<Layer> layer = layerOf(b);
        const Regions& regions = layer->regions();
        PlaceFinder finder(regions, partsWithinWalls(b, regions), b.position, b.position);
        if (const auto place = finder.nearest()) b.position = *place;
    }

    // An obstacle was put into the ground by hand. Units that wanted to rest there, or that a wall has cut off, get another
    // place. If one of them cannot get any, nothing is changed and the answer is false: the obstacle must go again.
    bool makeRoom(const Rect& area, bool isWall, UnitId owner) {
        std::vector<UnitId> lost;
        for (Body& b : bodies) {
            if (b.id == owner || !b.hasReservation()) continue;
            bool isLost = overlaps(squareAround(b.place, b.half), area);
            if (!isLost && isWall) {
                const std::shared_ptr<Layer> layer = wallsOf(b);
                isLost = layer->regions().partAt(b.place) != layer->regions().partAt(b.position);
            }
            if (isLost) lost.push_back(b.id);
        }
        const std::vector<UnitId> disturbed = lost;
        lost.push_back(owner);  // the place that it had before does not count any more
        std::vector<Point> before;
        std::vector<bool> across;
        bool possible = true;
        for (const UnitId id : disturbed) {
            Body& b = *find(id);
            before.push_back(b.place);
            const auto choice = choosePlace(b, lost);
            if (!choice) {
                possible = false;
                break;
            }
            b.place = choice->place;
            across.push_back(choice->acrossUnits);
            lost.erase(lost.begin());
        }
        if (!possible) {
            for (std::size_t i = 0; i < before.size(); ++i) find(disturbed[i])->place = before[i];
            return false;
        }
        fresh.push_back({area, isWall});
        for (std::size_t i = 0; i < disturbed.size(); ++i) {
            Body& b = *find(disturbed[i]);
            setOut(b, across[i]);
        }
        return true;
    }

    // --- Orders ---

    // Steps may not follow at once: until then nobody must be drawn between its last two places.
    void forgetLastStep() {
        if (std::all_of(bodies.begin(), bodies.end(), [](const Body& b) { return b.state == State::Resting; }))
            for (Body& b : bodies) b.previous = b.position;
    }

    void go(const std::vector<UnitId>& selected, Point target);
    void go(Body& b, Point target) {
        b.wanted = target;
        b.order = 0;
        setOut(b, *choosePlace(b, {}));
    }
    // Has exactly this group carried out exactly this order, and has nothing changed since then? Somebody who found the way
    // closed may stand farther away than necessary; without this question the repeated order would send units about again.
    bool isDone(const std::vector<Body*>& group, Point target) const {
        const long order = group.front()->order;
        if (order == 0) return false;
        long settled = 0;
        for (const Body* b : group) {
            if (b->state != State::Resting || b->order != order || !(b->wanted == target)) return false;
            settled = std::max(settled, b->settled);
        }
        const auto others = std::count_if(bodies.begin(), bodies.end(), [&](const Body& b) { return b.order == order && !b.marked; });
        return others == 0 && settled == ground.version();
    }
    void stop(Body& b) {
        b.further.clear();
        if (b.travels()) go(b, b.position);
    }

    // --- Time ---

    // Moves the unit by one step. True if it has arrived and has nothing else to do.
    bool advance(Body& b) {
        double left = b.spec.speed / stepsPerSecond;
        while (b.state == State::Moving && b.leg < b.way.size()) {
            const Point corner = b.way[b.leg];
            const double length = distance(b.legStart, corner);
            if (b.legDone + left < length - 1e-9) {
                b.legDone += left;
                const double part = b.legDone / length;
                const Point at = snap({b.legStart.x + (corner.x - b.legStart.x) * part, b.legStart.y + (corner.y - b.legStart.y) * part});
                b.position = ground.nudge(at, b.half, b.leg < b.freeFrom);
                return false;
            }
            left = std::max(0.0, left - (length - b.legDone));
            b.position = b.legStart = corner;
            b.legDone = 0;
            if (++b.leg < b.way.size()) continue;
            if (!(b.position == b.place)) {
                enqueue(b);
                return false;
            }
            std::optional<bool> across = takeNextTarget(b);
            while (across && b.place == b.position) across = takeNextTarget(b);
            if (!across) return true;
            setOut(b, *across);
            thinkInTurn();
        }
        return false;
    }

    void step() {
        ++steps;
        budget = budgetPerStep;
        for (Body& b : bodies) {
            b.previous = b.position;
            if (b.patienceLeft == 0) continue;
            if (b.lookedAt != ground.version()) {
                b.lookedAt = ground.version();
                const std::shared_ptr<Layer> layer = layerOf(b);
                const Regions& regions = layer->regions();
                if (regions.partAt(b.position) == regions.partAt(b.place)) {
                    enqueue(b);
                    continue;
                }
            }
            // If too many give up at the same time, the others wait a little longer.
            if (b.patienceLeft > 1)
                --b.patienceLeft;
            else if (budget > 0)
                setOut(b, *choosePlace(b, {}));
        }
        lookAtFresh();
        thinkInTurn();
        std::vector<UnitId> arrived;
        for (Body& b : bodies)
            if (b.state == State::Moving && advance(b)) arrived.push_back(b.id);
        for (const UnitId id : arrived) rest(*find(id));
        lookAtFresh();
    }
};

// An order for a group. All its units are taken off the ground first, so that they are no obstacles for each other.
void World::Impl::go(const std::vector<UnitId>& selected, Point target) {
    forgetLastStep();
    std::vector<Body*> group;  // in the order of selection
    for (const UnitId id : selected) {
        Body* b = find(id);
        if (!b || b->state == State::Held || b->marked) continue;
        b->marked = true;
        group.push_back(b);
    }
    if (group.empty()) return;
    if (isDone(group, target)) {
        for (Body* b : group) b->marked = false;
        return;
    }
    ++lastOrder;
    for (Body* b : group) {
        b->order = lastOrder;
        if (b->state == State::Resting) ground.remove(Ground::keyOfUnit(b->id));
        b->state = State::Waiting;
        b->quest.reset();
        b->queued = false;
        b->patienceLeft = 0;
        b->way.clear();
        b->further.clear();
        b->wanted = target;
    }

    // Units of the same size in the same part of the free space can exchange their places.
    struct Class {
        std::shared_ptr<Layer> layer;
        double half;
        int part;
        std::vector<std::size_t> members;  // index in `group`
        std::unique_ptr<PlaceFinder> finder;
    };
    std::vector<Class> classes;
    std::vector<std::size_t> classOf(group.size());
    for (std::size_t i = 0; i < group.size(); ++i) {
        Body& b = *group[i];
        const std::shared_ptr<Layer> layer = layerOf(b);
        const Regions& regions = layer->regions();
        int part = regions.partAt(b.position);
        if (part < 0) {
            PlaceFinder out(regions, partsWithinWalls(b, regions), b.position, b.position);
            if (const auto place = out.nearest()) part = regions.partAt(*place);
        }
        const auto same = std::find_if(classes.begin(), classes.end(), [&](const Class& c) { return c.half == b.half && c.part == part; });
        classOf[i] = static_cast<std::size_t>(same - classes.begin());
        if (same == classes.end()) classes.push_back({layer, b.half, part, {}, nullptr});
        classes[classOf[i]].members.push_back(i);
    }

    const auto outside = [](const Body& other) { return !other.marked; };
    // Places are given out in the order of the numbers, so that the same units get the same places again.
    std::vector<std::size_t> turn(group.size());
    std::iota(turn.begin(), turn.end(), std::size_t{0});
    std::sort(turn.begin(), turn.end(), [&](std::size_t a, std::size_t b) { return group[a]->id < group[b]->id; });

    std::vector<Point> places(group.size());
    std::vector<int> ranks(group.size());
    bool enough = true;
    {
        for (Class& c : classes) {
            const Regions& regions = c.layer->regions();
            Point middle;
            for (const std::size_t i : c.members) {
                middle.x += group[i]->position.x / static_cast<double>(c.members.size());
                middle.y += group[i]->position.y / static_cast<double>(c.members.size());
            }
            c.finder = std::make_unique<PlaceFinder>(regions, onlyPart(regions, c.part), target, middle);
            for (const std::size_t i : c.members) c.finder->prefer(group[i]->place, group[i]->rank);
            blockReservations(*c.finder, c.half, outside);
        }
        int rank = 0;
        for (const std::size_t i : turn) {
            const auto place = classes[classOf[i]].finder->nearest();
            if (!place) {
                enough = false;
                break;
            }
            places[i] = *place;
            ranks[i] = rank++;
            for (Class& c : classes) c.finder->block(squareAround(*place, c.half + group[i]->half));
        }
    }

    std::vector<std::size_t> bySelection;  // index of the place that the unit gets without any exchange
    if (enough) {
        // Without exchange: the first selected unit gets the best place of its class, and so on.
        std::vector<Point> given = places;
        std::vector<int> givenRanks = ranks;
        for (const Class& c : classes) {
            std::vector<std::size_t> best = c.members;
            std::sort(best.begin(), best.end(), [&](std::size_t a, std::size_t b) { return ranks[a] < ranks[b]; });
            for (std::size_t k = 0; k < best.size(); ++k) {
                given[c.members[k]] = places[best[k]];
                givenRanks[c.members[k]] = ranks[best[k]];
            }
        }
        places = given;
        ranks = givenRanks;
        // Two units exchange their places if that makes their straight ways shorter together.
        std::vector<double> cost(group.size());
        for (std::size_t i = 0; i < group.size(); ++i) cost[i] = distance(group[i]->position, places[i]);
        long tests = 2'000'000;
        bool changed = true;
        while (changed && tests > 0) {
            changed = false;
            for (const Class& c : classes) {
                for (std::size_t a = 0; a < c.members.size(); ++a) {
                    const std::size_t i = c.members[a];
                    for (std::size_t b = a + 1; b < c.members.size(); ++b) {
                        const std::size_t j = c.members[b];
                        const double forI = distance(group[i]->position, places[j]);
                        const double forJ = distance(group[j]->position, places[i]);
                        if (forI + forJ >= cost[i] + cost[j] - 1e-6) continue;
                        cost[i] = forI;
                        cost[j] = forJ;
                        std::swap(places[i], places[j]);
                        std::swap(ranks[i], ranks[j]);
                        changed = true;
                    }
                    tests -= static_cast<long>(c.members.size() - a);
                }
            }
        }
        // The ways may not be straight. The exchange counts only if it does not make them longer.
        const auto findWays = [&](const std::vector<Point>& to, double limit, bool& straight) {
            std::vector<std::unique_ptr<Quest>> quests;
            double sum = 0;
            for (std::size_t i = 0; i < group.size(); ++i) {
                quests.push_back(begin(*group[i], to[i]));
                Quest* quest = quests.back().get();
                if (!quest || !quest->search || sum > limit || quest->search->run(budget) != Search::Result::Found) {
                    sum = unlimited;
                    limit = -1;
                    continue;
                }
                if (quest->search->way().size() > 1 || !quest->detour.empty()) straight = false;
                sum += lengthOfWay(group[i]->position, quest->detour) + lengthOfWay(quest->start, quest->search->way());
            }
            return std::pair{sum, std::move(quests)};
        };
        bool straight = true;
        auto [sum, quests] = findWays(places, unlimited, straight);
        double atLeast = 0;  // no way is shorter than the straight line
        for (std::size_t i = 0; i < group.size(); ++i) atLeast += distance(group[i]->position, given[i]);
        if (!straight && atLeast < sum && sum < unlimited && places != given) {
            auto [otherSum, otherQuests] = findWays(given, sum, straight);
            if (otherSum < sum - 1e-6) {
                quests = std::move(otherQuests);
                places = given;
                ranks = givenRanks;
            }
        }
        for (std::size_t i = 0; i < group.size(); ++i) group[i]->quest = std::move(quests[i]);
    } else {
        // Not everybody can come near. Now nobody gives up its old place before it has a better one.
        long rounds = std::max<long>(1, std::min<long>(8, 400 / static_cast<long>(group.size())));
        for (std::size_t i = 0; i < group.size(); ++i) {
            places[i] = group[i]->place;
            ranks[i] = group[i]->rank;
        }
        bool changed = true;
        while (changed && rounds-- > 0) {
            changed = false;
            long units = 400;
            for (const std::size_t i : turn) {
                if (units-- == 0) break;
                Body& b = *group[i];
                const Class& c = classes[classOf[i]];
                const Regions& regions = c.layer->regions();
                PlaceFinder finder(regions, onlyPart(regions, c.part), target, b.position);
                blockReservations(finder, b.half, outside);
                for (std::size_t j = 0; j < group.size(); ++j)
                    if (j != i) finder.block(squareAround(places[j], b.half + group[j]->half));
                const auto place = finder.nearest();
                const Point aim = clampInto(regions.bounds(), target);
                if (!place) continue;
                if (regions.partAt(places[i]) == c.part && squaredDistance(*place, aim) >= squaredDistance(places[i], aim)) continue;
                places[i] = *place;
                changed = true;
            }
        }
    }

    for (std::size_t i = 0; i < group.size(); ++i) {
        group[i]->place = places[i];
        group[i]->rank = ranks[i];
        group[i]->marked = false;
    }
    for (Body* b : group)
        if (b->place == b->position && ground.isFree(b->position, b->half)) rest(*b);
    for (Body* b : group) {
        if (b->state == State::Resting) continue;
        std::unique_ptr<Quest> quest = std::move(b->quest);
        enqueue(*b);
        b->quest = std::move(quest);
    }
}

// --- The public side ---

World::World(double width, double height) {
    const auto isSide = [](double v) { return v >= smallestSide && v <= largestSide; };
    if (!isSide(width) || !isSide(height)) throw std::invalid_argument("the sides of a world are 100 to 20000 pixels long");
    impl_ = std::make_unique<Impl>(snap(width), snap(height));
}
World::~World() = default;
World::World(World&&) noexcept = default;
World& World::operator=(World&&) noexcept = default;

double World::width() const { return impl_->width; }
double World::height() const { return impl_->height; }

namespace {

void say(Refusal* why, Refusal what) {
    if (why) *why = what;
}

}  // namespace

std::optional<UnitId> World::addUnit(Point centre, const UnitSpec& spec, Refusal* why) {
    Impl& w = *impl_;
    say(why, Refusal::BadNumber);
    if (!isFinite(centre) || !(spec.size >= smallestUnit && spec.size <= largestUnit)) return std::nullopt;
    if (!(spec.speed >= slowest && spec.speed <= fastest) || spec.colour > 0xFFFFFF) return std::nullopt;
    say(why, Refusal::TooMany);
    if (w.bodies.size() >= mostUnits) return std::nullopt;
    Impl::Body b;
    b.half = snap(spec.size / 2);
    b.spec = spec;
    b.spec.size = 2 * b.half;
    b.spec.speed = snap(spec.speed);
    say(why, Refusal::OutsideWorld);
    if (std::abs(centre.x) > 2 * largestSide || std::abs(centre.y) > 2 * largestSide) return std::nullopt;
    b.position = b.previous = b.place = b.wanted = snap(centre);
    if (!holds(w.ground.boundsFor(b.half), b.position)) return std::nullopt;
    say(why, w.ground.isFreeOfWalls(b.position, b.half) ? Refusal::OnUnit : Refusal::OnWall);
    if (!w.ground.isFree(b.position, b.half)) return std::nullopt;
    b.id = w.lastUnit + 1;
    const Rect area = squareAround(b.position, b.half);
    w.ground.add(Ground::keyOfUnit(b.id), area);
    say(why, Refusal::NoRoom);
    if (!w.makeRoom(area, false, b.id)) {
        w.ground.remove(Ground::keyOfUnit(b.id));
        return std::nullopt;
    }
    ++w.lastUnit;
    w.bodies.push_back(std::move(b));
    w.lookAtFresh();
    say(why, Refusal::None);
    return w.lastUnit;
}

std::optional<UnitId> World::addUnitNear(Point centre, const UnitSpec& spec, Refusal* why) {
    Impl& w = *impl_;
    say(why, Refusal::BadNumber);
    if (!isFinite(centre) || !(spec.size >= smallestUnit && spec.size <= largestUnit)) return std::nullopt;
    say(why, Refusal::OutsideWorld);
    if (spec.size > std::min(w.width, w.height)) return std::nullopt;
    const double half = snap(spec.size / 2);
    const std::shared_ptr<Layer> layer = w.ground.layer(half, false);
    const Regions& regions = layer->regions();
    const Point wanted = w.tidy(centre);
    PlaceFinder finder(regions, std::vector<char>(static_cast<std::size_t>(regions.partCount()), 1), wanted, wanted);
    w.blockReservations(finder, half, [](const Impl::Body&) { return true; });
    say(why, Refusal::NoRoom);
    const auto place = finder.nearest();
    if (!place) return std::nullopt;
    return addUnit(*place, spec, why);
}

bool World::removeUnit(UnitId id) {
    Impl& w = *impl_;
    const Impl::Body* b = w.find(id);
    if (!b) return false;
    if (b->state == State::Resting) w.ground.remove(Ground::keyOfUnit(id));
    w.bodies.erase(w.bodies.begin() + (b - w.bodies.data()));
    return true;
}

Refusal World::checkWall(Rect area) const {
    const Impl& w = *impl_;
    if (!isFinite({area.left, area.top}) || !isFinite({area.right, area.bottom})) return Refusal::BadNumber;
    // What counts is the wall as it is stored: a saved map says 1198.084 for a side of 1198.083984375.
    area = {snap(area.left), snap(area.top), snap(area.right), snap(area.bottom)};
    if (area.width() < 1 || area.height() < 1) return Refusal::BadNumber;
    if (area.left < 0 || area.top < 0 || area.right > w.width || area.bottom > w.height) return Refusal::OutsideWorld;
    if (w.walls.size() >= mostWalls) return Refusal::TooMany;
    for (const Impl::Body& b : w.bodies)
        if (overlaps(area, squareAround(b.position, b.half))) return Refusal::OnUnit;
    return Refusal::None;
}

std::optional<WallId> World::addWall(Rect area, Refusal* why) {
    Impl& w = *impl_;
    const Refusal refusal = checkWall(area);
    say(why, refusal);
    if (refusal != Refusal::None) return std::nullopt;
    area = {snap(area.left), snap(area.top), snap(area.right), snap(area.bottom)};
    const WallId id = w.lastWall + 1;
    w.ground.add(Ground::keyOfWall(id), area);
    if (!w.makeRoom(area, true, 0)) {
        w.ground.remove(Ground::keyOfWall(id));
        say(why, Refusal::NoRoom);
        return std::nullopt;
    }
    ++w.lastWall;
    w.walls.push_back({id, area});
    w.lookAtFresh();
    return id;
}

bool World::removeWall(WallId id) {
    Impl& w = *impl_;
    if (std::erase_if(w.walls, [&](const Wall& wall) { return wall.id == id; }) == 0) return false;
    w.ground.remove(Ground::keyOfWall(id));
    return true;
}

void World::go(const std::vector<UnitId>& units, Point target) {
    if (!isFinite(target)) return;
    impl_->go(units, impl_->tidy(target));
    impl_->lookAtFresh();
    impl_->thinkInTurn();
}

void World::goAfterwards(const std::vector<UnitId>& units, Point target) {
    if (!isFinite(target)) return;
    std::vector<UnitId> idle;
    for (const UnitId id : units) {
        Impl::Body* b = impl_->find(id);
        if (!b) continue;
        if (b->travels())
            b->further.push_back(impl_->tidy(target));
        else
            idle.push_back(id);
    }
    if (!idle.empty()) go(idle, target);
}

void World::stop(const std::vector<UnitId>& units) {
    for (const UnitId id : units)
        if (Impl::Body* b = impl_->find(id)) impl_->stop(*b);
    impl_->lookAtFresh();
    impl_->thinkInTurn();
}

bool World::grab(UnitId id) {
    Impl::Body* b = impl_->find(id);
    if (!b || b->state == State::Held) return false;
    impl_->forgetLastStep();
    if (b->state == State::Resting) impl_->ground.remove(Ground::keyOfUnit(id));
    b->state = State::Held;
    b->order = 0;
    b->way.clear();
    b->further.clear();
    b->quest.reset();
    b->queued = false;
    b->patienceLeft = 0;
    if (!impl_->ground.isFree(b->position, b->half)) impl_->stepAside(*b);
    return true;
}

void World::drag(UnitId id, Point centre) {
    Impl::Body* b = impl_->find(id);
    if (!b || b->state != State::Held || !isFinite(centre)) return;
    b->position = b->previous = impl_->ground.slide(b->position, impl_->tidy(centre), b->half);
}

void World::release(UnitId id) {
    Impl& w = *impl_;
    Impl::Body* b = w.find(id);
    if (!b || b->state != State::Held) return;
    const Rect area = squareAround(b->position, b->half);
    if (w.ground.isFree(b->position, b->half)) {
        w.ground.add(Ground::keyOfUnit(id), area);
        if (w.makeRoom(area, false, id)) {
            b->place = b->wanted = b->position;
            b->state = State::Resting;
            w.lookAtFresh();
            return;
        }
        w.ground.remove(Ground::keyOfUnit(id));
    }
    b->state = State::Waiting;
    w.go(*b, b->position);
    w.lookAtFresh();
    w.thinkInTurn();
}

void World::step() { impl_->step(); }
long World::steps() const { return impl_->steps; }

bool World::atRest() const {
    return std::all_of(impl_->bodies.begin(), impl_->bodies.end(), [](const Impl::Body& b) { return b.state == State::Resting; });
}

const std::vector<Wall>& World::walls() const { return impl_->walls; }
std::size_t World::unitCount() const { return impl_->bodies.size(); }

std::vector<UnitId> World::unitIds() const {
    std::vector<UnitId> ids;
    for (const Impl::Body& b : impl_->bodies) ids.push_back(b.id);
    return ids;
}

namespace {

template <class Body>
Unit describe(const Body& b) {
    Unit unit{b.id, b.spec, b.position, b.previous, b.state, {}, {b.further.begin(), b.further.end()}};
    if (b.travels()) unit.target = b.place;
    return unit;
}

}  // namespace

std::optional<Unit> World::unit(UnitId id) const {
    const Impl::Body* b = impl_->find(id);
    if (!b) return std::nullopt;
    return describe(*b);
}

std::vector<Unit> World::units() const {
    std::vector<Unit> all;
    all.reserve(impl_->bodies.size());
    for (const Impl::Body& b : impl_->bodies) all.push_back(describe(b));
    return all;
}

std::vector<Point> World::way(UnitId id) const {
    const Impl::Body* b = impl_->find(id);
    if (!b || b->state != State::Moving) return {};
    return {b->way.begin() + static_cast<std::ptrdiff_t>(b->leg), b->way.end()};
}

Point World::finalPlace(UnitId id) const {
    const Impl::Body* b = impl_->find(id);
    return b ? b->place : Point{};
}

std::optional<std::pair<UnitId, UnitId>> World::findOverlap() const {
    std::vector<const Impl::Body*> resting;
    for (const Impl::Body& b : impl_->bodies)
        if (b.state == State::Resting) resting.push_back(&b);
    std::sort(resting.begin(), resting.end(), [](const Impl::Body* a, const Impl::Body* b) { return a->position.x - a->half < b->position.x - b->half; });
    for (std::size_t i = 0; i < resting.size(); ++i) {
        const Rect area = squareAround(resting[i]->position, resting[i]->half);
        for (std::size_t j = i + 1; j < resting.size(); ++j) {
            const Rect other = squareAround(resting[j]->position, resting[j]->half);
            if (other.left >= area.right) break;
            if (overlaps(area, other)) return std::pair{resting[i]->id, resting[j]->id};
        }
    }
    return std::nullopt;
}

}  // namespace muster
