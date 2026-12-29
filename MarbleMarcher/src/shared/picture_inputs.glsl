// Everything a picture needs besides the landscape. Read by both compilers like landscape_inputs.glsl.
INPUT(vec3, eye)
INPUT(vec3, viewRight)
INPUT(vec3, viewUp)
INPUT(vec3, viewAhead)
INPUT(real, halfWidth)            // extent of the picture plane at distance 1
INPUT(real, halfHeight)
INPUT(real, pointSize)            // size of one picture point at distance 1
INPUT(real, farAway)              // nothing is drawn beyond this distance
INPUT(vec3, skyUp)
INPUT(vec3, sunWay)               // unit vector towards the sun
INPUT(vec3, sunColour)
INPUT(vec3, zenithColour)
INPUT(vec3, horizonColour)
INPUT(vec3, stoneA)
INPUT(vec3, stoneB)
INPUT(vec3, stoneC)
INPUT(real, hollowReach)          // size of the hollows that are drawn darker
INPUT(int, marbleShown)
INPUT(vec3, marbleAt)
INPUT(real, marbleSize)
INPUT(vec3, glassColour)
INPUT(int, flagShown)
INPUT(vec3, flagFoot)
INPUT(vec3, flagUp)
INPUT(vec3, flagSide)
INPUT(real, flagUnit)             // marble radius the flag was built for
INPUT(real, flagWave)             // phase of the waving cloth
INPUT(vec3, flagColour)
INPUT(real, beamHeight)           // light above the flag that shows it from far away
INPUT(vec3, marbleX)              // the marble's own axes, turned as it has rolled
INPUT(vec3, marbleY)
INPUT(vec3, marbleZ)
INPUT(int, roundWorld)            // 1: up is away from the origin
INPUT(real, patterns)             // 1: surfaces have patterns and the sky has clouds, 0: bare shapes, to measure them
INPUT(int, carriedRounds)         // so many rounds of the folding carry the material along when the landscape moves
INPUT(real, layers)               // how clearly the stone shows layers, 0 to 1
INPUT(real, cracks)               // the same for cracks ...
INPUT(real, polish)               // ... and for shine
INPUT(int, coverKind)             // what lies on the flat places: 0 nothing, 1 sand, 2 grass, 3 snow
INPUT(vec3, coverColour)
INPUT(real, clouds)               // part of the sky they cover, about
