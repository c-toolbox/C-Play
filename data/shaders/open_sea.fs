/*{
    "DESCRIPTION": "The open sea as the sun sets, seen from a ship: real waves, a path of glitter below the sun, and clouds that glow from below. Move the sun for daylight or dusk.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature", "Water"],
    "INPUTS": [
        { "NAME": "sun", "LABEL": "Sun: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -8.0], "MAX": [180.0, 70.0], "DEFAULT": [0.0, 2.6] },
        { "NAME": "waves", "LABEL": "Waves", "TYPE": "float", "MIN": 0.0, "MAX": 2.5, "DEFAULT": 1.0 },
        { "NAME": "windFrom", "LABEL": "Direction of the waves (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 150.0 },
        { "NAME": "shipSpeed", "LABEL": "Speed of the ship (meters per second)", "TYPE": "float", "MIN": 0.0, "MAX": 15.0, "DEFAULT": 3.0 },
        { "NAME": "eyeHeight", "LABEL": "Height above the water (meters)", "TYPE": "float", "MIN": 1.5, "MAX": 30.0, "DEFAULT": 5.0 },
        { "NAME": "cloudAmount", "LABEL": "Clouds", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "haze", "LABEL": "Haze", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "below", "LABEL": "Look below the horizon (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 45.0, "DEFAULT": 24.0 },
        { "NAME": "exposure", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "vivid", "LABEL": "Color strength", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.15 },
        { "NAME": "quality", "LABEL": "Quality", "TYPE": "long", "VALUES": [0, 1, 2], "LABELS": ["Fast", "Normal", "High"], "DEFAULT": 1 },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 120.0 }
    ]
}*/

const float PI = 3.14159265;

#define travel vec2(0.0, -shipSpeed)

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

// A dome ends at the horizon. This lets the picture reach further down at its edge, and leaves the zenith as it is.
vec3 lookLower(vec3 d) {
    float fromZenith = acos(clamp(d.y, -1.0, 1.0));
    float s = max(sin(fromZenith), 0.0001);
    float angle = fromZenith + radians(below) * s * s;
    return vec3(d.x / s * sin(angle), cos(angle), d.z / s * sin(angle));
}

#define HAZE (vec3(0.0062, 0.0080, 0.0105) * haze)

// Sunlight in the air, with lengths in kilometers. What each kilometer at sea level scatters of red, green and blue.
const float EARTH = 6371.0;
const vec3 AIR = vec3(0.0058, 0.0136, 0.0331);
const vec3 OZONE = vec3(0.00080, 0.00188, 0.00009);
const float HAZETOP = 1.9; // where the haze is 2.7 times thinner

// How much air there is on the way out from a height, both in units of the height where the air is
// 2.7 times thinner. up: 1 is straight up, below 0 passes a lower place first. After Christian Schueler.
float airOnTheWay(float earth, float height, float up) {
    float c = sqrt(earth + height);
    if (up >= 0.0)
        return c / (c * up + 1.0) * exp(-height);
    float lowest = sqrt(1.0 - up * up) * (earth + height);
    return 2.0 * sqrt(lowest) * exp(min(earth - lowest, 40.0)) - c / (1.0 - c * up) * exp(-height);
}

// The color of the sun as seen from a height, white outside of the air.
vec3 sunlightAt(float height, float up) {
    float s = (EARTH + height) / (EARTH + 25.0);
    float ozone = 15.0 / sqrt(max(1.0 - (1.0 - up * up) * s * s, 0.008)) * smoothstep(45.0, 15.0, height);
    return exp(-AIR * 8.0 * airOnTheWay(EARTH / 8.0, height / 8.0, up)
               - HAZE * 1.1 * HAZETOP * airOnTheWay(EARTH / HAZETOP, height / HAZETOP, up) - OZONE * ozone);
}

