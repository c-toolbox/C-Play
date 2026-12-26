/*{
    "DESCRIPTION": "Soft colors that slowly flow into each other. A calm background while the audience arrives, or behind titles and pictures.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Abstract"],
    "INPUTS": [
        { "NAME": "colorA", "LABEL": "First color", "TYPE": "color", "DEFAULT": [0.02, 0.05, 0.22, 1.0] },
        { "NAME": "colorB", "LABEL": "Second color", "TYPE": "color", "DEFAULT": [0.0, 0.42, 0.52, 1.0] },
        { "NAME": "colorC", "LABEL": "Third color", "TYPE": "color", "DEFAULT": [0.48, 0.1, 0.55, 1.0] },
        { "NAME": "colorD", "LABEL": "Highlights", "TYPE": "color", "DEFAULT": [1.0, 0.52, 0.28, 1.0] },
        { "NAME": "highlights", "LABEL": "Amount of highlights", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.4 },
        { "NAME": "movement", "LABEL": "Movement", "TYPE": "float", "MIN": 0.0, "MAX": 5.0, "DEFAULT": 1.0 },
        { "NAME": "size", "LABEL": "Size", "TYPE": "float", "MIN": 0.3, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "folds", "LABEL": "Folds", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 0.6 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 0.9 },
        { "NAME": "horizonFade", "LABEL": "Fade at the horizon", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.0 },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 120.0 }
    ]
}*/

const float PI = 3.14159265;

vec3 viewDirection() {
#ifdef CPLAY
    return cplay_direction;
#else
    vec2 p = (isf_FragNormCoord * 2.0 - 1.0) * vec2(RENDERSIZE.x / RENDERSIZE.y, 1.0);
    return normalize(vec3(p.x, p.y + 0.8, -1.5));
#endif
}

float random(vec3 p) {
    vec3 q = fract(p * vec3(0.1547, 0.1213, 0.1379));
    q += dot(q, q.yzx + 27.19);
    return fract((q.x + q.y) * q.z * 3.17);
}

float noise(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec2 o = vec2(0.0, 1.0);
    return mix(mix(mix(random(i), random(i + o.yxx), f.x), mix(random(i + o.xyx), random(i + o.yyx), f.x), f.y),
               mix(mix(random(i + o.xxy), random(i + o.yxy), f.x), mix(random(i + o.xyy), random(i + o.yyy), f.x), f.y), f.z);
}

// A way through the noise at about this speed per second, which ends where it began.
vec2 circle(float speed) {
    float angle = 2.0 * PI * fract(TIME / loopSeconds);
    return speed * loopSeconds / (2.0 * PI) * vec2(sin(angle), 1.0 - cos(angle));
}

void main() {
    vec3 d = viewDirection();
    vec2 way = circle(movement * 0.045);
    vec3 p = d * 1.25 / size + vec3(5.0, 3.0, 8.0);
    vec3 push = vec3(noise(p + vec3(way.y, way.x, 0.0)), noise(p + vec3(7.3, way.y, way.x)), noise(p + vec3(-way.x, 4.1, 2.7 + way.y))) - 0.5;
    vec3 q = p + push * 2.4 * folds;
    vec3 push2 = vec3(noise(q * 0.9 + vec3(way.x * 0.7, 1.0, 9.0 - way.y * 0.7)), noise(q * 0.9 + vec3(3.0 + way.y * 0.6, -way.x * 0.6, 4.0)), noise(q * 0.9 + vec3(6.0, 2.0 - way.y * 0.8, way.x * 0.8))) - 0.5;
    q += push2 * 1.7 * folds;

    float a = noise(q + vec3(0.0, way * 0.5));
    float b = noise(q * 0.9 + vec3(11.0, way.yx * -0.4));
    vec3 color = mix(colorA.rgb, colorB.rgb, smoothstep(0.25, 0.75, a));
    color = mix(color, colorC.rgb, smoothstep(0.4, 0.8, b));
    float light = smoothstep(0.55, 0.95, noise(q * 1.1 + vec3(2.0 - way.y * 0.6, 17.0, way.x * 0.6)));
    color = mix(color, colorD.rgb, light * highlights);
    // The folds look like cloth when one side of them is a little lighter.
    color *= 0.82 + 0.55 * clamp(0.5 + push2.x + push.y, 0.0, 1.0);
    color *= mix(1.0, smoothstep(-0.05, 0.5, d.y), horizonFade);
    color *= brightness;
    // A little grain hides the steps between colors on projectors.
    color += (random(vec3(floor(isf_FragNormCoord * RENDERSIZE), 1.0)) - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
