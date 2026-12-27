/*{
    "DESCRIPTION": "A whole day in one loop. The sun rises, passes over the sky and sets, the stars come out and turn, and a full moon follows until dawn.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "startHour", "LABEL": "Starts at (hour)", "TYPE": "float", "MIN": 0.0, "MAX": 24.0, "DEFAULT": 5.0 },
        { "NAME": "noonDirection", "LABEL": "Direction at noon (degrees, 0 is the front)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 0.0 },
        { "NAME": "noonHeight", "LABEL": "Height of the sun at noon (degrees)", "TYPE": "float", "MIN": 20.0, "MAX": 90.0, "DEFAULT": 52.0 },
        { "NAME": "size", "LABEL": "Size of the sun and moon (degrees)", "TYPE": "float", "MIN": 0.5, "MAX": 15.0, "DEFAULT": 4.0 },
        { "NAME": "coverage", "LABEL": "Clouds", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "wind", "LABEL": "Wind", "TYPE": "float", "MIN": 0.0, "MAX": 5.0, "DEFAULT": 1.0 },
        { "NAME": "starlight", "LABEL": "Stars", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "moonlight", "LABEL": "Moon", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "brightness", "LABEL": "Brightness of the day", "TYPE": "float", "MIN": 0.0, "MAX": 1.5, "DEFAULT": 0.7 },
        { "NAME": "groundColor", "LABEL": "Below the horizon", "TYPE": "color", "DEFAULT": [0.05, 0.055, 0.06, 1.0] },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 240.0 }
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

vec3 rotateAround(vec3 v, vec3 axis, float angle) {
    return v * cos(angle) + cross(axis, v) * sin(angle) + axis * dot(axis, v) * (1.0 - cos(angle));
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

// Noise of several sizes, bent by other noise. The mean is 0.5.
float billows(vec3 q, int sizes) {
    q.xy += (noise(q * 0.7 + 7.0) - 0.5) * 0.9;
    float sum = 0.0;
    float weight = 0.5;
    float total = 0.0;
    for (int i = 0; i < sizes; ++i) {
        sum += weight * noise(q);
        total += weight;
        q = vec3(0.8 * q.x - 0.6 * q.y, 0.6 * q.x + 0.8 * q.y, q.z * 1.25) * vec3(2.07, 2.07, 1.0) + 3.1;
        weight *= 0.5;
    }
    return sum / total;
}

// Billows that drift by wind and change, both per second. Two skies, the second a loop behind the
// first: the first one fades into the second, which at the end is where the first one began.
float drifting(vec2 p, vec2 wind, float change, int sizes) {
    float phase = fract(TIME / loopSeconds);
    vec3 way = vec3(-wind, change) * loopSeconds;
    float fade = smoothstep(0.0, 1.0, phase);
    float first = billows(vec3(p, 0.4) + way * phase, sizes) - 0.5;
    float second = billows(vec3(p, 0.4) + way * (phase - 1.0), sizes) - 0.5;
    // A plain mix would have less contrast halfway.
    return 0.5 + mix(first, second, fade) / sqrt(fade * fade + (1.0 - fade) * (1.0 - fade));
}

// The sky without clouds, for the height of the sun: -1 to 1, 0 at sunrise and sunset.
vec3 skyColor(vec3 d, vec3 toSun) {
    float height = clamp(d.y, 0.0, 1.0);
    float sunUp = toSun.y;
    float toward = clamp(dot(d, toSun), -1.0, 1.0);
    float side = 0.5 + 0.5 * dot(d.xz, toSun.xz) / max(length(d.xz) * length(toSun.xz), 0.0001);
    float day = smoothstep(-0.10, 0.30, sunUp);
    float dusk = smoothstep(-0.32, 0.0, sunUp);
    vec3 zenith = mix(mix(vec3(0.003, 0.006, 0.020), vec3(0.045, 0.085, 0.25), dusk), vec3(0.10, 0.27, 0.62), day);
    vec3 horizon = mix(mix(vec3(0.010, 0.016, 0.042), vec3(0.20, 0.20, 0.34), dusk), vec3(0.56, 0.70, 0.86), day);
    // Red and yellow while the sun is near the horizon, most of it on its side.
    float low = exp(-pow((sunUp - 0.01) / 0.15, 2.0));
    horizon = mix(horizon, vec3(1.0, 0.36, 0.06), low * (0.10 + 0.88 * side * side * side));
    vec3 color = mix(horizon, zenith, pow(height, mix(0.42, 0.55, day)));
    color += vec3(0.75, 0.25, 0.32) * low * 0.30 * side * exp(-pow((height - 0.24) / 0.16, 2.0));
    vec3 sunlight = mix(vec3(1.0, 0.50, 0.20), vec3(1.0, 0.95, 0.85), smoothstep(0.0, 0.35, sunUp));
    return color + sunlight * (0.35 * exp((toward - 1.0) * 9.0) + 0.35 * exp((toward - 1.0) * 60.0)) * smoothstep(-0.16, 0.06, sunUp);
}

void main() {
    vec3 d = viewDirection();
    float hour = startHour / 24.0 + fract(TIME / loopSeconds);
    float angle = (hour - 0.5) * 2.0 * PI;
    vec3 noon = toDirection(vec2(noonDirection, noonHeight));
    vec3 pole = toDirection(vec2(noonDirection + 180.0, 90.0 - noonHeight));
    vec3 toSun = rotateAround(noon, pole, -angle);
    vec3 toMoon = -toSun;
    float height = clamp(d.y, 0.0, 1.0);
    float day = smoothstep(-0.12, 0.25, toSun.y);
    float night = smoothstep(0.0, -0.28, toSun.y);
    float pixel = 180.0 / RENDERSIZE.y;

    vec3 color = skyColor(d, toSun) * mix(1.0, brightness, day);
    float cloud = 0.0;
    vec3 cloudLight = vec3(0.0);
    if (coverage > 0.0 && d.y > 0.0) {
        vec2 p = d.xz / (height + 0.17);
        float azimuth = radians(noonDirection + 60.0);
        float billow = drifting(p * 1.1, vec2(sin(azimuth), -cos(azimuth)) * wind * 0.02, 0.012, 5);
        float level = mix(0.80, 0.28, coverage);
        cloud = smoothstep(level, level + 0.30, billow) * smoothstep(0.0, 0.2, height) * 0.92;
        float shade = clamp((billow - level) * 2.0, 0.0, 1.0);
        float side = 0.5 + 0.5 * dot(d, toSun);
        float low = exp(-pow((toSun.y - 0.0) / 0.16, 2.0));
        vec3 top = mix(vec3(0.030, 0.040, 0.075) * (0.7 + 0.6 * moonlight * max(toMoon.y, 0.0)), vec3(1.10, 1.08, 1.05) * brightness, day);
        vec3 base = mix(vec3(0.012, 0.016, 0.034), vec3(0.42, 0.48, 0.58) * brightness, day);
        // At sunrise and sunset they are lit from below.
        top = mix(top, vec3(1.05, 0.42, 0.24) * (0.35 + 0.75 * side), low * 0.85);
        base = mix(base, vec3(0.34, 0.16, 0.24), low * 0.7);
        cloudLight = mix(top, base, shade);
    }
    // The stars turn once in a loop, with the sun and the moon.
    if (night > 0.0 && starlight > 0.0)
        color += stars(rotateAround(d, pole, angle)) * night * starlight * smoothstep(0.0, 0.25, height);
    float disk = 0.5 * size;
    float fromSun = degrees(acos(clamp(dot(d, toSun), -1.0, 1.0)));
    vec3 sunlight = mix(vec3(1.0, 0.45, 0.16), vec3(1.0, 0.96, 0.88), smoothstep(0.0, 0.30, toSun.y));
    color += sunlight * (2.2 * smoothstep(disk + pixel, disk - pixel, fromSun) + 0.5 * exp(-max(fromSun - disk, 0.0) / (0.9 * size)));
    float fromMoon = degrees(acos(clamp(dot(d, toMoon), -1.0, 1.0)));
    if (moonlight > 0.0 && fromMoon < size * 8.0) {
        // A full moon, with its dark plains.
        vec3 east = normalize(cross(toMoon, pole));
        vec2 q = vec2(dot(d, east), dot(d, pole)) / sin(radians(disk));
        float plains = smoothstep(0.42, 0.62, noise(vec3(q * 1.9 + 4.0, 1.0)) * 0.65 + noise(vec3(q * 4.7 + 9.0, 5.0)) * 0.35);
        vec3 moon = mix(vec3(0.95, 0.94, 0.88), vec3(0.50, 0.52, 0.56), plains * 0.75);
        moon = mix(moon, moon * vec3(1.0, 0.72, 0.48), smoothstep(0.35, 0.0, toMoon.y));
        float shows = moonlight * smoothstep(0.10, -0.10, toSun.y);
        color = mix(color, moon * min(moonlight, 1.3), smoothstep(disk + pixel, disk - pixel, fromMoon) * smoothstep(0.10, -0.10, toSun.y));
        color += vec3(0.55, 0.65, 0.85) * 0.16 * exp(-max(fromMoon - disk, 0.0) / (1.3 * size)) * shows;
    }
    color = mix(color, cloudLight, cloud);
    vec3 ground = groundColor.rgb * mix(0.12, 1.0, day);
    color = mix(ground, color, smoothstep(-0.012, 0.012, d.y));
    color = mix(color, 1.0 - exp(-color * 1.6), 0.5);
    // A little grain hides the steps between colors on projectors.
    color += (random(vec3(floor(isf_FragNormCoord * RENDERSIZE), 1.0)) - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
