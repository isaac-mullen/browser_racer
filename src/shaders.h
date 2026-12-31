#pragma once

// Plain coloured triangles: the car, painted lines and the car's shadow.
inline const char* PLAIN_VERTEX = R"(#version 100
attribute vec3 vertexPosition;
attribute vec4 vertexColor;
uniform mat4 mvp;
varying vec4 color;
void main() {
    color = vertexColor;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
})";

inline const char* PLAIN_FRAGMENT = R"(#version 100
precision mediump float;
varying vec4 color;
uniform vec4 colDiffuse;
void main() { gl_FragColor = color * colDiffuse; })";

// What lights the world: the sky, street lamps of one colour on the left of the
// road and another on the right, and a cone of white ahead of the car.
#define LIGHTING R"(
uniform vec3 light;         // from the sky
uniform vec3 left, right;   // from the lamps
uniform vec3 car, nose, wing;   // where it is, and the ways its front and its right side point
vec3 lightAt(float sky, vec2 lamps) { return light * sky + left * min(lamps.x, 1.0) + right * min(lamps.y, 1.0); }
vec3 withBeam(vec3 p, vec3 lit) {
    p -= car;
    float ahead = dot(p, nose), side = abs(dot(p, wing));
    float beam = 0.6 * smoothstep(1.0, 9.0, ahead) * (1.0 - smoothstep(15.0, 62.0, ahead))
        * (1.0 - smoothstep(0.2, 1.0, side / (1.6 + 0.36 * ahead)));
    return mix(lit, max(lit, vec3(1.0, 0.95, 0.85)), beam);
}
)"

// How much of a thing the haze swallows, by its distance in metres.
#define HAZE R"(
uniform vec3 haze;
uniform float depth;    // metres, where two thirds are gone
float hazeAt(float away) { away /= depth; return 1.0 - exp(-away * away); }
)"

// The ground is drawn in blocks of a quarter of a metre, so it turns chunky up
// close like a scaled tile map. Each pattern fades to a flat colour before it
// gets too small to draw steadily.
inline const char* GROUND_VERTEX = R"(#version 100
attribute vec3 vertexPosition;
attribute vec3 vertexNormal;
attribute vec2 vertexTexCoord;
attribute vec4 vertexColor;
uniform mat4 mvp;
varying vec3 spot;      // where it is in the world
varying vec3 normal;    // and which way it faces
varying vec2 road;      // metres right of the centreline, and along it
varying vec4 tag;       // more about it: see tags.h
void main() {
    spot = vertexPosition;
    normal = vertexNormal;
    road = vertexTexCoord;
    tag = vertexColor;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
    // It counts as a little further away than it is, 3 metres in a hundred, so that
    // flat pictures of things standing on it do not sink in.
    gl_Position.z += 0.09;
})";