// The light of the clear sky in a direction, seen from a height.
vec3 clearSky(vec3 d, vec3 toSun, float height, int steps) {
    float r = EARTH + height;
    float b = r * d.y;
    float top = EARTH + 70.0;
    float far = -b + sqrt(b * b - r * r + top * top);
    float ground = b * b - r * r + EARTH * EARTH;
    if (d.y < 0.0 && ground > 0.0)
        far = -b - sqrt(ground);
    float toward = dot(d, toSun);
    float phaseAir = 0.0597 * (1.0 + toward * toward);
    float phaseHaze = 0.0796 * (0.36 / pow(1.64 - 1.6 * toward, 1.5) + 0.25);
    vec3 sum = vec3(0.0);
    vec3 depth = vec3(0.0);
    float before = 0.0;
    for (int i = 0; i < steps; ++i) {
        float f = (float(i) + 1.0) / float(steps);
        float t = far * f * f;
        float part = t - before;
        float middle = before + 0.5 * part;
        before = t;
        float rHere = sqrt(r * r + middle * middle + 2.0 * b * middle);
        float h = max(rHere - EARTH, 0.0);
        float up = (r * toSun.y + middle * toward) / rHere;
        vec2 density = exp(-h / vec2(8.0, HAZETOP));
        vec3 loss = AIR * density.x + HAZE * 1.1 * density.y + OZONE * max(1.0 - abs(h - 25.0) / 15.0, 0.0);
        vec3 seen = exp(-depth - loss * part * 0.5);
        depth += loss * part;
        vec3 light = sunlightAt(h, up);
        // The second part is light that was scattered more than once.
        sum += seen * part * (light * (AIR * density.x * phaseAir + HAZE * density.y * phaseHaze)
                              + (AIR * density.x + HAZE * density.y) * (light * 0.015 + vec3(0.018, 0.034, 0.075) * smoothstep(-0.12, 0.25, up)));
    }
    return sum;
}

// From light to screen: bright parts turn white slowly and keep their color for long.
vec3 toScreen(vec3 light) {
    float most = max(light.r, max(light.g, max(light.b, 0.00001)));
    vec3 c = mix(1.0 - exp(-light), light * (1.0 - exp(-most)) / most, 0.6 / (1.0 + most * 0.06));
    c = mix(vec3(dot(c, vec3(0.21, 0.72, 0.07))), c, vivid);
    return pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2));
}

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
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

// Noise in a plane that comes again after a whole number of cells in y.
float noise(vec2 p, float cells, float layer) {
    vec2 i = floor(p);
    vec2 f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    float y0 = again(i.y, cells);
    float y1 = y0 + 1.5 > cells ? 0.0 : y0 + 1.0;
#ifdef CPLAY
    uvec4 h = uint(int(i.x)) * 0x9e3779b1u + uvec4(0u, 0x9e3779b1u, 0u, 0x9e3779b1u) + uint(int(layer)) * 0xc2b2ae3du
            + uvec4(uvec2(uint(int(y0))), uvec2(uint(int(y1)))) * 0x85ebca77u;
    vec4 r = scramble(h) - 1.0;
#else
    vec4 r = random4(i.x + vec4(0.0, 1.0, 0.0, 1.0), vec4(y0, y0, y1, y1), layer);
#endif
    vec2 a = mix(r.xz, r.yw, f.x);
    return mix(a.x, a.y, f.y);
}

// Two kinds of noise at once.
vec2 noises(vec2 p, float cells, float layer) {
#ifdef CPLAY
    vec2 i = floor(p);
    vec2 f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    float y0 = again(i.y, cells);
    float y1 = y0 + 1.5 > cells ? 0.0 : y0 + 1.0;
    uvec4 h = uint(int(i.x)) * 0x9e3779b1u + uvec4(0u, 0x9e3779b1u, 0u, 0x9e3779b1u) + uint(int(layer)) * 0xc2b2ae3du
            + uvec4(uvec2(uint(int(y0))), uvec2(uint(int(y1)))) * 0x85ebca77u;
    vec4 r = scramble(h);
    vec4 s = uintBitsToFloat(((floatBitsToUint(r) * 0x9e3779b1u) >> 9u) | 0x3f800000u);
    vec4 m = mix(vec4(r.xz, s.xz), vec4(r.yw, s.yw), f.x) - 1.0;
    return mix(m.xz, m.yw, f.y);
#else
    return vec2(noise(p, cells, layer), noise(p, cells, layer + 40.0));
#endif
}

// Clouds in rows a few kilometers up, which the low sun lights from below. p: the place in cells.
// x: how thick, y: how much light from the sun reaches this place.
vec2 rowsOfClouds(vec2 p, vec2 toLight, float period) {
    vec2 bend = noises(p * vec2(0.45, 0.5) + 3.0, period * 0.5, 31.0) - 0.5;
    float amount = noise(p * vec2(0.33, 0.5) + 17.0, period * 0.5, 33.0);
    vec2 q = p + bend * vec2(1.1, 1.6);
    float here = 0.0;
    float there = 0.0;
    float weight = 0.5;
    vec2 scale = vec2(1.0, 1.0);
    for (int i = 0; i < 6; ++i) {
        vec2 at = q * scale + float(i) * vec2(5.3, 2.0);
        here += weight * noise(at, period * scale.y, 34.0 + float(i));
        if (i < 4)
            there += weight * noise(at + toLight * scale * 0.16, period * scale.y, 34.0 + float(i));
        weight *= 0.55;
        scale *= 2.0;
    }
    float edge = 1.16 - cloudAmount * 0.8 - amount * 0.36;
    return vec2(smoothstep(edge, edge + 0.36, here), clamp(0.5 + (here - 0.04 - there) * 3.2, 0.0, 1.0));
}

