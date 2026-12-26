/*{
    "DESCRIPTION": "The letters of north, east, south and west along the horizon, with a scale. Has a transparent background, for use over a sky.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Overlay", "Dome", "Space"],
    "INPUTS": [
        { "NAME": "front", "LABEL": "The front of the dome faces", "TYPE": "long", "VALUES": [0, 90, 180, 270], "LABELS": ["North", "East", "South", "West"], "DEFAULT": 180 },
        { "NAME": "adjust", "LABEL": "Adjustment (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 0.0 },
        { "NAME": "letters", "LABEL": "Letters", "TYPE": "long", "VALUES": [0, 1, 2], "LABELS": ["English: N E S W", "Swedish: N Ö S V", "German: N O S W"], "DEFAULT": 0 },
        { "NAME": "between", "LABEL": "Letters in between", "TYPE": "bool", "DEFAULT": true },
        { "NAME": "scale", "LABEL": "Scale", "TYPE": "bool", "DEFAULT": true },
        { "NAME": "meridian", "LABEL": "Line from north to south", "TYPE": "bool", "DEFAULT": false },
        { "NAME": "letterHeight", "LABEL": "Letter height (degrees)", "TYPE": "float", "MIN": 1.0, "MAX": 15.0, "DEFAULT": 5.0 },
        { "NAME": "elevation", "LABEL": "Elevation (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 60.0, "DEFAULT": 4.0 },
        { "NAME": "letterColor", "LABEL": "Color", "TYPE": "color", "DEFAULT": [1.0, 0.42, 0.22, 1.0] }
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

float segment(vec2 p, vec2 a, vec2 b) {
    vec2 ab = b - a;
    return length(p - a - ab * clamp(dot(p - a, ab) / dot(ab, ab), 0.0, 1.0));
}

// Distance to an oval, good enough close to the line.
float oval(vec2 p, vec2 center, vec2 radius) {
    vec2 q = (p - center) / radius;
    float l = length(q);
    return abs(l - 1.0) * l / max(length(q / radius), 0.0001);
}

// Distance to the lines of a letter that is 1 high and starts at 0. 0: N, 1: E, 2: S, 3: W, 4: V, 5: O, 6: O with dots.
float letter(vec2 p, int which) {
    if (which == 0)
        return min(min(segment(p, vec2(-0.32, 0.0), vec2(-0.32, 1.0)), segment(p, vec2(0.32, 0.0), vec2(0.32, 1.0))), segment(p, vec2(-0.32, 1.0), vec2(0.32, 0.0)));
    if (which == 1)
        return min(min(segment(p, vec2(-0.26, 0.0), vec2(-0.26, 1.0)), segment(p, vec2(-0.26, 1.0), vec2(0.28, 1.0))),
                   min(segment(p, vec2(-0.26, 0.5), vec2(0.2, 0.5)), segment(p, vec2(-0.26, 0.0), vec2(0.28, 0.0))));
    if (which == 2) {
        // Two ovals, each without the part where the letter is open.
        vec2 up = vec2(0.0, 0.75);
        vec2 low = vec2(0.0, 0.25);
        float a = p.x > 0.0 && p.y < 0.75 ? 9.0 : oval(p, up, vec2(0.27, 0.25));
        a = min(a, length(p - vec2(0.27, 0.77)));
        float b = p.x < 0.0 && p.y > 0.25 ? 9.0 : oval(p, low, vec2(0.29, 0.25));
        b = min(b, length(p - vec2(-0.29, 0.23)));
        return min(a, b);
    }
    if (which == 3)
        return min(min(segment(p, vec2(-0.48, 1.0), vec2(-0.25, 0.0)), segment(p, vec2(-0.25, 0.0), vec2(0.0, 0.85))),
                   min(segment(p, vec2(0.0, 0.85), vec2(0.25, 0.0)), segment(p, vec2(0.25, 0.0), vec2(0.48, 1.0))));
    if (which == 4)
        return min(segment(p, vec2(-0.36, 1.0), vec2(0.0, 0.0)), segment(p, vec2(0.0, 0.0), vec2(0.36, 1.0)));
    float o = oval(p, vec2(0.0, 0.5), vec2(0.36, 0.5));
    return which == 5 ? o : min(o, min(length(p - vec2(-0.15, 1.2)), length(p - vec2(0.15, 1.2))) - 0.02);
}

// 0 for a main direction, or the letter for it in the chosen language.
int mainLetter(int quarter) {
    if (quarter == 0)
        return 0;
    if (quarter == 1)
        return letters == 0 ? 1 : (letters == 1 ? 6 : 5);
    if (quarter == 2)
        return 2;
    return letters == 1 ? 4 : 3;
}

float ink(float distance2, float width, float pixel) {
    return 1.0 - smoothstep(width * 0.5 - pixel * 0.6, width * 0.5 + pixel * 0.6, distance2);
}

void main() {
    vec3 d = viewDirection();
    float pixel = 180.0 / RENDERSIZE.y;
    float height = degrees(asin(clamp(d.y, -1.0, 1.0)));
    // The azimuth of the sky: 0 is north, 90 is east.
    float azimuth = mod(degrees(atan(d.x, -d.z)) + float(front) + adjust, 360.0);
    float shrink = cos(radians(height));

    float light = 0.0;
    float eighth = floor(azimuth / 45.0 + 0.5);
    float aside = (azimuth - eighth * 45.0) * shrink;
    int part = int(mod(eighth, 8.0));
    if (part % 2 == 0) {
        vec2 p = vec2(aside, height - elevation) / letterHeight;
        light = ink(letter(p, mainLetter(part / 2)) * letterHeight, letterHeight * 0.13, pixel);
    } else if (between) {
        // North or south first, and smaller.
        float small = letterHeight * 0.55;
        vec2 p = vec2(aside, height - elevation) / small;
        int first = part == 1 || part == 7 ? 0 : 2;
        int second = mainLetter(part < 4 ? 1 : 3);
        float both = min(letter(p + vec2(0.52, 0.0), first), letter(p - vec2(0.52, 0.0), second));
        light = 0.75 * ink(both * small, small * 0.12, pixel);
    }

    if (scale) {
        // Lines every 5 degrees, longer ones every 15, just above the horizon.
        float below = elevation - 1.0;
        float five = abs(mod(azimuth + 2.5, 5.0) - 2.5) * shrink;
        float fifteen = abs(mod(azimuth + 7.5, 15.0) - 7.5) * shrink;
        float top = fifteen < 1.0 ? below : below * 0.55;
        float tick = ink(five, 0.16, pixel) * smoothstep(-pixel, pixel, height) * smoothstep(top + pixel, top - pixel, height);
        light = max(light, 0.7 * tick);
        light = max(light, 0.7 * ink(abs(height), 0.16, pixel));
    }
    if (meridian) {
        float toEast = radians(90.0 - float(front) - adjust);
        float away = degrees(asin(clamp(abs(d.x * sin(toEast) - d.z * cos(toEast)), 0.0, 1.0)));
        light = max(light, 0.5 * ink(away, 0.2, pixel) * smoothstep(elevation + letterHeight * 1.3, elevation + letterHeight * 1.3 + 1.0, height));
    }
    gl_FragColor = vec4(letterColor.rgb, light * letterColor.a);
}
