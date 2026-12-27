/*{
    "DESCRIPTION": "Dark clouds that drift over the dome, with lightning in them and down to the horizon. Press Lightning for a strike in front. The light swells and fades instead of flickering, but warn an audience that is sensitive to flashes.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "strike", "LABEL": "Lightning", "TYPE": "event" },
        { "NAME": "amount", "LABEL": "Lightning: amount", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "flash", "LABEL": "Lightning: brightness", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "bolts", "LABEL": "Lightning: share that reaches the ground", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "direction", "LABEL": "Lightning: direction (degrees, 0 is the front)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 0.0 },
        { "NAME": "spread", "LABEL": "Lightning: spread (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 360.0, "DEFAULT": 240.0 },
        { "NAME": "flashColor", "LABEL": "Lightning: color", "TYPE": "color", "DEFAULT": [0.72, 0.8, 1.0, 1.0] },
        { "NAME": "coverage", "LABEL": "Clouds", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.8 },
        { "NAME": "wind", "LABEL": "Wind", "TYPE": "float", "MIN": 0.0, "MAX": 5.0, "DEFAULT": 1.0 },
        { "NAME": "windDirection", "LABEL": "Wind direction (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 30.0 },
        { "NAME": "cloudColor", "LABEL": "Cloud color", "TYPE": "color", "DEFAULT": [0.2, 0.24, 0.32, 1.0] },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "groundColor", "LABEL": "Below the horizon", "TYPE": "color", "DEFAULT": [0.01, 0.012, 0.016, 1.0] },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 120.0 }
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

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

// Round lumps of several sizes with creases between them. The mean is about 0.5.
float billows(vec3 q, int sizes) {
    q.xy += (noise(q * 0.7 + 7.0) - 0.5) * 0.9;
    float sum = 0.0;
    float weight = 0.5;
    float total = 0.0;
    for (int i = 0; i < sizes; ++i) {
        float n = noise(q);
        sum += weight * (abs(n * 2.0 - 1.0) * 0.65 + n * 0.55);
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

// A jagged line: straight pieces between random points, with smaller ones on them. About -1 to 1.
float jagged(float x, float seed) {
    float sum = 0.0;
    float weight = 0.55;
    for (int i = 0; i < 5; ++i) {
        float cell = floor(x);
        sum += weight * (mix(random(vec3(cell + 7.0, seed, float(i))), random(vec3(cell + 8.0, seed, float(i))), fract(x)) * 2.0 - 1.0);
        x = x * 2.17 + 3.7;
        weight *= 0.5;
    }
    return sum;
}

// The light of one line with this distance to it, all in degrees.
float line(float away, float wide, float pixel) {
    float core = max(wide, pixel);
    return exp(-away * away / (core * core)) * min(1.0, wide / pixel * 1.5) + 0.05 * wide / (abs(away) + 0.25);
}

// A strike to the horizon: at is the azimuth from it and the elevation, in degrees.
float bolt(vec2 at, float top, float seed) {
    if (at.y > top || abs(at.x) > 40.0)
        return 0.0;
    float pixel = 180.0 / RENDERSIZE.y;
    float x = at.y * 0.13;
    float bend = (jagged(x + 0.02, seed) - jagged(x - 0.02, seed)) / 0.04 * 0.13 * 5.5;
    float straight = 1.0 / sqrt(1.0 + bend * bend);
    float light = line((at.x - 5.5 * jagged(x, seed)) * straight, 0.20, pixel);
    for (int i = 0; i < 5; ++i) {
        vec3 r = random3(vec3(float(i) + 3.0, seed, 71.0));
        float from = top * (0.3 + 0.6 * r.x);
        float size = from * (0.35 + 0.5 * r.y);
        float down = from - at.y;
        if (down < 0.0 || down > size)
            continue;
        float side = 5.5 * jagged(from * 0.13, seed) + (r.z < 0.5 ? -1.0 : 1.0) * down * (0.45 + 0.8 * fract(r.z * 7.0))
                     + 3.0 * (jagged(at.y * 0.2 + 5.0, seed + r.x * 50.0 + 9.0) - jagged(from * 0.2 + 5.0, seed + r.x * 50.0 + 9.0));
        light += line((at.x - side) * 0.75, 0.10, pixel) * 0.6 * (1.0 - down / size);
    }
    return light * smoothstep(top, top * 0.8, at.y);
}

// How bright a strike is after age seconds: it swells, dips once and fades. Never a flicker.
float swell(float age) {
    if (age < 0.0 || age > 2.5)
        return 0.0;
    return smoothstep(0.0, 0.07, age) * (0.55 * exp(-age * 5.0) + 0.6 * smoothstep(0.32, 0.42, age) * exp(-max(age - 0.42, 0.0) * 3.2)) * smoothstep(2.5, 1.6, age);
}

// Adds a strike: x is light in the clouds, y the line itself.
vec2 strikeAt(vec3 d, vec2 place, float age, float seed, bool ground, float cloud) {
    float light = swell(age);
    if (light <= 0.001)
        return vec2(0.0);
    float away = degrees(acos(clamp(dot(d, toDirection(place)), -1.0, 1.0)));
    // Clouds light up from the inside, so their thick parts stay darker.
    vec2 sum = vec2(light * (exp(-away * away / 380.0) + 0.30 * exp(-away / 34.0)) * mix(1.5, 0.35, cloud), 0.0);
    if (ground) {
        float azimuth = degrees(atan(d.x, -d.z));
        float elevation = degrees(asin(clamp(d.y, -1.0, 1.0)));
        float turn = mod(azimuth - place.x + 540.0, 360.0) - 180.0;
        sum.y = light * bolt(vec2(turn * cos(radians(elevation)), elevation), place.y, seed) * mix(1.0, 0.25, smoothstep(0.75, 1.0, elevation / place.y));
    }
    return sum;
}

void main() {
    vec3 d = viewDirection();
    float height = max(d.y, 0.0);
    float direction2 = radians(windDirection);
    vec2 blow = vec2(sin(direction2), -cos(direction2)) * wind * 0.022;
    // A low ceiling of clouds, with another one above it.
    vec2 p = d.xz / (height + 0.30) * 1.35;
    float low = drifting(p * 2.4, blow * 2.1, 0.035, 6);
    float high = drifting(p * 1.0 + 31.0, blow * 0.9, 0.016, 3);
    float level = mix(0.72, 0.02, coverage);
    float thick = smoothstep(level, level + 0.30, high * 0.6 + low * 0.4);
    // The undersides hang down in lumps, with dark creases between them.
    float lump = smoothstep(0.24, 0.72, low * 0.65 + high * 0.35);

    vec2 light = vec2(0.0);
    // A whole number of times in a loop when lightning can strike. At least two seconds are between
    // them, so that there are never many flashes in a second.
    float times = max(1.0, floor(loopSeconds / 4.0));
    float turn = fract(TIME / loopSeconds) * times;
    for (int i = 0; i < 2; ++i) {
        float now = floor(turn) - float(i);
        float count = again(now, times);
        vec3 r = random3(vec3(count + 1.0, 37.0, 3.0));
        vec3 s = random3(vec3(13.0, count + 7.0, 17.0));
        if (r.z > amount)
            continue;
        bool ground = s.y < bolts;
        vec2 place = vec2(direction + (r.x - 0.5) * spread, ground ? 24.0 + 22.0 * r.y : 25.0 + 50.0 * r.y);
        float age = (turn - now - 0.5 * fract(s.z * 7.0)) * loopSeconds / times;
        light += strikeAt(d, place, age, floor(s.x * 900.0) + 1.0, ground, thick) * (0.6 + 0.4 * s.z);
    }
#ifdef CPLAY
    // Seconds since Lightning was pressed, which other ISF hosts do not have.
    if (cplay_since_strike < 3.0)
        light += strikeAt(d, vec2(direction, 44.0), cplay_since_strike, floor(mod(TIME - cplay_since_strike, loopSeconds) * 2.0 + 0.5) + 5.0, true, thick) * 1.2;
#endif

    vec3 dark = cloudColor.rgb * 0.16;
    vec3 sky = mix(cloudColor.rgb * 0.8, cloudColor.rgb * vec3(0.18, 0.22, 0.34), smoothstep(0.0, 0.6, height));
    vec3 color = mix(sky, mix(dark, cloudColor.rgb * 1.7, lump * lump), thick);
    // Towards the horizon a paler band, as rain far away.
    color = mix(color, cloudColor.rgb * 0.9, exp(-height * 9.0) * 0.8);
    color *= brightness;
    color += flashColor.rgb * light.x * flash * (0.14 + 2.6 * lump * lump);
    color += mix(flashColor.rgb, vec3(1.0), 0.6) * light.y * flash * 1.5;
    color = mix(groundColor.rgb * (1.0 + light.x * flash * 2.0), color, smoothstep(-0.012, 0.012, d.y));
    color = 1.0 - exp(-color * 1.5);
    // A little grain hides the steps between colors on projectors.
    color += (random(vec3(floor(isf_FragNormCoord * RENDERSIZE), 1.0)) - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
