/*{
    "DESCRIPTION": "Lines of azimuth and elevation, to check where a picture lands on the dome. Green is the front, red the right, blue the left and yellow the back.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Test pattern", "Dome"],
    "INPUTS": [
        { "NAME": "step", "LABEL": "Degrees between lines", "TYPE": "long", "VALUES": [5, 10, 15, 30], "LABELS": ["5", "10", "15", "30"], "DEFAULT": 15 },
        { "NAME": "lineWidth", "LABEL": "Line width (degrees)", "TYPE": "float", "MIN": 0.05, "MAX": 2.0, "DEFAULT": 0.3 },
        { "NAME": "lineColor", "LABEL": "Lines", "TYPE": "color", "DEFAULT": [0.6, 0.6, 0.6, 1.0] },
        { "NAME": "sweep", "LABEL": "Sweeping line", "TYPE": "bool", "DEFAULT": true },
        { "NAME": "transparent", "LABEL": "Transparent background", "TYPE": "bool", "DEFAULT": false }
    ]
}*/

vec3 viewDirection() {
#ifdef CPLAY
    return cplay_direction;
#else
    vec2 p = (isf_FragNormCoord * 2.0 - 1.0) * vec2(RENDERSIZE.x / RENDERSIZE.y, 1.0);
    return normalize(vec3(p, -1.5));
#endif
}

// 1 on the line, 0 away from it. All in degrees.
float line(float distance, float width) {
    float pixel = 180.0 / RENDERSIZE.y;
    return 1.0 - smoothstep(width * 0.5, width * 0.5 + pixel, abs(distance));
}

// Distance from an angle to the nearest multiple of another one.
float toMultiple(float angle, float multiple) {
    return abs(mod(angle + multiple * 0.5, multiple) - multiple * 0.5);
}

void main() {
    vec3 d = viewDirection();
    float azimuth = degrees(atan(d.x, -d.z)); // 0 in front, to the right positive
    float elevation = degrees(asin(clamp(d.y, -1.0, 1.0)));
    float shrink = cos(radians(elevation)); // meridians get closer towards the zenith
    float spacing = float(step);

    vec4 color = vec4(0.0, 0.0, 0.0, transparent ? 0.0 : 1.0);
    float grid = line(toMultiple(elevation, spacing), lineWidth);
    // Fewer meridians near the zenith.
    float meridians = elevation > 75.0 ? 90.0 : (elevation > 45.0 ? max(spacing, 30.0) : spacing);
    grid = max(grid, line(toMultiple(azimuth, meridians) * shrink, lineWidth));
    color = mix(color, vec4(lineColor.rgb, 1.0), grid * lineColor.a);

    vec3 side = abs(azimuth) < 45.0 ? vec3(0.1, 1.0, 0.2)
              : (abs(azimuth) > 135.0 ? vec3(1.0, 0.9, 0.1) : (azimuth > 0.0 ? vec3(1.0, 0.15, 0.1) : vec3(0.2, 0.4, 1.0)));
    color = mix(color, vec4(side, 1.0), line(toMultiple(azimuth, 90.0) * shrink, lineWidth * 3.0));
    color = mix(color, vec4(1.0), line(elevation, lineWidth * 3.0)); // the horizon

    if (sweep) {
        float behind = mod(TIME * 30.0 - azimuth, 360.0);
        color = mix(color, vec4(1.0), 0.5 * exp(-behind / 8.0));
    }
    gl_FragColor = color;
}
