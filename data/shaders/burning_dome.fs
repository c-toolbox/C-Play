/*{
    "DESCRIPTION": "The dome is on fire. Flames climb from the horizon on all sides and lick towards the zenith, over charred panels with glowing cracks.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "flameHeight", "LABEL": "Height of the flames", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "flameSize", "LABEL": "Flame size", "TYPE": "float", "MIN": 0.3, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "speed", "LABEL": "Speed", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "turbulence", "LABEL": "Turbulence", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "fireColor", "LABEL": "Fire", "TYPE": "color", "DEFAULT": [1.0, 0.42, 0.1, 1.0] },
        { "NAME": "charred", "LABEL": "Glowing cracks in the dome", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "smoke", "LABEL": "Smoke", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "embers", "LABEL": "Embers", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "transparent", "LABEL": "Transparent background", "TYPE": "bool", "DEFAULT": false },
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

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

// Noise that comes again after a whole number of cells in y.
float noise(vec3 p, float cells) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec2 y = vec2(again(i.y, cells), again(i.y + 1.0, cells));
    vec4 low = vec4(random(vec3(i.x, y.x, i.z)), random(vec3(i.x + 1.0, y.x, i.z)),
                    random(vec3(i.x, y.x, i.z + 1.0)), random(vec3(i.x + 1.0, y.x, i.z + 1.0)));
    vec4 high = vec4(random(vec3(i.x, y.y, i.z)), random(vec3(i.x + 1.0, y.y, i.z)),
                     random(vec3(i.x, y.y, i.z + 1.0)), random(vec3(i.x + 1.0, y.y, i.z + 1.0)));
    vec4 a = mix(low, high, f.y);
    return mix(mix(a.x, a.y, f.x), mix(a.z, a.w, f.x), f.z);
}

// An angle that grows by about rate radians per second, but by whole turns in a loop.
float cycle(float rate) {
    float whole = max(1.0, floor(abs(rate) * loopSeconds / (2.0 * PI) + 0.5));
    return sign(rate) * whole * 2.0 * PI * fract(TIME / loopSeconds);
}

// Noise of several sizes that rises, the small ones faster. Each by a whole number of cells in a loop.
// From 0 to 1, the mean is 0.5.
float rising(vec3 p, float rate, int sizes) {
    float phase = fract(TIME / loopSeconds);
    float sum = 0.0;
    float weight = 0.5;
    float total = 0.0;
    for (int i = 0; i < sizes; ++i) {
        float cells = floor(rate * speed * loopSeconds + 0.5);
        sum += weight * noise(vec3(p.x, p.y - cells * phase, p.z), cells > 0.0 ? cells : 64.0);
        total += weight;
        weight *= 0.55;
        p = vec3(0.8 * p.x - 0.6 * p.z, p.y, 0.6 * p.x + 0.8 * p.z) * 2.03 + 5.3;
        rate *= 2.2;
    }
    return sum / total;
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

// How hot a sheet of flames is at a point in the room. fall: 0 at the bottom, 1 at the tips, and
// scale: noise cells for each radian.
float flames(vec3 p, float fall, float scale) {
    float phase = fract(TIME / loopSeconds);
    float sum = 0.0;
    float weight = 0.5;
    float rate = 1.1;
    for (int i = 0; i < 5; ++i) {
        // Threads that are thinner than the pixels would only flicker.
        if (scale * 2.5 > RENDERSIZE.y / PI) {
            sum += weight * 0.6;
            weight *= 0.52;
            continue;
        }
        scale *= 2.1;
        float cells = floor(rate * speed * loopSeconds + 0.5);
        float n = noise(vec3(p.x, p.y - cells * phase, p.z), cells > 0.0 ? cells : 64.0);
        // The large shapes are soft, and the small ones thin bright threads.
        sum += weight * (i < 2 ? n * 1.2 : 1.0 - abs(n * 2.0 - 1.0) * 1.3);
        weight *= 0.52;
        p = vec3(0.8 * p.x - 0.6 * p.z, p.y * 0.85, 0.6 * p.x + 0.8 * p.z) * 2.1 + 5.3;
        rate *= 2.0;
    }
    // Higher up only the hottest parts are left, as separate tongues.
    return (sum - 0.55) * (3.4 + 1.2 * min(fall, 1.5)) + 0.50 - 0.80 * fall;
}

// Distance to the nearest line between two panels, and a number of the panel.
vec2 cracks(vec3 p) {
    vec3 cell = floor(p);
    vec3 f = fract(p);
    float first = 9.0;
    float second = 9.0;
    float own = 0.0;
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                vec3 o = vec3(float(x), float(y), float(z));
                vec3 r = random3(cell + o + 11.0);
                vec3 v = o + r - f;
                float far = dot(v, v);
                if (far < first) {
                    second = first;
                    first = far;
                    own = r.x;
                } else if (far < second) {
                    second = far;
                }
            }
    return vec2(sqrt(second) - sqrt(first), own);
}

void main() {
    vec3 d = viewDirection();
    float up = asin(clamp(d.y, -1.0, 1.0)) / (PI * 0.5);
    float above = max(up, 0.0);
    vec3 color = vec3(0.0);

    // The noise is in the room, so there is no seam and nothing special at the zenith.
    // It changes with the height about as much near the horizon as higher up.
    vec3 room = vec3(d.x, 0.62 * d.y + 0.22 * up, d.z) * 4.4 / flameSize;
    // The flames bend, more so higher up. Some parts of the dome burn higher than others.
    vec2 bend = vec2(rising(room * 0.9 + 31.0, 0.5, 2), rising(room * 0.9 + 57.0, 0.5, 2)) - 0.5;
    room.xz += bend * turbulence * (0.3 + 1.2 * above) * 2.6 / flameSize;
    float reach = mix(0.10, 1.45, flameHeight) * (0.4 + 1.2 * rising(vec3(d.x, above * 0.15, d.z) * 1.7 + 80.0, 0.14, 2));
    float fall = above / max(reach, 0.01);
    // Three sheets of flames, the last one nearest.
    float back = flames(room * 1.7 + 3.0, fall * 0.85, 7.5 / flameSize);
    float middle = flames(room + 23.0, fall, 4.4 / flameSize);
    float front = flames(room * 0.68 + 47.0, fall * 1.3, 3.0 / flameSize);
    float behind = (1.0 - smoothstep(0.0, 0.25, back)) * (1.0 - smoothstep(0.0, 0.28, middle)) * (1.0 - 0.92 * smoothstep(0.0, 0.3, front));

    if (charred > 0.0 && behind > 0.004) {
        // The dome itself: black panels, and fire behind the cracks between them.
        vec3 q = d * 5.0;
        q += (vec3(noise(q * 1.7, 64.0), noise(q * 1.7 + 19.0, 64.0), noise(q * 1.7 + 41.0, 64.0)) - 0.5) * 0.7;
        vec2 crack = cracks(q);
        float burning = rising(vec3(d.x, up, d.z) * 2.2 + 71.0, 0.25, 3);
        float hot = smoothstep(0.35, 0.75, burning);
        color += glow((0.42 + 0.46 * hot) * exp(-crack.x * mix(13.0, 5.0, hot))) * smoothstep(0.30, 0.02, crack.x) * charred;
        color += glow(0.36 * hot * (0.5 + 0.5 * crack.y)) * charred * 0.5;
    }
    if (smoke > 0.0 && behind > 0.004) {
        // Smoke hides the dome above the flames, lit from below.
        float veil = smoothstep(0.3, 0.8, rising(vec3(d.x, up * 0.7, d.z) * 1.8 + 91.0, 0.3, 4));
        color = mix(color, glow(0.36 * (1.0 - 0.5 * above)) * vec3(0.32, 0.30, 0.34), veil * smoke * 0.9);
    }
    color = mix(color, glow(0.16 + 0.42 * (1.0 - exp(-back * 1.0))), smoothstep(0.0, 0.25, back));
    color = mix(color, glow(0.18 + 0.68 * (1.0 - exp(-middle * 0.9))), smoothstep(0.0, 0.28, middle));
    color = mix(color, glow(0.22 + 0.84 * (1.0 - exp(-front * 0.8))), smoothstep(0.0, 0.3, front) * 0.92);
    // The light of the fire on everything near it.
    color += glow(0.5) * exp(-above * 3.0 / max(flameHeight + 0.2, 0.2)) * 0.12;

    if (embers > 0.0) {
        vec2 spark = sparks(d, 7, embers, speed, 1.0, 1.0);
        color += glow(0.55 + 0.35 * spark.y) * spark.x * 2.0;
    }
    // Below the horizon only the glow of the ground is left.
    color *= smoothstep(-0.35, 0.0, up);
    color = 1.0 - exp(-color * 1.55 * brightness);
    // A little grain hides the steps between colors on projectors.
    color += (random(vec3(floor(isf_FragNormCoord * RENDERSIZE), 1.0)) - 0.5) / 255.0;
    color = max(color, 0.0);
    float alpha = transparent ? clamp(max(color.r, max(color.g, color.b)) * 1.6, 0.0, 1.0) : 1.0;
    gl_FragColor = vec4(color / max(alpha, 0.001), alpha);
}
