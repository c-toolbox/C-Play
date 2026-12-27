/*{
    "DESCRIPTION": "Meteors that all come from one point of the sky, flare up, change color and leave a glowing trace. Press Fireball for a very bright one. Has a transparent background, so place it over a starry sky.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Space"],
    "INPUTS": [
        { "NAME": "fireball", "LABEL": "Fireball", "TYPE": "event" },
        { "NAME": "amount", "LABEL": "Amount", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "radiant", "LABEL": "Where they come from: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -90.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 55.0] },
        { "NAME": "meteorSpeed", "LABEL": "Speed", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "trail", "LABEL": "Length of the trails", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "width", "LABEL": "Width", "TYPE": "float", "MIN": 0.3, "MAX": 4.0, "DEFAULT": 1.0 },
        { "NAME": "headColor", "LABEL": "Head", "TYPE": "color", "DEFAULT": [1.0, 0.95, 0.85, 1.0] },
        { "NAME": "trailColor", "LABEL": "Trail", "TYPE": "color", "DEFAULT": [0.35, 0.85, 0.75, 1.0] },
        { "NAME": "transparent", "LABEL": "Transparent background", "TYPE": "bool", "DEFAULT": true },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 60.0 }
    ]
}*/

const float PI = 3.14159265;

const int LANES = 14;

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

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

vec3 random3(vec3 p) {
    vec3 q = fract(p * vec3(0.1547, 0.1213, 0.1379));
    q += dot(q, q.yzx + 27.19);
    return fract(vec3(q.x * q.y, q.y * q.z, q.z * q.x) * vec3(7.31, 5.77, 9.13));
}

// Four random numbers at once, for four cells.
vec4 random4(vec4 x, vec4 y, float z) {
    vec4 a = fract(x * 0.1547);
    vec4 b = fract(y * 0.1213);
    float c = fract(z * 0.1379);
    vec4 s = a * (b + 27.19) + b * (c + 27.19) + c * (a + 27.19);
    return fract((a + b + 2.0 * s) * (c + s) * 3.17);
}

#ifdef CPLAY
// Random numbers from 1 to 2 for four cells, with whole numbers, which is faster.
vec4 scramble(uvec4 h) {
    h = (h ^ (h >> 15u)) * 0x2c1b3c6du;
    h ^= h >> 13u;
    return uintBitsToFloat((h * 0x297a2d39u >> 9u) | 0x3f800000u);
}
#endif

// Noise in space.
float noise(vec3 p) {
    vec3 i = floor(p);
    vec3 f = p - i;
    f = f * f * (3.0 - 2.0 * f);
#ifdef CPLAY
    uvec4 h = uint(int(i.x)) * 0x9e3779b1u + uint(int(i.y)) * 0xc2b2ae3du + uint(int(i.z)) * 0x85ebca77u
            + uvec4(0u, 0x9e3779b1u, 0xc2b2ae3du, 0x60ea27eeu);
    vec4 r = mix(scramble(h), scramble(h + 0x85ebca77u), f.z) - 1.0;
#else
    vec4 x = i.x + vec4(0.0, 1.0, 0.0, 1.0);
    vec4 y = i.y + vec4(0.0, 0.0, 1.0, 1.0);
    vec4 r = mix(random4(x, y, i.z), random4(x, y, i.z + 1.0), f.z);
#endif
    vec2 a = mix(r.xz, r.yw, f.x);
    return mix(a.x, a.y, f.y);
}

