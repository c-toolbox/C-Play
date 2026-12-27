/*{
    "DESCRIPTION": "Flying over a sea of clouds as the sun sets, past towers that glow in the last light. The clouds have real depth and cast long shadows. Lower Quality if the frame rate suffers.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "sun", "LABEL": "Sun: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -6.0], "MAX": [180.0, 60.0], "DEFAULT": [38.0, 1.8] },
        { "NAME": "speed", "LABEL": "Speed", "TYPE": "float", "MIN": 0.0, "MAX": 4.0, "DEFAULT": 1.0 },
        { "NAME": "heading", "LABEL": "Flight direction: 0 is to the front (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 0.0 },
        { "NAME": "coverage", "LABEL": "Clouds", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.45 },
        { "NAME": "towers", "LABEL": "Towers", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "cloudSize", "LABEL": "Cloud size", "TYPE": "float", "MIN": 0.4, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "height", "LABEL": "Height above the clouds (km)", "TYPE": "float", "MIN": 0.3, "MAX": 6.0, "DEFAULT": 1.2 },
        { "NAME": "highClouds", "LABEL": "Thin clouds high up", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "haze", "LABEL": "Haze", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.2 },
        { "NAME": "below", "LABEL": "Look below the horizon (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 45.0, "DEFAULT": 28.0 },
        { "NAME": "exposure", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "vivid", "LABEL": "Color strength", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.2 },
        { "NAME": "quality", "LABEL": "Quality", "TYPE": "long", "VALUES": [0, 1, 2], "LABELS": ["Fast", "Normal", "High"], "DEFAULT": 1 },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 180.0 }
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

// Noise in space that comes again after a whole number of cells in z.
float noise(vec3 p, float cells) {
    vec3 i = floor(p);
    vec3 f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    float z0 = again(i.z, cells);
    float z1 = z0 + 1.5 > cells ? 0.0 : z0 + 1.0;
#ifdef CPLAY
    uvec4 h = uint(int(i.x)) * 0x9e3779b1u + uint(int(i.y)) * 0xc2b2ae3du + uvec4(0u, 0x9e3779b1u, 0xc2b2ae3du, 0x60ea27eeu);
    vec4 r = mix(scramble(h + uint(int(z0)) * 0x85ebca77u), scramble(h + uint(int(z1)) * 0x85ebca77u), f.z) - 1.0;
#else
    vec4 x = i.x + vec4(0.0, 1.0, 0.0, 1.0);
    vec4 y = i.y + vec4(0.0, 0.0, 1.0, 1.0);
    vec4 r = mix(random4(x, y, z0), random4(x, y, z1), f.z);
#endif
    vec2 a = mix(r.xz, r.yw, f.x);
    return mix(a.x, a.y, f.y);
}

// The clouds are made of cells, of which a whole number pass in a loop. x: for each kilometer, y: in a loop.
vec2 cells() {
    float perKm = 0.16 / cloudSize;
    return vec2(perKm, speed > 0.0 ? max(1.0, floor(speed * 0.25 * loopSeconds * perKm + 0.5)) : 0.0);
}

// Round lumps with sharp creases between them, from about -0.3 to 0.7.
float lumps(float n) {
    return abs(2.0 * n - 1.0) - 0.3;
}

// How deep a place is inside a cloud, in km, with details down to the size of a pixel. Outside of
// the clouds it is below 0, and at most the distance up or down to them if careful is true.
float inside(vec3 p, float period, float pixel, int details, bool careful) {
    float size = 6.25 * cloudSize;
    vec3 u = p / size;
    vec2 wide = noises(u.xz + 3.0, period, 1.0);
    // Towers stay beside the way.
    float tall = smoothstep(0.5, 0.92, wide.y) * smoothstep(0.15, 0.85, abs(u.x));
    float top = (wide.x - 1.73 + coverage * 2.4) * 1.3 + tall * (0.8 + tall) * towers * 3.0 - 0.95;
    // Never so high that the way goes through it.
    top = min(top, height / cloudSize - 0.95 + 9.0 * max(abs(u.x) - 0.05, 0.0));
    float deep = top - p.y / cloudSize;
    float amount = 0.62 + 0.5 * tall * towers;
    float left = amount * 1.15;
    float scale = 3.0;
    float slant = 0.37;
    for (int i = 0; i < details; ++i) {
        if ((careful && deep + left < 0.0) || size < pixel * scale * 2.5)
            break;
        // Slanted, each size in another direction, so that no grid shows. It still fits in z.
        vec3 q = vec3(u.x + slant * u.y + 0.2 * wide.y, u.y * 1.1 - slant * u.x, u.z + slant * (u.x + 0.7 * u.y) + 0.2 * wide.x);
        slant = -1.27 * slant;
        deep += lumps(noise(q * scale + float(i) * 7.3, period * scale)) * amount;
        left -= amount * 0.55;
        amount *= 0.475;
        scale = floor(scale * 2.4 + 0.3);
    }
    return (careful && deep < 0.0 ? min(deep + left, -0.0001) : deep) * cloudSize;
}

// Thin clouds of ice high up: bundles of fine threads. p: the place in cells.
float ice(vec2 p, float period) {
    vec2 bend = noises(p * vec2(0.9, 1.0) + 31.0, period, 21.0) - 0.5;
    vec2 more = noises(p * vec2(2.2, 3.0) + 13.0, period * 3.0, 24.0) - 0.5;
    vec2 patches = noises(p * vec2(0.6, 1.0) + 47.0 + bend * 0.8, period, 22.0);
    // The threads lie across the way, a little bent.
    vec2 q = vec2(p.x, p.y + 0.45 * p.x) + bend * vec2(1.6, 0.9) + more * vec2(0.35, 0.22);
    float threads = 0.0;
    float weight = 0.5;
    vec2 scale = vec2(1.0, 4.0);
    for (int i = 0; i < 6; ++i) {
        threads += weight * noise(q * scale + float(i) * vec2(3.7, 1.0), period * scale.y, 25.0 + float(i));
        weight *= 0.6;
        scale *= 2.0;
    }
    float cover = smoothstep(0.62 - highClouds * 0.45, 1.15 - highClouds * 0.35, patches.x * 0.7 + patches.y * 0.45);
    return cover * smoothstep(0.42 - 0.12 * cover, 0.95, threads);
}

void main() {
    vec3 d = lookLower(viewDirection());
    vec3 toSun = toDirection(sun - vec2(heading, 0.0));
    float a = radians(heading);
    d.xz = vec2(d.x * cos(a) + d.z * sin(a), d.z * cos(a) - d.x * sin(a));
    float toward = dot(d, toSun);
    float ahead = max(toward, 0.0);
    float eye = 1.8; // the height over the sea that the color of the air depends on

    vec2 cell = cells();
    float period = cell.y < 0.5 ? 64.0 : cell.y;
    vec3 camera = vec3(0.0, height, -cell.y / cell.x * fract(TIME / loopSeconds));

    vec3 sunColor = sunlightAt(eye, toSun.y);
    vec3 skyAbove = clearSky(vec3(0.0, 1.0, 0.0), toSun, eye, 5);
    vec3 far = clearSky(normalize(vec3(d.x, 0.012, d.z)), toSun, eye, 8);

    int steps = quality == 0 ? 48 : (quality == 1 ? 72 : 130);
    float fine = quality == 0 ? 1.6 : (quality == 1 ? 1.0 : 0.6);
    int details = quality == 0 ? 4 : (quality == 1 ? 5 : 7);
    float pixelAngle = PI / RENDERSIZE.y;
    float highest = cloudSize * (max(coverage * 3.12 - 1.1, -1.5) + towers * 4.4);
    float base = -2.0 * cloudSize;
    float t = 0.02;
    float end = 110.0;
    if (camera.y > highest)
        t = d.y < 0.0 ? (camera.y - highest) / -d.y : 1000.0;
    if (d.y > 0.0)
        end = min(end, max(highest - camera.y, 0.0) / d.y);
    // How far a ray can go for each km that the clouds are below it.
    float reach = 1.1 / (max(-d.y, 0.0) + 1.1 * length(d.xz));
    vec3 toLight = normalize(toSun + vec3(0.0, 0.7, 0.0));
    vec3 mean = sunColor * 0.09 + skyAbove * 0.65; // of clouds that are too far away to have a shape

    vec3 color = vec3(0.0);
    float seen = 1.0;
    float before = 0.0;   // the last place outside of the clouds
    float farShade = 0.0; // shadow of other clouds
    float facing = 0.0;   // how much the surface faces the sun
    float near = 0.0;     // how deep it is in the cloud when seen from the light
    float part = 0.0;
    bool through = false; // past the clouds, down to the sea
    for (int i = 0; i < steps; ++i) {
        if (t > end || seen < 0.04)
            break;
        float used = float(i) / float(steps);
        float hurry = fine * exp2(3.0 * used * used * used); // larger steps before they run out
        vec3 p = camera + d * t;
        p.y += t * t / (2.0 * EARTH); // the Earth is round
        if (p.y < base) {
            through = true;
            break;
        }
        float pixel = t * pixelAngle;
        float deep = inside(p, period, pixel, details, true);
        if (deep <= 0.0) {
            before = t;
            part = 0.0;
            t += max(-deep * reach, (0.008 * t + 0.0002 * t * t + 0.015) * hurry);
            continue;
        }
        if (part == 0.0) {
            // The edge of the cloud is between this place and the last one.
            vec3 q = camera + d * before;
            q.y += before * before / (2.0 * EARTH);
            float first = min(inside(q, period, pixel, details, false), -0.0001);
            float middle = mix(before, t, first / (first - deep));
            q = camera + d * middle;
            q.y += middle * middle / (2.0 * EARTH);
            float there = inside(q, period, pixel, details, false);
            t = there > 0.0 ? mix(before, middle, first / (first - there)) : mix(middle, t, there / (there - deep));
            p = camera + d * t;
            p.y += t * t / (2.0 * EARTH);
            deep = 0.0;
            part = (0.016 + 0.003 * t) * fine;
            farShade = 0.0;
            float s = 0.22 * cloudSize;
            for (int j = 0; j < 4; ++j) {
                float there = inside(p + toSun * s, period, pixel, j == 0 ? 3 : 2, j > 0) / cloudSize;
                if (j == 0)
                    facing = smoothstep(0.12, -0.3, there);
                farShade += clamp(there * 4.0, 0.0, 1.0) * s;
                s *= 2.7;
            }
            near = inside(p + toLight * 0.11 * cloudSize, period, pixel, 3, false) / cloudSize;
        }
        float density = smoothstep(-0.01, 0.05 + 0.004 * t, deep);
        // The way of the light through the cloud itself, from the sun and from the sky.
        float covered = max(near + deep / cloudSize, 0.0);
        float free = clamp(0.35 - near * 3.0, 0.0, 1.0);
        float shade = covered * 1.1 + farShade / cloudSize;
        float direct = exp(-shade * 6.0) * (0.05 + 0.95 * facing * (0.4 + 0.6 * free));
        float soft = exp(-shade * 1.3);
        float silver = 0.8 + 1.4 * pow(ahead, 6.0) + 9.0 * pow(ahead, 60.0);
        vec3 light = sunColor * (0.23 * direct * silver + 0.035 * soft * (1.0 + ahead));
        float open = clamp(0.62 + 0.35 * p.y / cloudSize, 0.3, 1.0) * (0.15 + 0.3 * exp(-covered * 9.0) + 0.65 * free);
        light += (skyAbove * 0.9 + far * 0.2) * open;
        // The air in front of the cloud.
        vec3 clear = exp(-t * (AIR * 0.8 + HAZE * 0.4));
        light = mix(light, mean, smoothstep(45.0, 90.0, t)) * clear + far * (1.0 - clear);
        float opacity = 1.0 - exp(-density * 1.9);
        color += seen * opacity * light;
        seen *= 1.0 - opacity;
        t += part;
        part *= 1.8;
    }
    if (seen < 0.04) {
        color /= 1.0 - seen;
        seen = 0.0;
    }
    if (d.y < 0.0) {
        // The sea far below, or clouds that are too far away to have a shape.
        vec3 there = through ? skyAbove * 0.22 + far * 0.05 + sunColor * pow(1.0 + d.y, 5.0) * pow(max(dot(vec3(d.x, -d.y, d.z), toSun), 0.0), 60.0) : mean;
        vec3 clear = exp(-(through ? t + 2.0 / max(-d.y, 0.02) : t) * (AIR * 0.8 + HAZE * 0.4));
        color += seen * mix(far, there, clear);
    } else if (seen > 0.02) {
        vec3 sky = clearSky(d, toSun, eye, 12);
        // The disk of the sun, a little larger than in reality, and the glow around it.
        float fromSun = degrees(acos(clamp(toward, -1.0, 1.0)));
        sky += sunColor * (30.0 * smoothstep(0.5, 0.42, fromSun) + 0.25 * exp(-fromSun * 0.9));
        if (highClouds > 0.0) {
            float b = (EARTH + eye) * d.y;
            float way = -b + sqrt(b * b + (10.5 - eye) * (2.0 * EARTH + 10.5 + eye));
            float amount = ice((camera.xz + d.xz * way) * cell.x, period) * smoothstep(0.01, 0.2, d.y);
            vec3 light = sunlightAt(10.0, toSun.y) * (0.13 + 0.2 * pow(ahead, 8.0) + 0.5 * pow(ahead, 80.0));
            vec3 clear = exp(-way * AIR * 0.3);
            sky = mix(sky, sky * 0.8 + light * clear, amount * 0.9);
        }
        color += sky * seen;
    }

    // The eye gets used to the light: brighter after the sun has set, darker by day.
    float used = sun.y < 1.5 ? exp2((1.5 - sun.y) * 0.55) : mix(1.0, 0.42, smoothstep(2.0, 25.0, sun.y));
    color = toScreen(color * 14.0 * exposure * used);
    // A little grain hides the steps between colors on projectors.
    color += (random4(vec4(floor(isf_FragNormCoord.x * RENDERSIZE.x)), vec4(floor(isf_FragNormCoord.y * RENDERSIZE.y)), 1.0).x - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
