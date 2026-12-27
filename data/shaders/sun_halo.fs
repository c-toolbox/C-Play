/*{
    "DESCRIPTION": "The sun or the moon behind a thin veil of ice crystals, with all the rings and arcs they can make: the halo, sun dogs, the circle around the sky and the colored arc near the zenith.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "sun", "LABEL": "Sun: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, 0.0], "MAX": [180.0, 70.0], "DEFAULT": [0.0, 24.0] },
        { "NAME": "strength", "LABEL": "Strength of the halo", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "dogs", "LABEL": "Sun dogs", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "arcs", "LABEL": "Circle and arcs", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "glitter", "LABEL": "Glitter in the air", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.4 },
        { "NAME": "veil", "LABEL": "Veil of clouds", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "wind", "LABEL": "Wind", "TYPE": "float", "MIN": 0.0, "MAX": 5.0, "DEFAULT": 1.0 },
        { "NAME": "night", "LABEL": "Day to moonlit night", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.0 },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 1.5, "DEFAULT": 0.8 },
        { "NAME": "groundColor", "LABEL": "Below the horizon", "TYPE": "color", "DEFAULT": [0.1, 0.12, 0.15, 1.0] },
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

vec3 random3(vec3 p) {
    vec3 q = fract(p * vec3(0.1547, 0.1213, 0.1379));
    q += dot(q, q.yzx + 27.19);
    return fract(vec3(q.x * q.y, q.y * q.z, q.z * q.x) * vec3(7.31, 5.77, 9.13));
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

// An angle that grows by about rate radians per second, but by whole turns in a loop.
float cycle(float rate) {
    float whole = max(1.0, floor(abs(rate) * loopSeconds / (2.0 * PI) + 0.5));
    return sign(rate) * whole * 2.0 * PI * fract(TIME / loopSeconds);
}

// One star at most in each cell of a grid on the six faces of a cube.
float starLayer(vec3 d, float cells, float layer, float radius) {
    vec3 a = abs(d);
    vec3 f; // position on the face, and which face
    if (a.x >= a.y && a.x >= a.z)
        f = vec3(d.yz / a.x, d.x > 0.0 ? 0.0 : 1.0);
    else if (a.y >= a.z)
        f = vec3(d.xz / a.y, d.y > 0.0 ? 2.0 : 3.0);
    else
        f = vec3(d.xy / a.z, d.z > 0.0 ? 4.0 : 5.0);
    vec2 g = (atan(f.xy) * (4.0 / PI) * 0.5 + 0.5) * cells;
    vec2 cell = floor(g);
    vec3 r = random3(vec3(cell + 3.0, f.z * 17.0 + layer * 53.0 + 1.0));
    vec3 s = random3(vec3(cell.yx + 41.0, f.z * 29.0 + layer * 31.0 + 7.0));
    if (r.z > 0.3)
        return 0.0;
    vec2 toStar = (fract(g) - (0.2 + 0.6 * r.xy)) * PI * 0.5 / cells;
    float magnitude = 0.15 + 0.85 * pow(s.x, 6.0);
    float size = radius * (0.7 + 0.6 * magnitude);
    float light = magnitude * exp(-dot(toStar, toStar) / (size * size));
    return 0.85 * light * (1.0 - 0.4 * (0.5 + 0.5 * sin(cycle(2.0 + 5.0 * s.y) + s.z * 2.0 * PI)));
}

float stars(vec3 d) {
    // The smallest star covers about a pixel of a dome of this size, but stays visible in a very large one.
    float radius = 1.3 * max(PI / RENDERSIZE.y, 0.0012);
    return starLayer(d, 24.0, 0.0, radius * 1.4) * 1.4 + starLayer(d, 53.0, 1.0, radius) + starLayer(d, 97.0, 2.0, radius * 0.8) * 0.6;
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

// Light that is bent by ice: nothing below the edge, bright at it, fading beyond it. The edge is
// first red, then yellow and at last white, as the colors are bent by different angles. In degrees.
vec3 bent(float angle, float edge, float colors, float reach) {
    vec3 x = vec3(angle) - edge - vec3(-1.0, 0.0, 1.0) * colors;
    return smoothstep(-0.45, 0.45, x) * exp(-max(x, 0.0) / reach);
}

void main() {
    vec3 d = viewDirection();
    vec3 toSun = toDirection(sun);
    float height = clamp(d.y, 0.0, 1.0);
    float angle = degrees(acos(clamp(dot(d, toSun), -1.0, 1.0)));

    vec3 zenith = mix(vec3(0.13, 0.28, 0.56), vec3(0.006, 0.012, 0.035), night);
    vec3 horizon = mix(vec3(0.62, 0.70, 0.78), vec3(0.035, 0.05, 0.085), night);
    vec3 light = mix(vec3(1.0, 0.95, 0.86), vec3(0.80, 0.88, 1.0), night);
    float power = mix(1.0, 0.55, night);
    vec3 color = mix(horizon, zenith, pow(height, 0.55));

    // Long thin clouds of ice.
    vec2 p = d.xz / (height + 0.2);
    p = vec2(0.82 * p.x - 0.57 * p.y, (0.57 * p.x + 0.82 * p.y) * 2.6);
    float ice = smoothstep(0.30, 0.72, drifting(p * 0.8, vec2(0.02, 0.008) * wind, 0.008, 5));
    float cloud = veil * (0.35 + 0.65 * ice);
    if (night > 0.0)
        color += stars(d) * night * (1.0 - 0.8 * cloud);
    color = mix(color, light * mix(0.74, 0.10, night), cloud * mix(0.55, 0.8, night) * smoothstep(0.0, 0.15, height));
    // The crystals are not the same everywhere.
    float crystals = mix(0.75, 0.35 + 0.9 * ice, min(veil * 1.6, 1.0)) * power;

    // The sun with its glare. The sky inside the halo is a little darker.
    color *= 1.0 - 0.13 * min(strength, 1.0) * smoothstep(22.0, 20.0, angle) * smoothstep(4.0, 12.0, angle);
    color += light * (1.6 * smoothstep(1.7, 1.2, angle) + 0.75 * exp(-angle / 3.2) + 0.22 * exp(-angle / 14.0)) * mix(1.0, 0.8, night);

    float turn = mod(degrees(atan(d.x, -d.z)) - sun.x + 540.0, 360.0) - 180.0;
    float elevation = degrees(asin(clamp(d.y, -1.0, 1.0)));
    float level = elevation - sun.y;
    float around = abs(turn) * cos(radians(sun.y));

    // The halo at 22 degrees and the faint one at 46.
    color += bent(angle, 21.8, 0.45, 3.4) * light * strength * crystals * 0.40;
    color += bent(angle, 46.0, 0.8, 5.0) * light * strength * crystals * 0.10;
    // A sun dog on each side, with a tail away from the sun.
    float beside = 22.0 / max(pow(cos(radians(sun.y)), 0.35), 0.2);
    vec3 dog = bent(around, beside, 0.55, 3.8);
    color += dog * light * dogs * crystals * (1.25 * exp(-level * level / 1.7) + 0.25 * exp(-level * level / 9.0)) * smoothstep(65.0, 45.0, sun.y);
    // A white circle all around at the height of the sun.
    color += light * arcs * crystals * 0.22 * exp(-level * level / 0.30) * smoothstep(20.0, 24.0, around);
    // The arc that touches the top of the halo, and opens like wings when the sun is low.
    float wings = level - 21.9 - mix(0.020, 0.0, smoothstep(5.0, 60.0, sun.y)) * around * around;
    color += bent(wings, 0.0, 0.40, 1.3) * light * arcs * crystals * 0.75 * exp(-around * around / 210.0);
    // The colored arc around the zenith, only while the sun is below 32 degrees.
    vec3 bend2 = vec3(1.7082, 1.7187, 1.7345) - pow(cos(radians(sun.y)), 2.0);
    if (bend2.b < 1.0) {
        vec3 x = (vec3(elevation) - degrees(asin(sqrt(bend2)))) / 0.62;
        color += exp(-x * x) * arcs * crystals * 0.75 * smoothstep(80.0, 25.0, abs(turn));
    }
    if (glitter > 0.0) {
        // Crystals nearby that flash up as they turn, most of them near the halo.
        float near = 0.25 + exp(-pow((angle - 22.0) / 9.0, 2.0)) + exp(-angle / 10.0);
        float cells = 46.0;
        vec3 a = abs(d);
        vec2 f = a.y > max(a.x, a.z) ? d.xz / a.y : (a.x > a.z ? d.yz / a.x : d.xy / a.z);
        vec2 g = (atan(f) * (2.0 / PI) + 0.5) * cells;
        vec3 r = random3(vec3(floor(g) + 3.0, a.y > max(a.x, a.z) ? 5.0 : (a.x > a.z ? 7.0 + sign(d.x) : 11.0 + sign(d.z))));
        vec2 off = (fract(g) - 0.2 - 0.6 * r.xy) * PI * 0.5 / cells;
        float size = max(PI / RENDERSIZE.y, 0.0014);
        float flash = pow(0.5 + 0.5 * sin(cycle(0.5 + 0.7 * r.z) + r.x * 40.0), 40.0);
        color += light * flash * exp(-dot(off, off) / (size * size)) * near * glitter * 1.6 * power;
    }
    color = mix(groundColor.rgb * mix(1.0, 0.15, night), color * brightness, smoothstep(-0.012, 0.012, d.y));
    color = mix(color, 1.0 - exp(-color * 1.7), 0.5);
    // A little grain hides the steps between colors on projectors.
    color += (random(vec3(floor(isf_FragNormCoord * RENDERSIZE), 1.0)) - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
