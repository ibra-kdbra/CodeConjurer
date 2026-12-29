#include "core/course.hpp"

#include <algorithm>

#include "core/turns.hpp"
#include "core/version.hpp"

namespace marble {

Course::Course(const Level& level, int number, Start start)
    : original_(level), level_(level), number_(number), replay_(std::move(start.replay)), run_(level),
      heading_(level.startHeading()) {
    recording_.levelNumber = number;
    recording_.levelName = level.name;
    recording_.levelSum = level.sum;
    recording_.program = programVersion;
    if (replay_) {
        reader_.emplace(*replay_);
    }
    enter(start.flight ? Phase::flight : Phase::countdown);
}

void Course::enter(Phase phase) {
    phase_ = phase;
    inPhase_ = 0;
}

void Course::restart() {
    run_ = Run(original_);
    tricked_ = tricks_.any();
    if (tricked_) {
        useTricks();
    }
    if (recording_.length() > 0) {
        previous_ = recording_;
    }
    recording_.clear();
    recording_.result.reset();
    if (replay_) {
        reader_.emplace(*replay_);
    }
    heading_ = level_.startHeading();
    waiting_ = 0;
    ++attempts_;
    enter(Phase::countdown);
}

void Course::resumeAfterPause() {
    if (phase_ == Phase::playing) {
        waiting_ = resumeSteps;
    }
}

int Course::countdown() const {
    if (phase_ == Phase::playing && waiting_ > 0) return 1;
    if (phase_ != Phase::countdown) return 0;
    return 3 - inPhase_ / stepsPerSecond;
}

double Course::flash() const { return static_cast<double>(flash_) / flashSteps; }

Course::News Course::step(const Input& input) {
    News news;
    ++shown_;
    flash_ = std::max(flash_ - 1, 0);
    switch (phase_) {
        case Phase::flight:
            inPhase_ += input.hurry ? hurry : 1;
            if (inPhase_ >= flightSteps || input.skip) enter(Phase::descent);
            break;
        case Phase::descent:
            if (++inPhase_ >= descentSteps || input.skip) enter(Phase::countdown);
            break;
        case Phase::countdown:
            if (inPhase_ % stepsPerSecond == 0) news.count = 3 - inPhase_ / stepsPerSecond;
            if (++inPhase_ >= countdownSteps) {
                enter(Phase::playing);
                news.go = true;
            }
            break;
        case Phase::playing: {
            if (waiting_ > 0) {
                --waiting_;
                break;
            }
            Steering steering{input.keys, input.heading};
            if (reader_) {
                const std::optional<Steering> next = reader_->next();
                if (!next) {
                    enter(Phase::watched);
                    news.over = true;
                    break;
                }
                steering = *next;
            }
            if (flying_) {
                fly(input);
                steering.keys = 0;
            }
            heading_ = steering.heading;
            const StepReport report = run_.step(steering);
            if (recording_.length() < longestRun) {
                recording_.add(steering);
            }
            news.hit = report.hit;
            if (run_.state() == Run::State::goal) {
                if (recording_.length() == run_.steps()) recording_.result = run_.steps();  // else it was too long
                news.reached = true;
                enter(Phase::won);
            } else if (run_.state() != Run::State::rolling) {
                news.crushed = run_.state() == Run::State::crushed;
                news.fallen = !news.crushed;
                crushedLast_ = news.crushed;
                if (replay_) {
                    enter(Phase::watched);
                    news.over = true;
                } else {
                    restart();
                    flash_ = flashSteps;
                }
            }
            break;
        }
        case Phase::won:
            if (++inPhase_ == wonSteps) news.over = true;
            break;
        case Phase::watched:
            break;
    }
    return news;
}

void Course::useTricks() {
    level_ = tricks_.apply(original_);
    run_.change(level_, tricks_.feel(), !tricks_.on(Trick::noGoal), tricks_.on(Trick::freeze));
}

void Course::setTricks(const Tricks& tricks) {
    tricks_ = tricks;
    tricked_ = tricked_ || tricks.any();
    useTricks();
    if (tricks.on(Trick::fly) && !flying_) {
        flownTo_ = run_.marble().at + run_.up() * (10 * level_.radius);
    }
    if (!tricks.on(Trick::fly) && flying_) {
        // The marble continues where the camera has been flown to.
        Marble marble;
        marble.at = flownTo_;
        marble.north = run_.marble().north;
        run_.place(marble);
    }
    flying_ = tricks.on(Trick::fly);
}

View Course::flyingView(const Looking& looking) const {
    const vec3 up = run_.up();
    const SineCosine turn = onCircle(looking.headingTurns);
    const SineCosine tilt = onCircle(looking.pitch / 360.0);
    const vec3 north = levelled(run_.marble().north, up);
    const vec3 ahead = north * turn.cosine + cross(north, up) * turn.sine;
    return lookAt(flownTo_, flownTo_ + ahead * tilt.cosine - up * tilt.sine, up);
}

void Course::fly(const Input& input) {
    const View view = flyingView(input.looking);
    const auto pressed = [&](int key) { return input.keys & key ? 0.6 * level_.radius : 0.0; };
    flownTo_ += view.ahead * (pressed(Steering::ahead) - pressed(Steering::back)) +
                view.right * (pressed(Steering::right) - pressed(Steering::left));
}

vec3 Course::marbleAt(double part) const {
    if (phase_ == Phase::won) {
        // Pulled up along the pole while it circles around it.
        const Goal goal = original_.goal();
        const real r = level_.radius;
        const real t = std::min((inPhase_ + part) / wonSteps, 1.0);
        const vec3 from = run_.marble().at - goal.foot;
        const real height = dot(from, goal.up);
        const vec3 side = levelled(from - goal.up * height, goal.up);
        const SineCosine round = onCircle(t * 3.0);
        const real wide = mix(length(from - goal.up * height), 1.8 * r, smoothstep(0.0, 0.2, t));
        return goal.foot + goal.up * (height + smoothstep(0.0, 1.0, t) * 9.0 * r) +
               (side * round.cosine + cross(goal.up, side) * round.sine) * wide;
    }
    return mix(run_.before().at, run_.marble().at, phase_ == Phase::playing && waiting_ == 0 ? part : 1.0);
}

Scene Course::picture(double part, const Looking& looking, int width, int height) {
    Landscape land = run_.landscape();
    if (run_.solid().moves() && phase_ == Phase::playing && waiting_ == 0) {
        land = level_.shape.at(static_cast<real>(run_.motion() - 1) + part);  // between the last two steps
    }
    Scene scene = sceneOf(level_, land);
    const Solid solid(land);
    const vec3 at = marbleAt(part);
    World world;
    world.planet = level_.planet;
    const vec3 up = upAt(world, at);
    const vec3 north = levelled(run_.marble().north, up);

    Chase chase;
    chase.heading = watching() && phase_ != Phase::countdown ? heading_ / 65536.0 : looking.headingTurns;
    chase.pitch = looking.pitch;
    chase.distance = looking.distance;
    View view;
    if (flying_) {
        view = flyingView(looking);
    } else {
        real possible = 0;
        view = chaseView(solid, at, level_.radius, up, north, chase, &possible);
        // Closer at once, farther only slowly: otherwise the picture jumps behind every pillar. The speed is by the
        // time of the game, not by the number of pictures that are drawn.
        const double now = static_cast<double>(shown_) + part;
        const double grown = cameraReturn * std::max(now - reachTime_, 0.0);
        reachTime_ = std::max(now, reachTime_);
        if (possible > reach_ + 0.05) {
            reach_ = std::min<double>(possible, reach_ + grown);
            chase.distance = reach_;
            view = chaseView(solid, at, level_.radius, up, north, chase);
        } else {
            reach_ = possible;
        }
    }
    if (phase_ == Phase::flight || phase_ == Phase::descent) {
        const View far = flightView(level_, phase_ == Phase::flight ? (inPhase_ + part) / flightSteps : 1.0);
        if (phase_ == Phase::flight) {
            view = far;
        } else {
            const real t = smoothstep(0.0, 1.0, (inPhase_ + part) / descentSteps);
            const vec3 ahead = normalize(mix(far.ahead, view.ahead, t));
            const vec3 eye = mix(far.eye, view.eye, t);
            view = lookAt(eye, eye + ahead, normalize(mix(far.up, view.up, t)));
        }
    }
    aim(scene, view, width, height);
    scene.marbleAt = at;
    Rolled rolled = run_.rolled();
    rolled.roll(at - run_.marble().at, up, level_.radius);  // back to the moment between the steps
    scene.marbleX = rolled.x;
    scene.marbleY = rolled.y;
    scene.marbleZ = rolled.z;
    scene.marbleSize = level_.radius;
    scene.flagWave = (static_cast<double>(shown_) + part) * 0.09;
    return scene;
}

}  // namespace marble
