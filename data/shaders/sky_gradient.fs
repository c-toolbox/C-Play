/*{
    "DESCRIPTION": "A calm sky from the horizon to the zenith, with a glow like a sunset in one direction. A light background for other layers.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Nature"],
    "INPUTS": [
        { "NAME": "zenithColor", "LABEL": "Zenith", "TYPE": "color", "DEFAULT": [0.02, 0.05, 0.16, 1.0] },
        { "NAME": "horizonColor", "LABEL": "Horizon", "TYPE": "color", "DEFAULT": [0.16, 0.22, 0.42, 1.0] },
        { "NAME": "groundColor", "LABEL": "Below the horizon", "TYPE": "color", "DEFAULT": [0.02, 0.02, 0.03, 1.0] },
        { "NAME": "curve", "LABEL": "Height of the horizon color", "TYPE": "float", "MIN": 0.1, "MAX": 3.0, "DEFAULT": 0.6 },
        { "NAME": "glowColor", "LABEL": "Glow", "TYPE": "color", "DEFAULT": [1.0, 0.42, 0.12, 1.0] },
        { "NAME": "glowStrength", "LABEL": "Glow strength", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 0.8 },
        { "NAME": "glowDirection", "LABEL": "Glow direction (degrees, 0 is the front)", "TYPE": "float", "MIN": -180.0, "MAX": 180.0, "DEFAULT": 0.0 },
        { "NAME": "glowSize", "LABEL": "Glow size", "TYPE": "float", "MIN": 0.1, "MAX": 2.0, "DEFAULT": 0.7 },
        { "NAME": "breathing", "LABEL": "Slow change", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.2 },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 20.0 }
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

void main() {
    vec3 d = viewDirection();
    float height = clamp(d.y, 0.0, 1.0);
    vec3 color = mix(horizonColor.rgb, zenithColor.rgb, pow(height, curve));

    float azimuth = radians(glowDirection);
    vec2 ahead = vec2(sin(azimuth), -cos(azimuth));
    float side = length(d.xz) > 0.0 ? dot(normalize(d.xz), ahead) : 0.0;
    float change = 1.0 + breathing * 0.4 * sin(2.0 * PI * fract(TIME / loopSeconds));
    float size = glowSize * change;
    float glow = exp(-height * height / (0.12 * size * size)) * exp((side - 1.0) / (0.6 * size * size));
    color += glowColor.rgb * glow * glowStrength * change;

    color = mix(groundColor.rgb, color, smoothstep(-0.02, 0.02, d.y));
    // A little grain hides the steps between colors on projectors.
    color += (random(floor(isf_FragNormCoord * RENDERSIZE) + 0.5) - 0.5) / 255.0;
    gl_FragColor = vec4(color, 1.0);
}
