/*{
    "DESCRIPTION": "A clear night by a mountain lake while a meteor shower goes on: the Milky Way, thousands of stars that twinkle, and meteors that flare up, change color and leave a glowing trace. The lake mirrors it all. Press Fireball for a very bright one.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Space"],
    "INPUTS": [
        { "NAME": "fireball", "LABEL": "Fireball", "TYPE": "event" },
        { "NAME": "perMinute", "LABEL": "Meteors per minute", "TYPE": "float", "MIN": 0.0, "MAX": 240.0, "DEFAULT": 45.0 },
        { "NAME": "radiant", "LABEL": "Where they come from: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, 0.0], "MAX": [180.0, 90.0], "DEFAULT": [35.0, 52.0] },
        { "NAME": "meteorSpeed", "LABEL": "Meteor speed", "TYPE": "float", "MIN": 0.2, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "meteorLight", "LABEL": "Meteor brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "starBrightness", "LABEL": "Stars", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "milkyWay", "LABEL": "Milky Way", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "airglow", "LABEL": "Glow of the air", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "mountains", "LABEL": "Height of the mountains", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "forest", "LABEL": "Height of the trees", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "ripples", "LABEL": "Ripples on the lake", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "below", "LABEL": "Look below the horizon (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 45.0, "DEFAULT": 16.0 },
        { "NAME": "exposure", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.2, "MAX": 4.0, "DEFAULT": 1.0 },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 120.0 }
    ]
}*/

const float PI = 3.14159265;

const int LANES = 14;
const vec3 headColor = vec3(1.0, 0.93, 0.8);
const vec3 trailColor = vec3(0.35, 1.0, 0.62);
const float trail = 1.0;
const float width = 1.0;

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

// Stars, one at most in each cell of a grid on the six faces of a cube. fewest: how many of the
// cells have one. Most of them are faint and few are bright, as in the real sky.
vec3 starLayer(vec3 d, float cells, float layer, float radius, float density, float flicker) {
    vec3 a = abs(d);
    vec3 f; // position on the face, and which face
    if (a.x >= a.y && a.x >= a.z)
        f = vec3(d.yz / a.x, d.x > 0.0 ? 0.0 : 1.0);
    else if (a.y >= a.z)
        f = vec3(d.xz / a.y, d.y > 0.0 ? 2.0 : 3.0);
    else
        f = vec3(d.xy / a.z, d.z > 0.0 ? 4.0 : 5.0);
    vec2 g = (atan(f.xy) * (4.0 / PI) * 0.5 + 0.5) * cells;
    vec2 cell = floor(g);
    vec3 r = random3(vec3(cell + 3.0, f.z * 17.0 + layer * 53.0 + 1.0));
    if (r.z > density)
        return vec3(0.0);
    vec3 s = random3(vec3(cell.yx + 41.0, f.z * 29.0 + layer * 31.0 + 7.0));
    vec2 toStar = (fract(g) - (0.2 + 0.6 * r.xy)) * PI * 0.5 / cells;
    float far = dot(toStar, toStar) / (radius * radius);
    float bright = 0.0045 * pow(1.0 - 0.992 * s.x, -1.25);
    float light = bright * (exp(-far) + 0.004 * exp(-far / 40.0));
    light *= 1.0 + flicker * sin(cycle(3.0 + 6.0 * s.y) + s.z * 40.0);
    // From orange over white to blue.
    vec3 color = s.z < 0.35 ? mix(vec3(1.0, 0.62, 0.36), vec3(1.0, 0.92, 0.8), s.z / 0.35) : mix(vec3(1.0, 0.95, 0.88), vec3(0.62, 0.77, 1.0), (s.z - 0.35) / 0.65);
    return color * light;
}

