/*{
    "DESCRIPTION": "Rain on a dome of glass, with the picture outside. Every drop shows the picture upside down, as real ones do. Large drops run down and leave a clear track in the wet glass.",
    "CREDIT": "C-Play",
    "ISFVSN": "2",
    "CATEGORIES": ["Filter", "Dome", "Water"],
    "INPUTS": [
        { "NAME": "inputImage", "TYPE": "image" },
        { "NAME": "rain", "LABEL": "Rain", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.55 },
        { "NAME": "dropSize", "LABEL": "Size of the drops", "TYPE": "float", "MIN": 0.4, "MAX": 3.0, "DEFAULT": 1.25 },
        { "NAME": "runSpeed", "LABEL": "Speed of the drops that run", "TYPE": "float", "MIN": 0.2, "MAX": 3.0, "DEFAULT": 1.0 },
        { "NAME": "wetness", "LABEL": "How much the wet glass blurs", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 0.7 },
        { "NAME": "light", "LABEL": "Light in the drops", "TYPE": "float", "MIN": 0.0, "MAX": 2.0, "DEFAULT": 1.0 },
        { "NAME": "darken", "LABEL": "Darken the picture", "TYPE": "float", "MIN": 0.0, "MAX": 1.0, "DEFAULT": 0.15 },
        { "NAME": "loopSeconds", "LABEL": "Loop (seconds)", "TYPE": "float", "MIN": 10.0, "MAX": 900.0, "DEFAULT": 90.0 }
    ]
}*/

const float PI = 3.14159265;

// Up is up here, also in a flat picture, so that the drops run down.
vec3 viewDirection() {
#ifdef CPLAY
    return cplay_direction;
#else
    vec2 p = (isf_FragNormCoord * 2.0 - 1.0) * vec2(RENDERSIZE.x / RENDERSIZE.y, 1.0);
    return normalize(vec3(p, -1.5));
#endif
}

vec4 pictureAt(vec3 d) {
#ifdef CPLAY
    return IMG_NORM_PIXEL(inputImage, cplay_uvAt(d));
#else
    vec2 p = 1.5 * d.xy / max(-d.z, 0.001);
    return IMG_NORM_PIXEL(inputImage, vec2(p.x * RENDERSIZE.y / RENDERSIZE.x, p.y) * 0.5 + 0.5);
#endif
}

// The number of a cell when the same cells come again after count of them. Halfway into the cell,
// as the graphics card may round mod(count, count) to count.
float again(float cell, float count) {
    return floor(mod(floor(cell) + 0.5, count));
}

vec3 random3(vec3 p) {
    vec3 q = fract(p * vec3(0.1547, 0.1213, 0.1379));
    q += dot(q, q.yzx + 27.19);
    return fract(vec3(q.x * q.y, q.y * q.z, q.z * q.x) * vec3(7.31, 5.77, 9.13));
}

const float LANES = 96.0;

// A drop, if it covers more than the ones before. away: degrees from its middle, to the right and up.
// drop: how far away the picture in it comes from in degrees, how much it covers, its height.
void addDrop(vec2 away, float size, float tall, float soft, inout vec4 drop) {
    float upper = clamp(away.y / (size * tall), 0.0, 1.0);
    vec2 q = vec2(away.x / (size * (1.0 - 0.4 * upper * (tall - 1.0))), away.y > 0.0 ? away.y / (size * tall) : away.y / size);
    float r2 = dot(q, q);
    float cover = smoothstep(1.0 + soft / size, 1.0 - soft / size, sqrt(r2));
    if (cover <= drop.z)
        return;
    // It bends the light more and more toward its edge, and so turns the picture upside down.
    drop = vec4(-away - q * (9.0 + 34.0 * r2), cover, r2);
}

