// Colours of the picture. Like landscape.glsl this text is compiled twice: as GLSL for the window and as C++ for
// pictures without a graphics card.

vec3 skyLight(vec3 way) READS {
    real height = dot(way, skyUp);
    vec3 colour = mix(horizonColour, zenithColour, 1.0 - exp(-3.4 * max(height, 0.0)));
    colour = mix(horizonColour * 0.45, colour, smoothstep(-0.6, 0.0, height));
    real facing = max(dot(way, sunWay), 0.0);
    colour += sunColour * (0.16 * pow(facing, 10.0));
    colour += sunColour * (0.45 * pow(facing, 160.0));
    return colour;
}

real cloudsAt(vec3 q) READS {
    return 0.52 * hills(q).w + 0.27 * hills(q * 2.13).w;
}

// The sky with sun and clouds, for rays that look into it.
vec3 skySeen(vec3 way) READS {
    vec3 colour = skyLight(way);
    real height = dot(way, skyUp);
    real covered = 0.0;
    vec3 cloud = colour;
    if (clouds * patterns > 0.0 && height > 0.01) {
        // A flat layer above everything, slowly drifting.
        vec3 q = (way - skyUp * height) * (1.9 / (height + 0.16)) + skyUp * (3.0 + flagWave * 0.012) + sunWay * (flagWave * 0.01);
        real thick = cloudsAt(q);
        real towards = cloudsAt(q + (sunWay - skyUp * dot(sunWay, skyUp)) * 0.35);
        real edges = 0.14 * hills(q * 4.7).w + 0.07 * hills(q * 10.3).w;
        real least = mix(0.72, 0.30, clouds);
        covered = smoothstep(least, least + 0.22, thick + edges) * smoothstep(0.0, 0.10, height);
        // Thin parts and those towards the sun are bright.
        real bright = clamp(0.62 + 2.6 * (thick - towards) - 0.5 * covered * covered, 0.0, 1.0);
        cloud = mix(zenithColour * 0.45 + horizonColour * 0.35, sunColour * 0.75 + horizonColour * 0.45, bright);
        covered = covered * 0.92;
    }
    real facing = max(dot(way, sunWay), 0.0);
    colour += sunColour * (6.0 * smoothstep(0.9990, 0.9995, facing));
    return mix(colour, cloud, covered);
}

// Follows a ray until the landscape is closer than the size of a picture point there. `spread` is the width the ray
// has already reached at its start. Returns the way travelled, or -1 if nothing was met.
real travel(vec3 from, vec3 way, real spread, real grain, int steps) READS {
    real t = 0.0;
    real d = 0.0;
    real width = spread;
    for (int i = 0; i < steps; ++i) {
        d = landscapeDistance(from + way * t);
        width = spread + grain * t;
        if (d < width) {
            return t;
        }
        t = t + d;
        if (t > farAway) {
            return -1.0;
        }
    }
    // A ray that creeps along a slope for so long is as good as there.
    if (d < width * 6.0) {
        return t;
    }
    return -1.0;
}

vec3 surfaceNormal(vec3 p, real h) READS {
    // Differences along the four diagonals of a cube that do not share an edge.
    vec3 a = vec3(1.0, -1.0, -1.0);
    vec3 b = vec3(-1.0, -1.0, 1.0);
    vec3 c = vec3(-1.0, 1.0, -1.0);
    vec3 e = vec3(1.0, 1.0, 1.0);
    vec3 sum = a * landscapeDistance(p + a * h) + b * landscapeDistance(p + b * h) +
               c * landscapeDistance(p + c * h) + e * landscapeDistance(p + e * h);
    real size = length(sum);
    if (size < h * 1e-3) {
        return skyUp;
    }
    return sum / size;
}

// Part of the sun disc that can be seen from p. The disc has an angular radius of `disc`; an edge at distance t that
// the ray passes at distance d covers it linearly from d = disc * t to d = -disc * t.
real sunSeen(vec3 p, real start, int steps) READS {
    real disc = 0.035;
    real seen = 1.0;
    real t = start;
    for (int i = 0; i < steps; ++i) {
        real d = landscapeDistance(p + sunWay * t);
        real edge = disc * t;
        seen = min(seen, 0.5 + 0.5 * d / edge);
        if (seen <= 0.0 || t > farAway) {
            break;
        }
        t = t + max(d, edge * 0.6);
    }
    seen = clamp(seen, 0.0, 1.0);
    return seen * seen * (3.0 - 2.0 * seen);
}

