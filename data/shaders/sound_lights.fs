/*{
    "DESCRIPTION": "Lights that rise from the horizon with the bass, the mid and the treble of the sound that the master plays, and flash on the beat.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Sound"],
    "INPUTS": [
        { "NAME": "height", "LABEL": "Height (degrees)", "TYPE": "float", "MIN": 5.0, "MAX": 120.0, "DEFAULT": 55.0 },
        { "NAME": "lights", "LABEL": "Lights around the dome", "TYPE": "float", "MIN": 1.0, "MAX": 12.0, "DEFAULT": 3.0 },
        { "NAME": "turnSpeed", "LABEL": "Turn (degrees per second)", "TYPE": "float", "MIN": -60.0, "MAX": 60.0, "DEFAULT": 6.0 },
        { "NAME": "flash", "LABEL": "Flash on the beat", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.4 },
        { "NAME": "bassColor", "LABEL": "Bass", "TYPE": "color", "DEFAULT": [1.0, 0.15, 0.1, 1.0] },
        { "NAME": "midColor", "LABEL": "Mid", "TYPE": "color", "DEFAULT": [0.15, 0.9, 0.4, 1.0] },
        { "NAME": "trebleColor", "LABEL": "Treble", "TYPE": "color", "DEFAULT": [0.25, 0.4, 1.0, 1.0] }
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
    float azimuth = degrees(atan(d.x, -d.z)) + turnSpeed * TIME;
    float elevation = degrees(asin(clamp(d.y, -1.0, 1.0)));
#ifdef CPLAY
    vec3 sound = cplay_sound.yzw;
    float beat = cplay_beat;
#else
    vec3 sound = 0.5 + 0.5 * sin(TIME * vec3(2.0, 3.0, 5.0));
    float beat = 0.0;
#endif
    float count = floor(lights + 0.5);
    vec3 color = vec3(0.0);
    for (int i = 0; i < 3; ++i) {
        // Each light has its own place in every part of the horizon.
        float beside = abs(fract(azimuth / 360.0 * count + float(i) / 3.0) - 0.5) * 2.0;
        float loud = i == 0 ? sound.x : (i == 1 ? sound.y : sound.z);
        vec4 light = i == 0 ? bassColor : (i == 1 ? midColor : trebleColor);
        float reach = max(height * (0.25 + 0.75 * loud), 1.0);
        float up = exp(-pow(max(elevation, 0.0) / reach, 2.0));
        color += light.rgb * light.a * loud * up * smoothstep(0.75, 0.0, beside);
    }
    color *= 1.0 + flash * beat;
    color += flash * beat * 0.35 * exp(-max(elevation, 0.0) / height);
    float alpha = clamp(max(color.r, max(color.g, color.b)), 0.0, 1.0);
    gl_FragColor = vec4(color / max(alpha, 0.001), alpha);
}