// The drop that runs down in a lane. away: from it to this place in degrees, to the right and up.
// size: 0 if there is none. start: the elevation it comes from. run: for how long it has been running.
void runner(float lane, float place, float elevation, out vec2 away, out float size, out float start, out float run, out vec3 r) {
    float id = again(lane, LANES);
    vec3 own = random3(vec3(id + 2.0, 7.0, 13.0));
    float times = max(1.0, floor(loopSeconds * runSpeed / (9.0 + 12.0 * own.x) + 0.5));
    float turn = fract(TIME / loopSeconds) * times + own.y;
    float seconds = loopSeconds / times * runSpeed;
    float age = fract(turn) * seconds;
    r = random3(vec3(again(turn, times) + 1.0, id + 17.0, 5.0));
    float narrow = max(cos(radians(elevation)), 0.05);
    // It grows at first, and nothing is left of it when the next one comes.
    size = r.z > rain * 1.1 ? 0.0 : min(dropSize * (0.55 + 0.5 * r.x), 3.7 * narrow) * smoothstep(0.0, 0.5, age) * smoothstep(0.0, 1.0, seconds - age);
    run = max(age - 0.18 * seconds, 0.0);
    // It stops and goes, and its track winds a little.
    float gone = 9.0 * (run - 0.42 * (sin(run * 1.9 + 6.0 * r.y) - sin(6.0 * r.y))) * smoothstep(0.0, 1.2, run);
    start = 18.0 + 56.0 * r.y;
    float bend = 0.55 * sin(elevation * 0.16 + 30.0 * r.x) + 0.25 * sin(elevation * 0.43 + 50.0 * r.y);
    away = vec2((place - lane - 0.5) * 360.0 / LANES * narrow - bend * min(narrow * 1.4, 1.0) - (own.z - 0.5) * 1.4 * narrow, elevation - start + gone);
}

// The clear track that it leaves, from 1 behind it to 0 where the glass is wet again.
float trackOf(vec2 away, float size, float toStart, float wider) {
    if (away.y < 0.0 || toStart < 0.0)
        return 0.0;
    return smoothstep(size * 0.7 + wider, size * 0.5 + wider, abs(away.x)) * smoothstep(0.0, size, away.y) * exp(-away.y / 26.0);
}

// How much of a small drop is left: those in the way of a large one are taken along, and come back later.
float leftOf(vec3 middle, float radius) {
    float elevation = degrees(asin(clamp(middle.y, -1.0, 1.0)));
    float place = atan(middle.x, -middle.z) / (2.0 * PI) * LANES;
    float left = 1.0;
    for (int i = -1; i <= 1; ++i) {
        vec2 away; float size; float start; float run; vec3 r;
        runner(floor(place) + float(i), place, elevation, away, size, start, run, r);
        if (size > 0.02)
            left = min(left, 1.0 - smoothstep(0.12, 0.4, trackOf(away, size, start - elevation, radius * 0.7)));
    }
    return left;
}

// Drops that lie still, dry out and come again, one at most in each cell of a grid on the six faces of a cube.
void stillDrops(vec3 d, vec3 right, vec3 up, float layer, float size, float soft, inout vec4 drop) {
    vec3 a = abs(d);
    float face;
    vec2 f;
    if (a.x >= a.y && a.x >= a.z) { f = d.yz / a.x; face = d.x > 0.0 ? 0.0 : 1.0; }
    else if (a.y >= a.z) { f = d.xz / a.y; face = d.y > 0.0 ? 2.0 : 3.0; }
    else { f = d.xy / a.z; face = d.z > 0.0 ? 4.0 : 5.0; }
    float cells = max(2.0, floor(26.5 / size)); // so large that a drop never reaches further than half a cell
    vec2 g = (atan(f) * 2.0 / PI + 0.5) * cells;
    for (int i = 0; i < 4; ++i) {
        vec2 cell = floor(g - 0.5) + vec2(mod(float(i), 2.0), floor(float(i) * 0.5));
        if (min(cell.x, cell.y) < 0.0 || max(cell.x, cell.y) >= cells)
            continue;
        vec3 own = random3(vec3(cell + 3.0, face * 17.0 + layer * 53.0 + 1.0));
        float times = max(1.0, floor(loopSeconds / (7.0 + 14.0 * own.x) + 0.5));
        float turn = fract(TIME / loopSeconds) * times + own.y;
        float age = fract(turn);
        vec3 r = random3(vec3(cell.yx + 41.0, face * 29.0 + layer * 31.0 + again(turn, times) * 7.0));
        if (r.z > rain * 1.4 || age > 0.97)
            continue;
        // It lands in a moment, then dries slowly.
        float now = size * (0.35 + 0.65 * r.x * r.x) * smoothstep(0.0, 0.012, age) * (1.0 - 0.55 * age) * smoothstep(0.97, 0.9, age);
        float inCells = now * cells / 90.0;
        vec2 at = clamp(cell + fract(r.xy * 7.3 + own.zx), vec2(inCells * 1.7), vec2(cells - inCells * 1.7));
        if (now < 0.02 || distance(g, at) > inCells * 1.7)
            continue;
        vec2 m = tan((at / cells * 2.0 - 1.0) * (PI / 4.0));
        vec3 middle = normalize(face < 1.5 ? vec3(face < 0.5 ? 1.0 : -1.0, m) : (face < 3.5 ? vec3(m.x, face < 2.5 ? 1.0 : -1.0, m.y) : vec3(m, face < 4.5 ? 1.0 : -1.0)));
        now *= leftOf(middle, now);
        if (now < 0.02)
            continue;
        vec3 to = degrees(d - middle);
        vec2 away = vec2(dot(to, right), dot(to, up));
        // Not quite round.
        float angle = atan(away.y, away.x + 0.00001);
        addDrop(away / (1.0 + 0.11 * sin(angle * 2.0 + 6.0 * r.y) + 0.06 * sin(angle * 3.0 + 20.0 * r.x)), now, 1.0, soft, drop);
    }
}