// The marble lets most light through and collects it in the middle of its shadow.
real marbleShade(vec3 p) READS {
    if (marbleShown == 0) {
        return 1.0;
    }
    vec3 toMarble = marbleAt - p;
    real along = dot(toMarble, sunWay);
    if (along <= 0.0) {
        return 1.0;
    }
    real aside = length(toMarble - sunWay * along) / marbleSize;
    real covered = 1.0 - smoothstep(0.85, 1.1, aside);
    real focus = 1.0 - smoothstep(0.0, 0.5, aside);
    return 1.0 - 0.6 * covered + 0.9 * focus;
}

// How open the surroundings of p are: 1 on a peak, towards 0 in a crevice.
real openness(vec3 p, vec3 normal) READS {
    real open = 1.0;
    real h = hollowReach;
    for (int i = 0; i < 4; ++i) {
        real d = landscapeDistance(p + normal * h);
        open = open * (0.55 + 0.45 * clamp(d / h, 0.0, 1.0));
        h = h * 0.4;
    }
    if (marbleShown == 1) {
        vec3 toMarble = marbleAt - p;
        real away = length(toMarble);
        real covers = marbleSize * marbleSize / (away * away);
        open = open * (1.0 - 0.75 * clamp(covers * max(dot(normal, toMarble) / away, 0.0), 0.0, 1.0));
    }
    return open;
}

vec3 stoneColour(vec3 p) READS {
    vec3 tint = landscapeTint(p);
    vec3 colour = mix(stoneA, stoneB, smoothstep(0.25, 0.85, tint.x));
    colour = mix(colour, stoneC, smoothstep(0.35, 0.9, tint.y));
    return colour * (0.65 + 0.7 * tint.z);
}

// Light that is thrown to and fro in a hollow takes the colour of the stone.
real openFor(real open, real colour) READS { return open / (1.0 - min(colour, 0.95) * (1.0 - open) * 0.75); }

vec3 litSurface(vec3 p, vec3 way, real width, int shadowSteps) READS {
    vec3 shape = surfaceNormal(p, width);
    vec3 outside = p + shape * (width * 2.0);
    vec3 up = skyUp;
    if (roundWorld == 1) {
        up = normalize(p);
    }
    Material stuff = materialAt(p, shape, up, stoneColour(p), width * 0.5);
    vec3 normal = normalize(shape - (stuff.slope - shape * dot(stuff.slope, shape)));

    // The sun, round the edges of soft things too.
    real facing = dot(shape, sunWay);
    real sun = 0.0;
    if (facing > 0.0) {
        real wrap = 0.35 * stuff.soft;
        sun = max((dot(normal, sunWay) + wrap) / (1.0 + wrap), 0.0) * smoothstep(0.0, 0.12, facing) *
              sunSeen(outside, width * 2.0, shadowSteps) * marbleShade(outside);
    }
    // The sky from above, and from below what the ground sends back.
    real open = openness(p, shape) * (1.0 - 0.65 * stuff.hollow);
    vec3 overhead = mix(horizonColour, zenithColour, 0.55);
    vec3 fromBelow = stuff.colour * sunColour * (0.32 * max(sunWay.x * up.x + sunWay.y * up.y + sunWay.z * up.z, 0.15)) + horizonColour * 0.12;
    vec3 around = mix(fromBelow, overhead, 0.5 + 0.5 * dot(normal, up));
    vec3 light = sunColour * (1.55 * sun * (1.0 - 0.35 * stuff.hollow));
    light += vec3(around.x * openFor(open, stuff.colour.x), around.y * openFor(open, stuff.colour.y), around.z * openFor(open, stuff.colour.z)) * 0.62;
    vec3 colour = stuff.colour * light;

    // Shine: the sun as a spot, the sky as a veil.
    vec3 between = normalize(sunWay - way);
    real power = 6.0 + 240.0 * stuff.smoothed * stuff.smoothed;
    real spot = pow(max(dot(normal, between), 0.0), power) * (power + 8.0) * 0.04 * (0.03 + 0.75 * stuff.smoothed);
    colour += sunColour * (spot * sun);
    real grazing = pow(1.0 - clamp(-dot(way, normal), 0.0, 1.0), 5.0);
    colour = mix(colour, skyLight(reflect(way, normal)) * open, (0.05 + 0.75 * grazing) * stuff.smoothed);
    return colour;
}

