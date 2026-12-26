/*{
    "DESCRIPTION": "The picture moves and lights up with the sound that the master plays.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Sound"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "zoom", "LABEL": "Zoom with the bass", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.25 },
        { "NAME": "turning", "LABEL": "Turn with the mid (degrees)", "TYPE": "float", "MIN": -90.0, "MAX": 90.0, "DEFAULT": 0.0 },
        { "NAME": "light", "LABEL": "Light on the beat", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 0.5 },
        { "NAME": "split", "LABEL": "Split the colors on the beat (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 10.0, "DEFAULT": 1.0 },
        { "NAME": "quiet", "LABEL": "Brightness when it is quiet", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 1.0 },
        { "NAME": "center", "LABEL": "Center: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, 0.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 90.0] }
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

vec3 centerDirection() {
    float azimuth = radians(center.x);
    float elevation = radians(center.y);
    return vec3(cos(elevation) * sin(azimuth), sin(elevation), -cos(elevation) * cos(azimuth));
}

vec3 turn(vec3 v, vec3 axis, float angle) {
    return v * cos(angle) + cross(axis, v) * sin(angle) + axis * dot(axis, v) * (1.0 - cos(angle));
}

void main() {
    vec3 d = viewDirection();
    vec3 middle = centerDirection();
#ifdef CPLAY
    float level = cplay_sound.x, bass = cplay_sound.y, mid = cplay_sound.z, beat = cplay_beat;
#else
    float level = 1.0, bass = 0.0, mid = 0.0, beat = 0.0;
#endif
    d = turn(d, middle, radians(turning) * mid);
    vec3 axis = cross(middle, d);
    float away = acos(clamp(dot(d, middle), -1.0, 1.0));
    axis = length(axis) > 0.0001 ? normalize(axis) : vec3(0.0);
    vec4 color;
    float inward = away * zoom * bass * 0.5;
    float apart = radians(split) * beat * min(away, 1.0);
    if (axis == vec3(0.0)) {
        color = pictureAt(d);
    } else {
        color = pictureAt(turn(d, axis, -inward));
        color.r = pictureAt(turn(d, axis, -inward - apart)).r;
        color.b = pictureAt(turn(d, axis, -inward + apart)).b;
    }
    color.rgb *= mix(quiet, 1.0, level) * (1.0 + light * beat);
    gl_FragColor = vec4(min(color.rgb, 1.0), color.a);
}
