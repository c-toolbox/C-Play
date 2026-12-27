/*{
    "DESCRIPTION": "Soap bubbles that rise around the audience, sway in the wind and burst at last. The sky, the ground and the sun mirror in each of them twice, as in real ones. Has a transparent background, so place it over a panorama or a sky.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Water"],
    "INPUTS": [
        { "NAME": "count", "LABEL": "Number of bubbles", "TYPE": "long", "MIN": 1, "MAX": 40, "DEFAULT": 30 },
        { "NAME": "bubbleSize", "LABEL": "Size", "TYPE": "float", "MIN": 0.3, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "speed", "LABEL": "Speed", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "wind", "LABEL": "Wind: to the right and to the front", "TYPE": "point2D", "MIN": [-1.0, -1.0], "MAX": [1.0, 1.0], "DEFAULT": [0.35, 0.1] },
        { "NAME": "wobble", "LABEL": "Wobble", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "thickness", "LABEL": "Thickness of the film", "TYPE": "float", "MIN": 0.3, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "strength", "LABEL": "Strength of the film", "TYPE": "float", "MIN": 0.5, "MAX": 8.0, "DEFAULT": 2.2 },
        { "NAME": "sun", "LABEL": "Sun that mirrors in them: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, 0.0], "MAX": [180.0, 90.0], "DEFAULT": [-50.0, 38.0] },
        { "NAME": "skyColor", "LABEL": "Sky that mirrors in them", "TYPE": "color", "DEFAULT": [0.55, 0.75, 1.0, 1.0] },
        { "NAME": "groundColor", "LABEL": "Ground that mirrors in them", "TYPE": "color", "DEFAULT": [0.16, 0.2, 0.12, 1.0] },
        { "NAME": "exposure", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "vivid", "LABEL": "Color strength", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.15 },
        { "NAME": "transparent", "LABEL": "Transparent background", "TYPE": "bool", "DEFAULT": true },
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

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

// A way through the noise at about this speed per second, which ends where it began.
vec2 circle(float speed) {
    float angle = 2.0 * PI * fract(TIME / loopSeconds);
    return speed * loopSeconds / (2.0 * PI) * vec2(sin(angle), 1.0 - cos(angle));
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

// Noise of several sizes. The turn between them hides the grid. The mean is 0.5.
float billows(vec3 p, int sizes) {
    float sum = 0.0;
    float weight = 0.5;
    float total = 0.0;
    for (int i = 0; i < sizes; ++i) {
        sum += weight * noise(p);
        total += weight;
        p = vec3(0.8 * p.y - 0.6 * p.z, 0.64 * p.x + 0.36 * p.y + 0.48 * p.z + 0.35 * p.x, -0.6 * p.x + 0.5 * p.y + 0.64 * p.z) * 2.03 + 3.7;
        weight *= 0.52;
    }
    return sum / total;
}

// The slope of noise in space.
vec3 slopeOfNoise(vec3 p) {
    vec3 i = floor(p);
    vec3 f = p - i;
    vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0); // so smooth that the slope has no corners
    vec3 s = 30.0 * f * f * (1.0 - f) * (1.0 - f);
#ifdef CPLAY
    uvec4 h = uint(int(i.x)) * 0x9e3779b1u + uint(int(i.y)) * 0xc2b2ae3du + uint(int(i.z)) * 0x85ebca77u
            + uvec4(0u, 0x9e3779b1u, 0xc2b2ae3du, 0x60ea27eeu);
    vec4 a = scramble(h);
    vec4 b = scramble(h + 0x85ebca77u);
#else
    vec4 x = i.x + vec4(0.0, 1.0, 0.0, 1.0);
    vec4 y = i.y + vec4(0.0, 0.0, 1.0, 1.0);
    vec4 a = random4(x, y, i.z);
    vec4 b = random4(x, y, i.z + 1.0);
#endif
    vec4 m = mix(a, b, u.z);
    vec4 n = b - a;
    vec2 mx = mix(m.xz, m.yw, u.x);
    vec2 nx = mix(n.xz, n.yw, u.x);
    vec2 dx = m.yw - m.xz;
    return s * vec3(mix(dx.x, dx.y, u.y), mx.y - mx.x, mix(nx.x, nx.y, u.y));
}

// How much of white light a thin film of soapy water reflects, from 0 to 1 for each color. way: how
// much longer the way of the light through the film is, in thousandths of a millimeter. 0 is black.
// After Belcour and Barla.
vec3 film(float way) {
    float a = 2.0 * PI * way;
    vec3 xyz = vec3(0.8466, 1.0002, 1.0011) * cos(a * vec3(1.6810, 1.7953, 2.2084)) * exp(-a * a * vec3(0.0043278, 0.0093046, 0.0066121));
    xyz.x += 0.1539 * cos(a * 2.2399) * exp(-a * a * 0.0045282);
    vec3 color = vec3(dot(xyz, vec3(2.6897, -1.2759, -0.4138)), dot(xyz, vec3(-1.0216, 1.9779, 0.0438)), dot(xyz, vec3(0.0613, -0.2245, 1.1632)));
    return clamp(0.5 - 0.5 * color, 0.0, 1.0);
}

// From light to screen: bright parts turn white slowly and keep their color for long.
vec3 toScreen(vec3 light) {
    float most = max(light.r, max(light.g, max(light.b, 0.00001)));
    vec3 c = mix(1.0 - exp(-light), light * (1.0 - exp(-most)) / most, 0.6 / (1.0 + most * 0.06));
    c = mix(vec3(dot(c, vec3(0.21, 0.72, 0.07))), c, vivid);
    return pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2));
}

float size0(vec3 s) {
    return bubbleSize;
}

// What is around the bubbles and mirrors in them.
vec3 around(vec3 d) {
    float hills = 0.05 + 0.09 * noise(vec3(normalize(d.xz + 0.0001) * 2.3, 4.0)) + 0.02 * noise(vec3(normalize(d.xz + 0.0001) * 13.0, 8.0));
    vec3 color = mix(vec3(1.0, 0.97, 0.92), skyColor.rgb, smoothstep(0.0, 0.55, d.y)) * (0.75 + 0.55 * smoothstep(0.45, 0.75, billows(d * vec3(2.0, 4.0, 2.0) + 3.0, 3)));
    color = mix(color, groundColor.rgb * (0.6 + 0.6 * noise(d * 5.0)), smoothstep(0.02, -0.02, d.y - hills));
    float toSun = max(dot(d, toDirection(sun)), 0.0);
    return color + vec3(1.0, 0.9, 0.72) * (40.0 * smoothstep(0.9975, 0.999, toSun) + 1.2 * pow(toSun, 60.0));
}

// What all the bubbles in a direction look like. through: how much of what is behind them is left.
vec3 bubbles(vec3 d, out vec3 through) {
    through = vec3(1.0);
    vec3 light = vec3(0.0);
    float pixel = PI / RENDERSIZE.y;
    for (int i = 0; i < 40; ++i) {
        if (i >= count)
            break;
        // Each lane sends up a whole number of bubbles in a loop, one after the other.
        float lane = float(i);
        vec3 own = random3(vec3(lane + 2.0, 7.0, 13.0));
        float times = max(1.0, floor(loopSeconds * speed / (24.0 + 14.0 * own.x) + 0.5));
        float turn = fract(TIME / loopSeconds) * times + 0.05 + 0.9 * own.y;
        float number = again(turn, times);
        float seconds = loopSeconds / times;
        float life = fract(turn);
        vec3 r = random3(vec3(number + 1.0, lane + 17.0, 5.0));
        vec3 s = random3(vec3(lane + 29.0, number + 3.0, 11.0));
        // It rises from below the horizon past the audience, sways and bursts at some height.
        float size = size0(s) * (0.09 + 0.5 * r.z * r.z * r.z);
        float away = 1.1 + 3.2 * r.y + size * 2.2;
        float angle = 2.0 * PI * (r.x + lane * 0.618);
        float full = 2.0 * PI * fract(TIME / loopSeconds);
        float height = mix(-0.5 - size * 1.6, 1.2 + 4.6 * s.x, life);
        vec3 middle = vec3(sin(angle) * away, height, -cos(angle) * away);
        middle += vec3(wind.x, 0.0, -wind.y) * 3.0 * (life - 0.4);
        middle.xz += 0.16 * vec2(sin(full * floor(loopSeconds / 9.0 + 1.0) + 40.0 * s.y), cos(full * floor(loopSeconds / 11.0 + 1.0) + 40.0 * s.z));
        // The last moment: it bursts into drops.
        float left = (1.0 - life) * seconds;
        float burst = clamp(1.0 - left / 0.22, 0.0, 1.0);
        float b = dot(d, middle);
        float reach = size * (1.0 + 0.5 * burst) * 1.12;
        float off2 = dot(middle, middle) - b * b;
        if (b < 0.0 || off2 > reach * reach)
            continue;
        if (burst > 0.0) {
            vec3 q = (d * b - middle) / size;
            vec3 cell = q * (9.0 - 3.0 * burst);
            vec3 t = random3(floor(cell) + lane + 60.0);
            float ring = smoothstep(0.35, 0.0, abs(length(q) - 0.75 - 0.5 * burst));
            light += through * ring * step(0.45, t.x) * smoothstep(0.4, 0.1, length(fract(cell) - 0.3 - 0.4 * t)) * (1.0 - burst) * around(d) * 1.4;
            continue;
        }
        // It swings a little: longer and shorter, not quite a ball.
        float swing = 0.035 * wobble * sin(full * floor(loopSeconds * (0.5 + 0.35 / (size + 0.15)) + 1.0) + 9.0 * s.x) * (0.6 + 0.8 * exp(-life * seconds * 0.4));
        float radius = size * (1.0 + swing * (d * b - middle).y / size * 0.8);
        float inside2 = radius * radius - off2;
        float soft = 1.4 * size * b * pixel;
        float cover = smoothstep(-soft, soft, inside2);
        if (cover <= 0.0)
            continue;
        float half2 = sqrt(max(inside2, 0.0));
        for (int j = 0; j < 2; ++j) {
            // The near side bulges toward us, the far side away from us and shows everything upside down.
            vec3 n = (d * (j == 0 ? b - half2 : b + half2) - middle) / radius;
            vec3 facing = j == 0 ? n : -n;
            float c = clamp(-dot(d, facing), 0.0, 1.0);
            facing = normalize(facing + 0.05 * c * wobble * (slopeOfNoise(n * 1.6 + vec3(lane, circle(0.3)))));
            // The film: thin at the top, in whirls that turn around the bubble.
            float t = full * floor(loopSeconds * (0.03 + 0.05 * s.y) + 1.0) + lane;
            vec3 p = vec3(n.x * cos(t) + n.z * sin(t), n.y, n.z * cos(t) - n.x * sin(t));
            for (int k = 0; k < 3; ++k)
                p = normalize(p - cross(p, slopeOfNoise(p * 1.5 + lane * 3.1 + vec3(circle(0.1), 0.0)) + 0.3 * slopeOfNoise(p * 3.7 - lane)) * 0.26);
            float way = (0.4 + 0.5 * s.z) * (0.3 + 0.62 * (1.0 - mix(n.y, p.y, 0.7)) + 0.85 * (billows(p * vec3(1.1, 2.4, 1.1) + lane * 5.0, 4) - 0.5));
            way = max(way, 0.03) * 1.6 * thickness * sqrt(1.0 - (1.0 - c * c) / 1.77);
            float once = 0.02 + 0.98 * pow(1.0 - c, 5.0);
            vec3 f = film(way) * 4.0 * once * strength;
            vec3 back = (f + 0.00001) / ((1.0 - once) * (1.0 - once) + f + 0.00001);
            vec3 mirror = reflect(d, facing);
            light += through * back * cover * around(mirror);
            through *= 1.0 - back * cover;
        }
    }
    return light;
}

void main() {
    vec3 through;
    vec3 light = bubbles(viewDirection(), through);
    vec3 color = toScreen(light * 1.5 * exposure);
    float alpha = transparent ? max(max(color.r, max(color.g, color.b)), 1.0 - min(through.r, min(through.g, through.b))) : 1.0;
    alpha = transparent ? max(color.r, max(color.g, color.b)) : alpha;
    gl_FragColor = vec4(color / max(alpha, 0.001), alpha);
}
