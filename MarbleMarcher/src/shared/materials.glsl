// What the surfaces are made of: stone with layers, cracks and grain, and on its upper sides sand, grass or snow. All
// of it is calculated from the place, there are no pictures. Compiled twice like landscape.glsl.
//
// Lengths are marble radii here. Every pattern fades before it gets smaller than about two picture points, so that
// nothing flickers far away.

// A number between 0 and 1 that belongs to a point of a grid.
real chance(int x, int y, int z) READS {
    whole h = whole(x) * 0x4C957F2Du ^ whole(y) * 0x2545F491u ^ whole(z) * 0x9E3779B1u;
    h = (h ^ (h >> 15)) * 0x85EBCA6Bu;
    h = (h ^ (h >> 13)) * 0xC2B2AE35u;
    h = h ^ (h >> 16);
    return real(h & 0xFFFFFFu) * (1.0 / 16777216.0);
}

// Smooth random hills between 0 and 1, one per unit of length: slope in x, y, z and height in w.
vec4 hills(vec3 p) READS {
    vec3 corner = vec3(floor(p.x), floor(p.y), floor(p.z));
    vec3 f = p - corner;
    int x = int(corner.x);
    int y = int(corner.y);
    int z = int(corner.z);
    vec3 u = f * f * (vec3(3.0, 3.0, 3.0) - f * 2.0);
    vec3 du = f * (vec3(1.0, 1.0, 1.0) - f) * 6.0;
    real a = chance(x, y, z);
    real b = chance(x + 1, y, z);
    real c = chance(x, y + 1, z);
    real d = chance(x + 1, y + 1, z);
    real e = chance(x, y, z + 1);
    real g = chance(x + 1, y, z + 1);
    real h = chance(x, y + 1, z + 1);
    real i = chance(x + 1, y + 1, z + 1);
    // The value inside of the cube is a polynomial of u with these factors.
    real kx = b - a;
    real ky = c - a;
    real kz = e - a;
    real kxy = a - b - c + d;
    real kyz = a - c - e + h;
    real kzx = a - b - e + g;
    real kxyz = b - a + c - d + e - g - h + i;
    return vec4(du.x * (kx + kxy * u.y + kzx * u.z + kxyz * u.y * u.z), du.y * (ky + kyz * u.z + kxy * u.x + kxyz * u.z * u.x),
                du.z * (kz + kzx * u.x + kyz * u.y + kxyz * u.x * u.y),
                a + kx * u.x + ky * u.y + kz * u.z + kxy * u.x * u.y + kyz * u.y * u.z + kzx * u.z * u.x +
                    kxyz * u.x * u.y * u.z);
}

vec3 slopeOf(vec4 hill) READS { return vec3(hill.x, hill.y, hill.z); }

// 1 where a pattern of this size can be seen, 0 where it is smaller than two picture points of this width.
real visible(real size, real width) READS { return patterns * (1.0 - smoothstep(0.12, 0.45, width / size)); }

// A place on the material. In a landscape that moves the material moves with it: there the place is measured in the
// folded space, and the three axes tell how to turn a slope back.
struct Place {
    vec3 at;
    vec3 axisX;
    vec3 axisY;
    vec3 axisZ;
};

Place placeOf(vec3 p) READS {
    Place place;
    place.axisX = vec3(1.0, 0.0, 0.0);
    place.axisY = vec3(0.0, 1.0, 0.0);
    place.axisZ = vec3(0.0, 0.0, 1.0);
    vec3 q = p;
    real size = 1.0;
    for (int turn = 0; turn < carriedRounds; ++turn) {
        for (int m = 0; m < mirrorCount; ++m) {
            vec3 normal = vec3(mirror[m].x, mirror[m].y, mirror[m].z);
            real behind = dot(normal, q) - mirror[m].w;
            if (behind < 0.0) {
                q = q - normal * (2.0 * behind);
                place.axisX = reflect(place.axisX, normal);
                place.axisY = reflect(place.axisY, normal);
                place.axisZ = reflect(place.axisZ, normal);
            }
        }
        q = vec3(dot(turnX, q), dot(turnY, q), dot(turnZ, q)) + shift;
        place.axisX = vec3(dot(turnX, place.axisX), dot(turnY, place.axisX), dot(turnZ, place.axisX)) * shrink;
        place.axisY = vec3(dot(turnX, place.axisY), dot(turnY, place.axisY), dot(turnZ, place.axisY)) * shrink;
        place.axisZ = vec3(dot(turnX, place.axisZ), dot(turnY, place.axisZ), dot(turnZ, place.axisZ)) * shrink;
        size = size * shrink;
    }
    place.at = q * (size / flagUnit);
    return place;
}

