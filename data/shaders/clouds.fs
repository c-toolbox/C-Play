/*{
    "DESCRIPTION": "Clouds that drift over the whole sky, from a clear day to a red evening. Lower the brightness if the dome gets too light.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "coverage", "LABEL": "Coverage", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "cloudSize", "LABEL": "Cloud size", "TYPE": "float", "MIN": 0.3, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "wind", "LABEL": "Wind", "TYPE": "float", "MIN": 0.0, "MAX": 5.0, "DEFAULT": 1.0 },
        { "NAME": "windDirection", "LABEL": "Wind direction (degrees)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 40.0 },
        { "NAME": "change", "LABEL": "Speed of change", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "sun", "LABEL": "Sun: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -10.0], "MAX": [180.0, 90.0], "DEFAULT": [25.0, 22.0] },
        { "NAME": "evening", "LABEL": "Day to evening", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.2 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 1.5, "DEFAULT": 0.8 },
        { "NAME": "groundColor", "LABEL": "Below the horizon", "TYPE": "color", "DEFAULT": [0.05, 0.06, 0.07, 1.0] },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 180.0 }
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

float random(vec3 p) {
    vec3 q = fract(p * vec3(0.1547, 0.1213, 0.1379));
    q += dot(q, q.yzx + 27.19);
    return fract((q.x + q.y) * q.z * 3.17);
}

float noise(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec2 o = vec2(0.0, 1.0);
    return mix(mix(mix(random(i), random(i + o.yxx), f.x), mix(random(i + o.xyx), random(i + o.yyx), f.x), f.y),
               mix(mix(random(i + o.xxy), random(i + o.yxy), f.x), mix(random(i + o.xyy), random(i + o.yyy), f.x), f.y), f.z);
}

// Noise of several sizes, bent by other noise. The mean is 0.5.
float billows(vec3 q, int sizes) {
    q.xy += (noise(q * 0.7 + 7.0) - 0.5) * 0.9;
    float sum = 0.0;
    float weight = 0.5;
    float total = 0.0;
    for (int i = 0; i < sizes; ++i) {
        sum += weight * noise(q);
        total += weight;
        q = vec3(0.8 * q.x - 0.6 * q.y, 0.6 * q.x + 0.8 * q.y, q.z * 1.25) * vec3(2.07, 2.07, 1.0) + 3.1;
        weight *= 0.5;
    }
    return sum / total;
}

// How much cloud there is above a point of the ground.
float cloud(vec2 p, int sizes) {
    // Two skies drift with the wind, the second a loop behind the first. The first one fades into
    // the second, which at the end of the loop is where the first one began.
    float phase = fract(TIME / loopSeconds);
    float direction = radians(windDirection);
    vec3 way = vec3(-vec2(sin(direction), -cos(direction)) * wind * 0.02 / cloudSize, change * 0.015) * loopSeconds;
    float fade = smoothstep(0.0, 1.0, phase);
    float first = billows(vec3(p, 0.4) + way * phase, sizes) - 0.5;
    float second = billows(vec3(p, 0.4) + way * (phase - 1.0), sizes) - 0.5;
    // A plain mix would have less contrast halfway.
    float sum = 0.5 + mix(first, second, fade) / sqrt(fade * fade + (1.0 - fade) * (1.0 - fade));
    float level = mix(0.76, 0.1, coverage);
    return smoothstep(level, level + 0.3, sum);
}

void main() {
    vec3 d = viewDirection();
    vec3 toSun = toDirection(sun);
    float height = clamp(d.y, 0.0, 1.0);
    float toward = clamp(dot(d, toSun), -1.0, 1.0);

    vec3 zenith = mix(vec3(0.10, 0.27, 0.62), vec3(0.06, 0.09, 0.26), evening);
    vec3 horizon = mix(vec3(0.55, 0.70, 0.86), vec3(0.92, 0.45, 0.22), evening);
    vec3 sunlight = mix(vec3(1.0, 0.97, 0.9), vec3(1.0, 0.55, 0.25), evening);
    // In the evening the color is on the side of the sun.
    horizon = mix(horizon, mix(horizon, zenith * 1.6, 0.75), evening * (0.5 - 0.5 * toward));
    vec3 sky = mix(horizon, zenith, pow(height, mix(0.55, 0.42, evening)));
    sky += sunlight * (0.28 * exp((toward - 1.0) * 9.0) + 0.9 * exp((toward - 1.0) * 900.0));

    if (d.y > 0.0) {
        // A layer of clouds that bends down towards the horizon.
        vec2 p = d.xz / (d.y + 0.16) * 1.25 / cloudSize;
        float amount = cloud(p, 6);
        if (amount > 0.0) {
            // Less cloud towards the sun means that more light gets here.
            vec2 step2 = toSun.xz / (toSun.y + 0.35) * 0.16;
            float shade = cloud(p + step2, 4) * 0.6 + cloud(p + step2 * 2.4, 3) * 0.4;
            vec3 dark = mix(vec3(0.46, 0.52, 0.62), vec3(0.24, 0.18, 0.30), evening);
            vec3 light = mix(vec3(1.25, 1.22, 1.18), vec3(1.2, 0.72, 0.46), evening);
            vec3 color = mix(light, dark, clamp(shade * 0.85 + amount * 0.25 - 0.2, 0.0, 1.0));
            // Thin edges near the sun light up.
            color += sunlight * exp((toward - 1.0) * 12.0) * (1.0 - amount) * 0.9;
            color = mix(horizon, color, smoothstep(0.0, 0.28, d.y));
            sky = mix(sky, color, amount * smoothstep(0.0, 0.1, d.y));
        }
    }
    sky = mix(groundColor.rgb, sky * brightness, smoothstep(-0.012, 0.012, d.y));
    // A little grain hides the steps between colors on projectors.
    sky += (random(vec3(floor(isf_FragNormCoord * RENDERSIZE), 1.0)) - 0.5) / 255.0;
    gl_FragColor = vec4(sky, 1.0);
}
