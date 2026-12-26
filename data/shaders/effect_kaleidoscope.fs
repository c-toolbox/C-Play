/*{
    "DESCRIPTION": "Repeats a slice of the picture around a point, mirrored.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Distortion"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "segments", "LABEL": "Mirrors", "TYPE": "float", "MIN": 2.0, "MAX": 24.0, "DEFAULT": 6.0 },
        { "NAME": "turnSpeed", "LABEL": "Turn (degrees per second)", "TYPE": "float", "MIN": -45.0, "MAX": 45.0, "DEFAULT": 4.0 },
        { "NAME": "slice", "LABEL": "Slice of the picture (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 0.0 },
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

// Two directions across d.
void across(vec3 d, out vec3 right, out vec3 up) {
    right = normalize(cross(d, abs(d.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
    up = cross(right, d);
}

vec3 centerDirection() {
    float azimuth = radians(center.x);
    float elevation = radians(center.y);
    return vec3(cos(elevation) * sin(azimuth), sin(elevation), -cos(elevation) * cos(azimuth));
}

void main() {
    vec3 d = viewDirection();
    vec3 axis = centerDirection();
    vec3 right, up;
    across(axis, right, up);
    vec2 side = vec2(dot(d, right), dot(d, up));
    float part = 3.14159265 / floor(segments + 0.5);
    float turned = radians(turnSpeed) * TIME;
    float angle = atan(side.y, side.x) - turned;
    angle = abs(mod(angle, 2.0 * part) - part) + radians(slice) + turned * 0.5;
    gl_FragColor = pictureAt(normalize(axis * dot(d, axis) + length(side) * (right * cos(angle) + up * sin(angle))));
}