// The Milky Way: x is its light, y how much of it dust hides, z how near its bright middle is.
vec3 milkyWayAt(vec3 d) {
    vec3 middle = toDirection(vec2(-28.0, 14.0));
    vec3 right = toDirection(vec2(62.0, 0.0));
    vec3 along = right * 0.34 + cross(right, middle) * 0.94;
    vec3 across = normalize(cross(middle, along));
    float near = 0.5 + 0.5 * dot(d, middle);
    float bulge = pow(near, 9.0);
    float bend = billows(d * 2.3 + 11.0, 4) - 0.5;
    float latitude = asin(clamp(dot(d, across), -1.0, 1.0));
    float b = latitude + bend * 0.14;
    float width = mix(0.1, 0.23, bulge);
    float band = exp(-abs(b) / width * 1.25) * (1.0 - exp(-abs(b) / width * 6.0) * 0.12);
    float patches = billows(d * 7.0 + 5.0, 5);
    float light = band * mix(0.24, 1.0, bulge) * (0.35 + 1.5 * smoothstep(0.25, 0.8, patches));
    // Dust: a split along the middle with branches, and dark clouds beside it.
    vec3 q = d * 4.6 + vec3(bend * 1.3, 3.0, patches * 0.5);
    float ridge = 1.0 - abs(2.0 * billows(q, 6) - 1.0) * 3.4;
    float split = exp(-pow((b + 0.02) / (width * 0.32), 2.0));
    float dust = clamp(max(smoothstep(0.15, 0.95, ridge) * exp(-b * b / (width * width * 0.5)) * 1.1,
                           split * smoothstep(0.34, 0.6, billows(d * 6.0 + 27.0, 5)) * 1.25), 0.0, 1.0);
    return vec3(light, dust * smoothstep(0.0, 0.35, near), bulge);
}

vec3 nightSky(vec3 d) {
    float up = max(d.y, 0.0);
    // The air takes most of the light near the horizon, and lets stars twinkle there.
    float air = exp(-0.12 / (up + 0.04));
    float flicker = 0.12 + 0.4 * exp(-up * 7.0);
    vec3 way = milkyWayAt(d);
    float clear = 1.0 - 0.9 * way.y;
    vec3 color = way.x * clear * mix(vec3(0.5, 0.62, 0.95), vec3(1.0, 0.8, 0.58), clamp(way.z * 1.3 + way.y * 0.7, 0.0, 1.0)) * 0.021 * milkyWay;
    float radius = max(PI / RENDERSIZE.y, 0.0011);
    float crowd = min(way.x * clear * 2.0, 1.0);
    vec3 stars = starLayer(d, 17.0, 0.0, radius * 1.3, 0.3, flicker) * 5.0;
    stars += starLayer(d, 43.0, 1.0, radius, 0.4, flicker) * 2.0;
    stars += starLayer(d, 101.0, 2.0, radius * 0.85, 0.25 + 0.55 * crowd, flicker) * 1.1;
    stars += starLayer(d, 223.0, 3.0, radius * 0.8, 0.12 + 0.8 * crowd, flicker) * 0.75;
    color = (color + stars * starBrightness) * air;
    // The air itself glows a little: green low in the sky, dark blue above.
    float waves = billows(vec3(d.xz / (up + 0.25) * 1.6, circle(0.02).x), 3);
    float low = exp(-pow((asin(clamp(d.y, 0.0, 1.0)) - 0.2) / 0.17, 2.0));
    color += airglow * (vec3(0.00034, 0.00056, 0.0012) + vec3(0.0011, 0.0021, 0.0013) * low * (0.3 + 1.4 * waves) + vec3(0.0026, 0.0024, 0.0027) * exp(-up * 9.0));
    return color;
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

// The light of all meteors in a direction.
vec3 meteors(vec3 d) {
    vec3 origin = toDirection(radiant);
    vec3 light = vec3(0.0);
    float wanted = perMinute / 60.0 * loopSeconds / float(LANES); // for each lane in a loop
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
        float bright = 0.24 + 0.76 * pow(r.z, 3.5);
        float duration = (0.35 + 0.35 * s.x + 0.5 * bright * s.y) / meteorSpeed;
        float age = fract(at) * turn - s.y * max(turn - duration - 1.0, 0.0) * 0.8;
        if (age < 0.0 || age > duration + 7.0 * bright)
            continue;
        vec3 start = toDirection(vec2(r.x * 360.0, 8.0 + 62.0 * r.y * r.y + 10.0 * s.x));
        // One in six belongs to no shower.
        vec3 from = fract(s.x * 37.0) < 0.17 ? toDirection(vec2(s.y * 360.0, 30.0 + 50.0 * s.x)) : origin;
        float speed = 0.75 * meteorSpeed * (0.25 + 0.75 * length(cross(from, start)));
        light += meteor(d, from, start, age, duration, speed, bright, count + lane * 40.0) * smoothstep(turn, turn * 0.8, fract(at) * turn);
    }
    return light * meteorLight;
}

