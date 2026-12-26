/*{
    "DESCRIPTION": "A flight through a glowing tunnel, towards the zenith or any other point of the dome.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Abstract"],
    "INPUTS": [
        { "NAME": "travelSpeed", "LABEL": "Speed", "TYPE": "float", "MIN": -3.0, "MAX": 3.0, "DEFAULT": 0.6 },
        { "NAME": "twist", "LABEL": "Twist", "TYPE": "float", "MIN": -2.0, "MAX": 2.0, "DEFAULT": 0.5 },
        { "NAME": "turns", "LABEL": "Turns in a loop", "TYPE": "long", "MIN": -20, "MAX": 20, "DEFAULT": 1 },
        { "NAME": "end", "LABEL": "End of the tunnel: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -90.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 60.0] },
        { "NAME": "rings", "LABEL": "Rings", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.35 },
        { "NAME": "wallColor", "LABEL": "Wall", "TYPE": "color", "DEFAULT": [0.12, 0.25, 0.85, 1.0] },
        { "NAME": "glowColor", "LABEL": "Glow", "TYPE": "color", "DEFAULT": [0.85, 0.3, 0.9, 1.0] },
        { "NAME": "endColor", "LABEL": "Light at the end", "TYPE": "color", "DEFAULT": [0.8, 0.92, 1.0, 1.0] },
        { "NAME": "brightness", "LABEL": "Brightness", "TYPE": "float", "MIN": 0.0, "MAX": 3.0, "DEFAULT": 1.0 },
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

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

// The same grid of noise again after a number of cells along z.
float noise(vec3 p, float cells) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec3 a = vec3(i.xy, again(i.z, cells));
    vec3 b = vec3(i.xy, again(i.z + 1.0, cells));
    vec2 o = vec2(0.0, 1.0);
    return mix(mix(mix(random(a), random(a + o.yxx), f.x), mix(random(a + o.xyx), random(a + o.yyx), f.x), f.y),
               mix(mix(random(b), random(b + o.yxx), f.x), mix(random(b + o.xyx), random(b + o.yyx), f.x), f.y), f.z);
}

// Noise in the wall: around the tunnel, and along it. The way in a loop is a whole number of cells.
float wall(vec2 around, float z, float scale, float offset) {
    float way = abs(travelSpeed) * loopSeconds;
    float cells = way > 0.0 ? max(3.0, floor(scale * way + 0.5)) : 4096.0;
    return noise(vec3(around, z * (way > 0.0 ? cells / way : scale) + offset), cells);
}

void main() {
    vec3 d = viewDirection();
    vec3 ahead = toDirection(end);
    vec3 right = toDirection(vec2(end.x + 90.0, 0.0));
    vec3 up = cross(right, ahead);
    float c = dot(d, ahead);
    float s = max(sqrt(max(1.0 - c * c, 0.0)), 0.0001);
    float angle = atan(dot(d, up), dot(d, right));

    // How far along the wall this direction hits it, in units of the radius of the tunnel.
    float along = c / s;
    float phase = fract(TIME / loopSeconds);
    float travelled = travelSpeed * loopSeconds * phase;
    // Far away the wall is squeezed together: use fewer details there.
    float far = max(abs(along), 0.0);
    float z = along + travelled;
    float a = angle + float(turns) * 2.0 * PI * phase + twist * along * 0.5;
    // A circle through the noise instead of an angle, so that it closes without a seam.
    vec2 around = vec2(cos(a), sin(a));

    float push = wall(around * 1.5 + 7.0, z, 0.8, 0.0) - 0.5;
    float broad = wall(around * 1.6 + push, z, 0.55, push * 1.5);
    float fine = wall(around * 4.2 + push * 2.0, z, 1.5, 0.0) * 0.6 + wall(around * 9.0, z, 3.1, push * 3.0) * 0.4;
    float detail = exp(-far * 0.16);
    fine = mix(0.5, fine, detail);

    // Long bright strands in the wall.
    float strand = 1.0 - abs(wall(around * 3.0 + push * 1.3 + 5.0, z, 0.35, 0.0) * 2.0 - 1.0);
    strand = pow(strand, 9.0) * detail;

    vec3 color = wallColor.rgb * (0.10 + 0.9 * broad * fine * 1.6);
    color = mix(color, glowColor.rgb, smoothstep(0.55, 0.85, broad) * 0.55 * fine);
    color += mix(glowColor.rgb, vec3(1.0), 0.35) * strand * 0.75;

    // Two units between the rings, or close to it, so that a whole number of them pass by in a loop.
    float way = abs(travelSpeed) * loopSeconds;
    float spacing = way > 0.0 ? way / max(1.0, floor(way * 0.5 + 0.5)) : 2.0;
    float ring = abs(fract(z / spacing) - 0.5) * 2.0; // 1 on a ring
    float sharp = clamp(3.0 * (1.0 + along * along) / RENDERSIZE.y, 0.0, 1.0);
    color += endColor.rgb * smoothstep(0.93 - sharp, 1.0, ring) * rings * exp(-far * 0.28) * 0.8;

    // Darker behind us, and lost in the light far ahead.
    color *= mix(0.35, 1.0, smoothstep(-1.2, 0.6, along));
    float light = c > 0.0 ? exp(-s * 7.0) : 0.0;
    color = mix(color, endColor.rgb * 0.9, clamp(light * 1.15, 0.0, 1.0)) + endColor.rgb * exp((c - 1.0) * 7.0) * 0.16;
    gl_FragColor = vec4(1.0 - exp(-color * 1.5 * brightness), 1.0);
}
