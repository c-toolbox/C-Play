/*{
    "DESCRIPTION": "A double rainbow in a clearing sky after rain, with the sun low behind the audience. It gets stronger and weaker as the showers drift by.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "direction", "LABEL": "Direction (degrees, 0 is the front)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 0.0 },
        { "NAME": "sunHeight", "LABEL": "Height of the sun (degrees)", "TYPE": "float", "MIN": 0.0, "MAX": 40.0, "DEFAULT": 6.0 },
        { "NAME": "size", "LABEL": "Size (degrees, 42 is the real one)", "TYPE": "float", "MIN": 20.0, "MAX": 80.0, "DEFAULT": 42.0 },
        { "NAME": "width", "LABEL": "Width of the colors", "TYPE": "float", "MIN": 0.5, "MAX": 4.0, "DEFAULT": 1.4 },
        { "NAME": "strength", "LABEL": "Strength", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "second", "LABEL": "Second rainbow", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.6 },
        { "NAME": "showers", "LABEL": "Showers that drift by", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "coverage", "LABEL": "Clouds", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "wind", "LABEL": "Wind", "TYPE": "float", "MIN": 0.0, "MAX": 5.0, "DEFAULT": 1.0 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 1.5, "DEFAULT": 0.8 },
        { "NAME": "groundColor", "LABEL": "Below the horizon", "TYPE": "color", "DEFAULT": [0.04, 0.05, 0.05, 1.0] },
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

// A way through the noise at about this speed per second, which ends where it began.
vec2 circle(float speed) {
    float angle = 2.0 * PI * fract(TIME / loopSeconds);
    return speed * loopSeconds / (2.0 * PI) * vec2(sin(angle), 1.0 - cos(angle));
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

// Billows that drift by wind and change, both per second. Two skies, the second a loop behind the
// first: the first one fades into the second, which at the end is where the first one began.
float drifting(vec2 p, vec2 wind, float change, int sizes) {
    float phase = fract(TIME / loopSeconds);
    vec3 way = vec3(-wind, change) * loopSeconds;
    float fade = smoothstep(0.0, 1.0, phase);
    float first = billows(vec3(p, 0.4) + way * phase, sizes) - 0.5;
    float second = billows(vec3(p, 0.4) + way * (phase - 1.0), sizes) - 0.5;
    // A plain mix would have less contrast halfway.
    return 0.5 + mix(first, second, fade) / sqrt(fade * fade + (1.0 - fade) * (1.0 - fade));
}

// The colors of a rainbow: red at 0, violet at 1, dark outside.
vec3 spectrum(float x) {
    vec3 y = (vec3(x) - vec3(0.16, 0.47, 0.80)) / vec3(0.20, 0.19, 0.19);
    vec3 color = exp(-y * y);
    // Orange and yellow between red and green, and some red in the violet.
    color.r += 0.28 * exp(-pow((x - 0.95) / 0.13, 2.0)) + 0.25 * exp(-pow((x - 0.36) / 0.12, 2.0));
    return color;
}

void main() {
    vec3 d = viewDirection();
    vec3 toSun = toDirection(vec2(direction + 180.0, sunHeight));
    float height = clamp(d.y, 0.0, 1.0);
    float toward = dot(d, toSun);

    // Blue and clear on the side of the sun, gray with rain on the other side.
    float rain = smoothstep(0.55, -0.75, toward);
    vec3 zenith = mix(vec3(0.12, 0.28, 0.58), vec3(0.17, 0.22, 0.31), rain);
    vec3 horizon = mix(vec3(0.85, 0.72, 0.52), vec3(0.42, 0.45, 0.48), rain);
    vec3 sky = mix(horizon, zenith, pow(height, 0.5));
    sky += vec3(1.0, 0.8, 0.5) * (0.35 * exp((toward - 1.0) * 6.0) + 1.0 * exp((toward - 1.0) * 700.0));

    vec2 p = d.xz / (height + 0.18);
    float azimuth = radians(direction + 70.0);
    vec2 blow = vec2(sin(azimuth), -cos(azimuth)) * wind * 0.02;
    float billow = drifting(p, blow, 0.014, 6);
    float level = mix(0.80, 0.22, coverage) - 0.06 * rain;
    float cloud = smoothstep(level, level + 0.32, billow) * smoothstep(0.0, 0.22, height);
    // Lit by the low sun from the side.
    float shade = clamp((billow - level) * 1.9, 0.0, 1.0);
    vec3 lit = mix(vec3(1.05, 0.93, 0.78), vec3(0.62, 0.62, 0.66), rain);
    vec3 dark = mix(vec3(0.45, 0.46, 0.55), vec3(0.20, 0.23, 0.30), rain);
    vec3 color = mix(sky, mix(lit, dark, shade), cloud * 0.9);

    // The rain is not the same everywhere, and it moves.
    vec2 way = circle(0.10 * wind + 0.02);
    float shower = noise(vec3(d.xz * 1.7 + way, way.y * 0.6 + 3.0)) * 0.65 + noise(vec3(d.xz * 4.0 - way.yx * 1.3 + 9.0, d.y * 2.0)) * 0.35;
    float drops = mix(1.0, smoothstep(0.22, 0.66, shower), showers) * smoothstep(-0.02, 0.06, d.y);

    // The angle from the point opposite the sun, as if the bow had its real size.
    float angle = degrees(acos(clamp(-toward, -1.0, 1.0))) * 42.0 / size;
    float wide = 2.0 * width;
    float power = strength * drops;
    vec3 bow = spectrum((42.4 - angle) / wide) * 0.62;
    // Faint repeated colors inside the first bow.
    bow += spectrum((42.4 - wide * 1.12 - angle) / (wide * 0.34)) * vec3(0.05, 0.08, 0.10);
    bow += spectrum((angle - 50.4) / (wide * 1.7)) * 0.26 * second;
    // Brighter inside the first bow, and a dark band between the two.
    float inside = smoothstep(42.4, 42.4 - wide * 1.6, angle);
    float outside = smoothstep(50.4, 50.4 + wide * 2.0, angle);
    color *= 1.0 - 0.16 * min(strength, 1.0) * drops * (1.0 - inside) * (1.0 - outside) * smoothstep(80.0, 60.0, angle);
    color += vec3(0.13, 0.135, 0.14) * inside * power * (0.6 + 0.4 * angle / 42.0);
    color += bow * power * (1.0 - 0.45 * cloud);
    color = mix(groundColor.rgb, color * brightness, smoothstep(-0.012, 0.012, d.y));
    // A little grain hides the steps between colors on projectors.
    color += (random(vec3(floor(isf_FragNormCoord * RENDERSIZE), 1.0)) - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