// From light to screen: bright parts turn white slowly and keep their color for long.
vec3 toScreen(vec3 light) {
    float most = max(light.r, max(light.g, max(light.b, 0.00001)));
    vec3 c = mix(1.0 - exp(-light), light * (1.0 - exp(-most)) / most, 0.6 / (1.0 + most * 0.06));
    return pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2));
}

// The height of the mountains around, in degrees. around: a circle, so that it closes.
float ridge(vec2 around, float seed, float size) {
    float h = 0.0;
    float weight = 0.5;
    float scale = size;
    for (int i = 0; i < 7; ++i) {
        float n = noise(vec3(around * scale, seed + float(i) * 5.0));
        h += weight * (1.0 - abs(2.0 * n - 1.0));
        weight *= 0.47;
        scale *= 2.1;
    }
    return h;
}

// 1 inside of a row of conifers. angle: around in degrees, up: elevation in degrees.
float trees(float angle, float up, float count, float height, float seed) {
    float x = (angle / 360.0 + 0.5) * count;
    float dark = 0.0;
    for (int i = -2; i <= 2; ++i) {
        float cell = floor(x) + float(i);
        vec3 r = random3(vec3(again(cell, count), seed, 3.0));
        float tall = height * (0.45 + 0.55 * r.x) * (0.55 + 0.9 * noise(vec3(again(cell, count) * 0.09, seed, 7.0)));
        float away = abs(x - cell - 0.2 - 0.6 * r.y) * 360.0 / count;
        float below2 = tall - up;
        // Branches that hang down in steps, wider further down.
        float step2 = fract(below2 / tall * (9.0 + 5.0 * r.z) + 0.3 * sin(away * 60.0));
        float wide = 0.16 * below2 * (0.55 + 0.6 * step2) + 0.012 * height;
        float soft = max(180.0 / RENDERSIZE.y, 0.01);
        dark = max(dark, smoothstep(soft, -soft, away - wide) * smoothstep(-soft, soft, below2));
        // Below their tops they stand close together.
        dark = max(dark, smoothstep(-soft, soft, height * 0.3 * (0.55 + 0.9 * noise(vec3(x * 0.09, seed, 7.0))) - up));
    }
    return dark;
}