// Everything the ground can be made of has a small shader of its own, which is a paint()
// between these two pieces. A single one for all of it would be slow: some computers work
// out every part of a shader for every pixel, needed or not. In front of all that goes a line
// that tells whether there is snow.
inline const char *GROUND_BARE = "#version 100\n", *GROUND_SNOW = "#version 100\n#define SNOW\n";
#define GROUND_HEAD R"(
precision highp float;
varying vec3 spot;
varying vec3 normal;
varying vec2 road;
varying vec4 tag;
uniform vec3 eye;
uniform float focal;
uniform float halfWidth;
uniform float clock;    // seconds, for the water
)" LIGHTING HAZE R"(
vec3 c;                 // the colour of the ground
float shine = 0.0;      // how much of it is light of its own
vec2 lamps = vec2(0.0); // how much falls on it from the street lamps on the left and right
float away;             // metres to the eye
float column, row;      // metres of ground that one column and one row of pixels cover here
float shown(float size) { return clamp(2.0 - row / size, 0.0, 1.0); }
float stripe(float x, float size) { return mix(0.5, mod(floor(x / size), 2.0), shown(size)); }

vec3 detail(sampler2D tile, vec2 at, vec3 base) {
    vec4 t = texture2D(tile, at / 16.0);
    return mix(base, t.rgb, step(0.5, t.a) * shown(0.6));
}

// A different number from 0 to 1 for each square.
float chance(vec2 square) { return fract(sin(dot(mod(square, 511.0), vec2(12.9898, 78.233))) * 43758.5453); }

#ifdef SNOW
// Fresh snow, not quite even. What was cleared off a road lies beside that in a bank.
vec3 snow(vec2 at) {
    vec3 c = mix(vec3(0.76, 0.83, 0.97), vec3(0.85, 0.91, 1.03), mix(0.5, step(0.5, chance(floor(at / 2.5))), shown(2.5)));
    float bit = chance(floor(at * vec2(3.0, 2.0)));
    c = mix(c, vec3(1.0, 1.05, 1.12), step(0.92, bit) * shown(0.5));
    return mix(c, vec3(0.64, 0.71, 0.88), step(bit, 0.06) * shown(0.5));
}
vec3 wilds(vec2 at, float grass) {
    float rim = abs(road.x) - halfWidth - 0.8;
    vec3 c = snow(at);
    return tag.b > 0.5 ? c * mix(1.0, abs(rim) < 0.35 ? 0.62 : rim < 1.6 ? 1.12 : 1.0, shown(0.8)) : c;
}
#else
// The floor of the deep woods, or stony ground up in the mountains.
vec3 wilds(vec2 at, float grass) {
    vec3 c = mix(vec3(0.34, 0.35, 0.42), vec3(0.17, 0.27, 0.27), grass);
    c *= mix(1.0, mix(0.8, 1.12, step(0.5, chance(floor(at / 2.5)))), shown(2.5));
    float bit = chance(floor(at * vec2(3.0, 2.0)));
    c = mix(c, mix(vec3(0.5, 0.5, 0.58), vec3(0.28, 0.42, 0.36), grass), step(0.86, bit) * shown(0.5));
    return mix(c, c * 0.6, step(bit, 0.08) * shown(0.5));
}
#endif

// Slopes facing the moon are lighter.
float slope() { return 0.7 + 0.3 * normal.y + 0.4 * normal.x; }

// The light under a street lamp. They stand as world.cpp placed them: on
// alternate sides, 32 metres apart, leaning over the edge of the road.
float pool(float side, float shift) {
    vec2 d = vec2(road.x - side * (halfWidth + 0.75), mod(road.y + shift, 64.0) - 32.0) / 14.0;
    float near = max(0.0, 1.0 - dot(d, d));
    return near * near;
}
void lightStreet() { if (tag.r > 0.5) lamps = 0.75 * vec2(pool(-1.0, 0.0), pool(1.0, 32.0)); }
)"

#define GROUND_TAIL R"(
void main() {
    away = length(spot - eye), column = away / focal;
    row = away * column / max(abs(dot(eye - spot, normal)), 0.05);
    paint();
    vec3 lit = lightAt(1.0, lamps), murk = haze;
    // A tunnel has nothing to see by but its own lamps, 16 metres apart as rock.cpp placed them.
    if (tag.a < 0.5) {
        float near = (mod(road.y, 16.0) - 8.0) / 8.0;
#ifdef SNOW
        lit = vec3(0.5, 0.78, 1.0), murk = vec3(0.1, 0.2, 0.36);
#else
        lit = vec3(1.0, 0.68, 0.36), murk = vec3(0.27, 0.15, 0.1);
#endif
        lit *= 1.15 - 0.6 * near * near;
    }
    c *= mix(withBeam(spot, lit), vec3(1.0), shine);
    gl_FragColor = vec4(mix(c, murk, hazeAt(away) * (1.0 - 0.6 * shine)), 1.0);
})"

