/*{
    "DESCRIPTION": "A total eclipse of the sun. The moon moves over the sun, the day turns to night with a red horizon all around, and the corona appears. Then the light returns.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "sun", "LABEL": "Sun: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, 5.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 48.0] },
        { "NAME": "size", "LABEL": "Size of the sun (degrees)", "TYPE": "float", "MIN": 1.0, "MAX": 40.0, "DEFAULT": 12.0 },
        { "NAME": "totality", "LABEL": "Length of the darkness (share of the loop)", "TYPE": "float", "MIN": 0.1, "MAX": 0.7, "DEFAULT": 0.4 },
        { "NAME": "corona", "LABEL": "Corona", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "prominences", "LABEL": "Red flames at the edge", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "horizonGlow", "LABEL": "Red horizon", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "starlight", "LABEL": "Stars", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "brightness", "LABEL": "Brightness of the day", "TYPE": "float", "MIN": 0.0, "MAX": 1.5, "DEFAULT": 0.7 },
        { "NAME": "groundColor", "LABEL": "Below the horizon", "TYPE": "color", "DEFAULT": [0.03, 0.035, 0.045, 1.0] },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 180.0 }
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

// An angle that grows by about rate radians per second, but by whole turns in a loop.
float cycle(float rate) {
    float whole = max(1.0, floor(abs(rate) * loopSeconds / (2.0 * PI) + 0.5));
    return sign(rate) * whole * 2.0 * PI * fract(TIME / loopSeconds);
}

// A way through the noise at about this speed per second, which ends where it began.
vec2 circle(float speed) {
    float angle = 2.0 * PI * fract(TIME / loopSeconds);
    return speed * loopSeconds / (2.0 * PI) * vec2(sin(angle), 1.0 - cos(angle));
}

// One star at most in each cell of a grid on the six faces of a cube.
float starLayer(vec3 d, float cells, float layer, float radius) {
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
    if (r.z > 0.3)
        return 0.0;
    vec2 toStar = (fract(g) - (0.2 + 0.6 * r.xy)) * PI * 0.5 / cells;
    float magnitude = 0.15 + 0.85 * pow(s.x, 6.0);
    float size = radius * (0.7 + 0.6 * magnitude);
    float light = magnitude * exp(-dot(toStar, toStar) / (size * size));
    return 0.85 * light * (1.0 - 0.4 * (0.5 + 0.5 * sin(cycle(2.0 + 5.0 * s.y) + s.z * 2.0 * PI)));
}

float stars(vec3 d) {
    // The smallest star covers about a pixel of a dome of this size, but stays visible in a very large one.
    float radius = 1.3 * max(PI / RENDERSIZE.y, 0.0012);
    return starLayer(d, 24.0, 0.0, radius * 1.4) * 1.4 + starLayer(d, 53.0, 1.0, radius) + starLayer(d, 97.0, 2.0, radius * 0.8) * 0.6;
}

void main() {
    vec3 d = viewDirection();
    vec3 toSun = toDirection(sun);
    vec3 right = toDirection(vec2(sun.x + 90.0, 0.0));
    vec3 up = cross(right, toSun);
    float height = clamp(d.y, 0.0, 1.0);

    // On a flat map around the sun, where its edge is at 1.
    float toward = clamp(dot(d, toSun), -1.0, 1.0);
    vec2 p = vec2(dot(d, right), dot(d, up));
    p *= degrees(acos(toward)) / max(length(p), 0.00001) / (size * 0.5);
    float r = length(p);
    float pixel = 180.0 / RENDERSIZE.y / (size * 0.5);

    // The moon is a little larger. It crosses slowly while it covers the sun, and faster before and
    // after. At both ends of the loop it is beside the sun, where it cannot be seen.
    const float MOON = 1.055;
    float time = fract(TIME / loopSeconds) * 2.0 - 1.0;
    float part = abs(time) / totality;
    float outer = max(abs(time) - totality, 0.0) / (1.0 - totality);
    float moved = sign(time) * (min(part, 1.0) * (MOON - 1.0) + 2.15 * outer * (0.35 + 0.65 * outer));
    vec2 moon = vec2(moved, 0.28 * moved);
    float away = length(moon);
    float moonEdge = length(p - moon);

    // How much of the sun is left, from 0 to 1.
    float left = clamp((away - (MOON - 1.0)) / 2.0, 0.0, 1.0);
    float sunlight = clamp(left * (1.6 - 0.6 * left), 0.0, 1.0);
    float day = pow(sunlight, 0.42);
    float dark = 1.0 - smoothstep(0.0, 0.10, left);

    vec3 color = mix(vec3(0.60, 0.72, 0.86), vec3(0.11, 0.27, 0.62), pow(height, 0.5)) * day * brightness;
    // In the shadow of the moon it is evening on all sides.
    vec3 evening = mix(vec3(0.030, 0.045, 0.10), vec3(0.008, 0.013, 0.040), pow(height, 0.6));
    evening += vec3(1.0, 0.40, 0.08) * exp(-height * 11.0) * 0.50 * horizonGlow + vec3(0.40, 0.17, 0.20) * exp(-height * 4.2) * 0.16 * horizonGlow;
    color += evening * (1.0 - day);
    if (dark > 0.0 && starlight > 0.0)
        color += stars(d) * dark * starlight * 0.8 * smoothstep(0.05, 0.4, height) * smoothstep(1.3, 3.0, r);

    if (r < 14.0) {
        float covered = smoothstep(MOON + pixel, MOON - pixel, moonEdge);
        if (dark > 0.0) {
            // The corona: rays that follow the magnetic field, longer at the sides than at the poles.
            float turn = atan(p.y, p.x) + 0.35;
            vec2 ring = vec2(cos(turn), sin(turn));
            vec2 way = circle(0.03);
            float beyond = max(r - 1.0, 0.0);
            float wide = noise(vec3(ring * 1.7, way.x + 3.0)) * 0.6 + noise(vec3(ring * 4.2, way.y + 9.0)) * 0.4;
            float fine = noise(vec3(ring * 11.0, r * 0.35 + way.x + 21.0)) * 0.6 + noise(vec3(ring * 27.0, r * 0.5 - way.y + 5.0)) * 0.4;
            float sides = mix(0.55, 1.25, ring.x * ring.x) * (0.45 + 1.1 * wide);
            float light = 1.15 * exp(-beyond * 4.2) + 0.62 * exp(-beyond * 1.15 / sides) * (0.35 + 1.3 * fine) + 0.14 * exp(-beyond * 0.45 / sides);
            color += vec3(0.90, 0.95, 1.0) * light * corona * dark * smoothstep(0.96, 1.0, r) * (1.0 - covered);
            // Red flames at the edge of the sun, in a few places.
            float flame = smoothstep(0.60, 0.78, noise(vec3(ring * 3.3 + 40.0, 2.0 + way.y * 0.5))) * (0.5 + noise(vec3(ring * 19.0, r * 9.0 + way.x)));
            color += vec3(1.0, 0.22, 0.30) * flame * exp(-beyond * 19.0) * prominences * 1.5 * dark * smoothstep(0.97, 1.0, r) * (1.0 - covered);
        }
        // The moon is seen only in front of the sun and its corona.
        color = mix(color, color * mix(1.0, 0.25, dark), covered);
        // The sun, and the glare of what is left of it. Its last piece shines like a diamond.
        float disk = smoothstep(1.0 + pixel, 1.0 - pixel, r) * (1.0 - covered);
        color += vec3(1.0, 0.96, 0.88) * disk * 3.0 * smoothstep(0.0, 0.004, left);
        vec2 last = away > 0.0001 ? -moon / away : vec2(0.0);
        vec2 middle = mix(last, vec2(0.0), smoothstep(0.0, 0.5, left));
        float far = length(p - middle);
        float bead = smoothstep(0.0, 0.012, left) * smoothstep(0.30, 0.02, left);
        color += vec3(1.0, 0.97, 0.92) * bead * (1.4 * exp(-far * far * 9.0) + 0.5 * exp(-far * 2.2));
        color += vec3(1.0, 0.95, 0.85) * (0.55 * exp(-far * 1.1) + 0.25 * exp(-far * 0.32)) * day * brightness * 1.3;
    }
    color = mix(groundColor.rgb * mix(0.25, 1.0, day), color, smoothstep(-0.012, 0.012, d.y));
    color = mix(color, 1.0 - exp(-color * 1.7), 0.6);
    // A little grain hides the steps between colors on projectors.
    color += (random(vec3(floor(isf_FragNormCoord * RENDERSIZE), 1.0)) - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