vec3 throughAir(vec3 colour, vec3 way, real t) READS {
    // At the end of the sight the air hides that there is one.
    real far = t / farAway;
    real clear = exp(-0.8 * far * patterns - 3.5 * far * far);
    return mix(skyLight(way), colour, clear);
}

// What a ray sees that has already met the marble.
vec3 seenFromMarble(vec3 from, vec3 way, real travelled) READS {
    real spread = pointSize * travelled * 1.5;
    real grain = pointSize * 4.0;
    real t = travel(from, way, spread, grain, 70);
    if (t < 0.0) {
        return skySeen(way);
    }
    return throughAir(litSurface(from + way * t, way, spread + grain * t, 20), way, t);
}

// Snell's law for a ray that comes from the side the normal points to.
vec3 bent(vec3 way, vec3 normal, real ratio) READS {
    real against = -dot(way, normal);
    real rest = 1.0 - ratio * ratio * (1.0 - against * against);
    if (rest < 0.0) {
        return reflect(way, normal);
    }
    return way * ratio + normal * (ratio * against - sqrt(rest));
}

// The coloured ribbons inside of the marble, twisted around its axis: colour in x, y, z and how much they cover in w.
// `from` and `way` are measured in marble radii from its centre.
vec4 ribbonsSeen(vec3 from, vec3 way, real reach) READS {
    vec3 start = vec3(dot(marbleX, from), dot(marbleY, from), dot(marbleZ, from));
    vec3 ahead = vec3(dot(marbleX, way), dot(marbleY, way), dot(marbleZ, way));
    vec4 sum = vec4(0.0, 0.0, 0.0, 0.0);
    real t = 0.0;
    for (int i = 0; i < 26; ++i) {
        vec3 q = start + ahead * t;
        real turned = 2.3 * q.y;
        real c = cos(turned);
        real s = sin(turned);
        real u = c * q.x + s * q.z;
        real v = c * q.z - s * q.x;
        real wide = 0.52 * sqrt(max(1.0 - 1.35 * q.y * q.y, 0.0));
        real first = (1.0 - smoothstep(0.03, 0.06, abs(v))) * (1.0 - smoothstep(wide - 0.06, wide, abs(u)));
        real second = (1.0 - smoothstep(0.03, 0.06, abs(u))) * (1.0 - smoothstep(wide * 0.55 - 0.06, wide * 0.55, abs(v)));
        real stripe = smoothstep(0.30, 0.36, abs(u) / max(wide, 0.05)) * (1.0 - smoothstep(0.66, 0.72, abs(u) / max(wide, 0.05)));
        vec3 paint = mix(vec3(0.95, 0.36, 0.06), vec3(0.97, 0.93, 0.85), stripe);
        if (second > first) {
            paint = mix(glassColour * vec3(0.25, 0.45, 0.9), vec3(0.97, 0.95, 0.9), 0.15);
        }
        real step_ = max(0.045, 0.55 * min(abs(u), abs(v)));
        real part = clamp(max(first, second) * step_ * 16.0, 0.0, 1.0) * (1.0 - sum.w);
        sum = vec4(sum.x + paint.x * part, sum.y + paint.y * part, sum.z + paint.z * part, sum.w + part);
        t = t + step_;
        if (t > reach || sum.w > 0.97) {
            break;
        }
    }
    return sum;
}

