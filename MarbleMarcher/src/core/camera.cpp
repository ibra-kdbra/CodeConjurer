#include "core/camera.hpp"

#include "core/turns.hpp"

namespace marble {

View lookAt(const vec3& eye, const vec3& target, const vec3& up) {
    View view;
    view.eye = eye;
    view.ahead = normalize(target - eye);
    vec3 right = cross(view.ahead, up);
    if (dot(right, right) < 1e-10) {
        right = cross(view.ahead, abs(up.x) < 0.9 ? vec3(1, 0, 0) : vec3(0, 0, 1));
    }
    view.right = normalize(right);
    view.up = cross(view.right, view.ahead);
    return view;
}

View chaseView(const Surface& surface, const vec3& marble, real radius, const vec3& up, const vec3& north,
               const Chase& chase, real* reached) {
    const SineCosine turn = onCircle(chase.heading);
    const SineCosine tilt = onCircle(chase.pitch / 360.0);
    const vec3 ahead = north * turn.cosine + cross(north, up) * turn.sine;
    const vec3 back = up * tilt.sine - ahead * tilt.cosine;

    const real wanted = chase.distance * radius;
    const real margin = 0.2 * radius;
    real t = 0;
    for (int i = 0; i < 200 && t < wanted; ++i) {
        const real free = surface.clearance(marble + back * t) - margin;
        if (free < 0.01 * radius) {
            break;
        }
        t += free;
    }
    t = max(min(t, wanted), 1.3 * radius);
    if (reached != nullptr) {
        *reached = t / radius;
    }
    const vec3 eye = marble + back * t;
    // Looks a little over the marble, so that the way ahead has the larger part of the picture.
    const vec3 target = marble + up * (1.6 * radius) + ahead * (2.0 * radius);
    return lookAt(eye, target, up);
}

real landscapeReach(const Level& level) {
    if (level.planet) {
        return max(length(level.start), length(level.flag)) * 1.1;
    }
    return max(1.5, max(length(level.start), length(level.flag)) * 1.05);
}

View flightView(const Level& level, real part) {
    const real reach = landscapeReach(level);
    const SineCosine round = onCircle(level.heading / 360.0 + 0.5 + part);
    const real height = level.planet ? 0.5 : 0.65;
    const vec3 eye = vec3(round.sine, 0, -round.cosine) * (reach * 1.6) +
                     vec3(0, reach * height + (level.planet ? 0 : max(level.start.y, level.flag.y)), 0);
    return lookAt(eye, level.planet ? vec3(0, 0, 0) : (level.start + level.flag) * 0.35, {0, 1, 0});
}

Scene sceneOf(const Level& level, const Landscape& landscape) {
    Scene scene;
    static_cast<Landscape&>(scene) = landscape;
    const SineCosine height = onCircle(level.look.sunHeight / 360.0);
    const SineCosine heading = onCircle(level.look.sunHeading / 360.0);
    scene.skyUp = {0, 1, 0};
    scene.sunWay = {heading.sine * height.cosine, height.sine, -heading.cosine * height.cosine};
    scene.sunColour = level.look.sun;
    scene.zenithColour = level.look.zenith;
    scene.horizonColour = level.look.horizon;
    scene.stoneA = level.look.stoneA;
    scene.stoneB = level.look.stoneB;
    scene.stoneC = level.look.stoneC;
    scene.farAway = max(landscapeReach(level) * 8.0, 20.0);
    scene.hollowReach = 5.0 * level.radius;
    scene.patterns = 1.0;
    scene.roundWorld = level.planet ? 1 : 0;
    scene.carriedRounds = level.shape.moves() ? std::min(level.shape.rounds, 4) : 0;
    scene.layers = level.look.layers;
    scene.cracks = level.look.cracks;
    scene.polish = level.look.polish;
    scene.coverKind = static_cast<int>(level.look.ground);
    scene.coverColour = level.look.groundColour;
    scene.clouds = level.look.clouds;
    scene.marbleX = {1, 0, 0};
    scene.marbleY = {0, 1, 0};
    scene.marbleZ = {0, 0, 1};
    scene.marbleShown = 1;
    scene.marbleAt = level.start;
    scene.marbleSize = level.radius;
    scene.glassColour = level.look.glass;
    const Goal goal = level.goal();
    scene.flagShown = 1;
    scene.flagFoot = goal.foot;
    scene.flagUp = goal.up;
    scene.flagUnit = level.radius;
    scene.flagColour = level.look.flag;
    scene.beamHeight = max(landscapeReach(level) * 0.9, 16.0 * level.radius);
    // The cloth hangs at a right angle to the way from the start, so that it is seen from there.
    scene.flagSide = levelled(cross(goal.foot - level.start, goal.up), goal.up);
    return scene;
}

void aim(Scene& scene, const View& view, int width, int height) {
    const SineCosine half = onCircle(fieldOfViewDegrees / 720.0);
    scene.eye = view.eye;
    scene.viewRight = view.right;
    scene.viewUp = view.up;
    scene.viewAhead = view.ahead;
    scene.halfHeight = half.sine / half.cosine;
    scene.halfWidth = scene.halfHeight * width / height;
    scene.pointSize = 2.0 * scene.halfHeight / height;
}

}  // namespace marble
