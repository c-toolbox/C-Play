/*{
    "DESCRIPTION": "Lets the picture sway as if it were seen through water.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Distortion"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "strength", "LABEL": "Height of the waves (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 15.0, "DEFAULT": 2.0 },
        { "NAME": "scale", "LABEL": "Number of waves", "TYPE": "float", "MIN": 1.0, "MAX": 30.0, "DEFAULT": 7.0 },
        { "NAME": "speed", "LABEL": "Speed", "TYPE": "float", "MIN": 0.0, "MAX": 5.0, "DEFAULT": 1.0 },
        { "NAME": "shimmer", "LABEL": "Light in the waves", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.15 }
    ]
}*/

// The middle of a flat picture counts as the zenith, and its bottom as the front.
vec3 viewDirection() {
#ifdef CPLAY
    vec3 d = cplay_direction;
    return cplay_flat ? vec3(d.x, -d.z, d.y) : d;
#else
    vec2 p = (isf_FragNormCoord * 2.0 - 1.0) * vec2(1.0, RENDERSIZE.y / RENDERSIZE.x);
    return normalize(vec3(p.x, 1.0, p.y));
#endif
}

vec4 pictureAt(vec3 d) {
#ifdef CPLAY
    return IMG_NORM_PIXEL(inputImage, cplay_uvAt(cplay_flat ? vec3(d.x, d.z, -d.y) : d));
#else
    vec2 p = d.xz / max(d.y, 0.001);
    return IMG_NORM_PIXEL(inputImage, vec2(p.x, p.y * RENDERSIZE.x / RENDERSIZE.y) * 0.5 + 0.5);
#endif
}

void main() {
    vec3 d = viewDirection();
    float t = TIME * speed;
    vec3 p = d * scale;
    vec3 wave = vec3(sin(p.y * 1.1 + t) + sin(p.z * 1.7 - t * 0.7 + 1.0),
                     sin(p.z * 1.3 - t * 0.9 + 2.0) + sin(p.x * 1.9 + t * 0.6),
                     sin(p.x * 1.2 + t * 0.8 + 4.0) + sin(p.y * 1.6 - t * 1.1 + 3.0)) * 0.5;
    vec4 color = pictureAt(normalize(d + wave * tan(radians(strength))));
    float light = pow(clamp((wave.x + wave.y + wave.z) / 3.0 + 0.5, 0.0, 1.0), 4.0);
    gl_FragColor = vec4(min(color.rgb * (1.0 + shimmer * (4.0 * light - 0.5)), 1.0), color.a);
}
