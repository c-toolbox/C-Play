/*{
    "DESCRIPTION": "A few meters below the surface of the sea, looking up. All of the sky fits into a round window above, as in real water, with the sun in it. Around it the surface mirrors the deep. Rays of light move through the water, and small bubbles and dust drift by.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature", "Water"],
    "INPUTS": [
        { "NAME": "sun", "LABEL": "Sun: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, 0.0], "MAX": [180.0, 90.0], "DEFAULT": [25.0, 52.0] },
        { "NAME": "waves", "LABEL": "Waves", "TYPE": "float", "MIN": 0.0, "MAX": 2.5, "DEFAULT": 1.0 },
        { "NAME": "windFrom", "LABEL": "Direction of the waves (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 150.0 },
        { "NAME": "depth", "LABEL": "Depth (meters)", "TYPE": "float", "MIN": 1.0, "MAX": 30.0, "DEFAULT": 6.0 },
        { "NAME": "rays", "LABEL": "Rays of light", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "dust", "LABEL": "Dust in the water", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "waterColor", "LABEL": "Color of the water", "TYPE": "color", "DEFAULT": [0.02, 0.32, 0.5, 1.0] },
        { "NAME": "clear", "LABEL": "How far one can see (meters)", "TYPE": "float", "MIN": 5.0, "MAX": 80.0, "DEFAULT": 30.0 },
        { "NAME": "exposure", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "vivid", "LABEL": "Color strength", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.1 },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 120.0 }
    ]
}*/

const float PI = 3.14159265;

#define haze 0.8
const vec2 travel = vec2(0.0);
const float cloudAmount = 0.42;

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

// The sky above the water, with white clouds.
vec3 skyAt(vec3 d, vec3 toSun) {
    vec3 sky = clearSky(d, toSun, 0.02, 7);
    float up = max(d.y, 0.02);
    float period = max(2.0, 2.0 * floor(loopSeconds / 40.0 + 0.5));
    vec2 cloud = rowsOfClouds(d.xz / up * 0.55 + vec2(0.0, -period * fract(TIME / loopSeconds)), normalize(toSun.xz + 0.0001), period);
    vec3 light = sunlightAt(2.0, toSun.y) * (0.16 + 0.24 * cloud.y);
    return mix(sky, light, cloud.x * 0.9 * smoothstep(0.02, 0.2, d.y));
}

// Light that comes down between the waves, in rays toward the sun. around: an angle around it.
float raysAt(vec3 d, vec3 toLight, out float away) {
    vec3 right = normalize(cross(toLight, vec3(0.0, 0.0, 1.0)));
    vec3 other = cross(right, toLight);
    vec2 p = vec2(dot(d, right), dot(d, other));
    away = acos(clamp(dot(d, toLight), -1.0, 1.0));
    vec2 around = p / max(length(p), 0.0001);
    float slow = 0.0;
    vec2 c = circle(0.22);
    slow += noise(vec3(around * 4.0, 3.0) + vec3(c, 0.0)) * noise(vec3(around * 9.0, 11.0) - vec3(c.yx, 0.0));
    slow += 0.7 * noise(vec3(around * 19.0 + c, 5.0 + c.y)) * noise(vec3(around * 7.0 - c, 7.0));
    return smoothstep(0.18, 0.85, slow);
}