// One of the waves of the sea. It gives its way, its size (radians for each meter), how steep it is,
// and its turn now: a whole number of times up and down in a loop, also as seen from a moving ship.
void waveOf(int i, out vec2 way, out float size, out float steep, out float turn) {
    float f = float(i);
    size = 0.095 * pow(1.235, f);
    float a = radians(windFrom) + (fract(f * 0.618 + 0.2) - 0.5) * (0.9 + 0.075 * f) + 0.35 * sin(f * 2.7);
    way = vec2(sin(a), -cos(a));
    // The longest ones are swell, the short ones wind.
    steep = 0.062 * waves * (0.55 + 0.45 * smoothstep(0.0, 6.0, f)) * (1.0 - 0.35 * smoothstep(16.0, 28.0, f));
    float rate = sqrt(9.81 * size) - size * dot(way, travel);
    turn = 2.0 * PI * (floor(rate * loopSeconds / (2.0 * PI) + 0.5) * fract(TIME / loopSeconds) + fract(f * 0.381));
}

// The height of the sea in meters.
float seaAt(vec2 p, int count) {
    float height = 0.0;
    for (int i = 0; i < count; ++i) {
        vec2 way; float size; float steep; float turn;
        waveOf(i, way, size, steep, turn);
        float x = dot(p, way) * size - turn;
        float crest = exp(sin(x) - 1.0); // sharper above than below
        height += (crest - 0.45) * 1.55 * steep / size;
        p -= way * crest * cos(x) * steep / size * 0.9; // and they push each other
    }
    return height;
}

// The slope of the sea where waves are larger than the pixel, and how rough the smaller ones make it.
vec2 slopeAt(vec2 p, float pixel, int count, out float rough) {
    vec2 slope = vec2(0.0);
    float rest = 0.0005;
    for (int i = 0; i < count; ++i) {
        vec2 way; float size; float steep; float turn;
        waveOf(i, way, size, steep, turn);
        float x = dot(p, way) * size - turn;
        float crest = exp(sin(x) - 1.0);
        float push = crest * cos(x);
        float seen = exp(-pow(size * pixel * 0.55, 2.0));
        slope += way * push * 1.55 * steep * seen;
        rest += (1.0 - seen * seen) * steep * steep * 0.62;
        p -= way * push * steep / size * 0.9;
    }
    rough = sqrt(rest);
    return slope;
}

// The sky with its clouds, without the disk of the sun.
vec3 skyAt(vec3 d, vec3 toSun, int steps) {
    vec3 sky = clearSky(d, toSun, 0.02, steps);
    float ahead = max(dot(d, toSun), 0.0);
    vec3 sunHere = sunlightAt(0.05, toSun.y);
    sky += sunHere * (0.1 * pow(ahead, 90.0) + 0.6 * pow(ahead, 2200.0));
    if (cloudAmount > 0.0) {
        float up = max(d.y, 0.0);
        float b = EARTH * up;
        float way = -b + sqrt(b * b + 4.2 * (2.0 * EARTH + 4.2));
        // A whole number of cells passes by in a loop.
        float period = max(2.0, 2.0 * floor(loopSeconds / 30.0 + 0.5));
        vec2 p = d.xz * way * 0.16 + vec2(0.0, -period * fract(TIME / loopSeconds));
        vec2 cloud = rowsOfClouds(p, normalize(toSun.xz + 0.0001) * vec2(1.0, 1.0), period);
        vec3 clear = exp(-way * (AIR * 0.55 + HAZE * 0.12));
        vec3 light = sunlightAt(4.2, toSun.y + 0.012) * (0.05 + 0.3 * cloud.y * cloud.y) * (1.0 + 1.6 * pow(ahead, 5.0) + 5.0 * pow(ahead, 60.0) * (1.0 - cloud.x));
        vec3 shade = clearSky(vec3(0.0, 1.0, 0.0), toSun, 4.0, 4) * (0.75 - 0.35 * cloud.x) + sunHere * 0.012;
        sky = mix(sky, (light * (1.0 - 0.55 * cloud.x) + shade) * clear + sky * (1.0 - clear), cloud.x * (0.35 + 0.6 * cloud.x) * smoothstep(0.0, 0.06, up));
    }
    return sky;
}