vec3 glassSeen(vec3 at, vec3 way, real travelled) READS {
    vec3 normal = (at - marbleAt) / marbleSize;
    real against = clamp(-dot(way, normal), 0.0, 1.0);
    real mirrorPart = 0.05 + 0.95 * pow(1.0 - against, 5.0);
    vec3 mirrorWay = reflect(way, normal);
    vec3 mirrored = seenFromMarble(at, mirrorWay, travelled);

    vec3 inside = bent(way, normal, 1.0 / 1.5);
    real chord = -2.0 * marbleSize * dot(normal, inside);
    vec3 exitAt = at + inside * chord;
    vec3 exitNormal = (exitAt - marbleAt) / marbleSize;
    vec3 outWay = bent(inside, -exitNormal, 1.5);
    vec3 looked = seenFromMarble(exitAt, outWay, travelled);
    vec3 tint = mix(vec3(1.0, 1.0, 1.0), glassColour, 0.25 + 0.3 * chord / marbleSize);

    vec3 colour = looked * tint + glassColour * 0.05;
    vec4 ribbons = vec4(0.0, 0.0, 0.0, 0.0);
    // They fade when the camera has to come close, so that the way ahead stays in sight.
    real shown = smoothstep(4.0, 8.0, travelled / marbleSize);
    if (shown > 0.0) {
        ribbons = ribbonsSeen(normal, inside, chord / marbleSize) * shown;
    }
    real lit = 0.35 + 0.65 * sunSeen(marbleAt + sunWay * (marbleSize * 1.1), marbleSize * 0.2, 16);
    colour = colour * (1.0 - ribbons.w) + vec3(ribbons.x, ribbons.y, ribbons.z) * (sunColour * (0.75 * lit) + zenithColour * 0.35 + horizonColour * 0.2);
    colour = mix(colour, mirrored, mirrorPart);
    return colour + sunColour * (lit * (5.0 * pow(max(dot(mirrorWay, sunWay), 0.0), 900.0) + 0.35 * pow(max(dot(mirrorWay, sunWay), 0.0), 40.0)));
}

// Way along the ray to the marble, or -1.
real meetsMarble(vec3 from, vec3 way) READS {
    vec3 toMarble = marbleAt - from;
    real along = dot(toMarble, way);
    vec3 aside = toMarble - way * along;
    real rest = marbleSize * marbleSize - dot(aside, aside);
    if (rest < 0.0) {
        return -1.0;
    }
    return along - sqrt(rest);
}

// Distance to pole (x) and cloth (y) of the flag, both in units of flagUnit.
vec2 flagParts(vec3 p) READS {
    vec3 rel = (p - flagFoot) / flagUnit;
    real height = dot(rel, flagUp);
    real side = dot(rel, flagSide);
    real depth = dot(rel, cross(flagUp, flagSide));
    real over = height - clamp(height, 0.0, 7.0);
    real pole = length(vec3(over, side, depth)) - 0.13;
    real wave = 0.28 * clamp(side / 3.0, 0.0, 1.0) * sin(side * 2.1 - flagWave);
    real tall = max(1.1 - 0.33 * side, 0.02);
    real a = max(abs(height - 5.8) - tall, 0.0);
    real b = max(max(side - 3.2, -side), 0.0);
    real c = max(abs(depth - wave) - 0.05, 0.0);
    return vec2(pole, length(vec3(a, b, c)) * 0.75);
}

real meetsFlag(vec3 from, vec3 way, real limit) READS {
    vec3 middle = flagFoot + flagUp * (3.5 * flagUnit) - from;
    real along = dot(middle, way);
    real reach = 5.2 * flagUnit;
    vec3 aside = middle - way * along;
    if (dot(aside, aside) > reach * reach) {
        return -1.0;
    }
    real t = max(along - reach, 0.0);
    for (int i = 0; i < 60; ++i) {
        vec2 parts = flagParts(from + way * t);
        real d = min(parts.x, parts.y) * flagUnit;
        if (d < pointSize * t * 0.5) {
            return t;
        }
        t = t + d;
        if (t > along + reach || t > limit) {
            break;
        }
    }
    return -1.0;
}

