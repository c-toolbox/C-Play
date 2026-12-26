/*{
    "DESCRIPTION": "Meteors that all come from one point of the sky. Press Fireball for a large one. Has a transparent background, so place it over a starry sky.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Generator", "Dome", "Space"],
    "INPUTS": [
        { "NAME": "fireball", "LABEL": "Fireball", "TYPE": "event" },
        { "NAME": "amount", "LABEL": "Amount", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.5 },
        { "NAME": "radiant", "LABEL": "Where they come from: azimuth and elevation (degrees)", "TYPE": "point2D", "MIN": [-180.0, -90.0], "MAX": [180.0, 90.0], "DEFAULT": [0.0, 55.0] },
        { "NAME": "meteorSpeed", "LABEL": "Speed", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "trail", "LABEL": "Length of the trails", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "width", "LABEL": "Width", "TYPE": "float", "MIN": 0.3, "MAX": 4.0, "DEFAULT": 1.0 },
        { "NAME": "headColor", "LABEL": "Head", "TYPE": "color", "DEFAULT": [1.0, 0.95, 0.85, 1.0] },
        { "NAME": "trailColor", "LABEL": "Trail", "TYPE": "color", "DEFAULT": [0.35, 0.85, 0.75, 1.0] },
        { "NAME": "transparent", "LABEL": "Transparent background", "TYPE": "bool", "DEFAULT": true },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 60.0 }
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

// away and side: from the head of the meteor in degrees, away against its direction.
vec3 meteor(float away, float side, float size, float tail, float glow) {
    float pixel = 180.0 / RENDERSIZE.y;
    float thin = max(size * 0.16, pixel * 0.8);
    float taper = thin * mix(1.0, 0.35, clamp(away / tail, 0.0, 1.0));
    float line = exp(-side * side / (taper * taper)) * exp(-max(away, 0.0) / (tail * 0.4)) * smoothstep(-thin, thin * 0.5, away);
    float r2 = away * away + side * side;
    float head = exp(-r2 / (thin * thin * 3.0)) + 0.22 * size * exp(-r2 / (thin * thin * 60.0));
    return (trailColor.rgb * line * 0.9 + headColor.rgb * (head + line * exp(-max(away, 0.0) / (tail * 0.12)))) * glow;
}

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

void main() {
    vec3 d = viewDirection();
    vec3 origin = toDirection(radiant);
    vec3 right = toDirection(vec2(radiant.x + 90.0, 0.0));
    vec3 up = cross(right, origin);
    // The angle around the point they come from, and the distance to it, are all a meteor needs.
    vec2 flat2 = vec2(dot(d, right), dot(d, up));
    float distanceCos = dot(d, origin);

    vec3 light = vec3(0.0);
    for (int i = 0; i < 14; ++i) {
        float slot = float(i);
        vec3 own = random3(vec3(slot + 2.0, 7.0, 13.0));
        // A whole number of meteors in a loop, each with time to burn out before the next.
        float times = max(1.0, floor(loopSeconds / max(3.0 + 4.0 * own.x, 1.4 / meteorSpeed)));
        float turn = fract(TIME / loopSeconds) * times + own.y;
        float count = again(turn, times);
        float age = fract(turn) * loopSeconds / times;
        vec3 r = random3(vec3(count + 1.0, slot + 17.0, 5.0));
        vec3 s = random3(vec3(slot + 29.0, count + 3.0, 11.0));
        float duration = (0.5 + 0.9 * s.x) / meteorSpeed;
        if (s.z > amount || age > duration)
            continue;
        float angle = r.x * 2.0 * PI;
        vec2 path = vec2(cos(angle), sin(angle));
        // Along the path in degrees, and to the side of it.
        float along = degrees(atan(dot(flat2, path), distanceCos));
        float side = degrees(asin(clamp(dot(flat2, vec2(-path.y, path.x)), -1.0, 1.0)));
        float start = 6.0 + 60.0 * r.y;
        float speed = (18.0 + 0.55 * start) * meteorSpeed; // slower near the point they come from
        float bright = 0.3 + 0.7 * r.z * r.z;
        float life = age / duration;
        light += meteor(start + speed * age - along, side, bright * width, (5.0 + 0.25 * start) * trail,
                        bright * smoothstep(0.0, 0.2, life) * smoothstep(1.0, 0.7, life));
    }

#ifdef CPLAY
    // Seconds since Fireball was pressed, which other ISF hosts do not have.
    float since = cplay_since_fireball;
    float length3 = 3.2 / meteorSpeed;
    if (since < length3 + 3.0) {
        vec3 r = random3(vec3(floor(mod(TIME - since, loopSeconds) * 2.0 + 0.5) + 1.0, 3.0, 19.0));
        // Mostly downwards and to the sides, where people look.
        float angle = -PI * (0.15 + 0.7 * r.x);
        vec2 path = vec2(cos(angle), sin(angle));
        float along = degrees(atan(dot(flat2, path), distanceCos));
        float side = degrees(asin(clamp(dot(flat2, vec2(-path.y, path.x)), -1.0, 1.0)));
        float life = since / length3;
        float head = 4.0 + 62.0 * min(life, 1.0);
        float glow = smoothstep(0.0, 0.25, life) * smoothstep(1.0, 0.85, life);
        light += meteor(head - along, side, 2.6 * width, 26.0 * trail, 1.3 * glow);
        // What it leaves behind glows for a while.
        float left = smoothstep(4.0, 12.0, along) * smoothstep(head, head - 6.0, along);
        light += trailColor.rgb * left * exp(-side * side / (0.12 + 0.35 * since * width)) * 0.35 * smoothstep(length3 + 3.0, 1.0, since);
    }
#endif

    light *= smoothstep(-0.02, 0.04, d.y);
    light = 1.0 - exp(-light * 1.6);
    float alpha = transparent ? max(light.r, max(light.g, light.b)) : 1.0;
    gl_FragColor = vec4(light / max(alpha, 0.001), alpha);
}