void main() {
    vec3 d = viewDirection();
    vec3 toSun = toDirection(vec2(sun.x, max(sun.y, 3.0)));
    // The way to the sun in the water, where it stands higher.
    vec3 toLight = normalize(vec3(toSun.x, 1.33 * sqrt(max(1.0 - dot(toSun.xz, toSun.xz) / 1.769, 0.0)), toSun.z));
    vec3 sunColor = sunlightAt(0.02, toSun.y);
    vec3 above = clearSky(vec3(0.0, 1.0, 0.0), toSun, 0.02, 4) * 1.6 + sunColor * 0.09 * toSun.y;
    // What water takes away from each color for each meter, and the light it holds.
    vec3 loss = (vec3(0.05) - 0.045 * waterColor.rgb / max(max(waterColor.r, waterColor.g), max(waterColor.b, 0.001))) * 30.0 / clear * 1.6 + 0.6 / clear * 0.25;
    vec3 deep = waterColor.rgb * above * exp(-loss * depth * 0.5);
    float toward = max(dot(d, toLight), 0.0);
    // Darker below, bright toward the sun.
    vec3 body = deep * (0.12 + 0.88 * smoothstep(-0.9, 0.95, d.y)) * (0.75 + 1.3 * pow(toward, 5.0) + 1.5 * pow(toward, 40.0));

    vec3 color = body;
    float far = 1000.0;
    if (d.y > 0.02) {
        // Up to the surface, and out through it or back down.
        float t = depth / d.y;
        for (int i = 0; i < 2; ++i)
            t = (depth + seaAt(d.xz * t, 9)) / d.y;
        t = max(t, 0.1);
        far = t;
        vec2 p = d.xz * t;
        float pixel = t * PI / RENDERSIZE.y / pow(d.y, 0.8);
        float rough;
        vec2 slope = slopeAt(p, pixel, 25, rough);
        vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
        float c = dot(d, n);
        if (c < 0.01) {
            n = normalize(n + d * (0.01 - c));
            c = 0.01;
        }
        vec3 lit = vec3(0.0);
        vec3 back = reflect(d, -n);
        // The surface from below is a mirror for the deep, a little brighter where it leans to the light.
        vec3 mirrored = deep * (0.16 + 0.5 * smoothstep(-0.95, 0.2, back.y)) * (0.8 + 1.2 * pow(max(dot(back, normalize(vec3(toLight.x, -toLight.y, toLight.z))), 0.0), 8.0));
        // Each color bends a little differently, which gives the window a colored edge.
        for (int i = 0; i < 3; ++i) {
            float bends = 1.327 + 0.008 * float(i);
            vec3 outward = refract(d, -n, bends);
            float through = 0.0;
            vec3 sky = vec3(0.0);
            if (dot(outward, outward) > 0.25) {
                float outside = clamp(dot(outward, n), 0.0, 1.0);
                through = 1.0 - (0.02 + 0.98 * pow(1.0 - outside, 5.0));
                if (i < 2)
                    lit = skyAt(normalize(vec3(outward.x, abs(outward.y) + 0.01, outward.z)), toSun);
                float close = clamp(dot(outward, toSun), 0.0, 1.0);
                sky = lit + sunColor * (14.0 * smoothstep(0.99985, 0.99996, close) + 0.9 * pow(close, 900.0) + 0.22 * pow(close, 60.0));
            }
            vec3 part = i == 0 ? vec3(1.0, 0.0, 0.0) : (i == 1 ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0));
            vec3 one = mix(mirrored, sky, through) * part;
            color = i == 0 ? one : color + one;
        }
        color = mix(body, color, exp(-t * loss));
    }

    // Rays, seen against the water in front of the surface.
    if (rays > 0.0) {
        float away;
        float ray = raysAt(d, toLight, away);
        float seen = 1.0 - exp(-min(far, clear) * 2.2 / clear);
        color += rays * ray * waterColor.rgb * (sunColor * 0.11 + above * 0.2) * seen * (0.2 + 1.3 * exp(-away * 2.4)) * smoothstep(0.02, 0.35, away) * smoothstep(-0.7, 0.3, d.y);
    }

    // Dust and small bubbles that drift by, in shells around the eye.
    if (dust > 0.0) {
        vec2 c = circle(0.04);
        for (int i = 0; i < 4; ++i) {
            float shell = 0.6 + 0.75 * float(i);
            vec3 q = (d * shell + vec3(c.x, 0.4 * c.y, c.y * 0.6) + 0.05 * sin(vec3(1.3, 0.9, 1.7) * shell + d.yzx * 3.0 + cycle(0.11))) * 7.0;
            vec3 cell = floor(q);
            vec3 r = random3(cell + 40.0 + 11.0 * float(i));
            vec3 f = q - cell - 0.25 - 0.5 * r;
            f -= d * dot(f, d);
            float size = 0.008 + 0.03 * r.x * r.x * r.x;
            float soft = max(7.0 * shell * PI / RENDERSIZE.y, 0.004);
            float spot = smoothstep(size + soft, size * 0.3, length(f));
            color += dust * spot * step(0.8, fract(r.y * 17.0)) * (above * 0.35 + deep) * (0.4 + 2.0 * pow(toward, 6.0)) * 0.35;
        }
    }
    color = toScreen(color * 6.5 * exposure);
    // A little grain hides the steps between colors on projectors.
    color += (random4(vec4(floor(isf_FragNormCoord.x * RENDERSIZE.x)), vec4(floor(isf_FragNormCoord.y * RENDERSIZE.y)), 1.0).x - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
