/*{
    "DESCRIPTION": "A wave that runs through the picture from a point. Press Ripple to send one out, or let the beat do it.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Distortion", "Sound"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "ripple", "LABEL": "Ripple", "TYPE": "event" },
        { "NAME": "strength", "LABEL": "Height of the wave (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 20.0, "DEFAULT": 5.0 },
        { "NAME": "speed", "LABEL": "Speed (degrees per second)", "TYPE": "float", "MIN": 10.0, "MAX": 360.0, "DEFAULT": 90.0 },
        { "NAME": "width", "LABEL": "Width of the wave (degrees)", "TYPE": "float", "MIN": 2.0, "MAX": 60.0, "DEFAULT": 14.0 },
        { "NAME": "light", "LABEL": "Light on the wave", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 0.6 },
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
    vec3 origin = centerDirection();
    float away = degrees(acos(clamp(dot(d, origin), -1.0, 1.0)));
    float wave = 0.0;
#ifdef CPLAY
    // Seconds since Ripple was pressed, which other ISF hosts do not have.
    float front = cplay_since_ripple * speed;
    if (front < 220.0) {
        float offset = (away - front) / width;
        wave = exp(-offset * offset * 4.0) * (1.0 - front / 220.0);
    }
#endif
    vec3 axis = cross(origin, d);
    if (length(axis) > 0.0001)
        d = turn(d, normalize(axis), -radians(strength) * wave);
    vec4 color = pictureAt(d);
    gl_FragColor = vec4(min(color.rgb * (1.0 + light * wave), 1.0), color.a);
}