// Concrete in blocks, and the walls and lamps of a tunnel. In the snow those are of ice.
inline const char* STONE_FRAGMENT = GROUND_HEAD R"(
void paint() {
    c = mix(vec3(0.17, 0.17, 0.25), vec3(0.62, 0.62, 0.72), tag.g);
    c *= mix(1.0, 0.7, (1.0 - step(0.4, mod(road.y, 8.0))) * shown(1.0));
#ifdef SNOW
    if (tag.a < 0.5) {
        float lean = road.y + 0.8 * spot.y, facet = chance(vec2(floor(lean / 2.2), floor((spot.y + 0.3 * road.y) / 1.7)));
        c = mix(vec3(0.3, 0.42, 0.6), vec3(0.6, 0.76, 0.92), tag.g) * mix(1.0, 0.72 + 0.5 * facet, shown(1.7));
        c = mix(c, vec3(0.9, 0.97, 1.0), step(0.93, facet) * shown(0.8));
        if (tag.g > 0.95) c = vec3(0.85, 0.96, 1.0), shine = 1.0;
    } else if (normal.y > 0.9 && tag.g > 0.3) c = snow(spot.xz);
#else
    if (tag.a < 0.5 && tag.g > 0.95) c = vec3(1.0, 0.9, 0.65), shine = 1.0;
#endif
})" GROUND_TAIL;

inline const char* TARMAC_FRAGMENT = GROUND_HEAD R"(
uniform sampler2D texture1;     // its details
void paint() {
    const vec3 KERB_A = vec3(0.8, 0.8, 0.86), KERB_B = vec3(0.62, 0.62, 0.7);      // pale, to show where the road ends
    const vec3 ROAD_A = vec3(0.3, 0.3, 0.37), ROAD_B = vec3(0.25, 0.25, 0.32);
    const vec3 WHITE = vec3(0.933, 0.933, 0.867), YELLOW = vec3(1.0, 0.8, 0.13), BLACK = vec3(0.1, 0.08, 0.16);
    float side = abs(floor(road.x * 4.0) / 4.0 + 0.125);
    if (side > halfWidth) {                             // kerb, striped in corners
        c = tag.g > 0.5 ? mix(BLACK, YELLOW, stripe(road.y, 3.0)) : mix(KERB_B, KERB_A, stripe(road.y, 3.0));
        shine = tag.g > 0.5 ? 0.6 : 0.0;
        if (side > halfWidth + 0.5) c *= 0.75;
#ifdef SNOW
        // A little has crept over it on the straights.
        if (tag.g < 0.5 && side > halfWidth + 0.8 - 0.7 * chance(vec2(floor(road.y * 1.5), sign(road.x)))) c = snow(spot.xz);
#endif
    } else {
        c = detail(texture1, road, mix(ROAD_A, ROAD_B, stripe(road.y, 8.0)));
        if (abs(road.x) < max(0.25, column * 1.1) * 0.5) {
            float line = mix(0.3, step(mod(road.y, 12.0), 4.0), shown(5.0));
            c = mix(c, WHITE, line);
            shine = 0.35 * line;
        }
    }
    lightStreet();
})" GROUND_TAIL;

// A dirt road with ruts and a ragged edge.
inline const char* DIRT_FRAGMENT = GROUND_HEAD R"(
void paint() {
    float rim = abs(floor(road.x * 4.0) / 4.0 + 0.125) - halfWidth, rut = min(abs(rim + 1.75), abs(rim + 4.0));
    c = mix(vec3(0.45, 0.36, 0.33), vec3(0.37, 0.29, 0.29), stripe(road.y, 8.0));
    c *= mix(1.0, 0.72, step(rut, 0.4) * shown(0.6));
    float bit = chance(floor(road * vec2(4.0, 2.0)));
    c = mix(c, vec3(0.6, 0.55, 0.55), step(0.965, bit) * shown(0.4));
    if (rim > 0.75 - 1.3 * chance(vec2(floor(road.y), sign(road.x)))) c = wilds(spot.xz, 1.0);
})" GROUND_TAIL;

