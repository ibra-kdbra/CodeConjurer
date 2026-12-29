// The one and only definition of the landscape. The simulation compiles this text as C++ with double precision, the
// picture as GLSL with single precision.
//
// Every operation on the point is a mirror image, a turn, a shift or an enlargement by a known factor. All of them are
// continuous and none of them (measured in the original size) moves two points further apart. The result therefore
// changes by at most 1 per unit of length, so it can never be more than the distance to the surface.

vec3 foldOnce(vec3 q) READS {
    for (int m = 0; m < mirrorCount; ++m) {
        vec3 normal = vec3(mirror[m].x, mirror[m].y, mirror[m].z);
        real behind = min(dot(normal, q) - mirror[m].w, 0.0);
        q = q - normal * (2.0 * behind);
    }
    return vec3(dot(turnX, q), dot(turnY, q), dot(turnZ, q)) + shift;
}

real leafDistance(vec3 q) READS {
    vec3 beyond = abs(q) - leafHalf;
    real inner = min(max(beyond.x, max(beyond.y, beyond.z)), 0.0);
    return length(max(beyond, 0.0)) + inner - leafRound;
}

// What is cut away and what is added besides the folded solid.
real trimmed(vec3 p, real folded) READS {
    real d = folded;
    if (cutKind == 1) {
        d = max(d, p.y - cutSize);
    }
    if (cutKind == 2) {
        d = max(d, length(p) - cutSize);
    }
    if (coreKind == 1) {
        d = min(d, max(p.y - coreSize, length(vec3(p.x, 0.0, p.z)) - coreWide));
    }
    if (coreKind == 2) {
        d = min(d, length(p) - coreSize);
    }
    return d;
}

// Never more than the distance from p to the surface; negative inside.
real landscapeDistance(vec3 p) READS {
    vec3 q = p;
    real size = 1.0;
    for (int turn = 0; turn < foldRounds; ++turn) {
        q = foldOnce(q);
        size = size * shrink;
    }
    return trimmed(p, leafDistance(q) * size);
}

// Three weights between 0 and 1 that tell where in the folding a point lies. They change continuously, because the
// folding does, and give the surface its colours.
vec3 landscapeTint(vec3 p) READS {
    vec3 q = p;
    vec3 sum = vec3(0.0, 0.0, 0.0);
    real weight = 0.5;
    for (int turn = 0; turn < foldRounds; ++turn) {
        q = foldOnce(q);
        sum = sum + abs(q) * (weight / max(length(q), 1e-6));
        weight = weight * 0.62;
        if (turn > 5) {
            break;
        }
    }
    return sum * 0.76;
}
