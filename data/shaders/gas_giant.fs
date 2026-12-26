/*{
    "DESCRIPTION": "A giant planet with bands of clouds and a ring, in front of the stars.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Space"],
    "INPUTS": [
        { "NAME": "position", "LABEL": "Position: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -90.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 44.0] },
        { "NAME": "size", "LABEL": "Size (degrees)", "TYPE": "float", "MIN": 5.0, "MAX": 120.0, "DEFAULT": 32.0 },
        { "NAME": "tilt", "LABEL": "Tilt towards us (degrees)", "TYPE": "float", "MIN": -90.0, "MAX": 90.0, "DEFAULT": 16.0 },
        { "NAME": "roll", "LABEL": "Roll (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": -20.0 },
        { "NAME": "turns", "LABEL": "Turns of the planet in a loop", "TYPE": "long", "MIN": -20, "MAX": 20, "DEFAULT": 2 },
        { "NAME": "change", "LABEL": "Change of the clouds", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "sunSide", "LABEL": "Sun from the side (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": -55.0 },
        { "NAME": "rings", "LABEL": "Ring", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.85 },
        { "NAME": "lightColor", "LABEL": "Light bands", "TYPE": "color", "DEFAULT": [0.95, 0.85, 0.68, 1.0] },
        { "NAME": "darkColor", "LABEL": "Dark bands", "TYPE": "color", "DEFAULT": [0.62, 0.38, 0.22, 1.0] },
        { "NAME": "stormColor", "LABEL": "Storm", "TYPE": "color", "DEFAULT": [0.78, 0.26, 0.13, 1.0] },
        { "NAME": "starBrightness", "LABEL": "Star brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 0.8 },
        { "NAME": "starTurns", "LABEL": "Turns of the stars in a loop", "TYPE": "long", "MIN": -20, "MAX": 20, "DEFAULT": 1 },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 360.0 }
    ]
}*/

const float PI = 3.14159265;

vec3 viewDirection() {
#ifdef CPLAY
    return cplay_direction;
#else
    vec2 p = (isf_FragNormCoord * 2.0 - 1.0) * vec2(RENDERSIZE.x / RENDERSIZE.y, 1.0);
    return normalize(vec3(p.x, p.y + 0.8, -1.5));
#endif
}

// From azimuth (0 is the front, to the right positive) and elevation in degrees.
vec3 toDirection(vec2 degreesAzEl) {
    vec2 a = radians(degreesAzEl);
    return vec3(cos(a.y) * sin(a.x), sin(a.y), -cos(a.y) * cos(a.x));
}

vec3 random3(vec3 p) {
    vec3 q = fract(p * vec3(0.1547, 0.1213, 0.1379));
    q += dot(q, q.yzx + 27.19);
    return fract(vec3(q.x * q.y, q.y * q.z, q.z * q.x) * vec3(7.31, 5.77, 9.13));
}

float random(vec3 p) {
    vec3 q = fract(p * vec3(0.1547, 0.1213, 0.1379));
    q += dot(q, q.yzx + 27.19);
    return fract((q.x + q.y) * q.z * 3.17);
}

float noise(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec2 o = vec2(0.0, 1.0);
    return mix(mix(mix(random(i), random(i + o.yxx), f.x), mix(random(i + o.xyx), random(i + o.yyx), f.x), f.y),
               mix(mix(random(i + o.xxy), random(i + o.yxy), f.x), mix(random(i + o.xyy), random(i + o.yyy), f.x), f.y), f.z);
}

float clouds(vec3 p) {
    return noise(p) * 0.5 + noise(p.zxy * 2.1 + 4.0) * 0.27 + noise(p.yzx * 4.3 + 9.0) * 0.15 + noise(p * 8.7 + 2.0) * 0.08;
}

