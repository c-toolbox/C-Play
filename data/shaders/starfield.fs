/*{
    "DESCRIPTION": "Stars that twinkle and turn around a pole, like the night sky. Fills a dome or sphere without seams.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Space"],
    "INPUTS": [
        { "NAME": "density", "LABEL": "Density", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "starSize", "LABEL": "Star size", "TYPE": "float", "MIN": 0.5, "MAX": 4.0, "DEFAULT": 1.3 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "twinkle", "LABEL": "Twinkle", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.4 },
        { "NAME": "colorVariation", "LABEL": "Color variation", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "turns", "LABEL": "Turns in a loop", "TYPE": "long", "MIN": -20, "MAX": 20, "DEFAULT": 1 },
        { "NAME": "poleElevation", "LABEL": "Pole elevation (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 90.0, "DEFAULT": 58.0 },
        { "NAME": "background", "LABEL": "Background", "TYPE": "color", "DEFAULT": [0.0, 0.0, 0.01, 1.0] },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 480.0 }
    ]
}*/

const float PI = 3.14159265;

vec3 viewDirection() {
#ifdef CPLAY
    return cplay_direction;
#else
    vec2 p = (isf_FragNormCoord * 2.0 - 1.0) * vec2(RENDERSIZE.x / RENDERSIZE.y, 1.0);
    return normalize(vec3(p, -1.5));
#endif
}

vec3 random3(vec3 p) {
    vec3 q = fract(p * vec3(0.1547, 0.1213, 0.1379));
    q += dot(q, q.yzx + 27.19);
    return fract(vec3(q.x * q.y, q.y * q.z, q.z * q.x) * vec3(7.31, 5.77, 9.13));
}

vec3 rotateAround(vec3 v, vec3 axis, float angle) {
    return v * cos(angle) + cross(axis, v) * sin(angle) + axis * dot(axis, v) * (1.0 - cos(angle));
}

// An angle that grows by about rate radians per second, but by whole turns in a loop.
float cycle(float rate) {
    float whole = max(1.0, floor(abs(rate) * loopSeconds / (2.0 * PI) + 0.5));
    return sign(rate) * whole * 2.0 * PI * fract(TIME / loopSeconds);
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
    if (r.z > density)
        return vec3(0.0);

    float cellAngle = PI * 0.5 / cells;
    vec2 toStar = (fract(g) - (0.2 + 0.6 * r.xy)) * cellAngle;
    float magnitude = 0.15 + 0.85 * pow(s.x, 6.0);
    float size = radius * (0.7 + 0.6 * magnitude);
    float light = magnitude * exp(-dot(toStar, toStar) / (size * size));
    light *= 1.0 - twinkle * (0.5 + 0.5 * sin(cycle(2.0 + 5.0 * s.y) + s.z * 2.0 * PI));
    vec3 tint = mix(vec3(1.0, 0.75, 0.55), vec3(0.65, 0.8, 1.0), s.z);
    return light * mix(vec3(1.0), tint, colorVariation);
}

void main() {
    float elevation = radians(poleElevation);
    vec3 pole = vec3(0.0, sin(elevation), -cos(elevation));
    vec3 d = rotateAround(viewDirection(), pole, float(turns) * 2.0 * PI * fract(TIME / loopSeconds));

    // The smallest star covers about a pixel of a dome of this size, but stays visible in a very large one.
    float radius = starSize * max(PI / RENDERSIZE.y, 0.0012);
    vec3 stars = starLayer(d, 24.0, 0.0, radius * 1.4) * 1.4;
    stars += starLayer(d, 53.0, 1.0, radius);
    stars += starLayer(d, 97.0, 2.0, radius * 0.8) * 0.6;
    stars *= brightness;

    // Stars stay visible over a transparent background.
    float alpha = max(background.a, clamp(max(stars.r, max(stars.g, stars.b)), 0.0, 1.0));
    gl_FragColor = vec4((background.rgb * background.a + stars) / max(alpha, 0.001), alpha);
}
