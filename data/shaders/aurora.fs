/*{
    "DESCRIPTION": "Curtains of northern lights over the sky. Lower the quality if the frame rate suffers.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "lowColor", "LABEL": "Lower color", "TYPE": "color", "DEFAULT": [0.15, 1.0, 0.45, 1.0] },
        { "NAME": "highColor", "LABEL": "Upper color", "TYPE": "color", "DEFAULT": [0.55, 0.15, 0.85, 1.0] },
        { "NAME": "intensity", "LABEL": "Intensity", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "coverage", "LABEL": "Coverage", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "curtainSize", "LABEL": "Curtain size", "TYPE": "float", "MIN": 0.3, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "movement", "LABEL": "Movement", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "horizon", "LABEL": "Fade at the horizon", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.35 },
        { "NAME": "quality", "LABEL": "Quality", "TYPE": "long", "VALUES": [16, 32, 64], "LABELS": ["Fast", "Normal", "Fine"], "DEFAULT": 32 },
        { "NAME": "transparent", "LABEL": "Transparent background", "TYPE": "bool", "DEFAULT": true },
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

float random(vec2 p) {
    vec2 q = fract(p * vec2(0.1547, 0.1213));
    q += dot(q, q.yx + 27.19);
    return fract(q.x * q.y * 7.31);
}

float noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(random(i), random(i + vec2(1.0, 0.0)), f.x),
               mix(random(i + vec2(0.0, 1.0)), random(i + vec2(1.0, 1.0)), f.x), f.y);
}

// How much light there is above a point of the ground: thin, winding bands. way: from circle().
float curtain(vec2 p, vec2 way) {
    vec2 bend = vec2(noise(p * 0.6 + way.yx * 0.10), noise(p * 0.6 + vec2(17.3, 0.0) - way.yx * 0.08));
    p += bend * 2.2;
    float band = 1.0 - abs(noise(p * 0.9 + way * 0.05) * 2.0 - 1.0);
    float rays = 0.65 + 0.35 * noise(p * 7.0 + way * 0.4);
    float area = smoothstep(1.0 - coverage - 0.25, 1.0 - coverage + 0.25, noise(p * 0.25 - way.yx * 0.028));
    return pow(band, 14.0) * rays * area;
}

// A way through the noise at about this speed per second, which ends where it began.
vec2 circle(float speed) {
    float angle = 2.0 * PI * fract(TIME / loopSeconds);
    return speed * loopSeconds / (2.0 * PI) * vec2(sin(angle), 1.0 - cos(angle));
}

void main() {
    vec3 d = viewDirection();
    vec3 light = vec3(0.0);
    if (d.y > 0.01) {
        vec2 way = circle(movement);
        // Different for each pixel, so that few steps give grain instead of layers.
        float jitter = random(floor(isf_FragNormCoord * RENDERSIZE) + 0.5);
        for (int i = 0; i < quality; ++i) {
            float h = (float(i) + jitter) / float(quality);
            // Where the view direction is at this height above the ground.
            vec2 p = d.xz / (d.y + 0.12) * (1.0 + h * 0.9);
            float fade = smoothstep(0.0, 0.08, h) * exp(-h * 3.2);
            light += curtain(p * 1.6 / curtainSize + 40.0, way) * fade * mix(lowColor.rgb, highColor.rgb, smoothstep(0.1, 0.8, h));
        }
        light *= intensity * 9.0 / float(quality);
        light *= smoothstep(0.0, max(horizon, 0.001), d.y);
    }
    light = 1.0 - exp(-light);
    float alpha = transparent ? max(light.r, max(light.g, light.b)) : 1.0;
    gl_FragColor = vec4(light / max(alpha, 0.001), alpha);
}
