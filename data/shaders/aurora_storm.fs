/*{
    "DESCRIPTION": "A strong aurora seen from right below. Its rays cover the sky and meet overhead, and waves of light run through them. Lower the quality if the frame rate suffers.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "lowColor", "LABEL": "Main color", "TYPE": "color", "DEFAULT": [0.1, 1.0, 0.3, 1.0] },
        { "NAME": "highColor", "LABEL": "Upper color", "TYPE": "color", "DEFAULT": [0.95, 0.1, 0.35, 1.0] },
        { "NAME": "fringeColor", "LABEL": "Lower edge", "TYPE": "color", "DEFAULT": [0.75, 0.25, 1.0, 1.0] },
        { "NAME": "intensity", "LABEL": "Intensity", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "coverage", "LABEL": "Coverage", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "rays", "LABEL": "Rays", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.7 },
        { "NAME": "movement", "LABEL": "Movement", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "pulses", "LABEL": "Waves of light", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "meeting", "LABEL": "Where the rays meet: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, 45.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 72.0] },
        { "NAME": "horizon", "LABEL": "Fade at the horizon", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.4 },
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

// From azimuth (0 is the front, to the right positive) and elevation in degrees.
vec3 toDirection(vec2 degreesAzEl) {
    vec2 a = radians(degreesAzEl);
    return vec3(cos(a.y) * sin(a.x), sin(a.y), -cos(a.y) * cos(a.x));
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

// A way through the noise at about this speed per second, which ends where it began.
vec2 circle(float speed) {
    float angle = 2.0 * PI * fract(TIME / loopSeconds);
    return speed * loopSeconds / (2.0 * PI) * vec2(sin(angle), 1.0 - cos(angle));
}

// How much light there is on the ray through this point of the ground. way: from circle().
// blur: 1 where the steps are too long for the thin lines.
float curtain(vec2 p, vec2 way, float blur) {
    vec2 bend = vec2(noise(p * 0.6 + way.yx * 0.10), noise(p * 0.45 + vec2(17.3, 0.0) - way.yx * 0.07));
    float area = smoothstep(0.85 - coverage - 0.3, 0.85 - coverage + 0.3, bend.y);
    if (area <= 0.0)
        return 0.0;
    // Long winding bands with folds in them.
    vec2 q = p + bend * 3.0;
    float band = 1.0 - abs(noise(q * vec2(0.95, 1.55) + way * 0.06) * 2.0 - 1.0);
    // Thin lines across the bands, which become long rays as they are seen from below.
    float fine = noise(q * 5.5 + way * 0.35) * 0.5 + noise(p * 13.0 - way * 0.5) * 0.5;
    fine = mix(0.6, 2.4 * smoothstep(0.30, 0.80, fine), rays * (1.0 - blur));
    return (pow(band, 10.0) + 0.03) * fine * area;
}

void main() {
    vec3 d = viewDirection();
    vec3 light = vec3(0.0);
    if (d.y > 0.01) {
        vec2 way = circle(movement);
        vec3 along = toDirection(meeting);
        vec2 lean = along.xz / along.y;
        // Different for each pixel, so that few steps give grain instead of layers.
        float jitter = random(floor(isf_FragNormCoord * RENDERSIZE) + 0.5);
        vec2 ground = d.xz / (d.y + 0.2) * 1.15;
        float pulse = 1.0;
        if (pulses > 0.0) {
            // Waves that run from the horizon towards the point where the rays meet.
            float far = length(ground - lean) + 1.6 * noise(ground * 0.8 + 9.0);
            float turns = max(1.0, floor(movement * loopSeconds / 7.0 + 0.5));
            float wave = 0.5 + 0.5 * sin(far * 2.6 + 2.0 * PI * turns * fract(TIME / loopSeconds));
            pulse = mix(1.0, 0.35 + 1.5 * wave * wave, pulses);
        }
        float blur = smoothstep(0.10, 0.30, length(ground - lean) * 1.9 / float(quality));
        for (int i = 0; i < quality; ++i) {
            float h = (float(i) + jitter) / float(quality);
            h *= h * 0.6 + 0.4;
            // The view line at this height, followed down along the ray to the ground.
            vec2 p = ground * (1.0 + h * 1.9) - lean * h * 1.9;
            float fade = smoothstep(0.0, 0.09, h) * (exp(-h * 7.0) + 0.24 * exp(-h * 1.5)) * (0.4 + 1.2 * float(i) / float(quality));
            vec3 color = mix(lowColor.rgb, highColor.rgb, smoothstep(0.12, 0.55, h));
            color = mix(fringeColor.rgb, color, smoothstep(0.0, 0.10, h));
            light += curtain(p * 1.5 + 40.0, way, blur) * fade * color;
        }
        light *= pulse * intensity * 27.0 / float(quality);
        light *= smoothstep(0.0, max(horizon, 0.001), d.y);
    }
    light = 1.0 - exp(-light);
    float alpha = transparent ? max(light.r, max(light.g, light.b)) : 1.0;
    gl_FragColor = vec4(light / max(alpha, 0.001), alpha);
}
