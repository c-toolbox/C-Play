/*{
    "DESCRIPTION": "Shows the picture in large tiles.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Stylize"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "size", "LABEL": "Tile size (degrees)", "TYPE": "float", "MIN": 0.2, "MAX": 30.0, "DEFAULT": 4.0 },
        { "NAME": "gap", "LABEL": "Gap between the tiles", "TYPE": "float", "MIN": 0.0, "MAX": 0.5, "DEFAULT": 0.0 }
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

const float PI = 3.14159265;

void main() {
    vec3 d = viewDirection();
    float tile = radians(size);
    vec3 middle;
    vec2 inTile;
#ifdef CPLAY
    bool flatPicture = cplay_flat;
#else
    bool flatPicture = true;
#endif
    if (flatPicture) {
        vec2 p = d.xz / d.y / tile;
        inTile = fract(p);
        p = (floor(p) + 0.5) * tile;
        middle = normalize(vec3(p.x, 1.0, p.y));
    } else {
        // Rings around the zenith, each with a whole number of tiles.
        float polar = acos(clamp(d.y, -1.0, 1.0)) / tile;
        float ring = (floor(polar) + 0.5) * tile;
        float count = max(1.0, floor(2.0 * PI * sin(min(ring, PI)) / tile + 0.5));
        float around = (atan(d.x, -d.z) / (2.0 * PI) + 0.5) * count;
        inTile = fract(vec2(around, polar));
        float azimuth = ((floor(around) + 0.5) / count - 0.5) * 2.0 * PI;
        middle = vec3(sin(ring) * sin(azimuth), cos(ring), -sin(ring) * cos(azimuth));
    }
    vec4 color = pictureAt(middle);
    vec2 border = min(inTile, 1.0 - inTile);
    color.rgb *= step(gap * 0.5, min(border.x, border.y));
    gl_FragColor = color;
}
