/*{
    "DESCRIPTION": "Glowing sparks that rise all around the audience, as from a large fire below. Has a transparent background, so it can be placed over a photo, a video or a night sky.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "amount", "LABEL": "Amount", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.7 },
        { "NAME": "speed", "LABEL": "Speed", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "emberSize", "LABEL": "Size of the embers", "TYPE": "float", "MIN": 0.3, "MAX": 4.0, "DEFAULT": 1.0 },
        { "NAME": "sway", "LABEL": "Sway", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "fireColor", "LABEL": "Fire", "TYPE": "color", "DEFAULT": [1.0, 0.42, 0.1, 1.0] },
        { "NAME": "fireGlow", "LABEL": "Glow of the fire below", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.4 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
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

// The color of fire from its heat: dark in the color of the fire, then towards white.
vec3 glow(float heat) {
    vec3 missing = 1.0 - fireColor.rgb;
    missing *= missing;
    return pow(vec3(max(heat, 0.0)), 1.0 + 17.0 * missing * missing) * mix(vec3(1.0), fireColor.rgb, 0.3);
}

// Glowing sparks that rise all around, on tubes around a line straight up, one inside the other.
// x is the light, y how hot they are.
vec2 sparks(vec3 d, int tubes, float share, float speed, float wide, float swing) {
    const float CELLS = 13.0;
    const float LENGTH = 0.7; // of a cell, for a tube with radius 1
    float pixel = PI / RENDERSIZE.y;
    vec2 sum = vec2(0.0);
    for (int i = 0; i < tubes; ++i) {
        float tube = float(i);
        float size = pow(1.22, tube);
        // Each tube leans a little. It also hides the point where they all meet.
        vec3 axis = normalize(vec3(0.0, 1.0, 0.0) + 0.5 * (random3(vec3(tube + 3.0, 19.0, 5.0)) - 0.5));
        vec3 right = normalize(cross(axis, vec3(0.31, 0.12, 0.94)));
        vec3 up = cross(right, axis);
        float c = dot(d, axis);
        float s = max(sqrt(max(1.0 - c * c, 0.0)), 0.0001);
        float around = atan(dot(d, up), dot(d, right)) / (2.0 * PI);
        // It rises by a whole number of cells in a loop, and after those the same sparks come again.
        float cells = max(4.0, floor(0.55 * speed * (0.7 + 0.6 * fract(tube * 0.618)) * loopSeconds / (size * LENGTH) + 0.5));
        float risen = speed > 0.0 ? cells * fract(TIME / loopSeconds) : 0.0;
        // Each tube starts at another place. Otherwise they would line up in rings once in every loop.
        vec2 g = vec2((around + fract(tube * 0.381)) * CELLS, c / s / LENGTH - risen + tube * 0.618);
        vec2 cell = vec2(again(g.x, CELLS), again(g.y, cells));
        vec3 r = random3(vec3(cell + 5.0, tube * 7.0 + 4.0));
        if (r.z > share)
            continue;
        vec3 q = random3(vec3(cell.yx + 23.0, tube * 11.0 + 8.0));
        vec2 move = swing * vec2(0.2 * sin(cycle(0.9 + 1.4 * q.x) + q.y * 40.0) + 0.07 * sin(cycle(3.0 + 2.0 * q.z) + q.x * 40.0), 0.0);
        vec2 off = (fract(g) - vec2(0.35 + 0.3 * r.x, 0.3 + 0.4 * r.y) - move) * vec2(2.0 * PI / CELLS * s, LENGTH * s * s);
        float near = s / size; // 1 close by, 0 far away
        float own = 0.0075 * wide * near * (0.35 + 1.2 * q.z * q.z);
        float spark = max(own, pixel * 0.75);
        // Longer in the direction it flies.
        off.y /= 1.0 + 1.2 * speed * near;
        float far = dot(off, off) / (spark * spark);
        float light = (exp(-far) + 0.10 * exp(-far * 0.06)) * min(1.0, own / (pixel * 0.5));
        // They glow up and down, and cool on the way up.
        light *= 0.45 + 0.55 * sin(cycle(2.0 + 5.0 * q.y) + q.x * 40.0);
        light *= smoothstep(0.08, 0.4, s) * smoothstep(3.0, 10.0, LENGTH * s * s / spark);
        light = max(light, 0.0);
        sum += light * vec2(1.0, 0.45 + 0.55 * q.x);
    }
    return vec2(sum.x, sum.x > 0.0 ? sum.y / sum.x : 0.0);
}

void main() {
    vec3 d = viewDirection();
    float up = asin(clamp(d.y, -1.0, 1.0)) / (PI * 0.5);
    vec2 spark = sparks(d, 18, amount, speed, emberSize * 1.5, sway);
    vec3 light = glow(0.55 + 0.35 * spark.y) * spark.x * 2.6;
    if (fireGlow > 0.0) {
        // It flickers slowly, and not everywhere at once.
        vec2 way = circle(0.35 * speed);
        float flicker = 0.6 + 0.8 * noise(vec3(d.x * 1.6 + way.x, d.z * 1.6, way.y + 5.0));
        light += glow(0.62) * fireGlow * flicker * exp(-max(up, 0.0) * 7.0) * 0.9;
        light += glow(0.4) * fireGlow * flicker * exp(-max(up, 0.0) * 2.4) * 0.35;
    }
    light *= smoothstep(-0.25, 0.0, up) * brightness;
    light = 1.0 - exp(-light * 1.4);
    float alpha = transparent ? max(light.r, max(light.g, light.b)) : 1.0;
    gl_FragColor = vec4(light / max(alpha, 0.001), alpha);
}
