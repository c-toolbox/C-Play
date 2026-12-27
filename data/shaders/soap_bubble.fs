/*{
    "DESCRIPTION": "The dome as a huge soap bubble around the audience. The film is thin at the top and thick below, which makes its colors, and it flows in whirls. Press Pop to burst it; a new one closes a few seconds later. Has a transparent background, so place it over a panorama or a sky.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Water"],
    "INPUTS": [
        { "NAME": "pop", "LABEL": "Pop", "TYPE": "event" },
        { "NAME": "thickness", "LABEL": "Thickness of the film", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "flow", "LABEL": "Speed of the whirls", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "wobble", "LABEL": "Wobble", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "windows", "LABEL": "Windows that mirror in it", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 0.7 },
        { "NAME": "light", "LABEL": "Light all around", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "vivid", "LABEL": "Color strength", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.1 },
        { "NAME": "exposure", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "transparent", "LABEL": "Transparent background", "TYPE": "bool", "DEFAULT": true },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 150.0 }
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

// Where the piece of film that is now at a place was some seconds ago. It flows in whirls, without
// getting thicker or thinner, as it only moves along the bubble.
vec3 before(vec3 d, float seconds) {
    vec3 drift = vec3(circle(0.05), 3.0);
    float part = seconds / 8.0;
    for (int i = 0; i < 8; ++i) {
        vec3 whirl = slopeOfNoise(d * 1.9 + drift) * 0.075 + slopeOfNoise(d * 4.3 - drift) * 0.02;
        d = normalize(d - cross(d, whirl) * part);
    }
    return d;
}

// How much longer the way through the film is at a place, in thousandths of a millimeter. The film
// is thin at the top, as the water runs down, and whirls mix it.
float wayThrough(vec3 d) {
    // The film flows for half a minute. Two of them, each new one fades in while the other is at its
    // most mixed, so that it can go on forever.
    float times = max(1.0, floor(loopSeconds * max(flow, 0.05) / 34.0 + 0.5));
    float sum = 0.0;
    float weights = 0.0;
    float extra = 0.0;
    for (int i = 0; i < 2; ++i) {
        float turn = fract(TIME / loopSeconds) * times + 0.5 * float(i);
        float phase = fract(turn);
        float weight = 0.5 - 0.5 * cos(2.0 * PI * phase);
        vec3 p = before(d, 34.0 * phase * sign(flow));
        float seed = again(turn, times) * 7.3 + float(i) * 31.7;
        float n = billows(p * vec3(2.2, 5.0, 2.2) + seed, 5) - 0.5;
        sum += weight * (1.0 - p.y);
        extra += weight * n;
        weights += weight * weight;
    }
    float way = 0.16 + 1.25 * pow(max(sum, 0.0), 1.25) + 1.5 * extra / sqrt(weights);
    return max(way, 0.02) * thickness;
}

// From light to screen: bright parts turn white slowly and keep their color for long.
vec3 toScreen(vec3 light) {
    float most = max(light.r, max(light.g, max(light.b, 0.00001)));
    vec3 c = mix(1.0 - exp(-light), light * (1.0 - exp(-most)) / most, 0.6 / (1.0 + most * 0.06));
    c = mix(vec3(dot(c, vec3(0.21, 0.72, 0.07))), c, vivid);
    return pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2));
}

// A tall window with six panes that mirrors in the film. at: azimuth and elevation, size in degrees.
// upside: -1 for the ones that the far side of the bubble shows upside down.
float window(vec3 d, vec2 at, vec2 size, float upside, float soft) {
    vec3 middle = toDirection(at);
    float ahead = dot(d, middle);
    if (ahead < 0.3)
        return 0.0;
    vec3 right = toDirection(vec2(at.x + 90.0, 0.0));
    vec2 p = vec2(dot(d, right), dot(d, cross(right, middle))) / ahead / tan(radians(size * 0.5));
    // The sides bulge, as the bubble is round.
    p *= 1.0 + vec2(0.2, 0.1) * p.yx * p.yx;
    float corner = length(max(abs(p) - 0.8, 0.0)) / 0.2;
    float inside = smoothstep(1.0 + 6.0 * soft, 1.0 - 6.0 * soft, corner);
    float bars = smoothstep(0.02, 0.03 + 2.0 * soft, abs(p.x)) * smoothstep(0.015, 0.025 + 2.0 * soft, abs(abs(p.y) - 0.33));
    // More sky in the upper part.
    return inside * mix(0.3, 1.0, bars) * (0.64 + 0.36 * p.y * upside);
}

// What Pop does to the film. x: 0 where there is none, y: light on its edge, z: drops that fly off,
// w: how much the new film shakes. young: 1 for a new film, which is thick and pale.
vec4 burst(vec3 d, out float young) {
    young = 0.0;
#ifdef CPLAY
    // Seconds since Pop was pressed, which other ISF hosts do not have.
    float since = cplay_since_pop;
    if (since < 20.0) {
        vec3 r = random3(vec3(floor(mod(TIME - since, loopSeconds) * 2.0 + 0.5) + 1.0, 3.0, 19.0));
        if (since < 1.9) {
            float away = acos(clamp(dot(d, toDirection(vec2(-50.0 + 100.0 * r.x, 38.0 + 25.0 * r.y))), -1.0, 1.0));
            float hole = 3.4 * since;
            float rough = 0.06 * (noise(d * 14.0) - 0.5) + 0.025 * (noise(d * 45.0) - 0.5);
            float edge = exp(-pow((away + rough - hole - 0.012) / 0.014, 2.0));
            // Drops fly off where the film was a moment ago, and fall.
            float ago = (hole - away) / 3.4;
            float drops = 0.0;
            if (ago > -0.02) {
                for (int i = 0; i < 3; ++i) {
                    float cells = 22.0 + 20.0 * float(i);
                    vec3 q = normalize(d + vec3(0.0, 0.22 + 0.1 * float(i), 0.0) * ago * ago) * cells;
                    vec3 s = random3(floor(q) + 50.0 + 9.0 * float(i));
                    vec3 f = fract(q) - 0.3 - 0.4 * s;
                    drops += step(0.8, s.z) * smoothstep(0.17, 0.07, length(f)) * (0.4 + 0.6 * s.x);
                }
                drops *= exp(-max(ago, 0.0) * 2.4) * smoothstep(-0.02, 0.03, ago);
            }
            return vec4(smoothstep(0.0, 0.012, away + rough - hole), edge, drops, 0.0);
        }
        young = exp(-max(since - 7.0, 0.0) * 0.3);
        // A new film rises from the floor all around and closes at the top.
        float rise = clamp((since - 3.0) / 4.0, 0.0, 1.0);
        float up = asin(clamp(d.y, -1.0, 1.0)) / (0.5 * PI) + 0.02 * sin(cycle(1.7) + 5.0 * atan(d.x, -d.z)) * (1.0 - rise);
        // It starts at the lowest place, which only a full sphere shows, and passes the horizon after 3 seconds.
        float top = 1.06 * (since < 3.0 ? since - 3.0 : 1.0 - pow(1.0 - rise, 1.6));
        return vec4(smoothstep(0.0, 0.012, top - up), rise < 1.0 ? exp(-pow((top - up - 0.008) / 0.008, 2.0)) : 0.0, 0.0,
                    since > 7.0 ? 5.0 * exp(-(since - 7.0) * 0.45) * smoothstep(7.0, 7.4, since) : 0.0);
    }
#endif
    return vec4(1.0, 0.0, 0.0, 0.0);
}

// The film swings a little, which bends what mirrors in it.
vec3 swing(vec3 d, float shake) {
    vec3 bend = slopeOfNoise(d * 1.3 + vec3(circle(0.1), 7.0)) + 0.5 * slopeOfNoise(d * 2.7 + vec3(5.0, circle(0.16)));
    bend *= 1.0 + shake * sin(6.0 * TIME) * 0.6;
    return (bend - d * dot(bend, d)) * 0.045 * wobble;
}

void main() {
    vec3 d = viewDirection();
    float young;
    vec4 state = burst(d, young);
    vec3 m = normalize(d + swing(d, state.w));
    vec3 color = film(wayThrough(d) + young * 1.6);

    // What mirrors in it: large windows, and each once more, small and upside down on the far side.
    float w = window(m, vec2(-42.0, 38.0), vec2(30.0, 44.0), 1.0, 0.012) * 1.5 + window(m, vec2(-1.0, 46.0), vec2(22.0, 40.0), 1.0, 0.015)
            + window(m, vec2(128.0, 40.0), vec2(34.0, 42.0), 1.0, 0.012) * 1.2
            + window(m, vec2(118.0, 66.0), vec2(8.0, 11.0), -1.0, 0.04) * 0.9 + window(m, vec2(66.0, 27.0), vec2(9.0, 13.0), -1.0, 0.04)
            + window(m, vec2(-66.0, 68.0), vec2(9.0, 12.0), -1.0, 0.04) * 0.9;
    float all = 0.34 + 0.5 * smoothstep(0.35, 0.75, noise(m * 1.7 + 3.0)) + 0.35 * exp(-max(d.y, 0.0) * 5.0);
    vec3 shine = color * (all * light * 0.75 + w * windows * 1.7) + vec3(0.09, 0.1, 0.11) * w * windows;
    shine = shine * state.x + state.y * (0.35 + color * 0.8) + state.z * vec3(0.8, 0.9, 1.0);

    shine = toScreen(shine * exposure);
    float alpha = transparent ? max(shine.r, max(shine.g, shine.b)) : 1.0;
    gl_FragColor = vec4(shine / max(alpha, 0.001), alpha);
}
