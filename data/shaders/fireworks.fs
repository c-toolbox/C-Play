/*{
    "DESCRIPTION": "Fireworks over the horizon. Press Launch for a large one. Has a transparent background, so it can be placed over a night sky or a photo.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "launch", "LABEL": "Launch", "TYPE": "event" },
        { "NAME": "amount", "LABEL": "Amount", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "size", "LABEL": "Size (degrees)", "TYPE": "float", "MIN": 5.0, "MAX": 60.0, "DEFAULT": 34.0 },
        { "NAME": "direction", "LABEL": "Direction (degrees, 0 is the front)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 0.0 },
        { "NAME": "spread", "LABEL": "Spread (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 360.0, "DEFAULT": 150.0 },
        { "NAME": "elevation", "LABEL": "Height (degrees)", "TYPE": "float", "MIN": 15.0, "MAX": 80.0, "DEFAULT": 42.0 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "sparkle", "LABEL": "Sparkle", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "transparent", "LABEL": "Transparent background", "TYPE": "bool", "DEFAULT": true },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 60.0 }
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

vec3 hue(float h) {
    return clamp(abs(mod(h * 6.0 + vec3(0.0, 4.0, 2.0), 6.0) - 3.0) - 1.0, 0.0, 1.0);
}

// One rocket: it rises for a while, then bursts. age in seconds, all angles in degrees.
vec3 rocket(vec3 d, vec2 target, float age, float wide, float seed) {
    const float RISE = 1.3;
    const float GLOW = 2.9;
    if (age < 0.0 || age > RISE + GLOW)
        return vec3(0.0);
    float pixel = 180.0 / RENDERSIZE.y;
    vec3 middle = toDirection(target);
    vec3 right = toDirection(vec2(target.x + 90.0, 0.0));
    vec3 up = cross(right, middle);

    if (age < RISE) {
        // Rises along a line from the horizon to the target, slower at the end.
        float t = age / RISE;
        float height = target.y * (1.0 - (1.0 - t) * (1.0 - t));
        float side = degrees(asin(clamp(dot(d, right), -1.0, 1.0))) - sin(age * 9.0 + seed) * 0.15;
        float at = degrees(atan(d.y, max(dot(d, normalize(vec3(middle.x, 0.0, middle.z))), 0.0001)));
        float below = height - at;
        float thin = max(0.18, pixel * 0.8);
        float tail = exp(-max(below, 0.0) / 3.5) * smoothstep(-thin, thin, below);
        return vec3(1.0, 0.72, 0.4) * exp(-side * side / (thin * thin)) * tail * 0.6 * smoothstep(1.0, 0.85, t);
    }

    float t = age - RISE;
    float towards = dot(d, middle);
    if (towards < cos(radians(min(wide * 1.3 + 12.0, 89.0))))
        return vec3(0.0);
    // On a flat map around the burst. The sparks slow down in the air and fall.
    vec2 p = vec2(dot(d, right), dot(d, up));
    p *= degrees(acos(clamp(towards, -1.0, 1.0))) / max(length(p), 0.00001);
    float grown = 1.0 - exp(-t * 2.4);
    p.y += t * t * wide * 0.035;
    float r = length(p);
    float around = atan(p.y, p.x) / (2.0 * PI) + 0.5;

    vec3 first = mix(vec3(1.0), hue(fract(seed * 0.618)), 0.75);
    vec3 second = mix(vec3(1.0), hue(fract(seed * 0.618 + 0.25 + 0.3 * fract(seed * 0.37))), 0.75);
    float fade = exp(-t * 1.1) * smoothstep(GLOW, GLOW * 0.65, t);
    vec3 light = vec3(0.0);
    for (int i = 0; i < 5; ++i) {
        // Each ring of sparks is one distance from the middle of the ball.
        float ring = float(i);
        float reach = 1.0 - ring * 0.19;
        float count = floor(8.0 + 32.0 * reach);
        float slot = around * count + ring * 0.37;
        float index = mod(floor(slot), count);
        vec3 s = random3(vec3(index + 1.0, ring * 13.0 + 3.0, seed + 5.0));
        float angle = (fract(slot) - 0.22 - 0.56 * s.x) / count * 2.0 * PI;
        float distance2 = wide * 0.5 * reach * (0.78 + 0.34 * s.y) * grown;
        float side = angle * max(r, 0.01);
        float ahead = r - distance2;
        float thin = max(0.3 * (0.6 + 0.6 * s.z) * sqrt(wide / 30.0), pixel * 0.8);
        // Thinner near the middle, where the sparks are close together.
        thin = min(thin, max(r, 0.01) * 0.8 / count);
        // A trail behind each spark, shorter as it slows down.
        float trail = max(wide * 0.2 * exp(-t * 1.1), thin);
        float back = ahead < 0.0 ? ahead / trail : ahead / thin;
        float spark = exp(-side * side / (thin * thin) - back * back);
        float twinkle = 1.0 - sparkle * smoothstep(0.5, 1.4, t) * (0.5 + 0.5 * sin(t * (22.0 + 16.0 * s.x) + s.y * 40.0));
        light += spark * twinkle * mix(first, second, mod(ring, 2.0)) * (1.0 + 0.8 * exp(-t * 5.0));
    }
    light *= fade * 3.0;
    // The burst itself: short and small, not a flash of the whole dome.
    light += mix(vec3(1.0), first, 0.4) * exp(-r * r / (wide * wide * 0.012)) * exp(-t * 7.0) * 0.8;
    light += first * exp(-r * r / (wide * wide * 0.12)) * exp(-t * 2.5) * 0.06;
    return light;
}

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

void main() {
    vec3 d = viewDirection();
    vec3 light = vec3(0.0);
    for (int i = 0; i < 9; ++i) {
        float slot = float(i);
        vec3 own = random3(vec3(slot + 2.0, 5.0, 23.0));
        // A whole number of rockets in a loop.
        float times = max(1.0, floor(loopSeconds / (5.0 + 2.5 * own.x)));
        float period = loopSeconds / times;
        float turn = fract(TIME / loopSeconds) * times + own.y;
        float count = again(turn, times);
        vec3 r = random3(vec3(count + 1.0, slot + 31.0, 3.0));
        vec3 s = random3(vec3(slot + 11.0, count + 7.0, 17.0));
        if (r.z > amount)
            continue;
        vec2 target = vec2(direction + (r.x - 0.5) * spread, clamp(elevation + (r.y - 0.5) * 24.0, 8.0, 85.0));
        light += rocket(d, target, fract(turn) * period, size * (0.7 + 0.6 * s.x), floor(s.y * 900.0));
    }
#ifdef CPLAY
    // Seconds since Launch was pressed, which other ISF hosts do not have.
    if (cplay_since_launch < 6.0) {
        float seed = floor(mod(TIME - cplay_since_launch, loopSeconds) * 2.0 + 0.5);
        light += rocket(d, vec2(direction, min(elevation + 8.0, 80.0)), cplay_since_launch, min(size * 2.0, 90.0), seed);
    }
#endif
    light *= brightness * smoothstep(-0.01, 0.02, d.y);
    light = 1.0 - exp(-light * 1.5);
    float alpha = transparent ? max(light.r, max(light.g, light.b)) : 1.0;
    gl_FragColor = vec4(light / max(alpha, 0.001), alpha);
}
