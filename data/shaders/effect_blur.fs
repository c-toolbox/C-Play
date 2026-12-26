/*{
    "DESCRIPTION": "Softens the picture, as when it is out of focus.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Blur"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "radius", "LABEL": "Radius (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 15.0, "DEFAULT": 2.0 }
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

const int SAMPLES = 64;

// Point i of a disc that is covered evenly, turned a little different in each place to hide it.
vec2 discPoint(int i, vec3 d) {
    float noise = fract(sin(dot(floor(d * 700.0), vec3(12.9898, 78.233, 37.719))) * 43758.5453);
    float angle = float(i) * 2.39996323 + noise * 6.2831853;
    return sqrt((float(i) + 0.5) / float(SAMPLES)) * vec2(cos(angle), sin(angle));
}

void main() {
    vec3 d = viewDirection();
    vec3 right, up;
    across(d, right, up);
    float size = tan(radians(radius));
    vec4 sum = vec4(0.0);
    float total = 0.0;
    for (int i = 0; i < SAMPLES; ++i) {
        vec2 p = discPoint(i, d);
        float weight = exp(-2.0 * dot(p, p));
        vec4 color = pictureAt(normalize(d + (right * p.x + up * p.y) * size));
        sum += vec4(color.rgb * color.a, color.a) * weight;
        total += weight;
    }
    gl_FragColor = vec4(sum.rgb / max(sum.a, 0.0001), sum.a / total);
}
