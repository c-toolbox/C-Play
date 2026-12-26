/*{
    "DESCRIPTION": "Snow that falls all around the audience. Has a transparent background, so it can be placed over a photo, a video or a sky.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "amount", "LABEL": "Amount", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.7 },
        { "NAME": "fallSpeed", "LABEL": "Speed", "TYPE": "float", "MIN": 0.0, "MAX": 4.0, "DEFAULT": 1.0 },
        { "NAME": "flakeSize", "LABEL": "Flake size", "TYPE": "float", "MIN": 0.3, "MAX": 4.0, "DEFAULT": 1.0 },
        { "NAME": "wind", "LABEL": "Wind", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.25 },
        { "NAME": "windDirection", "LABEL": "Wind from (degrees, 0 is the front)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": -60.0 },
        { "NAME": "sway", "LABEL": "Sway", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "flakeColor", "LABEL": "Flakes", "TYPE": "color", "DEFAULT": [0.92, 0.96, 1.0, 1.0] },
        { "NAME": "background", "LABEL": "Background", "TYPE": "color", "DEFAULT": [0.02, 0.03, 0.07, 0.0] },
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

// An angle that grows by about rate radians per second, but by whole turns in a loop.
float cycle(float rate) {
    float whole = max(1.0, floor(abs(rate) * loopSeconds / (2.0 * PI) + 0.5));
    return sign(rate) * whole * 2.0 * PI * fract(TIME / loopSeconds);
}

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

void main() {
    vec3 d = viewDirection();
    // Where the flakes come from: straight above, or from the side when it is windy.
    vec3 from = normalize(toDirection(vec2(windDirection, 0.0)) * wind * 1.6 + vec3(0.0, 1.0, 0.0));

    float pixel = PI / RENDERSIZE.y;
    float snow = 0.0;
    // The flakes are on tubes around the line they fall along, one inside the other.
    const float CELLS = 17.0;
    const float LENGTH = 0.5; // of a cell, for a tube with radius 1
    for (int i = 0; i < 26; ++i) {
        float tube = float(i);
        float size = pow(1.15, tube);
        // Each tube leans a little, as gusts of wind do. It also hides the point they come from.
        vec3 axis = normalize(from + 0.42 * (random3(vec3(tube + 3.0, 11.0, 5.0)) - 0.5));
        vec3 right = normalize(cross(axis, vec3(0.31, 0.12, 0.94)));
        vec3 up = cross(right, axis);
        float c = dot(d, axis);
        float s = max(sqrt(max(1.0 - c * c, 0.0)), 0.0001);
        float around = atan(dot(d, up), dot(d, right)) / (2.0 * PI);

        float speed = 0.35 * fallSpeed * (0.8 + 0.4 * fract(tube * 0.618));
        // It falls by a whole number of cells in a loop, and after those the same flakes come again.
        float cells = max(4.0, floor(speed * loopSeconds / (size * LENGTH) + 0.5));
        float fallen = fallSpeed > 0.0 ? cells * fract(TIME / loopSeconds) : 0.0;
        // Each tube starts at another place. Otherwise they would line up in rings once in every loop.
        vec2 g = vec2((around + fract(tube * 0.381)) * CELLS, c / s / LENGTH + fallen + tube * 0.618);
        vec2 cell = vec2(again(g.x, CELLS), again(g.y, cells));
        vec3 r = random3(vec3(cell + 5.0, tube * 7.0 + 2.0));
        if (r.z > amount)
            continue;
        vec3 q = random3(vec3(cell.yx + 23.0, tube * 11.0 + 9.0));
        vec2 move = sway * 0.16 * vec2(sin(cycle(0.5 + 0.7 * q.x) + q.y * 40.0), 0.5 * sin(cycle(0.4 + 0.5 * q.y) + q.x * 40.0));
        vec2 off = (fract(g) - (0.35 + 0.3 * r.xy) - move) * vec2(2.0 * PI / CELLS * s, LENGTH * s * s);
        float near = s / size; // 1 close by, 0 far away
        float wide = 0.017 * flakeSize * near * (0.45 + 0.8 * q.z * q.z);
        float flake = max(wide, pixel * 0.75);
        // Flakes close by are soft, as if out of focus.
        float soft = mix(0.7, 0.95, smoothstep(0.2, 0.9, near));
        float light = smoothstep(flake * (1.0 + soft), flake * (1.0 - soft), length(off));
        light *= mix(0.95, 0.55, near) * (0.55 + 0.45 * q.x) * min(1.0, wide / (pixel * 0.6));
        // Far away the cells get too small for a flake.
        light *= smoothstep(3.0, 14.0, LENGTH * s * s / flake) * smoothstep(0.1, 0.55, s);
        snow = snow + light * (1.0 - snow);
    }
    float alpha = clamp(snow * flakeColor.a, 0.0, 1.0);
    float total = alpha + background.a * (1.0 - alpha);
    gl_FragColor = vec4((flakeColor.rgb * alpha + background.rgb * background.a * (1.0 - alpha)) / max(total, 0.001), total);
}