struct Material {
    vec3 colour;
    vec3 slope;    // of the fine relief, in the space of Place
    real hollow;   // 0 on the relief's top to 1 in its cracks
    real smoothed; // 0 dull to 1 polished
    real soft;     // light goes around the edges, as in grass and snow
};

Material plain(vec3 colour) READS {
    Material m;
    m.colour = colour;
    m.slope = vec3(0.0, 0.0, 0.0);
    m.hollow = 0.0;
    m.smoothed = 0.0;
    m.soft = 0.0;
    return m;
}

// Hills with sharp valleys between them: broken instead of rounded.
vec4 broken(vec3 p) READS {
    vec4 h = hills(p);
    real side = 2.0;
    if (h.w < 0.5) {
        side = -2.0;
    }
    return vec4(h.x * side, h.y * side, h.z * side, abs(h.w - 0.5) * 2.0);
}

// Layers, cracks, spots and grain. `height` is measured in the direction in which the layers lie on each other.
Material stoneAt(vec3 s, real height, vec3 heightWay, vec3 colour, real width) READS {
    Material m;
    vec4 wide = hills(s * 0.045);
    vec4 large = hills(s * 0.16 + vec3(17.0, 3.0, 9.0));
    vec4 middle = hills(s * 0.55 + slopeOf(large) * 0.25);
    vec4 small = broken(s * 1.35 + vec3(5.0, 11.0, 2.0) + slopeOf(middle) * 0.22);
    real seesSmall = visible(0.6, width);
    real seesMiddle = visible(1.8, width);

    // Rough stone: hills upon hills.
    m.slope = slopeOf(large) * (0.10 * visible(6.0, width)) + slopeOf(middle) * (0.14 * seesMiddle) + slopeOf(small) * (0.09 * seesSmall);
    real tone = 1.0 + patterns * (0.40 * (wide.w - 0.5) + 0.34 * (large.w - 0.5)) + 0.34 * seesMiddle * (middle.w - 0.5) +
                0.30 * seesSmall * (small.w - 0.25);
    m.hollow = 0.30 * seesMiddle * (1.0 - middle.w) + 0.25 * seesSmall * (1.0 - smoothstep(0.0, 0.25, small.w));
    real seesFine = visible(0.17, width);
    if (seesFine > 0.0) {
        vec4 fine = broken(s * 4.3 + slopeOf(small) * 0.08);
        vec4 finest = hills(s * 13.0);
        m.slope = m.slope + slopeOf(fine) * (0.11 * seesFine) + slopeOf(finest) * (0.14 * visible(0.07, width));
        tone += 0.50 * seesFine * (fine.w - 0.25) + 0.44 * visible(0.07, width) * (finest.w - 0.5);
    }

    // Layers of different hardness and colour, bent a little.
    if (layers > 0.0) {
        real bend = height + 5.0 * (large.w - 0.5) + 14.0 * (wide.w - 0.5);
        vec4 thick = hills(vec3(3.5, bend * 0.42, 1.5));
        vec4 thin = hills(vec3(8.5, bend * 1.9, 4.5));
        real seesThick = layers * visible(2.4, width);
        real seesThin = layers * visible(0.55, width);
        m.slope = m.slope + heightWay * (0.34 * seesThick * thick.y * 0.42 * 2.0 + 0.10 * seesThin * thin.y * 1.9);
        tone += 0.55 * seesThick * (thick.w - 0.5) + 0.30 * seesThin * (thin.w - 0.5);
        colour = mix(colour, mix(stoneB, stoneC, thick.w) * (0.6 + 0.4 * (colour.x + colour.y + colour.z)), 0.35 * seesThick);
    }

    // Cracks run where slow hills pass their middle height.
    if (cracks > 0.0) {
        vec3 bent = s * 0.21 + vec3(middle.w, small.w, large.w) * vec3(0.22, 0.10, 0.5);
        vec4 net = hills(bent + vec3(31.0, 7.0, 13.0));
        real off = abs(net.w - 0.5) * 2.0;
        real wideness = 0.035 + 0.12 * width;
        real crack = cracks * visible(1.4, width) * (1.0 - smoothstep(wideness * 0.3, wideness * 1.6, off)) * smoothstep(0.35, 0.6, wide.w + 0.25 * large.w);
        m.hollow = max(m.hollow, crack);
        tone = tone * (1.0 - 0.55 * crack);
        real side = 1.0;
        if (net.w < 0.5) {
            side = -1.0;
        }
        m.slope = m.slope + slopeOf(net) * (side * 1.1 * crack * smoothstep(0.0, 0.02, off));
    }

    // Iron and lichen: spots with a colour of their own.
    vec4 spots = hills(s * 0.33 + vec3(2.0, 21.0, 14.0) + vec3(small.w, middle.w, small.w) * 0.7);
    real rust = patterns * smoothstep(0.60, 0.80, spots.w);
    real pale = visible(0.8, width) * smoothstep(0.62, 0.72, 0.62 * hills(s * 0.38 + vec3(40.0, 1.0, 6.0) + slopeOf(small) * 0.18).w + 0.38 * hills(s * 2.7).w);
    colour = mix(colour, stoneA * vec3(1.12, 0.82, 0.62), 0.38 * rust);
    colour = mix(colour, stoneC * vec3(1.02, 1.06, 0.92), 0.42 * pale);
    m.colour = colour * max(tone, 0.15);
    m.smoothed = polish * (1.0 - 0.7 * pale) * (1.0 - m.hollow);
    m.soft = 0.0;
    return m;
}

