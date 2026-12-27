/*{
    "DESCRIPTION": "Thin silver-blue clouds that shine in the summer night, long after sunset. Fine waves run through them over the last light at the horizon.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "direction", "LABEL": "Direction of the light (degrees, 0 is the front)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 0.0 },
        { "NAME": "coverage", "LABEL": "Coverage", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.7 },
        { "NAME": "reach", "LABEL": "How far up they reach", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.8 },
        { "NAME": "waveSize", "LABEL": "Size of the waves", "TYPE": "float", "MIN": 0.3, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "movement", "LABEL": "Movement", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "cloudColor", "LABEL": "Clouds", "TYPE": "color", "DEFAULT": [0.62, 0.86, 1.0, 1.0] },
        { "NAME": "glowColor", "LABEL": "Light at the horizon", "TYPE": "color", "DEFAULT": [1.0, 0.5, 0.16, 1.0] },
        { "NAME": "starlight", "LABEL": "Stars", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 0.8 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "groundColor", "LABEL": "Below the horizon", "TYPE": "color", "DEFAULT": [0.004, 0.006, 0.012, 1.0] },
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

// How bright the clouds are above a point of the ground.
float silver(vec2 p) {
    vec2 way = circle(0.05 * movement);
    vec2 bend = vec2(noise(vec3(p * 0.7 + way, 3.0)), noise(vec3(p * 0.7 - way.yx, 9.0))) - 0.5;
    vec2 q = p + bend * 1.5;
    // Streaks, wide waves across them, and short ripples in some places.
    float streak = noise(vec3(q.x * 0.9, q.y * 3.2, way.x + 5.0)) * 0.6 + noise(vec3(q.x * 2.3 + 7.0, q.y * 8.0, way.y + 1.0)) * 0.4;
    float slow = movement > 0.0 ? cycle(0.35 * movement) : 0.0;
    float wave = 0.5 + 0.5 * sin((q.x * 0.8 + q.y * 0.3) * 9.0 + bend.y * 9.0 - slow);
    float fine = 0.5 + 0.5 * sin((q.x + q.y * 0.55) * 34.0 + bend.x * 22.0 - slow * 2.0);
    float where = smoothstep(0.42, 0.68, noise(vec3(p * 1.5 - way * 1.4, 17.0)));
    float light = smoothstep(0.30, 0.85, streak) * (0.55 + 0.75 * wave * wave) + 0.38 * fine * fine * where * smoothstep(0.25, 0.6, streak);
    float level = 1.0 - coverage;
    return light * smoothstep(level - 0.26, level + 0.24, noise(vec3(p * 0.55 + way * 0.7 + 31.0, 23.0)) * 0.7 + 0.3 * streak);
}

void main() {
    vec3 d = viewDirection();
    float height = clamp(d.y, 0.0, 1.0);
    float azimuth = radians(direction);
    vec2 ahead = vec2(sin(azimuth), -cos(azimuth));
    float side = dot(d.xz, ahead); // -1 away from the light, 1 towards it
    float toward = 0.5 + 0.5 * side / max(length(d.xz), 0.0001);

    // The sky of a light summer night.
    vec3 color = mix(vec3(0.050, 0.095, 0.21), vec3(0.008, 0.016, 0.055), pow(height, 0.55));
    color *= 0.45 + 0.75 * toward;
    float glow = exp(-height * 7.5) * pow(toward, 3.0);
    color += glowColor.rgb * glow * 0.75 + vec3(0.55, 0.60, 0.42) * exp(-pow((height - 0.17) / 0.11, 2.0)) * pow(toward, 3.0) * 0.26;

    // Only the part of the clouds that the sun still reaches is lit.
    float lit = smoothstep(mix(0.2, -1.25, reach), mix(0.9, 0.1, reach), side - height * mix(0.9, 0.25, reach));
    float light = 0.0;
    if (lit > 0.0 && d.y > 0.0) {
        vec2 p = d.xz / (height + 0.13);
        // Turned with the light, so that the waves lie across it.
        p = vec2(p.x * ahead.y - p.y * ahead.x, dot(p, ahead));
        light = silver(p * 0.62 / waveSize + 50.0) * lit * smoothstep(0.02, 0.16, height);
    }
    if (starlight > 0.0)
        color += stars(d) * starlight * smoothstep(0.1, 0.6, height + 0.35 * (1.0 - toward)) * (1.0 - min(light, 0.8));
    vec3 tint = mix(cloudColor.rgb, mix(cloudColor.rgb, glowColor.rgb + 0.45, 0.45), exp(-height * 8.0) * toward);
    color += tint * light * (0.65 + 0.55 * toward);
    color = mix(groundColor.rgb, color * brightness, smoothstep(-0.012, 0.012, d.y));
    color = 1.0 - exp(-color * 1.35);
    // A little grain hides the steps between colors on projectors.
    color += (random(vec3(floor(isf_FragNormCoord * RENDERSIZE), 1.0)) - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
