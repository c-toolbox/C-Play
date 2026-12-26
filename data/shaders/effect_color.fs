/*{
    "DESCRIPTION": "Brightness, contrast, saturation, hue and tint of the picture.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Color"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "contrast", "LABEL": "Contrast", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "saturation", "LABEL": "Saturation", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "hue", "LABEL": "Hue (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 0.0 },
        { "NAME": "tint", "LABEL": "Tint", "TYPE": "color", "DEFAULT": [1.0, 0.75, 0.45, 1.0] },
        { "NAME": "tintAmount", "LABEL": "Tint amount", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.0 },
        { "NAME": "horizon", "LABEL": "Darken towards the edge", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.0 }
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
    vec4 image = IMG_THIS_PIXEL(inputImage);
    vec3 color = (image.rgb * brightness - 0.5) * contrast + 0.5;

    // Turned around the grey axis.
    float angle = radians(hue);
    vec3 grey = vec3(0.57735);
    color = color * cos(angle) + cross(grey, color) * sin(angle) + grey * dot(grey, color) * (1.0 - cos(angle));

    float luminance = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = mix(vec3(luminance), color, saturation);
    color = mix(color, luminance * tint.rgb * 1.5, tintAmount);
    // From half way up to the horizon, or the edge of a flat picture.
#ifdef CPLAY
    float edge = cplay_flat ? 1.0 : 1.5;
#else
    float edge = 1.0;
#endif
    color *= 1.0 - horizon * smoothstep(edge * 0.45, edge, acos(clamp(viewDirection().y, -1.0, 1.0)));
    gl_FragColor = vec4(clamp(color, 0.0, 1.0), image.a);
}
