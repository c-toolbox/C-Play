/*{
    "DESCRIPTION": "Rings that spread from a point of the dome. Press Ripple to send one out.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Abstract"],
    "INPUTS": [
        { "NAME": "ripple", "LABEL": "Ripple", "TYPE": "event" },
        { "NAME": "rippleSpeed", "LABEL": "Ripple speed (degrees per second)", "TYPE": "float", "MIN": 5.0, "MAX": 180.0, "DEFAULT": 45.0 },
        { "NAME": "continuous", "LABEL": "Continuous rings", "TYPE": "bool", "DEFAULT": true },
        { "NAME": "spacing", "LABEL": "Distance between rings (degrees)", "TYPE": "float", "MIN": 3.0, "MAX": 60.0, "DEFAULT": 18.0 },
        { "NAME": "ringSpeed", "LABEL": "Ring speed (degrees per second)", "TYPE": "float", "MIN": -60.0, "MAX": 60.0, "DEFAULT": 8.0 },
        { "NAME": "ringWidth", "LABEL": "Ring width (degrees)", "TYPE": "float", "MIN": 0.2, "MAX": 10.0, "DEFAULT": 1.5 },
        { "NAME": "center", "LABEL": "Center: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -90.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 30.0] },
        { "NAME": "ringColor", "LABEL": "Rings", "TYPE": "color", "DEFAULT": [0.2, 0.55, 1.0, 1.0] },
        { "NAME": "rippleColor", "LABEL": "Ripple color", "TYPE": "color", "DEFAULT": [1.0, 0.85, 0.5, 1.0] },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 18.0 }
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

float ring(float offset, float width) {
    return exp(-offset * offset / (width * width));
}

void main() {
    float azimuth = radians(center.x);
    float elevation = radians(center.y);
    vec3 origin = vec3(cos(elevation) * sin(azimuth), sin(elevation), -cos(elevation) * cos(azimuth));
    float away = degrees(acos(clamp(dot(viewDirection(), origin), -1.0, 1.0)));

    float rings = 0.0;
    if (continuous) {
        // A whole number of rings in a loop.
        float passing = sign(ringSpeed) * max(1.0, floor(abs(ringSpeed) * loopSeconds / spacing + 0.5));
        float offset = mod(away - passing * spacing * fract(TIME / loopSeconds), spacing);
        rings = ring(min(offset, spacing - offset), ringWidth) * exp(-away / 90.0);
    }

    float front = 0.0;
#ifdef CPLAY
    // Seconds since Ripple was pressed, which other ISF hosts do not have.
    float reach = cplay_since_ripple * rippleSpeed;
    if (reach < 200.0)
        front = ring(away - reach, ringWidth * 2.0) * (1.0 - reach / 200.0);
#endif

    float alpha = clamp(rings * ringColor.a + front * rippleColor.a, 0.0, 1.0);
    vec3 color = ringColor.rgb * rings * ringColor.a + rippleColor.rgb * front * rippleColor.a;
    gl_FragColor = vec4(color / max(alpha, 0.001), alpha);
}