// Pavement and open ground in squares, grass between the trees, and walls of stone blocks.
inline const char* TOWN_FRAGMENT = GROUND_HEAD R"(
uniform sampler2D texture0;     // details of the pavement

// Rough grass in three shades, with a flower here and there.
vec3 meadow(vec2 at) {
    const vec3 A = vec3(0.26, 0.44, 0.42), B = vec3(0.2, 0.36, 0.38), C = vec3(0.36, 0.56, 0.48);
    vec3 c = mix(A, B, mix(0.5, step(0.5, chance(floor(at / 3.0))), shown(3.0)));
    float tuft = chance(floor(vec2(at.x * 4.0, at.y * 2.0)));
    c = mix(c, C, step(0.8, tuft) * shown(0.5));
    return mix(c, vec3(0.95, 0.7, 0.9), step(0.996, tuft) * shown(0.4));
}

void paint() {
    const vec3 STONE_A = vec3(0.467, 0.467, 0.533), STONE_B = vec3(0.4, 0.4, 0.467);
    bool open = tag.b < 0.5;
    vec2 at = open ? spot.xz : road;
    float dark = open ? abs(stripe(at.x, 12.0) - stripe(at.y, 12.0)) : stripe(at.y, 8.0);
    if (normal.y < 0.75) {                              // too steep for pavement
        float layer = floor(spot.y / 0.9), block = floor(at.y / 1.8 + 0.5 * mod(layer, 2.0));
        c = mix(vec3(0.33, 0.35, 0.44), vec3(0.45, 0.47, 0.56), mix(0.5, chance(vec2(block, layer)), shown(1.2)));
        c *= mix(1.0, 0.6, step(fract(spot.y / 0.9), 0.2) * shown(0.5));
#ifdef SNOW
        c = mix(c, snow(at), step(0.55, fract(spot.y / 0.9)) * step(0.4, chance(vec2(block, layer + 9.0))) * shown(0.8));
    } else c = wilds(spot.xz, 0.0);
#else
    } else c = tag.g > 0.5 ? meadow(spot.xz) : detail(texture0, at, mix(STONE_A, STONE_B, dark));
#endif
    c *= slope();
    lightStreet();
})" GROUND_TAIL;

// Out of town: rock where it is steep.
inline const char* WILD_FRAGMENT = GROUND_HEAD R"(
// Bare rock in uneven layers, each broken into blocks.
vec3 rock(float grass) {
    float run = abs(normal.x) > abs(normal.z) ? spot.z : spot.x;
    float up = spot.y + 0.16 * run + 2.2 * chance(vec2(floor(run / 7.0), 21.0));     // broken and shifted here and there
    float layer = floor(up / 1.5), wide = 2.5 + 4.0 * chance(vec2(layer, 5.0));
    float block = floor(run / wide + chance(vec2(layer, 17.0)));
    float shade = mix(0.5, 0.62 * chance(vec2(layer, 3.0)) + 0.38 * chance(vec2(block, layer)), shown(1.5));
    vec3 c = mix(vec3(0.25, 0.25, 0.33), vec3(0.47, 0.46, 0.55), shade);
#ifdef SNOW
    // It lies on every ledge that is wide enough.
    float ledge = step(fract(up / 1.5), 0.12 + 0.4 * chance(vec2(floor(run / 1.3), layer)));
    return mix(c, vec3(0.74, 0.81, 0.94), ledge * step(0.3, chance(vec2(block, layer + 40.0))) * mix(0.5, 1.0, shown(1.0)));
#else
    c *= mix(1.0, 0.68, step(fract(up / 1.5), 0.17) * shown(0.5));
    return mix(c, vec3(0.2, 0.33, 0.31), step(0.8, chance(vec2(block, layer + 40.0))) * grass * shown(1.5));     // moss
#endif
}

void paint() {
    c = (normal.y < 0.72 ? rock(tag.g) : wilds(spot.xz, tag.g)) * slope();
    lightStreet();
})" GROUND_TAIL;

