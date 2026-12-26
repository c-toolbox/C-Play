/*{
    "DESCRIPTION": "Glowing clouds of gas all around, slowly changing, with stars behind them.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Space"],
    "INPUTS": [
        { "NAME": "colorA", "LABEL": "First color", "TYPE": "color", "DEFAULT": [0.10, 0.28, 0.85, 1.0] },
        { "NAME": "colorB", "LABEL": "Second color", "TYPE": "color", "DEFAULT": [0.95, 0.18, 0.42, 1.0] },
        { "NAME": "colorC", "LABEL": "Bright parts", "TYPE": "color", "DEFAULT": [1.0, 0.78, 0.5, 1.0] },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "amount", "LABEL": "Amount of gas", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "size", "LABEL": "Size of the clouds", "TYPE": "float", "MIN": 0.3, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "change", "LABEL": "Speed of change", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "turns", "LABEL": "Turns in a loop", "TYPE": "long", "MIN": -20, "MAX": 20, "DEFAULT": 1 },
        { "NAME": "starBrightness", "LABEL": "Star brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 0.9 },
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
float clouds(vec3 p, int sizes) {
    float sum = 0.0;
    float weight = 0.5;
    for (int i = 0; i < sizes; ++i) {
        sum += weight * noise(p);
        p = vec3(0.8 * p.x - 0.6 * p.z, p.y, 0.6 * p.x + 0.8 * p.z) * 2.03;
        p = vec3(p.x, 0.8 * p.y - 0.6 * p.z, 0.6 * p.y + 0.8 * p.z) + 3.7;
        weight *= 0.5;
    }
    return sum;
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
    float size = radius * (0.7 + 0.8 * magnitude);
    return magnitude * exp(-dot(toStar, toStar) / (size * size)) * mix(vec3(1.0, 0.82, 0.66), vec3(0.72, 0.84, 1.0), s.z);
}

// A way through the noise at about this speed per second, which ends where it began.
vec2 circle(float speed) {
    float angle = 2.0 * PI * fract(TIME / loopSeconds);
    return speed * loopSeconds / (2.0 * PI) * vec2(sin(angle), 1.0 - cos(angle));
}

void main() {
    vec3 d = viewDirection();
    float turn = float(turns) * 2.0 * PI * fract(TIME / loopSeconds);
    d.xz = vec2(cos(turn) * d.x - sin(turn) * d.z, sin(turn) * d.x + cos(turn) * d.z);

    vec2 way = circle(change * 0.02);
    vec3 p = d * 1.7 / size + vec3(4.0 + way.y, way.x, 9.0);
    // Clouds pushed around by other clouds make the long, folded wisps.
    vec3 push = vec3(clouds(p + vec3(way.y, 0.0, way.x), 3), clouds(p + 5.2, 3), clouds(p + vec3(9.1, -way.x, 1.3 + way.y), 3)) - 0.45;
    float gas = clouds(p + push * 3.2, 5);
    float wisps = clouds(p * 2.6 + push * 5.0 + 17.0, 4);

    float level = mix(0.62, 0.2, amount);
    float density = smoothstep(level, level + 0.32, gas);
    // Soft bright edges, like the fronts of real gas clouds.
    float edge = 1.0 - abs(wisps * 2.0 - 0.94);
    float bright = smoothstep(0.45, 0.8, wisps) * density + 0.16 * pow(clamp(edge, 0.0, 1.0), 5.0) * density;
    vec3 color = mix(colorA.rgb, colorB.rgb, smoothstep(-0.12, 0.2, push.x + push.y * 0.5));
    color *= density * (0.25 + 1.1 * wisps);
    color += colorC.rgb * bright * bright * 1.1;
    // Dark dust in front.
    color *= 1.0 - 0.8 * smoothstep(0.5, 0.64, clouds(p * 1.8 - push * 2.5 + 41.0, 4));
    color *= brightness;

    // The smallest star covers about a pixel of a dome of this size, but stays visible in a very large one.
    float radius = 1.3 * max(PI / RENDERSIZE.y, 0.0012);
    vec3 stars = starLayer(d, 20.0, 0.0, radius * 1.4) * 1.4 + starLayer(d, 57.0, 1.0, radius * 0.9) * 0.9 + starLayer(d, 109.0, 2.0, radius * 0.8) * 0.6;
    color += stars * starBrightness * (1.0 - 0.7 * density);
    gl_FragColor = vec4(1.0 - exp(-color * 1.25), 1.0);
}
