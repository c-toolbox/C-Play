/*{
    "DESCRIPTION": "A black hole that bends the light of the stars and of the glowing disk around it.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Space"],
    "INPUTS": [
        { "NAME": "position", "LABEL": "Position: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -90.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 35.0] },
        { "NAME": "size", "LABEL": "Size of the shadow (degrees)", "TYPE": "float", "MIN": 4.0, "MAX": 60.0, "DEFAULT": 18.0 },
        { "NAME": "diskTilt", "LABEL": "Tilt of the disk (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 90.0, "DEFAULT": 12.0 },
        { "NAME": "diskRoll", "LABEL": "Roll of the disk (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": -14.0 },
        { "NAME": "diskBrightness", "LABEL": "Disk brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "diskSpeed", "LABEL": "Disk speed", "TYPE": "float", "MIN": -3.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "innerColor", "LABEL": "Inner disk", "TYPE": "color", "DEFAULT": [1.0, 0.86, 0.66, 1.0] },
        { "NAME": "outerColor", "LABEL": "Outer disk", "TYPE": "color", "DEFAULT": [1.0, 0.3, 0.07, 1.0] },
        { "NAME": "starBrightness", "LABEL": "Star brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "turns", "LABEL": "Turns of the stars in a loop", "TYPE": "long", "MIN": -20, "MAX": 20, "DEFAULT": 1 },
        { "NAME": "quality", "LABEL": "Quality", "TYPE": "long", "VALUES": [48, 80, 140], "LABELS": ["Fast", "Normal", "Fine"], "DEFAULT": 80 },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 480.0 }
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

// One star at most in each cell of a grid on the six faces of a cube.
vec3 starLayer(vec3 d, float cells, float layer, float radius) {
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
    vec3 s = random3(vec3(cell.yx + 41.0, f.z * 29.0 + layer * 31.0 + 7.0));
    if (r.z > 0.5)
        return vec3(0.0);
    vec2 toStar = (fract(g) - (0.2 + 0.6 * r.xy)) * PI * 0.5 / cells;
    float magnitude = 0.12 + 0.88 * pow(s.x, 7.0);
    float size2 = radius * (0.7 + 0.6 * magnitude);
    return magnitude * exp(-dot(toStar, toStar) / (size2 * size2)) * mix(vec3(1.0, 0.82, 0.66), vec3(0.72, 0.84, 1.0), s.z);
}

const float DISK_IN = 3.0;   // in units of the radius of the hole
const float DISK_OUT = 11.0;

// Streaks in the gas that go around, faster on the inside.
float gas(float radius, float angle, float age) {
    float a = angle - age * 5.5 / pow(radius, 1.5);
    vec2 around = vec2(cos(a), sin(a));
    float n = noise(vec3(around * radius * 0.55, radius * 2.6)) * 0.55 + noise(vec3(around * radius * 1.3 + 9.0, radius * 6.5)) * 0.45;
    return smoothstep(0.22, 0.85, n);
}

// Color of the disk where a ray that goes to travel crosses it, and how much it hides.
vec4 disk(vec3 p, vec3 travel, vec3 axis, vec3 side) {
    float radius = length(p);
    if (radius < DISK_IN || radius > DISK_OUT)
        return vec4(0.0);
    float angle = atan(dot(p, cross(axis, side)), dot(p, side));
    // Without starting over now and then, the streaks would be wound up more and more.
    float t = sign(diskSpeed) * max(1.0, floor(abs(diskSpeed) * loopSeconds / 24.0 + 0.5)) * fract(TIME / loopSeconds);
    float a = fract(t);
    float b = fract(t + 0.5);
    float streaks = mix(gas(radius, angle, (a - 0.5) * 24.0), gas(radius, angle + 2.0, (b - 0.5) * 24.0), abs(a * 2.0 - 1.0));

    float edge = smoothstep(DISK_IN, DISK_IN + 0.5, radius) * smoothstep(DISK_OUT, DISK_OUT * 0.55, radius);
    float hot = pow(DISK_IN / radius, 1.6);
    // The side that comes towards us is brighter and bluer.
    vec3 motion = normalize(cross(axis, p)) * (diskSpeed < 0.0 ? -1.0 : 1.0);
    float shift = 1.0 / (1.0 + dot(motion, travel) * 0.62 / sqrt(radius - 1.0));
    float light = edge * (0.18 + 1.1 * streaks) * (0.25 + 2.6 * hot) * shift * shift * shift;
    vec3 color = mix(outerColor.rgb, innerColor.rgb, clamp(hot * 1.15 * shift, 0.0, 1.0));
    return vec4(color * light * diskBrightness, clamp(edge * (0.35 + 0.8 * streaks), 0.0, 1.0) * 0.9);
}

void main() {
    vec3 travel = viewDirection();
    vec3 toHole = toDirection(position);
    vec3 right = toDirection(vec2(position.x + 90.0, 0.0));
    vec3 up = cross(right, toHole);
    vec3 rolled = up * cos(radians(diskRoll)) + right * sin(radians(diskRoll));
    vec3 side = cross(rolled, toHole);
    vec3 axis = rolled * cos(radians(diskTilt)) - toHole * sin(radians(diskTilt));

    // The shadow is 2.6 times as large as the hole itself, because of the bending.
    float away = 2.6 / tan(radians(size * 0.5 + 0.01));
    vec3 p = -toHole * away;
    vec3 turn = cross(p, travel);
    float bend = -1.5 * dot(turn, turn);

    vec3 color = vec3(0.0);
    float open = 1.0; // how much of what is behind can still be seen
    bool captured = false;
    float stride = 14.0 / float(quality);
    for (int i = 0; i < quality; ++i) {
        float r2 = dot(p, p);
        float r = sqrt(r2);
        if (r < 1.0) {
            captured = true;
            break;
        }
        if (r > max(away, DISK_OUT) * 1.05 && dot(p, travel) > 0.0)
            break;
        float h = stride * max(r - 0.6, 0.25);
        travel += p * (bend / (r2 * r2 * r)) * h;
        vec3 next = p + travel * h;
        float before = dot(p, axis);
        float after = dot(next, axis);
        if (before * after < 0.0) {
            vec4 d = disk(mix(p, next, before / (before - after)), normalize(travel), axis, side);
            color += d.rgb * open;
            open *= 1.0 - d.a;
        }
        p = next;
    }

    if (!captured) {
        vec3 d = normalize(travel);
        float drift = float(turns) * 2.0 * PI * fract(TIME / loopSeconds);
        d.xz = vec2(cos(drift) * d.x - sin(drift) * d.z, sin(drift) * d.x + cos(drift) * d.z);
        // The smallest star covers about a pixel of a dome of this size, but stays visible in a very large one.
        float radius = 1.2 * max(PI / RENDERSIZE.y, 0.0012);
        vec3 sky = (starLayer(d, 24.0, 0.0, radius * 1.4) * 1.4 + starLayer(d, 59.0, 1.0, radius) + starLayer(d, 113.0, 2.0, radius * 0.8) * 0.6) * starBrightness;
        // A faint band of haze makes the bending easier to see.
        float band = dot(d, vec3(0.48, 0.6, 0.64)) + 0.3 * noise(d * 3.0) - 0.15;
        sky += vec3(0.16, 0.19, 0.3) * exp(-band * band * 14.0) * (0.3 + 0.9 * noise(d * 7.0)) * 0.6 * starBrightness;
        color += sky * open;
    }
    gl_FragColor = vec4(1.0 - exp(-color * 1.3), 1.0);
}
