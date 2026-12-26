/*{
    "DESCRIPTION": "The triangles of a geodesic dome, lit up in slow waves. Press Pulse to send a ring of light down from the zenith.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Abstract"],
    "INPUTS": [
        { "NAME": "pulse", "LABEL": "Pulse", "TYPE": "event" },
        { "NAME": "divisions", "LABEL": "Divisions", "TYPE": "long", "MIN": 1, "MAX": 16, "DEFAULT": 6 },
        { "NAME": "lineWidth", "LABEL": "Line width (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 0.35 },
        { "NAME": "lineColor", "LABEL": "Lines", "TYPE": "color", "DEFAULT": [0.25, 0.75, 1.0, 1.0] },
        { "NAME": "lightColor", "LABEL": "Triangles", "TYPE": "color", "DEFAULT": [0.1, 0.45, 1.0, 1.0] },
        { "NAME": "accentColor", "LABEL": "Single triangles", "TYPE": "color", "DEFAULT": [1.0, 0.35, 0.6, 1.0] },
        { "NAME": "lights", "LABEL": "Single triangles that light up", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.25 },
        { "NAME": "movement", "LABEL": "Movement", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "turns", "LABEL": "Turns in a loop", "TYPE": "long", "MIN": -20, "MAX": 20, "DEFAULT": 1 },
        { "NAME": "transparent", "LABEL": "Transparent background", "TYPE": "bool", "DEFAULT": false },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 360.0 }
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

// Corners of an icosahedron with one of them at the zenith.
vec3 corner(int i) {
    if (i == 0)
        return vec3(0.0, 1.0, 0.0);
    if (i == 11)
        return vec3(0.0, -1.0, 0.0);
    bool upper = i < 6;
    float a = float(i - 1) * 2.0 * PI / 5.0 + (upper ? 0.0 : PI / 5.0);
    return vec3(0.894427 * sin(a), upper ? 0.447214 : -0.447214, -0.894427 * cos(a));
}

// A way through the noise at about this speed per second, which ends where it began.
vec2 circle(float speed) {
    float angle = 2.0 * PI * fract(TIME / loopSeconds);
    return speed * loopSeconds / (2.0 * PI) * vec2(sin(angle), 1.0 - cos(angle));
}

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

void main() {
    vec3 view = viewDirection();
    float angle = float(turns) * 2.0 * PI * fract(TIME / loopSeconds);
    vec3 d = vec3(cos(angle) * view.x - sin(angle) * view.z, view.y, sin(angle) * view.x + cos(angle) * view.z);

    // The three nearest corners are those of the triangle this direction is in.
    ivec3 id = ivec3(-1);
    vec3 best = vec3(-2.0);
    for (int i = 0; i < 12; ++i) {
        float near = dot(d, corner(i));
        if (near > best.x) {
            best = vec3(near, best.xy);
            id = ivec3(i, id.xy);
        } else if (near > best.y) {
            best = vec3(best.x, near, best.y);
            id = ivec3(id.x, i, id.y);
        } else if (near > best.z) {
            best.z = near;
            id.z = i;
        }
    }
    // Always in the same order, so that all pixels of the triangle agree.
    if (id.x > id.y) id.xy = id.yx;
    if (id.y > id.z) id.yz = id.zy;
    if (id.x > id.y) id.xy = id.yx;
    vec3 a = corner(id.x);
    vec3 b = corner(id.y);
    vec3 c = corner(id.z);

    // Weights of the corners, and from those the small triangle.
    vec3 w = vec3(dot(d, cross(b, c)), dot(d, cross(c, a)), dot(d, cross(a, b)));
    w /= w.x + w.y + w.z;
    float n = float(divisions);
    vec3 g = clamp(w, 0.0, 0.99999) * n;
    vec3 cell = floor(g);
    vec3 f = fract(g);
    bool pointsUp = f.x + f.y + f.z < 1.5;
    vec3 middleWeights = (cell + (pointsUp ? vec3(1.0 / 3.0) : vec3(2.0 / 3.0))) / n;
    vec3 middle = normalize(a * middleWeights.x + b * middleWeights.y + c * middleWeights.z);
    vec3 key = vec3(cell.x + 17.0 * cell.y + 1.0, cell.z + 17.0 * float(id.x) + (pointsUp ? 0.0 : 211.0), float(id.y) * 13.0 + float(id.z));
    vec3 r = random3(key);

    // Distance to the nearest line in degrees. The flat triangles are larger in the middle of a face.
    float flatten = dot(normalize(a + b + c), d);
    float height = degrees(0.9106) / n * flatten * flatten;
    vec3 e = min(f, 1.0 - f);
    float toLine = min(e.x, min(e.y, e.z)) * height;
    float pixel = 180.0 / RENDERSIZE.y;
    float line = lineWidth > 0.0 ? 1.0 - smoothstep(lineWidth * 0.5 - pixel * 0.5, lineWidth * 0.5 + pixel * 0.5, toLine) : 0.0;
    float glow = lineWidth > 0.0 ? exp(-toLine / (0.6 + lineWidth)) * 0.3 : 0.0;

    vec2 way = circle(movement);
    float wave = noise(middle * 1.6 + vec3(way.y * 0.14, -way.x * 0.14, way.x * 0.05));
    wave = smoothstep(0.35, 0.8, wave) * (0.55 + 0.45 * r.x);
    float inside = smoothstep(0.0, height * 0.32, toLine);
    vec3 light = lightColor.rgb * lightColor.a * wave * (0.25 + 0.45 * inside);

    // Now and then a single triangle lights up and fades away, a whole number of times in a loop.
    float times = max(1.0, floor(movement * loopSeconds / (6.0 + 8.0 * r.y) + 0.5));
    float t = (movement > 0.0 ? times * fract(TIME / loopSeconds) : 0.0) + r.z * 7.0;
    float now = random(vec3(key.xy, again(t, times)));
    if (now < lights) {
        float life = fract(t);
        light += accentColor.rgb * accentColor.a * smoothstep(0.0, 0.15, life) * pow(1.0 - life, 2.0) * (0.35 + 0.65 * inside) * 0.9;
    }

    float power = 0.45 + 0.55 * wave;
#ifdef CPLAY
    // Seconds since Pulse was pressed, which other ISF hosts do not have.
    float reach = cplay_since_pulse * 55.0;
    if (reach < 220.0) {
        float away = degrees(acos(clamp(middle.y, -1.0, 1.0)));
        float front = exp(-pow((away - reach) / 9.0, 2.0)) + 0.35 * smoothstep(reach, reach - 50.0, away) * exp(-(reach - away) / 40.0) * step(away, reach);
        front *= 1.0 - reach / 220.0;
        light += mix(lineColor.rgb, vec3(1.0), 0.4) * front * 0.8;
        power += front;
    }
#endif
    light += lineColor.rgb * lineColor.a * (line + glow) * power;
    light = clamp(light, 0.0, 1.0);
    float alpha = transparent ? max(light.r, max(light.g, light.b)) : 1.0;
    gl_FragColor = vec4(light / max(alpha, 0.001), alpha);
}