// One star at most in each cell of a grid on the six faces of a cube.
vec3 starLayer(vec3 d, float cells, float layer, float radius) {
    vec3 a = abs(d);
    vec3 f; // position on the face, and which face
    if (a.x >= a.y && a.x >= a.z)
        f = vec3(d.yz / a.x, d.x > 0.0 ? 0.0 : 1.0);
    else if (a.y >= a.z)
        f = vec3(d.xz / a.y, d.y > 0.0 ? 2.0 : 3.0);
    else
        f = vec3(d.xy / a.z, d.z > 0.0 ? 4.0 : 5.0);
    vec2 g = (atan(f.xy) * (4.0 / PI) * 0.5 + 0.5) * cells;
    vec2 cell = floor(g);
    vec3 r = random3(vec3(cell + 3.0, f.z * 17.0 + layer * 53.0 + 1.0));
    vec3 s = random3(vec3(cell.yx + 41.0, f.z * 29.0 + layer * 31.0 + 7.0));
    if (r.z > 0.5)
        return vec3(0.0);
    vec2 toStar = (fract(g) - (0.2 + 0.6 * r.xy)) * PI * 0.5 / cells;
    float magnitude = 0.12 + 0.88 * pow(s.x, 7.0);
    float size2 = radius * (0.7 + 0.6 * magnitude);
    return magnitude * exp(-dot(toStar, toStar) / (size2 * size2)) * mix(vec3(1.0, 0.82, 0.66), vec3(0.72, 0.84, 1.0), s.z);
}

// A way through the noise at about this speed per second, which ends where it began.
vec2 circle(float speed) {
    float angle = 2.0 * PI * fract(TIME / loopSeconds);
    return speed * loopSeconds / (2.0 * PI) * vec2(sin(angle), 1.0 - cos(angle));
}

// Color of the surface. n is where on the planet, with y towards its pole.
vec3 surface(vec3 n) {
    float latitude = n.y;
    // Every latitude has its own wind, so the clouds are not carried around as one piece.
    float wind = sin(latitude * 23.0) * 0.5;
    float turn = float(turns) * 2.0 * PI * fract(TIME / loopSeconds);
    vec2 way = circle(0.05 * change);
    vec3 swirl = n;
    swirl.xz = vec2(cos(turn) * n.x - sin(turn) * n.z, sin(turn) * n.x + cos(turn) * n.z);
    vec3 q = swirl * vec3(3.2, 7.0, 3.2) + vec3(way.y, way.x, wind);
    float push = clouds(q + clouds(q * 1.7 + 3.0) * 1.6) - 0.5;

    float bands = 0.5 + 0.5 * sin(latitude * 17.0 + push * 3.4 + sin(latitude * 7.0 + 1.0) * 2.0);
    float fine = 0.5 + 0.5 * sin(latitude * 61.0 + push * 7.0);
    vec3 color = mix(darkColor.rgb, lightColor.rgb, clamp(bands * 0.78 + fine * 0.22, 0.0, 1.0));
    color *= 0.86 + 0.5 * push + 0.07;

    // An oval storm in the south.
    float longitude = atan(swirl.x, swirl.z);
    vec2 s = vec2(longitude * 0.55 * sqrt(max(1.0 - latitude * latitude, 0.0)), latitude + 0.36) / vec2(0.15, 0.105);
    float storm = dot(s, s);
    float whirl = 0.5 + 0.5 * sin(sqrt(storm) * 9.0 - atan(s.y, s.x) + push * 5.0);
    color = mix(color, mix(stormColor.rgb, lightColor.rgb, whirl * 0.35), smoothstep(1.25, 0.65, storm));
    color = mix(color, lightColor.rgb, 0.6 * smoothstep(0.5, 0.0, abs(storm - 1.45)));
    return mix(color, darkColor.rgb * vec3(0.7, 0.8, 1.0), smoothstep(0.72, 0.98, abs(latitude)) * 0.7);
}

// How dense the ring is at a distance from the center, in planet radii.
float ringDensity(float r) {
    float grooves = noise(vec3(r * 26.0, 3.0, 1.0)) * 0.5 + noise(vec3(r * 74.0, 7.0, 5.0)) * 0.35 + 0.25;
    float shape = smoothstep(1.28, 1.42, r) * smoothstep(2.28, 2.22, r);
    float gap = 1.0 - 0.93 * smoothstep(0.045, 0.025, abs(r - 1.96));
    float dim = mix(0.45, 1.0, smoothstep(1.45, 1.62, r));
    return clamp(shape * gap * dim * grooves, 0.0, 1.0) * rings;
}