// The light of a meteor in a direction. origin: where it comes from, start: where it lights up,
// age: seconds since then. Its head moves along a great circle and leaves a wake that fades.
vec3 meteor(vec3 d, vec3 origin, vec3 start, float age, float duration, float speed, float bright, float seed) {
    vec3 side = normalize(cross(origin, start));
    vec3 ahead = cross(side, origin);
    float off = asin(clamp(dot(d, side), -1.0, 1.0));
    if (abs(off) > 0.35)
        return vec3(0.0);
    float first = acos(clamp(dot(origin, start), -1.0, 1.0));
    float along = atan(dot(d, ahead), dot(d, origin)) - first;
    // When the head was here, as a part of its life, and how long ago that is.
    float when = along / (speed * duration);
    float ago = age - when * duration;
    float pixel = PI / RENDERSIZE.y;
    float thin = max((0.0008 + 0.0008 * bright) * width, pixel * 0.8);
    // Brighter and brighter, with a flare close to the end.
    float life = clamp(when, 0.0, 1.0);
    float curve = pow(life, 0.8) * smoothstep(1.0, 0.86, life) * (0.75 + 0.9 * exp(-pow((life - 0.76) / 0.07, 2.0)));
    float inside = smoothstep(-0.002, 0.004, along) * step(when, 1.0);
    // Green from oxygen at first, then white, and red at last.
    vec3 color = mix(trailColor.rgb, headColor.rgb, smoothstep(0.15, 0.6, life));
    color = mix(color, headColor.rgb * vec3(1.0, 0.6, 0.5), smoothstep(0.82, 1.0, life));
    vec3 light = vec3(0.0);
    if (ago > 0.0) {
        float wake = exp(-ago / ((0.14 + 0.14 * bright) * trail)) + 0.12 * exp(-ago / (0.6 * trail));
        light += color * curve * inside * wake * exp(-off * off / (thin * thin));
        // Bright ones leave a trace that glows for seconds, and that winds high up bend and widen.
        float stays = smoothstep(0.6, 1.0, bright);
        if (stays > 0.0) {
            float bent = off + (noise(vec3(along * 34.0, seed, 3.0)) + 0.4 * noise(vec3(along * 90.0, seed, 5.0)) - 0.7) * 0.0085 * ago * smoothstep(0.0, 0.5, ago);
            float wide = thin * 1.2 + 0.0011 * sqrt(ago);
            light += mix(trailColor.rgb, vec3(0.6, 0.8, 0.9), 0.5) * stays * 0.06 * inside * smoothstep(0.1, 0.5, life) * curve * exp(-bent * bent / (wide * wide)) * exp(-ago / ((1.2 + 1.6 * bright) * (0.5 + 0.5 * trail))) * (0.4 + 1.2 * noise(vec3(along * 60.0, seed, 9.0)));
        }
    }
    if (age < duration * 1.02) {
        float now = age / duration;
        float power = pow(now, 0.8) * smoothstep(1.02, 0.86, now) * (0.75 + 0.9 * exp(-pow((now - 0.76) / 0.07, 2.0)));
        float ahead2 = along - speed * age;
        float r2 = (off * off + ahead2 * ahead2) / (thin * thin);
        vec3 hot = mix(mix(trailColor.rgb, vec3(1.0), 0.3), mix(headColor.rgb, vec3(1.0), 0.25), smoothstep(0.1, 0.5, now));
        float edge = max(1.0 - sqrt(off * off + ahead2 * ahead2) / 0.35, 0.0); // the glow ends before the light is cut off
        light += hot * power * (2.2 * exp(-r2 / 2.2) + edge * edge * (0.05 * bright / (1.0 + r2 / 14.0) + 0.004 * bright * bright / (1.0 + r2 / 500.0)));
    }
    return light * bright * bright * 4.0;
}

void main() {
    vec3 d = viewDirection();
    vec3 origin = toDirection(radiant);
    vec3 light = vec3(0.0);
    float wanted = amount * 2.8 * loopSeconds / float(LANES); // for each lane in a loop
    float times = max(1.0, ceil(wanted));
    float turn = loopSeconds / times;
    for (int i = 0; i < LANES; ++i) {
        float lane = float(i);
        float at = fract(TIME / loopSeconds) * times + fract(lane * 0.618 + 0.13);
        float count = again(at, times);
        vec3 r = random3(vec3(count + 1.0, lane + 17.0, 5.0));
        vec3 s = random3(vec3(lane + 29.0, count + 3.0, 11.0));
        if (s.z * times > wanted)
            continue;
        // Many faint ones and a few bright ones.
        float bright = 0.3 + 0.7 * pow(r.z, 3.0);
        float duration = (0.35 + 0.35 * s.x + 0.5 * bright * s.y) / meteorSpeed;
        float age = fract(at) * turn - s.y * max(turn - duration - 1.0, 0.0) * 0.8;
        if (age < 0.0 || age > duration + 7.0 * bright * (0.5 + 0.5 * trail))
            continue;
        vec3 start = toDirection(vec2(r.x * 360.0, 8.0 + 62.0 * r.y * r.y + 10.0 * s.x));
        float speed = 0.75 * meteorSpeed * (0.25 + 0.75 * length(cross(origin, start)));
        light += meteor(d, origin, start, age, duration, speed, bright, count + lane * 40.0) * smoothstep(turn, turn * 0.8, fract(at) * turn);
    }

#ifdef CPLAY
    // Seconds since Fireball was pressed, which other ISF hosts do not have.
    float since = cplay_since_fireball;
    float duration = 3.0 / meteorSpeed;
    if (since < duration + 13.0) {
        vec3 r = random3(vec3(floor(mod(TIME - since, loopSeconds) * 2.0 + 0.5) + 1.0, 3.0, 19.0));
        // Mostly downwards and to the sides, where people look.
        float angle = -PI * (0.15 + 0.7 * r.x);
        vec3 right = toDirection(vec2(radiant.x + 90.0, 0.0));
        vec3 path = right * cos(angle) + cross(right, origin) * sin(angle);
        vec3 start = normalize(origin * cos(0.15) + path * sin(0.15));
        light += meteor(d, origin, start, since, duration, 0.33 * meteorSpeed, 2.2, r.x * 90.0);
    }
#endif

    light *= smoothstep(-0.02, 0.04, d.y) * 2.2;
    light = pow(1.0 - exp(-light * 1.6), vec3(1.0 / 1.6));
    float alpha = transparent ? max(light.r, max(light.g, light.b)) : 1.0;
    gl_FragColor = vec4(light / max(alpha, 0.001), alpha);
}