void main() {
    vec3 d = lookLower(viewDirection());
    // The lake is a mirror with a few small waves.
    float mirror = 1.0;
    vec3 water = vec3(0.0);
    float pixel = 180.0 / RENDERSIZE.y;
    if (d.y < 0.0) {
        vec2 p = d.xz / max(-d.y, 0.004) * 1.6;
        vec2 slope = vec2(0.0);
        for (int i = 0; i < 6; ++i) {
            float a = float(i) * 2.4 + 0.5;
            float k = 1.3 * pow(1.75, float(i));
            vec2 way = vec2(cos(a), sin(a));
            slope += way * cos(dot(p, way) * k + 3.0 * noise(vec3(p * k * 0.13, float(i))) + cycle(sqrt(9.8 * k) * 0.45)) * 0.0022 * exp(-dot(p, p) * k * k * pixel * pixel * 0.0009);
        }
        // Wind touches the lake only here and there.
        slope *= ripples * (0.4 + 1.6 * smoothstep(0.4, 0.75, noise(vec3(p * 0.045 + 7.0, circle(0.03).x))));
        float upward = -d.y;
        mirror = 0.02 + 0.98 * pow(max(1.0 - upward, 0.0), 5.0);
        d = normalize(vec3(d.x - 2.0 * slope.x * upward, abs(upward + 2.0 * dot(slope, d.xz)), d.z - 2.0 * slope.y * upward));
        water = vec3(0.0002, 0.0003, 0.0005) * (1.0 - mirror);
    }

    float up = degrees(asin(clamp(d.y, -1.0, 1.0)));
    vec2 around = normalize(d.xz + vec2(0.00001, 0.0));
    float angle = degrees(atan(around.x, -around.y));

    vec3 lightOfAll = vec3(0.0);
    vec3 fire = vec3(0.0);
#ifdef CPLAY
    // Seconds since Fireball was pressed, which other ISF hosts do not have.
    float since = cplay_since_fireball;
    if (since < 16.0) {
        vec3 r = random3(vec3(floor(mod(TIME - since, loopSeconds) * 2.0 + 0.5) + 1.0, 3.0, 19.0));
        // Across the front, where people look.
        vec3 start = toDirection(vec2(-70.0 + 50.0 * r.x, 58.0 + 8.0 * r.y));
        vec3 from = toDirection(vec2(-120.0 + 40.0 * r.z, 40.0));
        fire = meteor(d, from, start, since, 3.0, 0.36, 2.4, r.x * 90.0) * meteorLight;
        float life = since / 3.0;
        lightOfAll = vec3(0.75, 1.0, 0.85) * (since < 3.0 ? pow(life, 1.6) * smoothstep(1.0, 0.85, life) : 0.0) * meteorLight;
    }
#endif

    vec3 color = vec3(0.0);
    float far = 0.0;
    float near = 0.0;
    float wood = 0.0;
    if (up < 25.0 * mountains + 5.0 * forest) {
        float top = mountains * 26.0 * max(ridge(around, 3.0, 1.3) - 0.42, 0.0);
        float top2 = mountains * 12.0 * max(ridge(around, 41.0, 2.1) - 0.4, 0.0);
        far = smoothstep(-pixel, pixel, top - up);
        near = smoothstep(-pixel, pixel, top2 - up);
        if (up < 5.0 * forest)
            wood = max(trees(angle, up, 760.0, 1.5 * forest, 5.0), trees(angle, up, 430.0, 3.4 * forest * smoothstep(0.45, 0.75, noise(vec3(around * 2.5, 60.0))), 9.0));
        // Rock with snow that the stars light up a little.
        float rough = billows(vec3(around * 16.0, up * 0.32), 5);
        float snow = smoothstep(0.5, 0.68, rough + 0.02 * (up - 5.0));
        vec3 rock = vec3(0.00022, 0.00029, 0.00048) * (0.3 + 1.4 * rough) + snow * vec3(0.0005, 0.00063, 0.0009);
        rock += lightOfAll * (0.006 + 0.022 * snow);
        vec3 rock2 = vec3(0.00012, 0.00015, 0.00024) * (0.4 + 1.2 * billows(vec3(around * 24.0, up * 0.5 + 9.0), 4)) + lightOfAll * 0.007;
        color = mix(rock, rock2, near);
        // Mist over the shore.
        float mist = exp(-up * 0.55) * (0.5 + billows(vec3(around * 3.0 + circle(0.012), up * 0.25), 3));
        color += vec3(0.0009, 0.0011, 0.0016) * mist * airglow * 0.7 + lightOfAll * mist * 0.012;
        color = mix(color, vec3(0.00003, 0.00004, 0.00005) + lightOfAll * 0.0015, wood);
    }
    float free = (1.0 - far) * (1.0 - near) * (1.0 - wood);
    color *= 1.0 - free;
    if (free > 0.0) {
        vec3 sky = nightSky(d) + (meteors(d) + fire) * exp(-0.06 / (max(d.y, 0.0) + 0.05));
        color += sky * free + lightOfAll * 0.004 * free;
    }
    color = color * mirror + water;

    color = toScreen(color * 16.0 * exposure);
    // A little grain hides the steps between colors on projectors.
    color += (random4(vec4(floor(isf_FragNormCoord.x * RENDERSIZE.x)), vec4(floor(isf_FragNormCoord.y * RENDERSIZE.y)), 1.0).x - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
