/*{
    "DESCRIPTION": "Twists the picture around a point.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Distortion"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "angle", "LABEL": "Twist (degrees)", "TYPE": "float", "MIN": -720.0, "MAX": 720.0, "DEFAULT": 120.0 },
        { "NAME": "radius", "LABEL": "Radius (degrees)", "TYPE": "float", "MIN": 5.0, "MAX": 180.0, "DEFAULT": 70.0 },
        { "NAME": "sway", "LABEL": "Sway", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.3 },
        { "NAME": "swaySeconds", "LABEL": "Seconds for one sway", "TYPE": "float", "MIN": 1.0, "MAX": 60.0, "DEFAULT": 12.0 },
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
    vec3 axis = centerDirection();
    float away = degrees(acos(clamp(dot(d, axis), -1.0, 1.0)));
    float inside = max(0.0, 1.0 - away / radius);
    float swaying = mix(1.0, sin(6.2831853 * TIME / swaySeconds), sway);
    gl_FragColor = pictureAt(turn(d, axis, radians(angle) * swaying * inside * inside));
}