// A river, with the lights of the city on it. In the snow it is frozen.
inline const char* RIVER_FRAGMENT = GROUND_HEAD R"(
#ifdef SNOW
void paint() {
    vec2 at = floor(spot.xz * 2.0) / 2.0;
    vec2 bent = at + vec2(9.0 * sin(at.y * 0.06) + 3.0 * sin(at.y * 0.23), 9.0 * sin(at.x * 0.07) + 3.0 * sin(at.x * 0.19));
    vec2 crack = abs(fract(bent / vec2(23.0, 17.0)) - 0.5);
    float drift = 0.5 + 0.28 * sin(at.x * 0.11 + 2.0 * sin(at.y * 0.05)) + 0.28 * sin(at.y * 0.13 + 1.7 * sin(at.x * 0.04));
    c = mix(vec3(0.3, 0.44, 0.62), vec3(0.36, 0.52, 0.7), mix(0.5, step(0.5, chance(floor(bent / vec2(23.0, 17.0)))), shown(8.0)));
    c = mix(c, vec3(0.62, 0.78, 0.92), step(0.485, max(crack.x, crack.y)) * shown(0.8));
    if (drift + 0.2 * chance(floor(at / 1.5)) > 0.72) c = snow(spot.xz);
}
#else
void paint() {
    vec2 square = floor(spot.xz);
    float glint = chance(square + floor(clock * 1.5 + 3.0 * chance(square + 7.0)));
    shine = step(0.92, glint) * shown(1.2);
    c = mix(vec3(0.16, 0.26, 0.42), mix(left, right, step(0.96, glint)), 0.75 * shine);
}
#endif
)" GROUND_TAIL;

// The open sea. What glints on it is in squares that are as large as one row of pixels is
// deep, which makes them wide and flat, and most of it lies below the moon and the city.
inline const char* SEA_FRAGMENT = GROUND_HEAD R"(
uniform vec2 moon, city;        // the ways to the moon and to the lights across the water
uniform vec3 moonlight;
void paint() {
    vec2 way = normalize(spot.xz - eye.xz);
    float size = exp2(ceil(log2(max(row, 0.7))));
    vec2 square = floor(spot.xz / size);
    float glint = chance(square + floor(clock * 1.2 + 4.0 * chance(square + 7.0)));
    float below = pow(max(dot(way, moon), 0.0), 90.0), lights = pow(max(dot(way, city), 0.0), 24.0);
    float swell = chance(floor(vec2(spot.x + spot.z * 0.4, spot.z - spot.x * 0.4) / (size * vec2(3.0, 1.0))) + floor(clock * 0.7));
    c = mix(vec3(0.09, 0.17, 0.33), vec3(0.14, 0.25, 0.42), step(0.55, swell));
    shine = step(1.0 - 0.012 - 0.5 * below - 0.1 * lights, glint);
    c = mix(c, below > lights * 0.4 ? moonlight : mix(left, right, step(0.5, chance(square + 3.0))), 0.8 * shine);
    // Surf, where the land begins.
    float surf = road.x + 9.0 + 3.0 * sin(clock * 0.8 + road.y * 0.05);
    float foam = step(abs(surf), 5.0) * step(0.35, chance(floor(spot.xz / max(size, 1.5)) + floor(clock * 0.9)));
    shine = max(shine, 0.3 * foam);
    c = mix(c, vec3(0.6, 0.72, 0.85), 0.7 * foam);
    away *= 0.3;                // the haze leaves it to be seen as far as the horizon
})" GROUND_TAIL;

