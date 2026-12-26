/*{
    "DESCRIPTION": "Test pictures for projectors: steps and ramps of gray, colors, and even surfaces for checking the brightness and the blending between projectors.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Test pattern", "Dome"],
    "INPUTS": [
        { "NAME": "picture", "LABEL": "Picture", "TYPE": "long", "VALUES": [0, 1, 2, 3, 4], "LABELS": ["All together", "Gray steps", "Colors", "One color", "One color, changing"], "DEFAULT": 0 },
        { "NAME": "color", "LABEL": "One color", "TYPE": "color", "DEFAULT": [1.0, 1.0, 1.0, 1.0] },
        { "NAME": "level", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 1.0 },
        { "NAME": "steps", "LABEL": "Gray steps", "TYPE": "long", "VALUES": [8, 16, 32], "LABELS": ["8", "16", "32"], "DEFAULT": 16 },
        { "NAME": "seconds", "LABEL": "Seconds for each color", "TYPE": "float", "MIN": 1.0, "MAX": 30.0, "DEFAULT": 5.0 }
    ]
}*/

vec3 viewDirection() {
#ifdef CPLAY
    return cplay_direction;
#else
    vec2 p = (isf_FragNormCoord * 2.0 - 1.0) * vec2(RENDERSIZE.x / RENDERSIZE.y, 1.0);
    return normalize(vec3(p.x, p.y + 0.8, -1.5));
#endif
}

vec3 bar(float i) {
    // White, yellow, cyan, green, magenta, red, blue, black.
    float n = 7.0 - i;
    return vec3(mod(floor(n / 2.0), 2.0), floor(n / 4.0), mod(n, 2.0));
}

void main() {
    vec3 d = viewDirection();
    float height = degrees(asin(clamp(d.y, -1.0, 1.0)));
    float around = atan(d.x, -d.z) / 6.2831853 + 0.5; // 0.5 is the front

    vec3 result;
    if (picture == 3) {
        result = color.rgb;
    } else if (picture == 4) {
        float i = mod(floor(TIME / seconds), 4.0);
        result = i < 0.5 ? vec3(1.0) : (i < 1.5 ? vec3(1.0, 0.0, 0.0) : (i < 2.5 ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0)));
    } else {
        float n = float(steps);
        // From black to white and back, so that there is no step behind the audience.
        float twice = 1.0 - abs(around * 2.0 - 1.0);
        vec3 gray = vec3(min(floor(twice * n), n - 1.0) / (n - 1.0));
        vec3 colors = bar(min(floor(around * 8.0), 7.0));
        if (picture == 1)
            result = gray;
        else if (picture == 2)
            result = colors * (height < 45.0 ? 1.0 : 0.5);
        else if (height < 12.0)
            result = vec3(twice);
        else if (height < 30.0)
            result = gray;
        else if (height < 52.0)
            result = colors;
        else if (height < 70.0)
            result = colors * 0.5;
        else if (height < 80.0)
            // The darkest steps, which show whether black is lifted. All of them should be visible.
            result = vec3(floor(around * 12.0) * 2.0 / 255.0);
        else
            result = vec3(0.5);
    }
    gl_FragColor = vec4(result * level, 1.0);
}
