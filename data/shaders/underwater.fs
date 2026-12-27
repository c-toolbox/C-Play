/*{
    "DESCRIPTION": "Below the surface of the sea: moving light on the water above, beams of sunlight and small particles that float by.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature", "Water"],
    "INPUTS": [
        { "NAME": "sun", "LABEL": "Sunlight from: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, 20.0], "MAX": [180.0, 90.0], "DEFAULT": [15.0, 62.0] },
        { "NAME": "beams", "LABEL": "Beams of light", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "waves", "LABEL": "Light on the surface", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "waveSize", "LABEL": "Wave size", "TYPE": "float", "MIN": 0.3, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "movement", "LABEL": "Movement", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "particles", "LABEL": "Particles", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "surfaceColor", "LABEL": "Water above", "TYPE": "color", "DEFAULT": [0.16, 0.62, 0.74, 1.0] },
        { "NAME": "deepColor", "LABEL": "Water to the sides", "TYPE": "color", "DEFAULT": [0.01, 0.10, 0.23, 1.0] },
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

// The same grid of noise again after a number of cells along z.
float noise(vec3 p, float cells) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec3 a = vec3(i.xy, again(i.z, cells));
    vec3 b = vec3(i.xy, again(i.z + 1.0, cells));
    vec2 o = vec2(0.0, 1.0);
    return mix(mix(mix(random(a), random(a + o.yxx), f.x), mix(random(a + o.xyx), random(a + o.yyx), f.x), f.y),
               mix(mix(random(b), random(b + o.yxx), f.x), mix(random(b + o.xyx), random(b + o.yyx), f.x), f.y), f.z);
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

// Noise that changes in place at about rate cells per second, by a whole number of them in a loop.
// It is slowest on the borders of the cells, so each noise starts at another place between those.
float changing(vec2 p, float rate, float start) {
    float cells = max(3.0, floor(rate * movement * loopSeconds + 0.5));
    return noise(vec3(p, start + (movement > 0.0 ? cells * fract(TIME / loopSeconds) : 0.0)), cells);
}

// Bright lines where waves gather the light.
float net(vec2 p) {
    vec2 bend = vec2(changing(p * 0.8, 0.22, 0.1), changing(p * 0.8 + 19.0, 0.22, 0.6)) - 0.5;
    p += bend * 1.6;
    float a = 1.0 - abs(changing(p * 1.1 + 43.0, 0.264, 0.35) * 2.0 - 1.0);
    float b = 1.0 - abs(changing(p.yx * 1.9 + 7.0, 0.33, 0.85) * 2.0 - 1.0);
    return pow(a, 7.0) * 0.8 + pow(b, 7.0) * 0.45 + pow(a * b, 5.0) * 0.7;
}

// Particles on tubes around the zenith, which slowly sink and sway.
float floating(vec3 d) {
    float s = max(length(d.xz), 0.0001);
    float around = atan(d.x, -d.z) / (2.0 * PI) + 0.5;
    float radius = 1.6 * PI / RENDERSIZE.y;
    float light = 0.0;
    for (int i = 0; i < 9; ++i) {
        float tube = float(i);
        float size = pow(1.28, tube);
        // They sink by a whole number of cells in a loop, and after those the same ones come again.
        float cells = max(4.0, floor(movement * loopSeconds * 0.045 / (size * 0.5) + 0.5));
        float sunk = movement > 0.0 ? cells * fract(TIME / loopSeconds) : 0.0;
        vec2 g = vec2((around + fract(tube * 0.381)) * 13.0, d.y / s / 0.5 + sunk + tube * 0.618);
        vec2 cell = vec2(again(g.x, 13.0), again(g.y, cells));
        vec3 r = random3(vec3(cell + 5.0, tube * 7.0 + 2.0));
        if (r.z > particles)
            continue;
        vec2 sway = 0.12 * vec2(sin(cycle(movement * (0.3 + 0.4 * r.x)) + r.y * 40.0), cos(cycle(movement * (0.25 + 0.3 * r.y)) + r.x * 40.0));
        vec2 off = (fract(g) - (0.35 + 0.3 * r.xy) - sway) * vec2(2.0 * PI / 13.0 * s, 0.5 * s * s);
        float near = 1.0 / size;
        float dotSize = radius * (0.7 + 2.6 * near * r.x);
        light += exp(-dot(off, off) / (dotSize * dotSize)) * (0.25 + 0.75 * r.y) * (0.35 + 0.65 * near) * smoothstep(2.0, 8.0, 0.5 * s * s / dotSize);
    }
    return light;
}

void main() {
    vec3 d = viewDirection();
    vec3 toSun = toDirection(sun);
    float height = d.y * 0.5 + 0.5;
    float toward = dot(d, toSun);

    vec3 color = deepColor.rgb * (0.25 + 0.75 * smoothstep(0.0, 0.62, height));
    color = mix(color, surfaceColor.rgb * 0.62, pow(clamp(d.y, 0.0, 1.0), 1.7));
    color += surfaceColor.rgb * exp((toward - 1.0) * 4.0) * 0.45;

    if (d.y > 0.02) {
        // The surface is a plane above. Far away it disappears in the water.
        vec2 p = d.xz / (d.y + 0.05) * 2.6 / waveSize;
        float near = smoothstep(0.12, 0.8, d.y);
        float light = net(p) * near;
        color += mix(surfaceColor.rgb, vec3(1.0), 0.45) * light * waves * (0.35 + 0.9 * exp((toward - 1.0) * 3.0));
        color += vec3(0.9, 1.0, 0.95) * exp((toward - 1.0) * 60.0) * (0.5 + 1.2 * light);
    }

    // Beams spread out from the sun. A point on a circle instead of an angle avoids a seam.
    vec3 aside = d - toSun * toward;
    aside /= max(length(aside), 0.0001);
    float wide = acos(clamp(toward, -1.0, 1.0));
    vec2 way = circle(movement);
    float beam = noise(aside * 5.0 + vec3(way.y * 0.16, way.x * 0.16, 3.0)) * noise(aside * 11.0 + vec3(way.x * 0.11, 9.0, way.y * 0.11));
    beam = smoothstep(0.18, 0.62, beam) * smoothstep(0.05, 0.4, wide) * exp(-wide * 1.05);
    color += mix(surfaceColor.rgb, vec3(1.0), 0.3) * beam * beams * 0.75;

    color += vec3(0.75, 0.95, 1.0) * floating(d) * 0.5 * (0.5 + height * 0.6);
    // A little grain hides the steps between colors on projectors.
    color += (random(vec3(floor(isf_FragNormCoord * RENDERSIZE), 1.0)) - 0.5) / 255.0;
    gl_FragColor = vec4(1.0 - exp(-color * 1.3), 1.0);
}
