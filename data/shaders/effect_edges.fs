/*{
    "DESCRIPTION": "Draws the outlines in the picture as glowing lines.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Stylize"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "width", "LABEL": "Line width (degrees)", "TYPE": "float", "MIN": 0.05, "MAX": 2.0, "DEFAULT": 0.25 },
        { "NAME": "gain", "LABEL": "Line strength", "TYPE": "float", "MIN": 0.0, "MAX": 10.0, "DEFAULT": 3.0 },
        { "NAME": "background", "LABEL": "Picture behind", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.15 },
        { "NAME": "pictureColors", "LABEL": "Lines in the colors of the picture", "TYPE": "bool", "DEFAULT": false },
        { "NAME": "lineColor", "LABEL": "Lines", "TYPE": "color", "DEFAULT": [0.2, 0.9, 1.0, 1.0] }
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

// Two directions across d.
void across(vec3 d, out vec3 right, out vec3 up) {
    right = normalize(cross(d, abs(d.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
    up = cross(right, d);
}

float brightnessAt(vec3 d) {
    return dot(pictureAt(d).rgb, vec3(0.2126, 0.7152, 0.0722));
}

void main() {
    vec3 d = viewDirection();
    vec3 right, up;
    across(d, right, up);
    right *= tan(radians(width));
    up *= tan(radians(width));
    vec2 slope = vec2(0.0);
    for (int i = -1; i <= 1; ++i) {
        float weight = i == 0 ? 2.0 : 1.0;
        slope.x += weight * (brightnessAt(normalize(d + right + float(i) * up)) - brightnessAt(normalize(d - right + float(i) * up)));
        slope.y += weight * (brightnessAt(normalize(d + up + float(i) * right)) - brightnessAt(normalize(d - up + float(i) * right)));
    }
    vec4 image = IMG_THIS_PIXEL(inputImage);
    float line = clamp(length(slope) * 0.25 * gain, 0.0, 1.0);
    vec3 color = pictureColors ? image.rgb / max(max(image.r, max(image.g, image.b)), 0.05) : lineColor.rgb;
    gl_FragColor = vec4(min(image.rgb * background + color * line, 1.0), image.a);
}
