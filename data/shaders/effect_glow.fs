/*{
    "DESCRIPTION": "Lets the bright parts of the picture shine.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Glow"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "amount", "LABEL": "Glow", "TYPE": "float", "MIN": 0.0, "MAX": 4.0, "DEFAULT": 1.5 },
        { "NAME": "radius", "LABEL": "Radius (degrees)", "TYPE": "float", "MIN": 0.5, "MAX": 20.0, "DEFAULT": 5.0 },
        { "NAME": "threshold", "LABEL": "Shines from brightness", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.55 },
        { "NAME": "tint", "LABEL": "Color", "TYPE": "color", "DEFAULT": [1.0, 0.95, 0.85, 1.0] }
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
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int i = 0; i < SAMPLES; ++i) {
        vec2 p = discPoint(i, d);
        float weight = exp(-3.0 * dot(p, p));
        vec4 color = pictureAt(normalize(d + (right * p.x + up * p.y) * size));
        float brightness = max(color.r, max(color.g, color.b));
        sum += color.rgb * color.a * smoothstep(threshold, threshold + 0.3, brightness) * weight;
        total += weight;
    }
    vec4 color = IMG_THIS_PIXEL(inputImage);
    vec3 glow = sum / total * amount * tint.rgb;
    // Added as light, so that bright places keep their color.
    gl_FragColor = vec4(1.0 - (1.0 - color.rgb) * exp(-glow), color.a);
}