vec3 flagSeen(vec3 p) READS {
    vec2 parts = flagParts(p);
    vec3 paint = flagColour;
    if (parts.x < parts.y) {
        // The pole has rings, so that its height can be judged.
        real height = dot(p - flagFoot, flagUp) / flagUnit;
        real ring = height - 2.0 * floor(height * 0.5);
        paint = mix(vec3(0.95, 0.95, 0.95), flagColour, smoothstep(0.95, 1.05, ring));
    }
    return paint * (sunColour * 0.45 + zenithColour * 0.35 + horizonColour * 0.25);
}

// Light column above the flag. `limit` is the distance of whatever the ray meets.
vec3 beamSeen(vec3 from, vec3 way, real limit) READS {
    vec3 toFoot = flagFoot - from;
    real together = dot(way, flagUp);
    real footAlong = dot(toFoot, way);
    real footUp = dot(toFoot, flagUp);
    real spread = max(1.0 - together * together, 1e-4);
    real height = clamp((footAlong * together - footUp) / spread, 0.0, beamHeight);
    vec3 nearest = toFoot + flagUp * height;
    real t = dot(nearest, way);
    if (t <= 0.0 || t > limit) {
        return vec3(0.0, 0.0, 0.0);
    }
    real aside = length(nearest - way * t);
    real width = max(0.45 * flagUnit, 2.4 * pointSize * t);
    // Fades towards its top, but stays clear for most of its height: it has to show over things in front of the flag.
    real strength = 1.2 * smoothstep(5.0, 30.0, t / flagUnit) * sqrt(max(1.0 - height / beamHeight, 0.0));
    return flagColour * (strength * exp(-(aside * aside) / (width * width)));
}

// From light to paper: dark places keep their depth, bright ones their colour until they get lighter than paper.
real tone(real light) READS {
    real strong = pow(max(light, 0.0), 1.28);
    return min(1.06 * strong / (strong + 0.56), 1.0);
}

vec3 developed(vec3 light) READS {
    real grey = 0.25 * light.x + 0.6 * light.y + 0.15 * light.z;
    vec3 rich = max(mix(vec3(grey, grey, grey), light, 1.12), 0.0);
    // A part of what is too bright goes over to the other colours, so that the sun is white and not yellow.
    real over = 0.10 * max(grey - 0.8, 0.0);
    rich = rich + vec3(over, over, over);
    return vec3(pow(tone(rich.x), 0.4545), pow(tone(rich.y), 0.4545), pow(tone(rich.z), 0.4545));
}

// u and v run from -1 to 1 over the picture, v upwards. The result is ready for the screen (0 to 1, gamma applied).
vec3 pictureAt(real u, real v) READS {
    vec3 way = normalize(viewAhead + viewRight * (u * halfWidth) + viewUp * (v * halfHeight));
    // The ray stops where the landscape comes closer than this. Gaps and bumps smaller than about two picture points
    // are closed by that, so that they fade with the distance instead of making noise.
    real grain = pointSize * 2.0;
    real t = travel(eye, way, 0.0, grain, 170);
    real limit = t;
    if (t < 0.0) {
        limit = farAway;
    }
    int seen = 0;
    if (t >= 0.0) {
        seen = 1;
    }
    if (marbleShown == 1) {
        real toMarble = meetsMarble(eye, way);
        if (toMarble > 0.0 && toMarble < limit) {
            limit = toMarble;
            seen = 2;
        }
    }
    if (flagShown == 1) {
        real toFlag = meetsFlag(eye, way, limit);
        if (toFlag > 0.0 && toFlag < limit) {
            limit = toFlag;
            seen = 3;
        }
    }

    vec3 at = eye + way * limit;
    vec3 colour = vec3(0.0, 0.0, 0.0);
    if (seen == 0) {
        colour = skySeen(way);
    }
    if (seen == 1) {
        colour = throughAir(litSurface(at, way, grain * limit, 48), way, limit);
    }
    if (seen == 2) {
        colour = glassSeen(at, way, limit);
    }
    if (seen == 3) {
        colour = throughAir(flagSeen(at), way, limit);
    }
    if (flagShown == 1) {
        colour += beamSeen(eye, way, limit);
    }

    return developed(colour);
}
