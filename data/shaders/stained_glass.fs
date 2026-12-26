/*{
    "DESCRIPTION": "Pieces of colored glass that slowly change shape, with light that moves behind them.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Abstract"],
    "INPUTS": [
        { "NAME": "pieces", "LABEL": "Number of pieces", "TYPE": "float", "MIN": 1.5, "MAX": 12.0, "DEFAULT": 5.0 },
        { "NAME": "lead", "LABEL": "Width of the lines (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 4.0, "DEFAULT": 0.9 },
        { "NAME": "leadColor", "LABEL": "Lines", "TYPE": "color", "DEFAULT": [0.01, 0.01, 0.015, 1.0] },
        { "NAME": "colorShift", "LABEL": "Color", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.58 },
        { "NAME": "colorRange", "LABEL": "Variation of color", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "saturation", "LABEL": "Saturation", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.85 },
        { "NAME": "movement", "LABEL": "Movement of the pieces", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 0.6 },
        { "NAME": "lightSpeed", "LABEL": "Movement of the light", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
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
    f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec2 o = vec2(0.0, 1.0);
    return mix(mix(mix(random(i), random(i + o.yxx), f.x), mix(random(i + o.xyx), random(i + o.yyx), f.x), f.y),
               mix(mix(random(i + o.xxy), random(i + o.yxy), f.x), mix(random(i + o.xyy), random(i + o.yyy), f.x), f.y), f.z);
}

vec3 hue(float h) {
    return clamp(abs(mod(h * 6.0 + vec3(0.0, 4.0, 2.0), 6.0) - 3.0) - 1.0, 0.0, 1.0);
}

// The middle of the piece in a cell of space. The dome cuts through the cells.
vec3 middle(vec3 cell) {
    vec3 r = random3(cell + 31.0);
    // Each piece goes back and forth a whole number of times in a loop.
    vec3 times = max(vec3(1.0), floor(movement * loopSeconds * (0.028 + 0.033 * r.zxy) + 0.5)) * sign(movement);
    return 0.5 + 0.38 * sin((times * fract(TIME / loopSeconds) + r) * 2.0 * PI);
}

// A way through the noise at about this speed per second, which ends where it began.
vec2 circle(float speed) {
    float angle = 2.0 * PI * fract(TIME / loopSeconds);
    return speed * loopSeconds / (2.0 * PI) * vec2(sin(angle), 1.0 - cos(angle));
}

void main() {
    vec3 d = viewDirection();
    vec3 p = d * pieces;
    vec3 cell = floor(p);
    vec3 f = p - cell;

    // The nearest middle, and then the distance to the border with every other one.
    float best = 100.0;
    vec3 bestCell = vec3(0.0);
    vec3 toBest = vec3(0.0);
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            for (int z = -1; z <= 1; ++z) {
                vec3 o = vec3(float(x), float(y), float(z));
                vec3 to = o + middle(cell + o) - f;
                float far = dot(to, to);
                if (far < best) {
                    best = far;
                    bestCell = o;
                    toBest = to;
                }
            }
    float border = 100.0; // in radians
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            for (int z = -1; z <= 1; ++z) {
                vec3 o = vec3(float(x), float(y), float(z));
                vec3 between = o + middle(cell + o) - f - toBest;
                float length2 = dot(between, between);
                if (length2 < 0.0001)
                    continue;
                vec3 across = between / sqrt(length2);
                // The border is a plane, which cuts the dome in a circle around its normal.
                float offset = dot(p + toBest + between * 0.5, across) / pieces;
                if (abs(offset) < 1.0)
                    border = min(border, abs(acos(clamp(dot(across, d), -1.0, 1.0)) - acos(offset)));
            }

    vec3 id = cell + bestCell;
    vec3 r = random3(id + 77.0);
    vec3 tint = mix(vec3(1.0), hue(fract(colorShift + (r.x - 0.5) * colorRange)), saturation * (0.7 + 0.3 * r.y));
    // Unevenness in the glass.
    float glass = noise(d * 26.0 + r * 50.0) * 0.5 + noise(d * 61.0 + r * 90.0) * 0.25;
    vec2 way = circle(lightSpeed);
    float light = noise(d * 1.5 + vec3(way.y * 0.08, -way.x * 0.07, way.x * 0.05 + 6.0));
    light = 0.10 + 1.25 * smoothstep(0.25, 0.85, light);
    float degreesToLine = degrees(border);
    vec3 color = tint * light * (0.55 + 0.4 * r.z) * (0.78 + 0.5 * glass);
    color *= 0.55 + 0.45 * smoothstep(0.0, lead + 2.6, degreesToLine); // darker towards the lines

    float pixel = 180.0 / RENDERSIZE.y;
    float line = lead > 0.0 ? 1.0 - smoothstep(lead * 0.5 - pixel * 0.7, lead * 0.5 + pixel * 0.7, degreesToLine) : 0.0;
    color = mix(color * brightness, leadColor.rgb * (1.0 + 2.0 * light), line);
    gl_FragColor = vec4(color, 1.0);
}
