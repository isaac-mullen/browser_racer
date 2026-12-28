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
uniform vec4 car;           // where it is, and the way it points
vec3 lightAt(vec2 p, float sky, vec2 lamps) {
    vec3 lit = light * sky + left * min(lamps.x, 1.0) + right * min(lamps.y, 1.0);
    p -= car.xy;
    float ahead = dot(p, car.zw), side = abs(dot(p, vec2(-car.w, car.z)));
    float beam = 0.6 * smoothstep(1.0, 9.0, ahead) * (1.0 - smoothstep(15.0, 62.0, ahead))
        * (1.0 - smoothstep(0.2, 1.0, side / (1.6 + 0.36 * ahead)));
    return mix(lit, max(lit, vec3(1.0, 0.95, 0.85)), beam);
}
)"

// How much of a thing the haze swallows, by its distance in metres.
#define HAZE R"(
uniform vec3 haze;
float hazeAt(float away) { away /= 260.0; return 1.0 - exp(-away * away); }
)"

// The ground is drawn in blocks of a quarter of a metre, so it turns chunky up
// close like a scaled tile map. Each pattern fades to a flat colour before it
// gets too small to draw steadily.
inline const char* GROUND_VERTEX = R"(#version 100
attribute vec3 vertexPosition;
attribute vec2 vertexTexCoord;
attribute vec4 vertexColor;
uniform mat4 mvp;
varying vec2 ground;    // world x and z
varying vec2 road;      // metres right of the centreline, and along it
varying vec3 tag;       // what this is: see World::build
void main() {
    ground = vertexPosition.xz;
    road = vertexTexCoord;
    tag = vertexColor.rgb;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
})";

inline const char* GROUND_FRAGMENT = R"(#version 100
precision highp float;
varying vec2 ground;
varying vec2 road;
varying vec3 tag;
uniform sampler2D texture0;     // details of the pavement
uniform sampler2D texture1;     // details of the road
uniform vec3 eye;
uniform float focal;
uniform float halfWidth;
)" LIGHTING HAZE R"(
float row;      // metres of ground that one row of pixels covers here
float shown(float size) { return clamp(2.0 - row / size, 0.0, 1.0); }
float stripe(float x, float size) { return mix(0.5, mod(floor(x / size), 2.0), shown(size)); }

vec3 detail(sampler2D tile, vec2 at, vec3 base) {
    vec4 t = texture2D(tile, at / 16.0);
    return mix(base, t.rgb, step(0.5, t.a) * shown(0.6));
}

// The light under a street lamp. They stand as World::build placed them: on
// alternate sides, 32 metres apart, leaning over the edge of the road.
float pool(float side, float shift) {
    vec2 d = vec2(road.x - side * (halfWidth + 0.75), mod(road.y + shift, 64.0) - 32.0) / 14.0;
    float near = max(0.0, 1.0 - dot(d, d));
    return near * near;
}

void main() {
    float away = length(ground - eye.xz), column = away / focal;
    row = away * column / eye.y;
    float across = floor(road.x * 4.0) / 4.0 + 0.125, side = abs(across);

    const vec3 STONE_A = vec3(0.467, 0.467, 0.533), STONE_B = vec3(0.4, 0.4, 0.467);
    const vec3 KERB_A = vec3(0.8, 0.8, 0.86), KERB_B = vec3(0.62, 0.62, 0.7);      // pale, to show where the road ends
    const vec3 ROAD_A = vec3(0.3, 0.3, 0.37), ROAD_B = vec3(0.25, 0.25, 0.32);
    const vec3 WHITE = vec3(0.933, 0.933, 0.867), YELLOW = vec3(1.0, 0.8, 0.13), BLACK = vec3(0.1, 0.08, 0.16);
    vec3 c;
    float shine = 0.0;                                  // how much of it is light of its own
    if (tag.r < 0.25) {                                 // open ground, in squares
        c = detail(texture0, ground, mix(STONE_A, STONE_B, abs(stripe(ground.x, 12.0) - stripe(ground.y, 12.0))));
    } else if (tag.r < 0.75) {                          // pavement along the road
        c = detail(texture0, road, mix(STONE_A, STONE_B, stripe(road.y, 8.0)));
    } else if (side > halfWidth) {                      // kerb, striped in corners
        c = tag.g > 0.5 ? mix(BLACK, YELLOW, stripe(road.y, 3.0)) : mix(KERB_B, KERB_A, stripe(road.y, 3.0));
        shine = tag.g > 0.5 ? 0.6 : 0.0;
        if (side > halfWidth + 0.5) c *= 0.75;
    } else {
        c = detail(texture1, road, mix(ROAD_A, ROAD_B, stripe(road.y, 8.0)));
        if (abs(road.x) < max(0.25, column * 1.1) * 0.5) {
            float paint = mix(0.3, step(mod(road.y, 12.0), 4.0), shown(5.0));
            c = mix(c, WHITE, paint);
            shine = 0.35 * paint;
        }
    }

    vec2 lamps = tag.r > 0.25 ? 0.75 * vec2(pool(-1.0, 0.0), pool(1.0, 32.0)) : vec2(0.0);
    c *= mix(lightAt(ground, 1.0, lamps), vec3(1.0), shine);
    gl_FragColor = vec4(mix(c, haze, hazeAt(away) * (1.0 - 0.6 * shine)), 1.0);
})";

// Pictures from the sprite sheet, standing in the world. Pixels that are three
// quarters opaque shine by themselves. The colour of a corner says how it is lit:
// red and alpha by the lamps on the left and right, green by the sky. Blue is how
// well its shine carries through the haze.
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
    lit = lightAt(vertexPosition.xz, vertexColor.g, vertexColor.ra);
    faded = hazeAt(length(vertexPosition.xz - eye.xz));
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
    bool shines = t.a < 0.9;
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

// The finished car picture, with a dark line round its edge. Its shadow is the
// part that is only half there.
inline const char* OUTLINE_FRAGMENT = R"(#version 100
precision highp float;
varying vec2 fragTexCoord;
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
})";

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