// Wind has drawn ripples into the sand; pebbles lie on it.
Material sandAt(vec3 s, vec2 level, vec3 levelX, vec3 levelY, real width) READS {
    Material m;
    vec4 wide = hills(s * 0.06 + vec3(9.0, 2.0, 5.0));
    vec4 middle = hills(s * 0.30);
    real across = level.x * 0.83 + level.y * 0.56 + 5.0 * (wide.w - 0.5) + 1.3 * (middle.w - 0.5);
    vec3 acrossWay = levelX * 0.83 + levelY * 0.56 + slopeOf(wide) * 0.30 + slopeOf(middle) * 0.39;
    real seesRipples = visible(1.0, width) * smoothstep(0.25, 0.6, middle.w * 0.5 + wide.w * 0.6);
    real phase = across * 5.2;
    real wave = sin(phase + 0.5 * sin(phase));
    m.slope = slopeOf(wide) * (0.10 * patterns) + slopeOf(middle) * (0.12 * patterns) + acrossWay * (0.16 * seesRipples * cos(phase + 0.5 * sin(phase)));
    real tone = 1.0 + patterns * 0.30 * (wide.w - 0.5) + 0.22 * patterns * (middle.w - 0.5) + 0.07 * seesRipples * wave;
    m.hollow = 0.22 * seesRipples * (0.5 - 0.5 * wave);
    real seesGrain = visible(0.10, width);
    if (seesGrain > 0.0) {
        vec4 grain = hills(s * 11.0);
        m.slope = m.slope + slopeOf(grain) * (0.14 * seesGrain);
        tone += 0.55 * seesGrain * (grain.w - 0.5);
    }
    real seesRough = visible(0.4, width);
    vec4 rough = hills(s * 2.6);
    m.slope = m.slope + slopeOf(rough) * (0.05 * seesRough);
    tone += 0.12 * seesRough * (rough.w - 0.5);
    m.colour = coverColour * max(tone, 0.2);
    m.smoothed = 0.04;
    m.soft = 0.1;

    vec2 square = vec2(floor(level.x * 1.1), floor(level.y * 1.1));
    real here = chance(int(square.x), int(square.y), 11);
    if (here > 0.86) {
        real big = 0.06 + 1.7 * (here - 0.86);
        real x = (level.x - (square.x + 0.5) / 1.1) / big;
        real y = (level.y - (square.y + 0.5) / 1.1) / big;
        real away = sqrt(x * x + y * y) + 0.5 * (hills(s * 3.4 + vec3(here * 90.0, 0.0, 0.0)).w - 0.5);
        real stone = visible(0.5, width) * (1.0 - smoothstep(0.82, 1.0, away));
        m.colour = mix(m.colour, mix(stoneA, stoneC, here * 77.0 - floor(here * 77.0)) * (0.35 + 0.55 * rough.w), stone);
        m.slope = mix(m.slope, (levelX * x + levelY * y) * -1.1 + slopeOf(rough) * 0.3, stone);
        m.hollow = max(m.hollow * (1.0 - stone), 0.75 * visible(0.5, width) * (1.0 - smoothstep(1.0, 1.5, away)) * (1.0 - stone));
        m.smoothed = mix(m.smoothed, 0.25, stone);
    }
    return m;
}

