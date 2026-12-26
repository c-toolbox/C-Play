/*{
    "DESCRIPTION": "A slowly changing kaleidoscope with its center at the zenith, or anywhere else on the dome.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Abstract"],
    "INPUTS": [
        { "NAME": "segments", "LABEL": "Segments", "TYPE": "long", "MIN": 2, "MAX": 24, "DEFAULT": 8 },
        { "NAME": "center", "LABEL": "Center: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -90.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 90.0] },
        { "NAME": "movement", "LABEL": "Movement", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "turn", "LABEL": "Rotation (degrees per second)", "TYPE": "float", "MIN": -20.0, "MAX": 20.0, "DEFAULT": 1.5 },
        { "NAME": "detail", "LABEL": "Detail", "TYPE": "float", "MIN": 0.5, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "colorShift", "LABEL": "Color", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.0 },
        { "NAME": "colorRange", "LABEL": "Variation of color", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.55 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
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

vec3 palette(float t) {
    return 0.5 + 0.5 * cos(2.0 * PI * (colorRange * t * vec3(1.0, 1.05, 1.1) + vec3(0.62, 0.42, 0.18) + colorShift));
}

vec2 rotate(vec2 p, float angle) {
    return vec2(cos(angle) * p.x - sin(angle) * p.y, sin(angle) * p.x + cos(angle) * p.y);
}

// An angle that grows by about rate radians per second, but by whole turns in a loop.
float cycle(float rate) {
    float whole = max(1.0, floor(abs(rate) * loopSeconds / (2.0 * PI) + 0.5));
    return sign(rate) * whole * 2.0 * PI * fract(TIME / loopSeconds);
}

void main() {
    vec3 d = viewDirection();
    vec3 middle = toDirection(center);
    vec3 right = toDirection(vec2(center.x + 90.0, 0.0));
    vec3 up = cross(right, middle);
    // 0 in the center, 1 at 90 degrees from it.
    float away = acos(clamp(dot(d, middle), -1.0, 1.0)) / (PI * 0.5);
    float angle = atan(dot(d, up), dot(d, right));

    // Mirror the picture into every segment.
    float wedge = 2.0 * PI / float(segments);
    // After a turn by whole segments it looks the same.
    angle += sign(turn) * max(1.0, floor(abs(radians(turn)) * loopSeconds / wedge + 0.5)) * wedge * fract(TIME / loopSeconds);
    angle = abs(mod(angle, wedge) - wedge * 0.5);
    vec2 p = vec2(cos(angle), sin(angle)) * away * 1.7 * detail;

    // Mirror it outwards too, so that it reaches the horizon.
    p = abs(mod(p + 1.0, 2.0) - 1.0);

    float a = cycle(movement * 0.078);
    float b = cycle(movement * 0.066);
    float c = cycle(movement * 0.042);
    float e = cycle(movement * 0.12);
    float tone = 0.9 * sin(c); // of the colors, there and back
    float pixel = 3.4 * detail / RENDERSIZE.y;
    vec3 color = vec3(0.0);
    float scale = 1.0;
    // Fold, move and turn the picture again and again, and draw the shapes of every step.
    for (int i = 0; i < 5; ++i) {
        float n = float(i);
        p = abs(p - vec2(0.42 + 0.16 * sin(a + n), 0.31 + 0.14 * cos(b + n * 1.7)));
        p = rotate(p, 0.55 + 0.35 * sin(c + n * 0.9));
        p *= 1.38;
        scale *= 1.38;
        float ring = abs(length(p) - 0.55 - 0.2 * sin(e + n * 2.1)) / scale;
        float bar = abs(p.x - 0.18 * cos(b + n)) / scale;
        float wide = 0.006 + pixel;
        vec3 tint = palette(n * 0.21 + away * 0.6 + tone);
        color += tint * (exp(-ring * ring / (wide * wide * 3.0)) + 0.014 / (ring + 0.02) * 0.5) * 0.62;
        color += palette(n * 0.17 + 0.4 - away * 0.4) * exp(-bar * bar / (wide * wide)) * 0.35;
    }
    // Broad areas of color between the lines.
    color += palette(length(p) * 0.35 + 2.0 * tone) * 0.10 * (0.6 + 0.4 * sin(length(p) * 3.0 - cycle(movement * 0.36)));
    gl_FragColor = vec4(1.0 - exp(-color * brightness), 1.0);
}
