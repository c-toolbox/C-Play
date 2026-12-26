/*{
    "DESCRIPTION": "Disturbs the picture as on a broken screen. Let Disturbance follow the beat to do it in time.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Glitch", "Sound"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "amount", "LABEL": "Disturbance", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.35 },
        { "NAME": "shift", "LABEL": "Shift (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 60.0, "DEFAULT": 15.0 },
        { "NAME": "bands", "LABEL": "Bands", "TYPE": "float", "MIN": 4.0, "MAX": 120.0, "DEFAULT": 30.0 },
        { "NAME": "split", "LABEL": "Split the colors (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 10.0, "DEFAULT": 1.5 },
        { "NAME": "rate", "LABEL": "Changes per second", "TYPE": "float", "MIN": 1.0, "MAX": 30.0, "DEFAULT": 10.0 }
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

float hash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

vec3 shifted(vec3 d, float angle) {
#ifdef CPLAY
    if (!cplay_flat)
        return vec3(d.x * cos(angle) - d.z * sin(angle), d.y, d.x * sin(angle) + d.z * cos(angle));
#endif
    return normalize(vec3(d.x / d.y + angle, 1.0, d.z / d.y));
}

void main() {
    vec3 d = viewDirection();
    // From the top to the bottom.
    float height = d.z / max(d.y, 0.001) * 0.5 + 0.5;
#ifdef CPLAY
    if (!cplay_flat)
        height = asin(clamp(d.y, -1.0, 1.0)) / 1.5707963;
#endif
    float now = floor(TIME * rate);
    float band = floor(height * bands);
    float block = floor(height * bands * 0.2);
    float moved = step(1.0 - amount * 0.7, hash(vec2(band, now))) * (hash(vec2(band, now + 0.5)) * 2.0 - 1.0);
    moved += step(1.0 - amount * 0.4, hash(vec2(block + 0.3, now))) * (hash(vec2(block + 0.7, now)) * 2.0 - 1.0);
    float angle = radians(shift) * moved * amount;
    float apart = radians(split) * amount * (0.4 + abs(moved));
    vec4 color = pictureAt(shifted(d, angle));
    color.r = pictureAt(shifted(d, angle + apart)).r;
    color.b = pictureAt(shifted(d, angle - apart)).b;
    color.rgb *= 1.0 - 0.25 * amount * step(0.5, fract(height * bands * 4.0));
    gl_FragColor = color;
}