// Soft tufts of different age, single blades where they can be seen, and a few flowers. `level` is the place measured
// along the ground.
Material grassAt(vec3 s, vec2 level, real width) READS {
    Material m;
    vec4 wide = hills(s * 0.07 + vec3(4.0, 8.0, 15.0));
    vec4 large = hills(s * 0.31 + vec3(1.0, 6.0, 3.0));
    vec4 tuft = hills(s * 1.25 + slopeOf(large) * 0.3);
    vec4 leaf = hills(s * 4.1 + slopeOf(tuft) * 0.5);
    real seesTuft = visible(0.8, width);
    real seesLeaf = visible(0.22, width);
    m.slope = slopeOf(large) * (0.10 * patterns) + slopeOf(tuft) * (0.24 * seesTuft) + slopeOf(leaf) * (0.14 * seesLeaf);
    real tone = 1.0 + patterns * (0.36 * (wide.w - 0.5) + 0.30 * (large.w - 0.5)) + 0.66 * seesTuft * (tuft.w - 0.5) + 0.75 * seesLeaf * (leaf.w - 0.5);
    m.hollow = 0.55 * seesTuft * (1.0 - tuft.w) + 0.4 * seesLeaf * (1.0 - leaf.w);
    // Dry yellow and deep green places.
    vec3 dry = coverColour * vec3(1.45, 1.12, 0.62);
    vec3 deep = coverColour * vec3(0.62, 0.86, 0.72);
    vec3 colour = mix(deep, coverColour, smoothstep(0.2, 0.6, 0.5 + 0.5 * patterns * (wide.w - 0.5) + 0.5 * seesTuft * (tuft.w - 0.5)));
    colour = mix(colour, dry, patterns * 0.55 * smoothstep(0.55, 0.85, 0.5 + 0.55 * (large.w - 0.5) + 0.45 * seesLeaf * (leaf.w - 0.5)));
    m.colour = colour * max(tone, 0.12);

    // Every grid has one blade in each of its squares: dark at the root, light and thin at the tip.
    if (visible(0.16, width) > 0.0) {
        for (int k = 0; k < 9; ++k) {
            real often = 0.62 + 0.13 * real(k);
            real c = cos(real(k) * 1.9);
            real n = sin(real(k) * 1.9);
            real x = (level.x * c - level.y * n) * often + 0.37 * real(k);
            real y = (level.x * n + level.y * c) * often + 0.71 * real(k);
            real one = chance(int(floor(x)), int(floor(y)), 50 + k);
            real two = chance(int(floor(x)), int(floor(y)), 90 + k);
            x = x - floor(x) - 0.5;
            y = y - floor(y) - 0.5;
            real leanX = one - 0.5;
            real leanY = two - 0.35;
            real size = sqrt(leanX * leanX + leanY * leanY) + 1e-3;
            real along = (x * leanX + y * leanY) / size;
            real aside = (x * leanY - y * leanX) / size + (one - 0.5) * 0.9 * (0.16 - along * along);
            real up = smoothstep(-0.42, 0.42, along);
            real thick = 0.075 * (1.0 - 0.8 * up);
            real blade = visible(0.17 / often, width) * (1.0 - smoothstep(thick * 0.5, thick + width * often, abs(aside))) *
                         (1.0 - smoothstep(0.34, 0.42, abs(along)));
            m.colour = mix(m.colour, mix(coverColour, dry, one * 0.7) * ((0.42 + 1.15 * up) * (0.7 + 0.5 * two) * (0.6 + 0.8 * large.w)), 0.92 * blade);
            m.hollow = m.hollow * (1.0 - blade * up);
        }
    }
    m.smoothed = 0.02;
    m.soft = 0.45;

    vec2 square = vec2(floor(level.x * 1.6), floor(level.y * 1.6));
    real here = chance(int(square.x), int(square.y), 7);
    if (here > 0.93 && wide.w > 0.45) {
        real x = level.x * 1.6 - square.x - 0.5;
        real y = level.y * 1.6 - square.y - 0.5;
        real away = sqrt(x * x + y * y) * 0.625;
        real flower = visible(0.35, width) * (1.0 - smoothstep(0.08, 0.13, away));
        vec3 petals = mix(vec3(0.95, 0.92, 0.85), flagColour, smoothstep(0.9649, 0.9651, here));
        m.colour = mix(m.colour, petals * 0.9, flower);
        m.colour = mix(m.colour, vec3(0.95, 0.7, 0.1), visible(0.2, width) * (1.0 - smoothstep(0.03, 0.05, away)));
        m.hollow = m.hollow * (1.0 - flower);
    }
    return m;
}

