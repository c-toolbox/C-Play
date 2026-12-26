/*{
    "DESCRIPTION": "The Milky Way across the sky, with dark dust lanes and thousands of stars.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Space"],
    "INPUTS": [
        { "NAME": "bandBrightness", "LABEL": "Milky Way brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "dust", "LABEL": "Dust lanes", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.8 },
        { "NAME": "starBrightness", "LABEL": "Star brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "starSize", "LABEL": "Star size", "TYPE": "float", "MIN": 0.5, "MAX": 4.0, "DEFAULT": 1.2 },
        { "NAME": "center", "LABEL": "Brightest part: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -90.0], "MAX": [180.0, 90.0], "DEFAULT": [-15.0, 28.0] },
        { "NAME": "tilt", "LABEL": "Tilt of the band (degrees)", "TYPE": "float", "MIN": -90.0, "MAX": 90.0, "DEFAULT": 60.0 },
        { "NAME": "turns", "LABEL": "Turns in a loop", "TYPE": "long", "MIN": -20, "MAX": 20, "DEFAULT": 1 },
        { "NAME": "poleElevation", "LABEL": "Pole elevation (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 90.0, "DEFAULT": 58.0 },
        { "NAME": "coreColor", "LABEL": "Color of the core", "TYPE": "color", "DEFAULT": [1.0, 0.8, 0.58, 1.0] },
        { "NAME": "armColor", "LABEL": "Color of the band", "TYPE": "color", "DEFAULT": [0.56, 0.66, 0.95, 1.0] },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 900.0 }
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

vec3 rotateAround(vec3 v, vec3 axis, float angle) {
    return v * cos(angle) + cross(axis, v) * sin(angle) + axis * dot(axis, v) * (1.0 - cos(angle));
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

// Noise of several sizes. The turn between them hides the grid.
float clouds(vec3 p) {
    float sum = 0.0;
    float weight = 0.5;
    for (int i = 0; i < 5; ++i) {
        sum += weight * noise(p);
        p = vec3(0.8 * p.y - 0.6 * p.z, 0.64 * p.x + 0.48 * p.y * 0.6 + 0.6 * p.z * 0.8, p.x * -0.768 + 0.36 * p.y + 0.48 * p.z) * 2.04 + 3.7;
        weight *= 0.5;
    }
    return sum;
}

// An angle that grows by about rate radians per second, but by whole turns in a loop.
float cycle(float rate) {
    float whole = max(1.0, floor(abs(rate) * loopSeconds / (2.0 * PI) + 0.5));
    return sign(rate) * whole * 2.0 * PI * fract(TIME / loopSeconds);
}

// One star at most in each cell of a grid on the six faces of a cube.
vec3 starLayer(vec3 d, float cells, float layer, float radius, float density) {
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
    if (r.z > density)
        return vec3(0.0);
    vec2 toStar = (fract(g) - (0.2 + 0.6 * r.xy)) * PI * 0.5 / cells;
    float magnitude = 0.12 + 0.88 * pow(s.x, 7.0);
    float size = radius * (0.7 + 0.6 * magnitude);
    float light = magnitude * exp(-dot(toStar, toStar) / (size * size));
    light *= 0.85 + 0.15 * sin(cycle(2.0 + 4.0 * s.y) + s.z * 2.0 * PI);
    return light * mix(vec3(1.0, 0.82, 0.66), vec3(0.72, 0.84, 1.0), s.z);
}

void main() {
    vec3 d = rotateAround(viewDirection(), toDirection(vec2(0.0, poleElevation)), float(turns) * 2.0 * PI * fract(TIME / loopSeconds));

    // The band is a circle around the sky, through its brightest part.
    vec3 core = toDirection(center);
    vec3 right = toDirection(vec2(center.x + 90.0, 0.0));
    vec3 along = right * cos(radians(tilt)) + cross(right, core) * sin(radians(tilt));
    vec3 across = cross(core, along);

    float shape = clouds(d * 3.0 + 11.0);
    float latitude = asin(clamp(dot(d, across), -1.0, 1.0)) + (shape - 0.48) * 0.28;
    float nearCore = 0.5 + 0.5 * dot(d, core);
    float bulge = pow(nearCore, 7.0);
    float width = mix(0.11, 0.24, bulge);
    float band = exp(-latitude * latitude / (width * width));

    float grain = clouds(d * 9.0 + 5.0);
    float light = band * mix(0.22, 1.0, bulge) * (0.25 + 1.5 * grain * grain * 1.6);
    float lane = 1.0 - abs(clouds(d * 5.0 + vec3(shape * 1.6, 3.0, 21.0)) * 2.0 - 0.96);
    lane = smoothstep(0.72, 0.98, lane) * exp(-latitude * latitude / (width * width * 0.34));
    lane = clamp(lane * 1.25 * dust, 0.0, 1.0);

    vec3 color = mix(armColor.rgb, coreColor.rgb, clamp(bulge * 1.4 + lane * 0.4, 0.0, 1.0));
    color *= light * (1.0 - 0.92 * lane) * 0.62 * bandBrightness;
    color += vec3(0.75, 0.16, 0.24) * smoothstep(0.62, 0.78, clouds(d * 7.0 + 31.0)) * band * 0.16 * bandBrightness; // glowing gas

    // The smallest star covers about a pixel of a dome of this size, but stays visible in a very large one.
    float radius = starSize * max(PI / RENDERSIZE.y, 0.0012);
    // More and fainter stars inside the band.
    float crowd = band * (1.0 - 0.8 * lane);
    vec3 stars = starLayer(d, 24.0, 0.0, radius * 1.5, 0.4) * 1.5;
    stars += starLayer(d, 61.0, 1.0, radius, 0.3 + 0.4 * crowd);
    stars += starLayer(d, 127.0, 2.0, radius * 0.8, 0.12 + 0.7 * crowd) * 0.6;
    stars += starLayer(d, 211.0, 3.0, radius * 0.7, 0.05 + 0.85 * crowd) * 0.45;
    gl_FragColor = vec4(color + stars * starBrightness, 1.0);
}