void main() {
    vec3 d = lookLower(viewDirection());
    vec3 toSun = toDirection(sun);
    vec3 sunColor = sunlightAt(0.02, toSun.y) * smoothstep(-0.012, 0.004, toSun.y);
    int steps = quality == 0 ? 7 : (quality == 1 ? 10 : 16);
    vec3 color;
    if (d.y >= -0.0006) {
        color = skyAt(vec3(d.x, max(d.y, 0.0004), d.z), toSun, steps);
        float fromSun = degrees(acos(clamp(dot(d, toSun), -1.0, 1.0)));
        color += sunlightAt(0.02, toSun.y) * 30.0 * smoothstep(0.56, 0.46, fromSun);
    } else {
        // Down to the waves: from the highest crest in shorter and shorter steps.
        float highest = 1.5 * waves + 0.05;
        float t = max(eyeHeight - highest, 0.3) / -d.y;
        int large = quality == 0 ? 7 : 10;
        if (t < 260.0) {
            for (int i = 0; i < (quality == 0 ? 5 : 9); ++i) {
                vec3 p = vec3(0.0, eyeHeight, 0.0) + d * t;
                float gap = p.y - seaAt(p.xz, large);
                t += gap / (-d.y + 0.35) * 0.85;
            }
        } else {
            t = eyeHeight / -d.y;
        }
        t = max(t, 0.2);
        vec2 p = d.xz * t;
        float pixel = t * PI / RENDERSIZE.y / pow(max(-d.y, 0.0015), 0.6);
        float rough;
        vec2 slope = slopeAt(p, pixel, quality == 0 ? 18 : (t < 40.0 ? 34 : 27), rough);
        // Gusts make the water rougher here and there.
        float gust = 0.75 + 0.5 * noise(p * 0.021 + 7.0, 4096.0, 51.0);
        rough = max(rough * gust, 0.018);
        slope *= gust;
        vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
        float c = min(dot(-d, n), 1.0);
        if (c < 0.02) {
            n = normalize(n - d * (0.02 - c)); // the back of a wave, which the eye does not see
            c = 0.02;
        }
        vec3 r = reflect(d, n);
        // What would mirror from below the horizon is another wave.
        float width = clamp(-d.y * 0.6, 0.02, 0.16);
        float wave = smoothstep(width, -width - 0.05, r.y);
        r.y = max(r.y, 0.0) + max(rough * 0.55, 0.05);
        r = normalize(r);
        float mirror = 0.02 + 0.98 * pow(1.0 - c, 5.0 * exp(-2.69 * rough)) / (1.0 + 22.7 * pow(rough, 1.5));
        vec3 sky = skyAt(r, toSun, steps);

        // Sunlight that small waves throw to the eye.
        vec3 h = normalize(toSun - d);
        vec2 away = h.xz / h.y + slope;
        float spread = rough * rough;
        float glint = exp(-0.5 * dot(away, away) / spread) / (2.0 * PI * spread) / (4.0 * h.y * h.y * h.y * h.y * max(c, 0.05));
        float once = 0.02 + 0.98 * pow(1.0 - clamp(dot(h, -d), 0.0, 1.0), 5.0);
        vec3 shine = sunColor * min(glint * once, 40.0) * smoothstep(-0.01, 0.02, toSun.y);

        // Light from within the water, more where a wave stands against the sun.
        vec3 above = clearSky(vec3(0.0, 1.0, 0.0), toSun, 0.02, 4);
        float thin = pow(max(dot(d, toSun), 0.0), 3.0) * clamp(length(slope) * 1.6 - 0.1, 0.0, 0.6);
        vec3 water = vec3(0.02, 0.09, 0.12) * (above + sunColor * 0.06) + vec3(0.014, 0.06, 0.055) * sunColor * thin;
        sky = mix(sky, water + sky * 0.25, wave);
        color = mix(water, sky, clamp(mirror, 0.0, 1.0)) + shine;
        // The air in front of the sea.
        vec3 far = skyAt(normalize(vec3(d.x, 0.004, d.z)), toSun, 6);
        vec3 clear = exp(-t * 0.001 * (AIR + HAZE) * 2.0);
        color = mix(far, color, clear);
    }
    // The eye gets used to the light: brighter after the sun has set, darker by day.
    float used = sun.y < 2.0 ? exp2((2.0 - sun.y) * 0.5) : mix(1.0, 0.4, smoothstep(2.0, 30.0, sun.y));
    color = toScreen(color * 13.0 * exposure * used);
    // A little grain hides the steps between colors on projectors.
    color += (random4(vec4(floor(isf_FragNormCoord.x * RENDERSIZE.x)), vec4(floor(isf_FragNormCoord.y * RENDERSIZE.y)), 1.0).x - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
