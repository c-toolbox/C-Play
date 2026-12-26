/*{
    "DESCRIPTION": "The spectrum of the sound that the master plays, as bars that stand on the horizon.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Sound"],
    "INPUTS": [
        { "NAME": "spectrum", "TYPE": "audioFFT" },
        { "NAME": "height", "LABEL": "Height (degrees)", "TYPE": "float", "MIN": 5.0, "MAX": 90.0, "DEFAULT": 50.0 },
        { "NAME": "base", "LABEL": "Starts at elevation (degrees)", "TYPE": "float", "MIN": -30.0, "MAX": 60.0, "DEFAULT": 5.0 },
        { "NAME": "repeats", "LABEL": "Times around the dome", "TYPE": "float", "MIN": 1.0, "MAX": 12.0, "DEFAULT": 4.0 },
        { "NAME": "bars", "LABEL": "Bars in each", "TYPE": "float", "MIN": 8.0, "MAX": 96.0, "DEFAULT": 32.0 },
        { "NAME": "gap", "LABEL": "Gap between the bars", "TYPE": "float", "MIN": 0.0, "MAX": 0.9, "DEFAULT": 0.3 },
        { "NAME": "lowColor", "LABEL": "Color at the bottom", "TYPE": "color", "DEFAULT": [0.1, 0.4, 1.0, 1.0] },
        { "NAME": "highColor", "LABEL": "Color at the top", "TYPE": "color", "DEFAULT": [1.0, 0.25, 0.6, 1.0] }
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

void main() {
    vec3 d = viewDirection();
    float azimuth = degrees(atan(d.x, -d.z));
    float elevation = degrees(asin(clamp(d.y, -1.0, 1.0)));

    // Each repeat goes from low to high and back, so that they meet.
    float count = floor(repeats + 0.5);
    float part = abs(fract(azimuth / 360.0 * count) * 2.0 - 1.0);
    float bar = part * floor(bars + 0.5);
    float start = floor(bar) / floor(bars + 0.5);
    float end = start + 1.0 / floor(bars + 0.5);

    // As the ear hears it: the same distance for each octave from 40 Hz to 14 kHz.
    float from = 40.0 * pow(350.0, start) / 24000.0;
    float to = 40.0 * pow(350.0, end) / 24000.0;
    float loudness = 0.0;
    for (int i = 0; i < 6; ++i)
        loudness = max(loudness, IMG_NORM_PIXEL(spectrum, vec2(mix(from, to, float(i) / 5.0), 0.5)).r);

    float level = (elevation - base) / height;
    float edge = abs(fract(bar) - 0.5) * 2.0;
    float inside = smoothstep(0.0, 0.05, 1.0 - gap - edge) * step(0.0, level) * smoothstep(0.0, 0.02, loudness - level);
    vec4 color = mix(lowColor, highColor, clamp(level, 0.0, 1.0));
    gl_FragColor = vec4(color.rgb, color.a * inside);
}