void main() {
    vec3 d = viewDirection();
    vec3 toPlanet = toDirection(position);
    vec3 right = toDirection(vec2(position.x + 90.0, 0.0));
    vec3 up = cross(right, toPlanet);
    vec3 rolled = up * cos(radians(roll)) + right * sin(radians(roll));
    vec3 axis = rolled * cos(radians(tilt)) - toPlanet * sin(radians(tilt));
    vec3 meridian = normalize(cross(cross(axis, toPlanet), axis) + right * 0.0001);
    vec3 across = cross(axis, meridian);
    float a = radians(sunSide);
    vec3 sun = normalize(-toPlanet * cos(a) + right * sin(a) + up * 0.18);

    float pixel = PI / RENDERSIZE.y;
    float radius = sin(radians(size * 0.5));
    // The smallest star covers about a pixel of a dome of this size, but stays visible in a very large one.
    float starRadius = 1.2 * max(pixel, 0.0012);
    float drift = float(starTurns) * 2.0 * PI * fract(TIME / loopSeconds);
    vec3 sky = vec3(cos(drift) * d.x - sin(drift) * d.z, d.y, sin(drift) * d.x + cos(drift) * d.z);
    vec3 color = (starLayer(sky, 24.0, 0.0, starRadius * 1.4) * 1.4 + starLayer(sky, 59.0, 1.0, starRadius) + starLayer(sky, 113.0, 2.0, starRadius * 0.8) * 0.6) * starBrightness;

    // The planet, one unit away.
    float along = dot(d, toPlanet);
    float miss = length(toPlanet - d * along); // from the center of the planet to the line of sight
    float near = 1000.0;
    float cover = along > 0.0 ? smoothstep(radius + pixel, radius - pixel, miss) : 0.0;
    if (cover > 0.0) {
        near = along - sqrt(max(radius * radius - miss * miss, 0.0));
        vec3 n = normalize(d * near - toPlanet);
        float day = dot(n, sun);
        float light = smoothstep(-0.12, 0.9, day);
        // The shadow of the ring.
        float side = dot(sun, axis);
        float reach = -dot(n, axis) / (abs(side) < 0.001 ? 0.001 : side);
        if (reach > 0.0)
            light *= 1.0 - 0.75 * ringDensity(length(n + sun * reach));
        vec3 ground = surface(vec3(dot(n, across), dot(n, axis), dot(n, meridian)));
        float facing = clamp(-dot(n, d), 0.0, 1.0);
        ground *= light * (0.35 + 0.65 * sqrt(facing)) * 1.15;
        ground += lightColor.rgb * vec3(0.7, 0.85, 1.1) * pow(1.0 - facing, 4.0) * light * 0.35; // air at the edge
        color = mix(color, ground, cover);
    }
    // A thin glow outside the edge, on the day side.
    if (along > 0.0) {
        vec3 edge = normalize(d * along - toPlanet);
        float glow = exp(-max(miss - radius, 0.0) / (radius * 0.02)) * (1.0 - cover);
        color += lightColor.rgb * vec3(0.7, 0.85, 1.1) * glow * smoothstep(-0.2, 0.9, dot(edge, sun)) * 0.3;
    }

    // The ring, in front of the planet or behind it.
    float slope = dot(d, axis);
    float where = dot(toPlanet, axis) / (abs(slope) < 0.00001 ? 0.00001 : slope);
    if (rings > 0.0 && where > 0.0 && where < near) {
        vec3 p = (d * where - toPlanet) / radius;
        float density = ringDensity(length(p));
        float toSun = dot(p, sun);
        float shade = toSun < 0.0 ? smoothstep(0.97, 1.03, length(p - sun * toSun)) : 1.0; // shadow of the planet
        float bright = (0.35 + 0.65 * abs(dot(sun, axis)) + 0.25) * mix(0.03, 1.0, shade);
        color = mix(color, mix(lightColor.rgb, vec3(0.8, 0.78, 0.76), 0.5) * bright, density * smoothstep(0.0, 0.02, abs(slope)));
    }
    gl_FragColor = vec4(color, 1.0);
}