void main() {
    vec3 d = viewDirection();
    float elevation = degrees(asin(clamp(d.y, -1.0, 1.0)));
    vec3 right = length(d.xz) > 0.0001 ? normalize(vec3(-d.z, 0.0, d.x)) : vec3(1.0, 0.0, 0.0);
    vec3 up = cross(right, d);
    float soft = max(180.0 / RENDERSIZE.y, 0.02);
    vec4 drop = vec4(0.0);

    // Drops that run down, in lanes around the dome, with small ones that stay behind in their tracks.
    float clean = 0.0;
    float place = atan(d.x, -d.z) / (2.0 * PI) * LANES;
    for (int i = -1; i <= 1; ++i) {
        vec2 away; float size; float start; float run; vec3 r;
        runner(floor(place) + float(i), place, elevation, away, size, start, run, r);
        if (size < 0.02)
            continue;
        addDrop(away, size, 1.0 + 0.55 * smoothstep(0.0, 1.0, run), soft, drop);
        clean = max(clean, trackOf(away, size, start - elevation, 0.0));
        float apart = 1.1 * dropSize;
        float bead = floor(elevation / apart);
        vec3 b = random3(vec3(bead + 90.0, r.x * 90.0, r.y * 90.0));
        float middle = (bead + 0.36 + 0.28 * b.z) * apart;
        float left = size * (0.13 + 0.22 * b.x) * exp(-away.y / 30.0);
        if (b.y > 0.35 && left > 0.02 && middle < start && away.y - elevation + middle > size)
            addDrop(vec2(away.x - 0.25 * size * (b.z - 0.5), elevation - middle), left, 1.15, soft, drop);
    }
    stillDrops(d, right, up, 0.0, 1.05 * dropSize, soft, drop);
    stillDrops(d, right, up, 1.0, 0.66 * dropSize, soft, drop);
    stillDrops(d, right, up, 2.0, 0.4 * dropSize, soft, drop);
    stillDrops(d, right, up, 3.0, 0.27, soft, drop);
    stillDrops(d, right, up, 4.0, 0.19, soft, drop);

    // The picture through the wet glass, less blurred where a drop has just run.
    float blur = radians(0.85) * wetness * (1.0 - 0.92 * clean);
    vec4 color = pictureAt(d) * 2.0;
    for (int i = 0; i < 24; ++i) {
        float a = 2.399963 * float(i);
        float r = blur * sqrt((float(i) + 0.5) / 24.0);
        color += pictureAt(normalize(d + (right * cos(a) + up * sin(a)) * r));
    }
    color /= 26.0;
    color.rgb *= 1.0 - darken;
    if (drop.z > 0.0) {
        vec2 to = tan(clamp(radians(drop.xy), -1.2, 1.2));
        vec3 from = normalize(d + right * to.x + up * to.y);
        // A dome has no picture below the horizon. It mirrors there, as in water.
        if (d.y > 0.0)
            from.y = abs(from.y);
        vec4 inside = pictureAt(normalize(from));
        float r2 = drop.w;
        // Dark at the edge, with a glint at the top and light that gathers at the bottom.
        inside.rgb *= (1.05 - 0.75 * smoothstep(0.45, 1.0, r2)) * (0.75 + 0.35 * light);
        vec2 q = -(drop.xy) / 43.0;
        float glint = exp(-dot(q - vec2(-0.16, 0.3), q - vec2(-0.16, 0.3)) * 60.0) + 0.35 * exp(-dot(q - vec2(0.12, -0.42), q - vec2(0.12, -0.42)) * 26.0);
        vec3 bright = max(inside.rgb, color.rgb);
        inside.rgb += light * glint * (0.12 + 0.75 * bright);
        color = mix(color, inside, drop.z);
    }
    gl_FragColor = vec4(min(color.rgb, 1.0), color.a);
}
