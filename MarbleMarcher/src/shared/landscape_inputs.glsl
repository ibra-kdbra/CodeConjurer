// Numbers that describe one landscape at one moment.
// Read by the C++ compiler (members of a struct) and by the GLSL compiler (uniforms).
INPUT(int, foldRounds)            // how often mirrors + turn + shift are applied
INPUT(int, mirrorCount)
INPUT_ARRAY(vec4, mirror, 8)      // unit normal and distance of each mirror plane
INPUT(vec3, turnX)                // rows of the matrix that turns and enlarges
INPUT(vec3, turnY)
INPUT(vec3, turnZ)
INPUT(vec3, shift)
INPUT(real, shrink)               // 1 / enlargement of one round
INPUT(vec3, leafHalf)             // the solid at the end of the folding: a box ...
INPUT(real, leafRound)            // ... with this rounding (box 0 0 0 = ball)
INPUT(int, cutKind)               // 0 nothing, 1 keep y < cutSize, 2 keep the ball of radius cutSize
INPUT(real, cutSize)
INPUT(int, coreKind)              // 0 nothing, 1 round table with its top at y = coreSize, 2 ball of radius coreSize
INPUT(real, coreSize)
INPUT(real, coreWide)             // radius of the table
