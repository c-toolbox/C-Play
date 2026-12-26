/*{
    "DESCRIPTION": "A flight through the stars. They come from the point ahead, pass on all sides and disappear behind.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Space"],
    "INPUTS": [
        { "NAME": "travelSpeed", "LABEL": "Speed", "TYPE": "float", "MIN": 0.0, "MAX": 5.0, "DEFAULT": 1.0 },
        { "NAME": "heading", "LABEL": "Ahead: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -90.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 35.0] },
        { "NAME": "streaks", "LABEL": "Streaks", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.15 },
        { "NAME": "density", "LABEL": "Density", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "starSize", "LABEL": "Star size", "TYPE": "float", "MIN": 0.5, "MAX": 4.0, "DEFAULT": 1.5 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "turns", "LABEL": "Turns in a loop", "TYPE": "long", "MIN": -20, "MAX": 20, "DEFAULT": 0 },
        { "NAME": "farStars", "LABEL": "Distant stars", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "haze", "LABEL": "Glow ahead", "TYPE": "color", "DEFAULT": [0.12, 0.2, 0.42, 1.0] },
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

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

// Stars that are too far away to move.
float distantStars(vec3 d, float cells, float radius) {
    vec3 a = abs(d);
    vec3 f = a.x >= a.y && a.x >= a.z ? vec3(d.yz / a.x, d.x > 0.0 ? 0.0 : 1.0)
           : (a.y >= a.z ? vec3(d.xz / a.y, d.y > 0.0 ? 2.0 : 3.0) : vec3(d.xy / a.z, d.z > 0.0 ? 4.0 : 5.0));
    vec2 g = (atan(f.xy) * (4.0 / PI) * 0.5 + 0.5) * cells;
    vec3 r = random3(vec3(floor(g) + 3.0, f.z * 17.0 + 1.0));
    vec2 toStar = (fract(g) - (0.2 + 0.6 * r.xy)) * PI * 0.5 / cells;
    return r.z * r.z * r.z * exp(-dot(toStar, toStar) / (radius * radius));
}

void main() {
    vec3 d = viewDirection();
    vec3 ahead = toDirection(heading);
    vec3 right = toDirection(vec2(heading.x + 90.0, 0.0));
    vec3 up = cross(right, ahead);
    float c = dot(d, ahead);
    float s = max(sqrt(max(1.0 - c * c, 0.0)), 0.0001);
    float phase = fract(TIME / loopSeconds);
    float around = atan(dot(d, up), dot(d, right)) / (2.0 * PI) + float(turns) * phase;

    // The smallest star covers about a pixel of a dome of this size, but stays visible in a very large one.
    float radius = starSize * max(PI / RENDERSIZE.y, 0.0012);
    vec3 light = vec3(0.0);
    // The stars are on tubes around the line of travel, one inside the other.
    const float CELLS = 11.0;
    const float LENGTH = 0.9; // of a cell, for a tube with radius 1
    for (int i = 0; i < 26; ++i) {
        float tube = float(i);
        float size = pow(1.17, tube);
        // Where this direction meets the tube.
        // It moves by a whole number of cells in a loop, and after those the same stars come again.
        float cells = max(6.0, floor(travelSpeed * loopSeconds / (size * LENGTH) + 0.5));
        float travelled = travelSpeed > 0.0 ? cells * phase : 0.0;
        // Each tube starts at another place. Otherwise they would line up in rings once in every loop.
        vec2 g = vec2((around + fract(tube * 0.381)) * CELLS, c / s / LENGTH + travelled + tube * 0.618);
        vec2 cell = vec2(again(g.x, CELLS), again(g.y, cells));
        vec3 r = random3(vec3(cell + 5.0, tube * 7.0 + 2.0));
        if (r.z > density)
            continue;
        vec3 q = random3(vec3(cell.yx + 23.0, tube * 11.0 + 9.0));
        vec2 off = fract(g) - vec2(0.2 + 0.6 * r.x, 0.3 + 0.4 * r.y);
        // As angles on the sky. A long exposure draws lines.
        float side = off.x * 2.0 * PI / CELLS * s;
        float streak = min(travelSpeed / size * streaks * 0.35, LENGTH * 0.25) * s * s;
        float front = max(abs(off.y * LENGTH * s * s) - streak, 0.0);
        float depth = size / s;
        float near = 1.0 / (1.0 + depth * depth * 0.02);
        float star = radius * (0.7 + 0.7 * near + 0.5 * q.y * q.y);
        float glow = exp(-(side * side + front * front) / (star * star));
        // Far ahead and behind the cells get smaller than a star.
        glow *= smoothstep(2.0, 9.0, LENGTH * s * s / star);
        light += glow * near * (0.35 + 0.9 * q.x) * mix(vec3(1.0, 0.8, 0.62), vec3(0.68, 0.82, 1.0), q.z);
    }
    light *= 1.3 * brightness;
    light += farStars * brightness * vec3(0.8, 0.88, 1.0) * (distantStars(d, 43.0, radius) + 0.7 * distantStars(d.yzx, 89.0, radius * 0.75));
    light += haze.rgb * haze.a * 0.5 * exp((c - 1.0) * 9.0);
    gl_FragColor = vec4(light, 1.0);
}