// Pictures from the sprite sheet, standing in the world. Pixels that are three
// quarters opaque shine by themselves. The colour of a corner says how it is lit:
// red and alpha by the lamps on the left and right, green by the sky. Blue is how
// well its shine carries through the haze, or none if it is out.
inline const char* SPRITE_VERTEX = R"(#version 100
attribute vec3 vertexPosition;
attribute vec2 vertexTexCoord;
attribute vec4 vertexColor;
uniform mat4 mvp;
uniform vec3 eye;
varying vec2 at;
varying vec3 lit;
varying float faded;
varying float carries;
)" LIGHTING HAZE R"(
varying vec3 fog;
void main() {
    at = vertexTexCoord;
    lit = withBeam(vertexPosition, lightAt(vertexColor.g, vertexColor.ra));
    faded = hazeAt(length(vertexPosition - eye));
    fog = haze;
    carries = vertexColor.b;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
})";

inline const char* SPRITE_FRAGMENT = R"(#version 100
precision highp float;
varying vec2 at;
varying vec3 lit;
varying vec3 fog;
varying float faded;
varying float carries;
uniform sampler2D texture0;
void main() {
    vec4 t = texture2D(texture0, at);
    if (t.a < 0.5) discard;
    bool shines = t.a < 0.9 && carries > 0.01;
    gl_FragColor = vec4(mix(shines ? t.rgb : t.rgb * lit, fog, shines ? faded * (1.0 - carries) : faded), 1.0);
})";

// A soft ball of light, added to what is behind it. Its corners are at 1 and -1.
inline const char* GLOW_FRAGMENT = R"(#version 100
precision mediump float;
varying vec2 fragTexCoord;
varying vec4 fragColor;
void main() {
    float near = max(0.0, 1.0 - length(fragTexCoord));
    gl_FragColor = vec4(fragColor.rgb * fragColor.a * near * near, 1.0);
})";

// The finished picture of a car, with a dark line round its edge. Its shadow is the
// part that is only half there.
#define CAR_FRAGMENT R"(
precision highp float;
varying vec2 fragTexCoord;
varying vec4 fragColor;
uniform sampler2D texture0;
uniform vec2 size;
vec4 at(float x, float y) { return texture2D(texture0, fragTexCoord + vec2(x, y) / size); }
void main() {
    vec4 t = at(0.0, 0.0);
    if (t.a > 0.5) {
        gl_FragColor = vec4(t.rgb, 1.0);
    } else if (max(max(at(1.0, 0.0).a, at(-1.0, 0.0).a), max(at(0.0, 1.0).a, at(0.0, -1.0).a)) > 0.5) {
        gl_FragColor = vec4(0.133, 0.067, 0.2, 1.0);
    } else if (t.a > 0.1) {
        gl_FragColor = vec4(0.067, 0.067, 0.133, 0.6);
    } else {
        discard;
    }
#ifdef GHOST
    // No colours, and one can see through it. What was red is light, and the windows stay dark.
    float grey = max(max(gl_FragColor.r, gl_FragColor.g), gl_FragColor.b);
    gl_FragColor = vec4(vec3(t.a > 0.5 ? grey + 0.1 : grey), gl_FragColor.a * 0.6 * fragColor.a);
#endif
})"
inline const char *OUTLINE_FRAGMENT = "#version 100\n" CAR_FRAGMENT, *GHOST_FRAGMENT = "#version 100\n#define GHOST\n" CAR_FRAGMENT;

// Blows the small screen up to the real one, and limits it to 4096 colours with
// a dither pattern in between, as on the machines this imitates.
inline const char* SCREEN_FRAGMENT = R"(#version 100
precision highp float;
varying vec2 fragTexCoord;
uniform sampler2D texture0;
uniform vec2 size;
float bayer2(vec2 p) { p = floor(p); return fract(p.x / 2.0 + p.y * p.y * 0.75); }
float bayer4(vec2 p) { return bayer2(p * 0.5) * 0.25 + bayer2(p); }
void main() {
    vec2 pixel = floor(fragTexCoord * size);
    vec3 c = texture2D(texture0, (pixel + 0.5) / size).rgb;
    gl_FragColor = vec4(floor(c * 15.0 + 0.02 + 0.96 * bayer4(pixel)) / 15.0, 1.0);
})";