// Soft waves with a crust, and crystals that flash.
Material snowAt(vec3 s, real width) READS {
    Material m;
    vec4 wide = hills(s * 0.08 + vec3(6.0, 1.0, 12.0));
    vec4 middle = hills(vec3(s.x * 0.5 + 2.0 * wide.w, s.y * 0.35, s.z * 0.28));
    vec4 crust = hills(s * 1.8);
    real seesCrust = visible(0.6, width);
    m.slope = slopeOf(wide) * (0.14 * patterns) + slopeOf(middle) * (0.22 * visible(2.0, width)) + slopeOf(crust) * (0.09 * seesCrust);
    real tone = 1.0 + patterns * 0.10 * (wide.w - 0.5) + 0.10 * patterns * (middle.w - 0.5) + 0.06 * seesCrust * (crust.w - 0.5);
    m.hollow = 0.10 * seesCrust * (1.0 - crust.w);
    real seesGrain = visible(0.08, width);
    if (seesGrain > 0.0) {
        vec4 grain = hills(s * 13.0);
        m.slope = m.slope + slopeOf(grain) * (0.07 * seesGrain);
        tone += 0.10 * seesGrain * (grain.w - 0.5);
    }
    m.colour = coverColour * tone;
    m.smoothed = 0.12;
    m.soft = 0.3;
    vec3 cell = vec3(floor(s.x * 9.0), floor(s.y * 9.0), floor(s.z * 9.0));
    if (chance(int(cell.x), int(cell.y), int(cell.z)) > 0.985) {
        m.smoothed = mix(m.smoothed, 1.0, visible(0.16, width));
    }
    return m;
}

// The material at p with this normal. The slope of the result is turned back into the space of p.
Material materialAt(vec3 p, vec3 normal, vec3 up, vec3 colour, real width_) READS {
    Place place = placeOf(p);
    real width = width_ / flagUnit;
    vec3 s = place.at;
    real height = s.y;
    vec3 heightWay = vec3(0.0, 1.0, 0.0);
    if (roundWorld == 1) {
        height = length(p) / flagUnit;
        heightWay = up;
    }
    Material m = plain(colour);
    real cover = 0.0;
    if (coverKind > 0) {
        // It lies where it is flat enough, with an uneven edge, and lets the highest stones look out.
        vec4 edge = hills(s * 0.4 + vec3(12.0, 30.0, 8.0));
        vec4 fine = hills(s * 1.9);
        real flatness = dot(normal, up) + patterns * (0.30 * (edge.w - 0.5) + 0.14 * visible(0.6, width) * (fine.w - 0.5));
        cover = smoothstep(0.74, 0.86, flatness);
    }
    if (cover < 1.0) {
        m = stoneAt(s, height, heightWay, colour, width);
    }
    if (cover > 0.0) {
        Material top = plain(coverColour);
        // The two axes that lie best along the ground there.
        vec3 over = abs(place.axisX * up.x + place.axisY * up.y + place.axisZ * up.z);
        vec3 levelX = vec3(1.0, 0.0, 0.0);
        vec3 levelY = vec3(0.0, 0.0, 1.0);
        if (over.x > max(over.y, over.z)) {
            levelX = vec3(0.0, 1.0, 0.0);
        }
        if (over.z > max(over.x, over.y)) {
            levelY = vec3(0.0, 1.0, 0.0);
        }
        vec2 level = vec2(dot(s, levelX), dot(s, levelY));
        if (coverKind == 1) {
            top = sandAt(s, level, levelX, levelY, width);
        }
        if (coverKind == 2) {
            top = grassAt(s, level, width);
        }
        if (coverKind == 3) {
            top = snowAt(s, width);
        }
        // The colours of the landscape shine through a little, so that large flat places are not all the same.
        real grey = (colour.x + colour.y + colour.z) * 0.3333;
        top.colour = top.colour * mix(vec3(1.0, 1.0, 1.0), colour / max(grey, 0.05), 0.18) * (0.78 + 0.4 * min(grey, 1.0));
        if (cover < 1.0) {
            m.colour = mix(m.colour, top.colour, cover);
            m.slope = mix(m.slope, top.slope, cover);
            m.hollow = mix(m.hollow, top.hollow, cover) + 0.5 * cover * (1.0 - cover);
            m.smoothed = mix(m.smoothed, top.smoothed, cover);
            m.soft = mix(m.soft, top.soft, cover);
        }
        if (cover >= 1.0) {
            m = top;
        }
    }
    if (carriedRounds > 0) {
        m.slope = vec3(dot(place.axisX, m.slope), dot(place.axisY, m.slope), dot(place.axisZ, m.slope));
    }
    return m;
}
