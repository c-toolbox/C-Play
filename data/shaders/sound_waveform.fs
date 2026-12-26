/*{
    "DESCRIPTION": "The waveform of the sound that the master plays, as a glowing line around the dome.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Sound"],
    "INPUTS": [
        { "NAME": "waveform", "TYPE": "audio" },
        { "NAME": "elevation", "LABEL": "Elevation (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 90.0, "DEFAULT": 35.0 },
        { "NAME": "height", "LABEL": "Height (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 60.0, "DEFAULT": 25.0 },
        { "NAME": "lineWidth", "LABEL": "Line width (degrees)", "TYPE": "float", "MIN": 0.1, "MAX": 5.0, "DEFAULT": 0.6 },
        { "NAME": "glow", "LABEL": "Glow", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 0.7 },
        { "NAME": "rings", "LABEL": "Rings", "TYPE": "float", "MIN": 1.0, "MAX": 6.0, "DEFAULT": 1.0 },
        { "NAME": "lineColor", "LABEL": "Color", "TYPE": "color", "DEFAULT": [0.3, 1.0, 0.7, 1.0] }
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
    float around = atan(d.x, -d.z) / 3.14159265;
    float at = degrees(asin(clamp(d.y, -1.0, 1.0)));
    // There and back, so that the line meets itself.
    float value = IMG_NORM_PIXEL(waveform, vec2(1.0 - abs(around), 0.5)).r * 2.0 - 1.0;

    float light = 0.0;
    float count = floor(rings + 0.5);
    for (int i = 0; i < 6; ++i) {
        if (float(i) >= count)
            break;
        float ring = elevation + float(i) * (90.0 - elevation) / count;
        float away = abs(at - ring - value * height * 0.5 * (1.0 - float(i) / 8.0)) / lineWidth;
        light += (exp(-away * away) + glow * 0.4 * exp(-away * 0.25)) * (1.0 - float(i) / count * 0.6);
    }
    light = min(light, 1.0);
    gl_FragColor = vec4(mix(lineColor.rgb, vec3(1.0), light * light * 0.5), light * lineColor.a);
}
