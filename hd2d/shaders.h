#pragma once
namespace hd2d {

// The strong lights of a spell, each with a shadow map seen from above. Places in pixels of the map.
#define HD2D_KEYS_GLSL \
  "\n" \
  "uniform int uKeys; uniform vec4 uKey[4]; uniform vec3 uKeyColour[4]; uniform mat4 uKeyMat[4]; uniform sampler2DArrayShadow uKeyShadow;\n" \
  "uniform float uStretch;  // how much higher than drawn the world stands\n" \
  "float keySeen(int i, vec3 p) {\n" \
  "  vec4 q = uKeyMat[i] * vec4(p.x, p.y * uStretch, p.z, 1);\n" \
  "  if (q.w < 4.0) return -1.0;  // as high as the light itself, nobody knows\n" \
  "  vec3 s = q.xyz / q.w * 0.5 + 0.5;\n" \
  "  if (any(lessThan(s.xy, vec2(0))) || any(greaterThan(s.xy, vec2(1)))) return -1.0;\n" \
  "  return texture(uKeyShadow, vec4(s.xy, float(i), s.z));\n" \
  "}\n"
// While the ground of one area takes the place of another both are drawn, each pixel belongs to one of them. uShare: above 0 the
// part of the new one, below 0 the old one leaves that part out. uLevel: how much lower the old one counts its heights.
#define HD2D_SHARE_GLSL \
  "uniform float uShare;\n" \
  "float grain() { return fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715)))); }\n" \
  "bool otherGround() { return uShare > 0.0 ? grain() >= uShare : grain() < -uShare; }\n"
static const char kShadowVs[] = R"(#version 330 core
layout(location=0) in vec3 aPlace; layout(location=1) in vec2 aUv; layout(location=3) in float aMat; layout(location=4) in float aLean; layout(location=6) in float aOwn;
uniform mat4 uLight; uniform float uRise, uStretch, uLevel;
out vec2 uv, spot; flat out float mat, card;
void main() { vec3 aPos = aPlace + vec3(0, uLevel, uLevel); spot = vec2(aPos.x, aPos.z - aPos.y); uv = aUv; mat = aMat < -4.0 ? 1.0 : aMat; card = aLean < 0.0 ? 1.0 : 0.0; gl_Position = uLight * vec4(aPos.x, aPos.y * uStretch - aOwn * (uStretch - uStretch / uRise), aPos.z, 1);
  if ((aMat > 1.2 && aMat < 1.3) || (aMat > 1.35 && aMat < 1.45)) gl_Position = vec4(2, 2, 2, 1); }  // the shadows of single blades would only flicker
)";
static const char kShadowFs[] = R"(#version 330 core
)" HD2D_SHARE_GLSL R"(
in vec2 uv, spot; flat in float mat, card;
uniform sampler2D uMap, uSprites; uniform vec3 uGrass; uniform vec4 uArea; uniform float uDotted;  // 1: figures have a round spot below them instead
void main() {
  if (otherGround()) discard;
  if (any(lessThan(spot, uArea.xy)) || any(greaterThan(spot, uArea.zw)) || (mat > 0.14 && mat < 0.18)) discard;
  if (mat > 0.5 && mat < 1.5) {
    vec4 t = texture(uMap, uv / vec2(textureSize(uMap, 0)));
    if (t.a < 0.5 || (card > 0.5 && all(lessThan(abs(t.rgb - uGrass), vec3(0.03))))) discard;
  }
  if (mat > 2.06 && mat < 2.1) discard;  // fire casts none
  if (uDotted > 0.5 && mat > 1.5 && mat < 2.1) discard;
  if (mat > 1.5 && mat < 2.5 && texture(uSprites, uv / vec2(textureSize(uSprites, 0))).a < 0.5) discard;
}
)";

static const char kSceneVs[] = R"(#version 330 core
layout(location=0) in vec3 aPlace; layout(location=1) in vec2 aUv; layout(location=2) in vec3 aNormal; layout(location=3) in float aMat;
layout(location=4) in float aLean; layout(location=5) in vec4 aLimit; layout(location=6) in float aOwn;
out float tall;  // its height as drawn, without any stretching
uniform mat4 uViewProj, uLight, uView; uniform float uRise, uStretch, uLean, uTall, uSouth, uRoom, uNudge, uLevel; uniform vec3 uEye, uSunDir;
uniform float uTime; uniform vec3 uLinkAt;
flat out vec4 limit; flat out float card; out vec3 world; out vec2 uv, spot; out vec3 normal; flat out float mat; out vec4 lightPos; out float viewZ;
void main() {
  vec3 aPos = aPlace + vec3(0, uLevel, uLevel);
  world = vec3(aPos.x, aPos.y * uStretch - aOwn * (uStretch - uStretch / uRise), aPos.z);
  tall = aPos.y;
  uv = aUv; mat = aMat < -4.0 ? 1.1 : max(aMat, 0.0);  // below -4: leaves painted on a surface, with holes
  vec3 still = world;
  if (aMat < 0.0) {  // a bush: its foot stays where it is, the leaves follow the same wind as the grass
    float gust = 0.55 + 0.45 * sin(uTime * 0.5 + aPos.x * 0.021 - aPos.z * 0.013);
    float sway = sin(uTime * 1.7 - aPos.x * 0.085 + aPos.z * 0.05) + 0.4 * sin(uTime * 3.7 + aPos.x * 0.45 + aPos.z * 0.38);
    world += -(aMat < -4.0 ? aMat + 5.0 : aMat) * gust * vec3(0.4 + 1.1 * sway, 0.25 * sin(uTime * 2.9 + aPos.x * 0.5 - aPos.z * 0.6), 0.35 * sway);
  }
  bool blade = aMat > 1.2 && aMat < 1.3;
  if (blade) {  // high grass: a light wind in slow waves across the field, and it gives way to Link
    float gust = 0.55 + 0.45 * sin(uTime * 0.5 + aPos.x * 0.021 - aPos.z * 0.013);
    float sway = sin(uTime * 1.7 - aPos.x * 0.085 + aPos.z * 0.05) + 0.35 * sin(uTime * 3.1 + aPos.x * 0.31 + aPos.z * 0.23);
    vec2 away = vec2(aPos.x - uLinkAt.x, aPos.z - uLinkAt.y - uLinkAt.z + 3.0);
    float near = 1.0 - smoothstep(3.0, 10.0, length(away));
    world.xz += aNormal.x * (vec2(1.0 + 1.5 * sway, 0.3 * sway) * gust + away / (length(away) + 0.5) * near * 1.6);
  }
  bool flame = aMat > 1.35 && aMat < 1.45;
  if (flame) {  // it flickers, more towards its tip
    float own = floor(aPos.x / 16.0) * 1.7 + floor(aPos.z / 24.0) * 2.3;
    world.x += aNormal.x * (sin(uTime * 7.0 + own + aPos.y * 0.6) + 0.5 * sin(uTime * 13.0 + own * 2.0));
    world.y += aNormal.x * 0.9 * sin(uTime * 9.0 + own * 1.3);
  }
  spot = vec2(aPos.x, aPos.z - aPos.y);  // the point of the map that is drawn here
  normal = blade || flame ? vec3(0, 1, 0) : vec3(aNormal.x, aNormal.y / (aOwn == 0.0 ? uStretch : uStretch / uRise), aNormal.z);
  lightPos = uLight * vec4((aMat < 0.0 ? still : world) + normal / max(length(normal), 1e-6) * 0.8, 1);
  if (aMat < -4.0) lightPos = uLight * vec4(still + uSunDir * 16.0, 1);  // or it would lie in its own shadow, all but its edge
  viewZ = -(uView * vec4(world, 1)).z;
  gl_Position = uViewProj * vec4(world, 1);
  // Cards lean back to face the camera, but keep the depth they have when
  // standing upright. So heads never sink into the wall behind them.
  float lean = max(aLean, 0.0) * uStretch / uRise;  // cards are no higher for steeper walls
  // Seen from high above they are as large as before, so their depth has to be that of something higher.
  vec4 stand = uViewProj * vec4(world.x, world.y + lean * (uTall - 1.0), world.z, 1);
  float depth = stand.z / stand.w, len = sqrt(1.0 + uLean * uLean);
  gl_Position = uViewProj * vec4(world.x, world.y + lean * (1.12 / len - 1.0), world.z - lean * uLean * 1.12 / len, 1);
  if (aLean > 0.0) gl_Position.z = depth * gl_Position.w;
  if (aLean < -1.0) {
    vec4 near = uViewProj * vec4(world + normalize(uEye - world) * (-1.0 - aLean), 1);
    gl_Position.z = near.z / near.w * gl_Position.w;
  }
  if (aMat > 1.5 && aMat < 2.1) {
    // Figures keep the exact shape of the original: every pixel is a square of whole
    // screen pixels. Their place on the screen and their depth come in aNormal.
    normal = vec3(0, 0.3, 1);
    if (aMat > 2.02) lightPos = uLight * vec4(world + uSunDir * 90.0, 1);  // nothing of the same big figure casts its shadow on it
    gl_Position = vec4(aNormal.xy, aNormal.z - uNudge, 1);
  }
  float pass = aMat > 0.01 && aMat < 0.03 ? 1.0 : aMat > 0.14 && aMat < 0.16 ? (aNormal.x > 0.5 ? 4.0 : 2.0) : uRoom > 0.5 && aMat > 0.24 && aMat < 0.26 ? 3.0 : 0.0;
  if (abs(pass - uSouth) > 0.5) gl_Position = vec4(2, 2, 2, 1);  // drawn in the other pass
  limit = aLimit; card = aLean != 0.0 ? 1.0 : 0.0;
}
)";
static const char kSceneFs[] = R"(#version 330 core
)" HD2D_REFINE_GLSL HD2D_SHARE_GLSL R"(
uniform vec3 uFlat; uniform float uPlain; in float tall; in vec3 world; in vec2 uv, spot; in vec3 normal; flat in float mat; flat in vec4 limit; flat in float card; in vec4 lightPos; in float viewZ;
layout(location=0) out vec4 color; layout(location=1) out vec4 aux;
uniform sampler2D uMap, uSprites; uniform sampler2DShadow uShadow;
uniform vec3 uSunDir, uSunColor, uSkyColor, uBounceColor, uGrass, uEye, uFog;
uniform float uTime, uFogStart, uFogEnd, uFilters, uGlass, uWallTop, uRise;
uniform vec3 uWindow;  // around Link on the screen: middle and size
uniform vec3 uLinkAt;  // his feet: x, height, y on the map
uniform float uBelow, uWet;  // 1: he is under a bridge, it also hides him where it lies north of his feet
uniform float uFront, uReveal;  // what hides him: 1 leaves it out, 2 draws only that, 3 the same but solid; how far the window is open
uniform vec4 uArea;  // only this part of the map is shown: left, top, right, bottom
uniform vec4 uFarSky;  // the sky behind the pyramid: its first texel, the size of one on the screen, where it ends in the south
uniform vec4 uFloor; uniform float uFloorMoves;  // where its pattern of 32 x 32 is in the map, and how far it has moved
uniform float uGloom;  // the woods under the spell: cold and dim, less so around Link
uniform float uMeadow;  // the wet meadows: waves of wind in the grass, moss on the old stones
uniform float uAir, uGust;  // 1 the heat of the desert, -1 the dull light of the swamp; how strong the wind is
uniform float uRealm, uRealmMix;  // the dark world: 1 skeleton forest, 2 village of outcasts, 3 pyramid, 4 swamp of evil, 5 ice lake, 6 the rest
uniform float uPeak, uFlash;  // Death Mountain: 1 shadows of clouds, -1 its dark twin; lightning far away
uniform float uDark;  // dark rooms, uDark 2: with the lamp
// What shines in the scene: place and reach, heights in pixels of the map. uLampAt: where its cells in uLampSeen begin on the map.
uniform int uLamps, uCasts; uniform vec4 uLamp[10]; uniform vec3 uLampColour[10], uAmbient; uniform vec2 uLampAt[10];
uniform float uLampRoom; uniform sampler2D uLampSeen;
uniform vec4 uDay; uniform float uSunPower;  // the light of the time of day, how colourful it is; how strong the shadows of sun or moon are
uniform int uPanes; uniform vec4 uPane[12]; uniform float uEvening;  // doors, windows and lanterns that shine at night: place and kind
uniform int uLampCasts[10];  // which figures are close to it, one bit for each
uniform int uDots; uniform vec4 uDot[24];  // inside: the round shadows below the figures, their middle and radius
uniform vec4 uCast[12]; uniform float uCastTop;  // figures: feet (x, height, z); their outlines lie from that row of uSprites on, 4 x 3 of them
)" HD2D_KEYS_GLSL R"(
uniform int uKeyCasts[4]; uniform vec4 uWave[4], uScorch[12]; uniform int uScorches, uWaves; uniform vec3 uWaveColour[4]; uniform vec4 uBurnt;  // rings of light that run outwards, ground that still glows
uniform sampler2D uCover; uniform vec2 uCoverAt; uniform float uCoverMix, uCoverFigures, uCoverBehind, uRain, uCoverShare; uniform vec3 uCoverFixed, uNight; uniform vec4 uCoverBox;  // leaf shadows, fog, rain

vec2 uvX, uvY; vec3 lightX, lightY, worldX, worldY;  // taken before anything is discarded: afterwards they are wrong at the edges of holes
float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p); f = f * f * (3 - 2 * f);
  return mix(mix(hash(i), hash(i + vec2(1,0)), f.x), mix(hash(i + vec2(0,1)), hash(i + vec2(1,1)), f.x), f.y);
}
// Without filters every screen pixel shows exactly one texel, nothing is mixed.
// With filters texel edges are softened over one screen pixel.
vec4 pixelArtIn(sampler2D t, vec2 p, vec2 wide, vec4 limit) {
  if (uRefine > 0) return refine(t, p, limit);
  if (uFilters < 0.5) return texelFetch(t, clamp(ivec2(floor(p)), ivec2(limit.xy), ivec2(limit.zw) - 1), 0);
  vec2 w = max(wide, vec2(1e-4));
  vec2 b = floor(p - 0.5), f = clamp((fract(p - 0.5) - 0.5) / min(w, vec2(1)) + 0.5, 0.0, 1.0);
  ivec2 ib = ivec2(b), lo = ivec2(limit.xy), m = ivec2(limit.zw) - 1;
  vec4 a0 = texelFetch(t, clamp(ib, lo, m), 0), a1 = texelFetch(t, clamp(ib + ivec2(1,0), lo, m), 0);
  vec4 a2 = texelFetch(t, clamp(ib + ivec2(0,1), lo, m), 0), a3 = texelFetch(t, clamp(ib + ivec2(1,1), lo, m), 0);
  a0.rgb *= a0.a; a1.rgb *= a1.a; a2.rgb *= a2.a; a3.rgb *= a3.a;
  return mix(mix(a0, a1, f.x), mix(a2, a3, f.x), f.y);
}
vec4 pixelArt(sampler2D t, vec2 p) { return pixelArtIn(t, p, fwidth(p), limit); }
// The shadow of a whole texel at once, so that shadows have the same pixels as the drawing.
float hardShadow() {
  vec2 a = uvX, b = uvY, d = floor(uv) + 0.5 - uv;
  float det = abs(mat - 1.1) < 0.01 ? 0.0 : a.x * b.y - a.y * b.x;  // leaves: next to their holes the neighbours are not to be trusted
  vec3 p = lightPos.xyz;
  if (abs(det) > 1e-7) {
    vec2 k = vec2(d.x * b.y - d.y * b.x, a.x * d.y - a.y * d.x) / det;
    p += lightX * k.x + lightY * k.y;
  }
  p = p * 0.5 + 0.5;
  if (any(lessThan(p, vec3(0))) || any(greaterThan(p, vec3(1)))) return 1.0;
  if (abs(mat - 1.1) < 0.01) {  // leaves shade each other everywhere: a hard limit would run through their pixels as fine lines
    float s = 0.0, px = 1.0 / float(textureSize(uShadow, 0).x);
    for (int i = 0; i < 12; i++) {
      float d = sqrt((float(i) + 0.5) / 12.0), t = float(i) * 2.39996;
      s += texture(uShadow, vec3(p.xy + vec2(cos(t), sin(t)) * d * px * 9.0, p.z - 0.0012));
      if (i == 0) i = 8;                                               // first the outer ones
      else if (i == 11) { if (s < 0.01 || s > 3.99) return s / 4.0; i = 0; }  // all alike: not at an edge
      else if (i == 8) break;
    }
    return s / 12.0;
  }
  return step(0.5, texture(uShadow, vec3(p.xy, p.z - 0.0012)));
}
// The light of Link's lamp: the same on everything around him, it fades out into the dark. One value for a whole texel.
float lamp(bool figure) {
  vec3 p = world;
  vec2 a = uvX, b = uvY, d = floor(uv) + 0.5 - uv;
  float det = abs(mat - 1.1) < 0.01 ? 0.0 : a.x * b.y - a.y * b.x;  // leaves: next to their holes the neighbours are not to be trusted
  if (!figure && abs(det) > 1e-7) p += worldX * (d.x * b.y - d.y * b.x) / det + worldY * (a.x * d.y - a.y * d.x) / det;
  return 1.0 - smoothstep(36.0, 150.0, length(p.xz - vec2(uLinkAt.x, uLinkAt.y + uLinkAt.z)));
}
// The outlines of the figures between a light and a point, 0 in their shadow. The light is taken for higher than it is, and
// a shadow fades out behind its figure: close to a flame it would else never end and could darken a whole room.
// darkest: at the feet. near, reach: from there on it gets lighter, and there it is gone.
float unshaded(vec3 p, vec3 from, int which, float darkest, float near, float reach) {
  float lit = 1.0;
  from.y += 13.0;
  for (int k = 0; k < uCasts && which >> k != 0; k++) {
    if ((which >> k & 1) == 0) continue;
    vec2 to = uCast[k].xz - from.xz;
    float far = length(to);
    if (far < 7.0) continue;
    vec2 d = to / far;
    float t = far / max(dot(p.xz - from.xz, d), 0.01);
    if (t >= 0.99) continue;
    vec3 q = from + (p - from) * t;
    float side = dot(q.xz - uCast[k].xz, vec2(-d.y, d.x)), up = q.y - uCast[k].y;
    if (abs(side) > 31.0 || up < -2.0 || up > 59.0) continue;
    // Seen from north or south it is the outline on the screen, from the side it is taken for the same.
    if (d.y > 0.0) side = -side;
    ivec2 c = ivec2(floor(vec2(32.0 + side, 60.0 - up))) + ivec2(k % 4 * 64, int(uCastTop) + k / 4 * 64);
    // Not the first one decides: a faded shadow must not wipe out a darker one of another figure.
    if (texelFetch(uSprites, c, 0).a > 0.5) lit = min(lit, mix(darkest, 1.0, smoothstep(near, reach, length(p.xz - uCast[k].xz))));
  }
  return lit;
}
vec3 texelMiddle(bool figure) {
  vec3 p = world;
  vec2 a = uvX, b = uvY, d = floor(uv) + 0.5 - uv;
  float det = abs(mat - 1.1) < 0.01 ? 0.0 : a.x * b.y - a.y * b.x;  // leaves: next to their holes the neighbours are not to be trusted
  if (!figure && abs(det) > 1e-7) p += clamp(worldX * (d.x * b.y - d.y * b.x) / det + worldY * (a.x * d.y - a.y * d.x) / det, vec3(-3), vec3(3));
  return vec3(p.x, tall + (p.y - world.y) / uStretch, p.z);
}
float dots(vec3 p) {
  float dark = 0.0;
  for (int k = 0; k < uDots; k++) {
    vec3 d = p - uDot[k].xyz;
    if (abs(d.y) > 5.0) continue;
    float r = length(d.xz * vec2(1.0, 1.25)) / uDot[k].w;
    if (r < 1.0) dark = max(dark, r < 0.72 ? 0.52 : 0.30);  // two steps, in whole pixels
  }
  return dark;
}
vec3 lamps(vec3 p, vec3 n, bool figure) {
  vec3 sum = vec3(0);
  for (int i = 0; i < uLamps; i++) {
    vec3 to = uLamp[i].xyz - p;
    float r = uLamp[i].w, far = dot(to, to) / (r * r);
    if (far >= 1.0) continue;
    float a = (1.0 - far) * (1.0 - far);
    if (uLampRoom > 0.5) a *= texture(uLampSeen, (clamp((vec2(p.x, p.z - p.y) - uLampAt[i]) / 8.0, vec2(0.5), vec2(31.5)) + vec2(i * 32, 0)) / vec2(320.0, 32.0)).r;
    if (!figure) a *= clamp(0.50 + 0.70 * dot(n, normalize(to + vec3(0, 6, 0))), 0.0, 1.0);
    if (a < 0.01) continue;
    if (!figure && uLampCasts[i] != 0) a *= unshaded(p, uLamp[i].xyz, uLampCasts[i], 0.12, 12.0, 52.0);
    sum += uLampColour[i] * a;
  }
  return sum / (1.0 + 0.40 * max(sum.r, max(sum.g, sum.b)));  // many fires together do not burn the colours out
}
vec3 keys(vec3 p, vec3 n, bool figure) {
  vec3 sum = vec3(0);
  for (int i = 0; i < uKeys; i++) {
    vec3 to = uKey[i].xyz - p;
    float far = dot(to, to) / (uKey[i].w * uKey[i].w);
    if (far >= 1.0) continue;
    vec3 d = normalize(to);
    float a = (1.0 - far) * (1.0 - far) / (1.0 + 5.0 * far);
    if (!figure) a *= clamp((n.y > 0.9 && d.y > 0.0 ? 0.12 : -0.14) + 1.25 * dot(n, d), 0.0, 1.0);
    if (a * max(uKeyColour[i].r, uKeyColour[i].b) < 0.02) continue;
    float seen = keySeen(i, p + (figure ? d * 1.6 + vec3(0, 2, 0) : n.y > 0.9 ? d * 1.6 + n : d * 6.0 + n * 2.0));
    seen = seen < 0.0 ? (figure || dot(n, d) > 0.35 ? 1.0 : 0.0) : step(0.5, seen);
    if (!figure && uKeyCasts[i] != 0 && seen > 0.0 && n.y > 0.5) seen *= unshaded(p, uKey[i].xyz, uKeyCasts[i], 0.12, 12.0, 52.0);
    sum += uKeyColour[i] * a * mix(figure ? 0.25 : 0.04, 1.0, seen);
  }
  return sum;
}
// The outline of a figure shines on the side of the light, one pixel wide.
float rim() {
  float most = 0.0; vec2 to = vec2(0);
  for (int i = 0; i < uKeys; i++) {
    vec2 d = uKey[i].xz - world.xz;
    float a = max(uKeyColour[i].r, uKeyColour[i].b) * max(1.0 - dot(d, d) / (uKey[i].w * uKey[i].w), 0.0);
    if (a > most) most = a, to = vec2(d.x, -d.y);
  }
  if (most < 0.05) return 0.0;
  vec2 side = normalize(uvX) * sign(to.x), up = normalize(uvY) * sign(to.y);
  ivec2 at = ivec2(floor(uv)), a = at + ivec2(round(side)), b = at + ivec2(round(up)), lo = ivec2(limit.xy), hi = ivec2(limit.zw);
  bool edge = abs(to.x) > abs(to.y) * 0.4 && all(greaterThanEqual(a, lo)) && all(lessThan(a, hi)) && texelFetch(uSprites, a, 0).a < 0.5;
  edge = edge || (abs(to.y) > abs(to.x) * 0.4 && to.y > 0.0 && all(greaterThanEqual(b, lo)) && all(lessThan(b, hi)) && texelFetch(uSprites, b, 0).a < 0.5);
  return edge ? min(most, 1.6) : 0.0;
}
float shadow() {
  vec3 p = lightPos.xyz * 0.5 + 0.5;
  if (any(lessThan(p, vec3(0))) || any(greaterThan(p, vec3(1)))) return 1.0;
  float s = 0.0, px = 1.0 / float(textureSize(uShadow, 0).x);
  float a = hash(gl_FragCoord.xy) * 6.283;
  mat2 r = mat2(cos(a), sin(a), -sin(a), cos(a));
  for (int i = 0; i < 12; i++) {
    float d = sqrt((float(i) + 0.5) / 12.0), t = float(i) * 2.39996;
    s += texture(uShadow, vec3(p.xy + r * vec2(cos(t), sin(t)) * d * px * 3.0, p.z - 0.0012));
    if (i == 0) i = 7;                                            // first the outer ones
    else if (i == 11) { if (s < 0.01 || s > 4.99) return s / 5.0; i = 0; }  // all alike: not at an edge
    else if (i == 7) break;
  }
  return s / 12.0;
}
void main() {
  uvX = dFdx(uv), uvY = dFdy(uv), lightX = dFdx(lightPos.xyz), lightY = dFdy(lightPos.xyz), worldX = dFdx(world), worldY = dFdy(world);
  if (otherGround()) discard;
  float inside = 1.0, away = smoothstep(0.55, 1.0, distance(gl_FragCoord.xy, uWindow.xy) / uWindow.z);
  if (uFront > 0.5) {
    bool solid = mat < 0.01 || (mat > 0.03 && mat < 0.14) || (mat > 0.26 && mat < 1.2) || (mat > 1.3 && mat < 1.5) || mat > 2.3;  // not the high grass
    float high = world.z - spot.y - uLinkAt.y;
    // Odd limits on purpose: level ground exactly at the limit (5 below the big trees) would come out in stripes.
    bool thing = (mat > 0.9 && mat < 1.5) || (mat > 2.3 && mat < 2.5), front = solid && away < 1.0 && high > (thing ? 1.37 : 6.37) && world.z > uLinkAt.z + uLinkAt.y + 1.0 - uBelow * 48.0;
    // Nobody shall look into a hollow thing: without what is in front its other side would show.
    if (thing && away < 1.0 && dot(normal, uEye - world) < 0.0) discard;
    if (front == (uFront < 1.5)) discard;
  }
  if (mat < 1.5 || mat > 2.1) {
    // Beyond its edges the area fades away, so that Link never walks into nothing.
    float out_x = max(uArea.x - spot.x, spot.x - uArea.z);
    inside = 1.0 - clamp(max(uArea.y - spot.y, out_x) / 28.0, 0.0, 1.0);
    if (inside <= 0.0 || spot.y > uArea.w - 0.01) discard;
    if (spot.y < min(uArea.y, uFarSky.w)) discard;  // behind the pyramid is only the sky, no neighbour
  }
  // So far away that it stands still, see kFarSkyFs.
  if (spot.y < uFarSky.w && (mat < 0.5 || mat > 2.5) && texelFetch(uMap, ivec2(floor(uv)), 0).a < 0.5) discard;
  vec4 t; vec3 n = dot(normal, normal) > 1e-8 ? normalize(normal) : vec3(0, 1, 0); float gloss = 0.0;
  if (mat > 1.5 && mat < 2.5) {
    t = pixelArt(uSprites, uv);
    if (t.a < 0.5) discard;
    t.rgb /= t.a;
  } else {
    vec2 seen = uv; vec4 within = limit;
    // The flat camera: the walls take what is drawn at this very place of the map, not what their shape was given.
    if (uFlat.z > 0.5 && mat < 0.12 && n.y < 0.99) seen = spot - uFlat.xy, within = vec4(0, 0, textureSize(uMap, 0));
    if (uAir > 0.5 && mat < 0.01) {  // the air over the hot sand shimmers, the more the further away: whole pixels move
      float far = smoothstep(50.0, 190.0, uLinkAt.y + uLinkAt.z - world.z), row = floor(world.z - tall);
      seen.x += floor(0.5 + far * 1.5 * sin(row * 0.42 + uTime * 4.2) * sin(row * 0.13 - uTime * 1.7));
    }
    // A slanted wall of a room (it rises to both sides alike): its lines are drawn as stairs of pixels, which the
    // height would pull out into teeth. So the colour goes by how far across the wall a place is, and they stay straight.
    if (uRise > 1.001 && mat < 0.01 && abs(normal.x) > 0.3 && abs(abs(normal.x) - abs(normal.z)) < 0.02) {
      float way = normal.x * normal.z > 0.0 ? 1.0 : -1.0, x = floor(seen.x);
      seen = vec2(x, way * (floor(seen.x + way * seen.y) - x)) + 0.5;
    }
    t = mat > 3.5 ? vec4(0) : pixelArtIn(uMap, seen, (abs(uvX) + abs(uvY)), within);
    if (uPlain > 0.5 && mat > 0.12 && mat < 0.27) discard;  // trial: the lid around the rooms is not drawn
    if (uFloorMoves > 0.5) {  // what looks like the floor at this place slides along
      ivec2 here = ivec2(floor(uv)), from = ivec2(uFloor.xy);
      vec4 slid = pixelArtIn(uMap, uFloor.xy + mod(uv + uFloor.zw - uFloor.xy, 32.0), (abs(uvX) + abs(uvY)), vec4(uFloor.xy - 8.0, uFloor.xy + 40.0));
      if (mat < 0.01 && n.y > 0.9 && texelFetch(uMap, here, 0) == texelFetch(uMap, from + ((here - from) & 31), 0)) t = slid;
    }
    if (mat > 0.5 && mat < 1.5) {
      if (t.a < 0.5) discard;
      t.rgb /= t.a;
      if (card > 0.5 && all(lessThan(abs(t.rgb - uGrass), vec3(0.03)))) discard;  // lawn painted around a bush
    } else {
      if (mat < 0.03 && t.a > 0.9 && t.a < 0.998) discard;  // beyond a diagonal wall
      // Bare grass is a single colour in the original. Give it some pixel sized life.
      vec2 g = floor(world.xz);
      float v = 0.90 + 0.13 * hash(g) + 0.24 * (noise(world.xz / 23.0) - 0.5) + 0.12 * (noise(world.xz / 6.0) - 0.5);
      float blade = step(0.965, hash(floor(world.xz / vec2(1.0, 3.0)) + 7.0));
      vec3 grass = uFilters > 0.5 ? uGrass * v * (1.0 + 0.16 * blade) : uGrass;
      if (uCoverBehind > 0.5 && t.a < 0.99) {
        vec4 below = texelFetch(uCover, ivec2(floor(spot + 0.01) + uCoverAt) & 511, 0);
        bool own = all(greaterThanEqual(spot, uCoverBox.xy)) && all(lessThan(spot, uCoverBox.zw));
        grass = min(uGrass + (own && below.a > 0.5 ? below.rgb : uCoverFixed), vec3(1));
        if (spot.y < uFarSky.w) t = vec4(t.rgb / max(t.a, 0.01), 1);  // the edge of the pyramid, the rest was left out above
      }
      t.rgb = t.rgb + grass * (1.0 - t.a);
    }
  }
  // Over the southern walls the pattern fades in smoothly from their upper edge downwards. Around Link both are nearly gone.
  float alpha = uFront > 1.5 && uFront < 2.5 ? mix(1.0, mix(0.1, 1.0, away), uReveal) : 1.0;
  if (mat > 0.01 && mat < 0.03) {  // solid at its foot, at its upper edge only a fifth is left
    float high = clamp((floor(tall + 0.01) + 0.5) / max(uWallTop, 1.0), 0.0, 1.0);
    alpha = min(uGlass, mix(1.0, 0.2, high)) * mix(0.1, 1.0, away);
  }
  if (mat > 0.14 && mat < 0.16) {
    alpha = uGlass;
    if (normal.x > 0.5 && uGlass < 0.99) {
      float below = clamp(normal.x / 30.0, 0.0, 1.0);
      alpha = min(uGlass * (0.1 + 1.4 * below * below), 1.0) * away;
    }
    n = vec3(0, 1, 0);  // its normal only carries the step
  }
  vec3 fire = vec3(0);
  if (mat > 1.35 && mat < 1.45) {  // from white over yellow to orange, in whole pixels; uv.y is the height
    float heat = floor(uv.y) + 3.0 * hash(vec2(floor(uv.x), floor(uTime * 9.0))) - 1.0 + 0.5 * abs(uv.x - floor(limit.x) - 8.0);
    fire = heat < 3.0 ? vec3(1.0, 0.97, 0.80) : heat < 6.5 ? vec3(0.98, 0.82, 0.25) : heat < 9.5 ? vec3(0.95, 0.53, 0.13) : vec3(0.82, 0.28, 0.10);
  }
  bool pool = mat > 2.5 && mat < 3.5;
  vec2 surface = world.xz;
  bool lid = mat > 0.14 && mat < 0.16;  // water and fog are inside of the room
  float mirror = 0.0;  // how much this place reflects, see kMirrorFs
  if (uWet > 0.0 && mat < 0.01 && n.y > 0.98) {  // the rain leaves puddles, in whole pixels of the ground
    vec2 q = floor(vec2(world.x, world.z - tall) + 0.01);
    vec2 bent = q + 16.0 * vec2(noise(q / 13.0 + 3.0), noise(q / 13.0 + 57.0));  // no straight edges
    float deep = 0.80 * noise(bent / vec2(31.0, 19.0) + 11.0) + 0.20 * noise(q / 7.0) - (1.0 - 0.33 * uWet);
    if (deep > 0.0) {  // the grey sky lies in them, lightest at the edge that faces away
      float ring = 0.0;
      vec2 c = floor(q / 13.0);
      for (int k = 0; k < 2; k++) {  // drops draw rings
        float t = uTime * 1.1 + hash(c + 5.0 * float(k)) * 7.0, turn = floor(t), r = floor(fract(t) * 9.0);
        vec2 to = q - (c * 13.0 + 3.0 + floor(7.0 * vec2(hash(c + turn * 0.37 + 0.1), hash(c - turn * 0.53 + 0.2))));
        if (uRain > 0.5 && r < 5.0 && abs(length(to * vec2(1.0, 1.5)) - r) < 0.55) ring = 1.0;
      }
      mirror = 0.8;
      t.rgb = mix(t.rgb * 0.80, vec3(0.50, 0.60, 0.68), (deep < 0.018 ? 0.16 : 0.38) + 0.30 * ring);
    }
  }
  bool lamplit = uDark > 1.5;   // no sun gets in here
  if (lamplit && alpha < 1.0 && uLinkAt.z + uLinkAt.y - 8.0 < world.z && away < 0.5) discard;  // nothing dims Link
  if (uRain > 0.0) t.rgb = min(t.rgb * mix(vec3(1), uCoverMix < 0.9 ? vec3(0.76, 0.83, 0.90) : vec3(1.20, 1.28, 1.36), uRain), vec3(1));  // dull light, and lightning
  else if (uCoverMix != 0.0 && !(lid && uCoverMix > 0.0) && (uCoverFigures > 0.5 || mat < 1.5 || mat > 2.1)) {
    // Mixed like the console does it, over the place of the drawing. So it lies on trees as well.
    vec4 over = texelFetch(uCover, ivec2(floor(spot + 0.01) + uCoverAt) & 511, 0);
    if (uCoverMix < 0.0) t.rgb = max(t.rgb - (over.a > 0.5 ? over.rgb : uCoverFixed) * uCoverShare, vec3(0));  // the dark around the light of the lamp
    else if (over.a > 0.5 && !(over.a < 0.9 && mat > 0.1 && mat < 0.28)) {  // no water on the rock around a room
      t.rgb = mix(t.rgb, min((t.rgb + over.rgb) * uCoverMix, vec3(1)), uCoverShare);
      if (over.a < 0.9 && !(mat > 0.1 && mat < 0.28)) pool = true, surface = spot;  // deep water in a palace
    }
  }
  t.rgb = max(t.rgb - uNight, vec3(0));
  if (uMeadow > 0.0 && (mat < 1.5 || mat > 2.5)) {
    bool lies = mat < 0.01 && n.y > 0.9;
    if (t.g > t.r + 0.10 && t.g > t.b + 0.10 && (lies || (mat > 1.2 && mat < 1.3))) {
      vec2 q = floor(vec2(world.x, world.z - tall) + 0.01);
      float wave = noise(vec2(q.x * 0.020 - uTime * 0.95, q.y * 0.034 - uTime * 0.22)) * 0.72 + noise(q * vec2(0.075, 0.11) - vec2(uTime * 1.9, 0.0)) * 0.28;
      float crest = floor(smoothstep(0.50, 0.74, wave) * 3.0 + 0.5) / 3.0, blade = step(0.45, hash(floor(q / vec2(1.0, 2.0))));
      t.rgb = min(t.rgb * (1.0 + uMeadow * (0.10 + 0.16 * blade) * crest * vec3(1.35, 1.0, 0.7)), vec3(1));
    } else if (!lies && t.g > t.b && ((t.b - t.r > 0.08) || (t.r > 0.6 && t.g > t.r + 0.08 && t.b > t.r - 0.01))) {  // the pale stone
      vec2 q = floor(uv);
      float moss = 0.62 * noise(q / 9.0) + 0.38 * noise(q / 3.0) + (n.y > 0.6 ? 0.07 : 0.0), dim = dot(t.rgb, vec3(0.30, 0.59, 0.11));
      float c = floor(q.x / 9.0), stem = abs(q.x - c * 9.0 - 4.0 - floor(1.9 * sin(q.y * 0.45 + c * 2.0) + 0.5));
      bool vine = n.y < 0.6 && hash(vec2(c, floor(q.y / 48.0))) > 0.62 && (stem < 0.5 || (stem < 1.5 && hash(q) > 0.55));
      if (vine) t.rgb = mix(t.rgb, (hash(q + 3.0) > 0.5 ? vec3(0.24, 0.46, 0.13) : vec3(0.15, 0.33, 0.10)), uMeadow);
      else if (moss > 0.60) t.rgb = mix(t.rgb, vec3(0.44, 0.66, 0.20) * (0.35 + 0.95 * dim) * (hash(q) > 0.7 ? 0.82 : 1.0), uMeadow * (moss > 0.65 ? 1.0 : 0.55));
    }
  }
  if (uAir != 0.0) {
    bool figure = mat > 1.5 && mat < 2.5;
    float much = abs(uAir) * (figure ? 0.45 : 1.0);
    if (uAir < 0.0) t.rgb = mix(t.rgb, mix(vec3(dot(t.rgb, vec3(0.30, 0.59, 0.11))), t.rgb, 0.74) * vec3(0.88, 0.95, 0.80), much);
    else {
      if (mat < 0.01 && n.y > 0.9 && t.r > 0.45 && t.g > 0.40 && t.r - t.b > 0.18) {  // veils of sand run over the ground
        vec2 q = floor(vec2(world.x, world.z - tall) + 0.01);
        float bend = 9.0 * noise(q / 47.0), veil = noise(vec2(q.x * 0.021 - uTime * 1.5, (q.y + bend) * 0.17)) * 0.62 + noise(vec2(q.x * 0.06 - uTime * 3.4, (q.y + bend) * 0.43)) * 0.38;
        float a = floor(smoothstep(0.55, 0.80, veil) * 3.0 + 0.5) / 3.0;
        t.rgb = mix(t.rgb, vec3(0.86, 0.77, 0.47), a * (0.16 + 0.50 * uGust) * uAir);
      }
      t.rgb = min(t.rgb * mix(vec3(1), vec3(1.09, 1.02, 0.90), much), vec3(1));
    }
  }
  if (uPeak != 0.0) {
    bool figure = mat > 1.5 && mat < 2.5;
    vec2 q = floor(vec2(world.x, world.z - tall) + 0.01);
    if (uPeak > 0.0) {
      float cloud = 0.65 * noise((q + vec2(-uTime * 13.0, -uTime * 4.0)) / vec2(120.0, 84.0)) + 0.35 * noise((q + vec2(-uTime * 13.0, -uTime * 4.0)) / 38.0);
      t.rgb *= 1.0 - uPeak * vec3(0.34, 0.29, 0.20) * floor(smoothstep(0.50, 0.66, cloud) * 4.0 + 0.5) / 4.0;
    } else {
      t.rgb *= mix(vec3(1), vec3(0.92, 0.76, 0.80), -uPeak * (figure ? 0.4 : 1.0));
      t.rgb = min(t.rgb * (1.0 + uFlash * vec3(0.20, 0.18, 0.34)), vec3(1));
    }
  }
  if (uRealm > 0.5) {
    bool figure = mat > 1.5 && mat < 2.5;
    vec2 q = floor(vec2(world.x, world.z - tall) + 0.01);
    float much = uRealmMix * (figure ? 0.5 : 1.0), grey = dot(t.rgb, vec3(0.30, 0.59, 0.11));
    float far = floor(smoothstep(50.0, 220.0, length(world.xz - vec2(uLinkAt.x, uLinkAt.y + uLinkAt.z))) * 10.0 + 0.5) / 10.0;
    if (uRealm > 3.5 && uRealm < 4.5 && (mat < 0.01 || (mat > 2.5 && mat < 3.5)) && n.y > 0.8) {  // deep water is plain to see. The rain darkens everything, so ask the map itself
      vec3 raw = texelFetch(uMap, ivec2(floor(uv)), 0).rgb;
      if (raw.r < 0.02 && raw.g > 0.28 && raw.g < 0.355 && raw.b < 0.18) t.rgb *= mix(vec3(1), vec3(0.6, 0.62, 0.86), min(uRealmMix * 2.2, 1.0));
    }
    if (uRealm < 1.5) t.rgb = mix(t.rgb, mix(vec3(grey), t.rgb, 0.66) * vec3(0.74, 0.62, 0.86) * mix(1.0, 0.68, far), much);
    else if (uRealm < 2.5) t.rgb = mix(t.rgb, mix(vec3(grey), t.rgb, 0.80) * vec3(0.92, 0.83, 0.74) * mix(1.0, 0.86, far), much);
    else if (uRealm < 3.5) t.rgb = mix(t.rgb, t.rgb * vec3(0.96, 0.87, 0.84), much);
    else if (uRealm < 4.5) t.rgb = mix(t.rgb, mix(vec3(grey), t.rgb, 0.80) * vec3(0.84, 0.92, 0.78) * mix(1.0, 0.80, far), much);
    else if (uRealm < 5.5) {
      if (!figure && mat < 0.01 && n.y > 0.9 && t.r > t.b + 0.04 && t.r > 0.2) {  // frost on the land, thick close to the palace
        float close = 1.0 - smoothstep(260.0, 620.0, distance(q, vec2(3264.0, 3520.0)));
        float f = 0.55 * noise(q / 26.0) + 0.30 * noise(q / 8.0) + 0.15 * hash(q) + 0.30 * close;
        t.rgb = mix(t.rgb, vec3(0.93, 0.93, 0.90) * (0.74 + 0.42 * grey), much * (f > 0.80 ? 0.85 : f > 0.70 ? 0.45 : f > 0.63 ? 0.18 : 0.0));
      }
      t.rgb = mix(t.rgb, min(mix(vec3(grey), t.rgb, 0.80) * vec3(0.84, 0.94, 1.10), vec3(1)), much);
    } else t.rgb = mix(t.rgb, t.rgb * vec3(0.95, 0.90, 0.93), much);
    if ((uRealm > 1.5 && uRealm < 3.5) || uRealm > 5.5) {  // slow, dark clouds
      vec2 c = q + vec2(-uTime * 7.0, -uTime * 2.2);
      float cloud = 0.65 * noise(c / vec2(130.0, 90.0)) + 0.35 * noise(c / 40.0);
      t.rgb *= 1.0 - uRealmMix * vec3(0.38, 0.42, 0.28) * floor(smoothstep(0.48, 0.66, cloud) * 4.0 + 0.5) / 4.0;
      if (uRealm < 3.5) t.rgb = min(t.rgb * (1.0 + uFlash * vec3(0.18, 0.15, 0.34)), vec3(1));
    }
  }
  if (uGloom > 0.0) {
    bool figure = mat > 1.5 && mat < 2.5;
    float far = smoothstep(40.0, 210.0, length(world.xz - vec2(uLinkAt.x, uLinkAt.y + uLinkAt.z)));
    float wood = clamp((t.r - t.b) * 5.0, 0.0, 1.0) * step(t.g, t.r);  // wood and earth stay brown
    vec3 dusk = mix(vec3(dot(t.rgb, vec3(0.30, 0.59, 0.11))), t.rgb, mix(0.68, 1.0, wood)) * mix(vec3(0.56, 0.72, 0.88), vec3(0.72, 0.68, 0.74), wood) * mix(1.0, 0.66, floor(far * 10.0 + 0.5) / 10.0);
    t.rgb = mix(t.rgb, dusk, uGloom * (figure ? 0.55 : 1.0));
  }
  vec3 lit_up = vec3(0), ambient = uAmbient;
  bool shines = (mat > 2.06 && mat < 2.1) || (mat > 1.35 && mat < 1.45);
  if (shines) ambient = vec3(1);
  else if (uLamps > 0 && !(mat > 0.01 && mat < 0.03) && !(mat > 0.1 && mat < 0.35) && !(uDark > 0.5 && mat > 1.5 && mat < 2.1 && uCoverFigures < 0.5)) {
    bool figure = mat > 1.5 && mat < 2.1;
    lit_up = lamps(texelMiddle(figure), n, figure);
  }
  vec3 glow = pow(t.rgb, vec3(2.2)) * lit_up;  // also of what the dark hides
  if (uKeys + uScorches + uWaves > 0 && !shines && !(mat > 0.01 && mat < 0.03) && !(mat > 0.1 && mat < 0.35)) {
    bool figure = mat > 1.5 && mat < 2.1;
    vec3 p = texelMiddle(figure), own = pow(t.rgb, vec3(2.2)), grey = vec3(dot(own, vec3(0.30, 0.59, 0.11)));
    vec3 k = uKeys > 0 ? keys(p, n, figure) : vec3(0);
    k = k / (1.0 + 0.48 * max(k.r, max(k.g, k.b)));
    glow += mix(own, grey, 0.45) * k * (figure ? 0.7 : 1.35) + 0.006 * k;
    if (figure && uKeys > 0) glow += k * rim() * 0.30;
    for (int i = 0; i < uWaves; i++) {
      float past = uWave[i].z - distance(p.xz, uWave[i].xy), band = past < 0.0 ? smoothstep(-5.0, 0.0, past) : exp(-past / 20.0);
      glow += (mix(own, grey, 0.6) * 2.2 + 0.10) * uWaveColour[i] * uWave[i].w * floor(band * 6.0 + 0.5) / 6.0;
    }
    if (uScorches > 0 && mat < 0.01 && n.y > 0.7 && all(greaterThan(p.xz, uBurnt.xy)) && all(lessThan(p.xz, uBurnt.zw))) {  // burnt ground: glowing cracks that cool down
      vec2 q = floor(vec2(world.x, world.z - tall) + 0.01);
      float heat = 0.0, burnt = 0.0, frost = 0.0;
      for (int i = 0; i < uScorches; i++) {
        float in_it = 1.0 - length((p.xz - uScorch[i].xy) * vec2(1.0, 1.15)) / uScorch[i].z;
        if (in_it > 0.0 && uScorch[i].w < 0.0) frost = max(frost, min(in_it * 2.2, 1.0) * min(-uScorch[i].w * 2.0, 1.0));  // below zero: rime
        else if (in_it > 0.0) heat = max(heat, uScorch[i].w * min(in_it * 2.0, 1.0)), burnt = max(burnt, min(in_it * 3.0, 1.0) * min(uScorch[i].w * 2.0, 1.0));
      }
      if (frost > 0.0) {
        float crystal = max(1.0 - abs(noise(q / 4.0) - 0.5) * 5.0, 0.0) * 0.7 + 0.5 * hash(q);
        float ice = floor(clamp(frost * 1.5 - 0.75 + crystal * 0.75, 0.0, 1.0) * 4.0 + 0.5) / 4.0;
        t.rgb = mix(t.rgb, vec3(0.74, 0.90, 1.0), 0.72 * ice), glow += ice * vec3(0.02, 0.05, 0.09);
      }
      if (burnt > 0.0) {
        float crack = abs(noise(q / 5.0) - 0.5) * 2.0 + 0.25 * hash(q);
        float hot = floor(clamp((heat * 0.75 - crack) * 2.2, 0.0, 1.0) * 4.0 + 0.5) / 4.0;
        t.rgb *= 1.0 - 0.55 * floor(burnt * 3.0 + 0.5) / 3.0, glow *= 1.0 - 0.65 * burnt;
        glow += hot * mix(vec3(0.55, 0.05, 0.0), vec3(0.95, 0.30, 0.03), hot);
      }
    }
  }
  if (uPanes > 0 && uEvening > 0.0 && (mat < 0.5 || (mat > 0.9 && mat < 1.2))) {
    vec3 p = vec3(world.x, tall, world.z);
    bool dark = max(t.r, max(t.g, t.b)) < 0.36;
    for (int k = 0; k < uPanes; k++) {
      vec3 d = abs(p - uPane[k].xyz);
      float kind = uPane[k].w;
      if (kind < 1.5 ? dark && d.x < 5.0 && d.y < 5.0 && d.z < 5.0 : kind < 2.5 ? dark && d.x < 9.0 && d.y < 4.5 && d.z < 5.0 : length(d) < 8.5) {
        glow += pow(kind < 2.5 ? vec3(1.0, 0.76, 0.34) : mix(t.rgb, vec3(1.0, 0.88, 0.55), 0.6), vec3(2.2)) * uEvening * (uFilters > 0.5 ? 1.8 : 1.0);
        break;
      }
    }
  }
  if (uDay.a < 0.999 || uDay.rgb != vec3(1)) {
    vec3 seen_by = mix(vec3(dot(t.rgb, vec3(0.30, 0.59, 0.11))), t.rgb, uDay.a) * uDay.rgb;
    t.rgb = min(mix(t.rgb, seen_by, shines ? 0.0 : mat > 1.5 && mat < 2.1 ? 0.75 : 1.0), vec3(1));  // figures stay a little easier to see
  }
  if (uDots > 0 && n.y > 0.5 && (mat < 0.01 || (mat > 0.04 && mat < 0.1) || (mat > 0.9 && mat < 1.2) || (mat > 2.5 && mat < 3.5))) {
    // Close to a fire the shadow that falls away from it takes its place.
    float spot_dark = dots(texelMiddle(false)) * (1.0 - 0.60 * clamp(max(lit_up.r, max(lit_up.g, lit_up.b)) * 2.2 - 0.15, 0.0, 1.0));
    t.rgb *= pow(1.0 - spot_dark, 0.65);
    glow *= 1.0 - 0.6 * spot_dark;
  }
  if (uDark > 0.5) {
    bool figure = mat > 1.5 && mat < 2.5, beyond = mat > 0.1 && mat < 0.28;
    vec3 dim = max(t.rgb - uCoverFixed, vec3(0));
    if (uDark > 1.5 && !beyond) dim = max(dim, t.rgb * lamp(figure) * (figure ? 1.0 : unshaded(texelMiddle(false), vec3(uLinkAt.x, uLinkAt.y + 12.0, uLinkAt.y + uLinkAt.z), 0xffe, 0.42, 5.0, 42.0)) * (uFilters > 0.5 ? vec3(1.12, 0.98, 0.78) : vec3(1)));
    if (!figure || uCoverFigures > 0.5) t.rgb = dim;
  }
  vec3 albedo = pow(t.rgb, vec3(2.2));
  if (mat > 1.35 && mat < 1.45) {  // fire shines by itself
    color = vec4(pow(fire, vec3(2.2)) * (uFilters > 0.5 ? vec3(2.4, 1.9, 1.3) : vec3(1)) * inside, alpha);
    aux = vec4(viewZ, 0, 1, 1);
    return;
  }
  // Pull the neon greens of the SNES palette towards moss.
  float green = clamp((albedo.g - max(albedo.r, albedo.b)) * 3.0, 0.0, 1.0);
  if (uFilters > 0.5 && (mat < 1.5 || mat > 2.5)) albedo = mix(albedo, albedo * vec3(1.25, 0.72, 0.80), green);
  vec3 flat_n = n;
  if ((mat > 0.005 && mat < 0.007) || (mat > 0.021 && mat < 0.023)) albedo *= 0.66;  // the back of a doorway
  if ((mat > 0.007 && mat < 0.009) || (mat > 0.023 && mat < 0.025)) albedo *= 0.56;  // its sides
  if (pool && !(mat > 1.5 && mat < 2.5) && n.y > 0.95) mirror = 1.0;
  if (pool) {  // water moves and glints, with and without filters
    vec2 q = floor(surface);
    float a = noise(q / 7.0 + vec2(uTime * 0.7, uTime * 0.25)), b = noise(q / 4.0 - vec2(uTime * 0.4, -uTime * 0.5));
    float wave = a * b;
    vec3 ripple = normalize(vec3((a - 0.5) * 0.35, 1.0, (b - 0.5) * 0.35));
    float level = smoothstep(0.8, 0.95, n.y);  // the walls of a channel only shimmer, else the glints run down in streaks
    if (level >= 1.0) n = ripple;
    vec3 v = normalize(uEye - world), h = normalize(v + uSunDir);
    gloss = pow(max(dot(ripple, h), 0.0), 90.0) * 1.6 + smoothstep(0.42, 0.62, wave) * 0.35;
    gloss *= level;
    albedo *= 0.85 + 0.4 * a;
  }
  if (uFilters < 0.5) {
    // Plain picture: flat ground in the sun has exactly the colours of the original,
    // slopes and shadows only get darker.
    float lit = mat > 1.5 && mat < 2.1 ? 1.0 : clamp(dot(flat_n, uSunDir) / uSunDir.y, 0.0, 1.0);
    bool sky = mat > 0.1 && mat < 0.4;  // far away, nothing casts a shadow there
    float shade = sky || lamplit || (mat > 2.06 && mat < 2.1) ? 1.0 : 0.40 + 0.60 * mix(0.80, lit * hardShadow(), uSunPower);
    // The glints go out with the picture when the game fades it, and in dark rooms.
    vec3 glint = pool ? gloss * vec3(1.0, 0.97, 0.90) * pow(clamp(max(t.r, max(t.g, t.b)) / 0.45, 0.0, 1.0), 2.5) : vec3(0);
    shade = mix(shade, max(shade, 0.85), clamp(max(lit_up.r, lit_up.b) * 1.5, 0.0, 1.0));  // close to a fire the other light hardly counts
    if (mat > 0.065 && mat < 0.075) albedo *= 0.3;  // a sheer drop
    color = vec4(((albedo + glint) * shade * ambient + glow) * inside, alpha);
    aux = vec4(viewZ, mirror, mat > 0.9 && mat < 2.5 ? 1.0 : 0.0, 1);  // the third: something that stands there
    return;
  }
  float ndl = max(dot(n, uSunDir), 0.0);
  if (mat > 1.5 && mat < 2.1) ndl = 0.62;     // figures are flat cards: light them evenly
  float s = mat > 0.1 && mat < 0.4 ? 1.0 : mix(0.72, shadow(), uSunPower);  // nothing casts a shadow on the pattern around a room
  vec3 light = uSunColor * ndl * s + mix(uBounceColor, uSkyColor, n.y * 0.5 + 0.5);
  if (lamplit || (mat > 2.06 && mat < 2.1)) light = vec3(1.25);
  vec3 c = albedo * light * ambient + glow * 1.15 + gloss * uSunColor * (0.3 + 0.7 * s);
  if (mat > 0.065 && mat < 0.075) c *= 0.3;  // a sheer drop
  c = mix(c, uFog, uDark > 0.5 ? 0.0 : smoothstep(uFogStart, uFogEnd, viewZ) * 0.75);
  color = vec4(c * inside, alpha);
  aux = vec4(viewZ, mirror, mat > 0.9 && mat < 2.5 ? 1.0 : 0.0, 1);  // the third: something that stands there
}
)";

static const char kScreenVs[] = R"(#version 330 core
out vec2 uv;
void main() { vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0; uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0, 1); }
)";
// The sky behind the pyramid: always at the same place of the screen, everything else is drawn over it.
static const char kFarSkyFs[] = R"(#version 330 core
layout(location=0) out vec4 color;
uniform sampler2D uCover; uniform vec4 uFarSky; uniform float uTop; uniform vec3 uTint = vec3(1);
void main() {
  ivec2 p = ivec2(floor(vec2(gl_FragCoord.x, uTop - gl_FragCoord.y) / uFarSky.z + uFarSky.xy));
  color = vec4(pow(texelFetch(uCover, ivec2(p.x & 511, clamp(p.y, 0, 160)), 0).rgb * uTint, vec3(2.2)), 1);
}
)";
// The light of a spell in the smoke above the ground. What stands before it cuts dark lanes into it. Drawn in the
// pixels of the figures: each looks along its way through the lowest 100 pixels of the air.
static const char kSmokeFs[] = R"(#version 330 core
in vec2 uv; out vec4 o;
uniform sampler2D uAux; uniform mat4 uBack; uniform vec3 uEye, uFwd; uniform float uBase, uTime, uThick;
)" HD2D_KEYS_GLSL R"(
float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p); f = f * f * (3 - 2 * f);
  return mix(mix(hash(i), hash(i + vec2(1,0)), f.x), mix(hash(i + vec2(0,1)), hash(i + vec2(1,1)), f.x), f.y);
}
void main() {
  vec4 b = uBack * vec4(uv * 2.0 - 1.0, 1, 1);
  vec3 dir = normalize(b.xyz / b.w - uEye), sum = vec3(0);
  float from = (uEye.y - (uBase + 100.0) * uStretch) / max(-dir.y, 0.05), to = min(texture(uAux, uv).r / dot(dir, uFwd), from + 420.0);
  if (to <= from) discard;
  const int kSteps = 24;
  float wide = (to - from) / float(kSteps);
  for (int s = 0; s < kSteps; s++) {
    vec3 p = uEye + dir * (from + (float(s) + 0.5) * wide);
    p.y /= uStretch;
    float up = max(p.y - uBase, 0.0), thick = exp(-up / 40.0) * (0.35 + 1.1 * noise(p.xz / 27.0 + vec2(uTime * 0.5, up * 0.05 - uTime * 0.3)));
    for (int i = 0; i < uKeys; i++) {
      vec3 d = uKey[i].xyz - p;
      float far = dot(d, d) / (uKey[i].w * uKey[i].w);
      if (far >= 1.0 || max(uKeyColour[i].r, uKeyColour[i].b) < 0.01) continue;
      sum += uKeyColour[i] * thick * abs(keySeen(i, p)) * (0.55 * (1.0 - far) * (1.0 - far) + 1.6 / (1.0 + dot(d, d) / 420.0));
    }
  }
  sum *= wide * uThick;
  float most = max(sum.r, max(sum.g, sum.b));
  sum /= 1.0 + 0.8 * most;
  most = max(sum.r, max(sum.g, sum.b));
  if (most < 0.0002) discard;
  o = vec4(sum * pow(floor(pow(most, 1.0 / 2.2) * 40.0 + 0.5) / 40.0, 2.2) / most, 0);  // steps that look alike in the dark, too
}
)";
// What stands behind water and puddles, mirrored in them: follows the ray through the finished picture.
// Alpha: how sure it is, below zero where nothing reflects.
static const char kMirrorFs[] = R"(#version 330 core
out vec4 o;
uniform vec2 uSize; uniform float uPx; uniform sampler2D uTex, uAux; uniform mat4 uBack, uViewProj; uniform vec3 uEye, uFwd; uniform float uTime, uStanding;  // 1: only what stands is mirrored, not the walls
float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p); f = f * f * (3 - 2 * f);
  return mix(mix(hash(i), hash(i + vec2(1,0)), f.x), mix(hash(i + vec2(0,1)), hash(i + vec2(1,1)), f.x), f.y);
}
vec3 seen(vec3 p) { vec4 c = uViewProj * vec4(p, 1); return vec3(c.xy / c.w * 0.5 + 0.5, c.w); }
void main() {
  o = vec4(0, 0, 0, -1);
  vec2 uv = min(gl_FragCoord.xy * uPx, uSize - 0.5) / uSize;
  vec2 here = textureLod(uAux, uv, 0.0).rg;
  if (here.g < 0.01) return;
  o = vec4(0);
  vec4 b = uBack * vec4(uv * 2.0 - 1.0, 1, 1);
  vec3 dir = normalize(b.xyz / b.w - uEye), p = uEye + dir * (here.r / dot(dir, uFwd));
  vec2 q = floor(p.xz);
  vec3 n = normalize(vec3((noise(q / vec2(9.0, 4.0) + vec2(uTime * 0.6, uTime * 0.9)) - 0.5) * 0.16, 1.0, 0.0));
  vec3 ray = reflect(dir, n);
  const float kStep = 3.0;
  for (int i = 1; i <= 44; i++) {
    float way = float(i) * kStep;
    vec3 at = seen(p + ray * way);
    if (any(lessThan(at.xy, vec2(0))) || any(greaterThan(at.xy, vec2(1)))) return;
    vec2 there = textureLod(uAux, at.xy, 0.0).rg;
    float past = at.z - there.r;
    if (past < 0.3 || past > 9.0 || there.g > 0.01) continue;
    if (uStanding > 0.5 && textureLod(uAux, at.xy, 0.0).b < 0.5) continue;  // steep walls only come out as smears
    float lo = way - kStep, hi = way;
    for (int k = 0; k < 4; k++) {
      float mid = (lo + hi) * 0.5; vec3 m = seen(p + ray * mid);
      if (m.z > textureLod(uAux, m.xy, 0.0).r + 0.3) hi = mid; else lo = mid;
    }
    at = seen(p + ray * hi);
    vec2 rim = smoothstep(vec2(0), vec2(0.06), min(at.xy, 1.0 - at.xy));
    float a = rim.x * rim.y * (1.0 - smoothstep(50.0, 132.0, hi));
    o = vec4(min(textureLod(uTex, at.xy, 0.0).rgb, vec3(6)) * a, a);
    return;
  }
}
)";
// Blurs it, more along the height than across, and only with what lies on water itself.
static const char kMirrorSoftFs[] = R"(#version 330 core
out vec4 o; uniform sampler2D uTex;
void main() {
  ivec2 at = ivec2(gl_FragCoord.xy), most = textureSize(uTex, 0) - 1;
  vec4 sum = vec4(0); float all = 0.0;
  for (int y = -4; y <= 4; y++) for (int x = -2; x <= 2; x++) {
    vec4 t = texelFetch(uTex, clamp(at + ivec2(x, y), ivec2(0), most), 0);
    if (t.a < 0.0) continue;
    float w = exp(-float(x * x) / 2.0 - float(y * y) / 9.0);
    sum += t * w, all += w;
  }
  o = all > 0.0 ? sum / all : vec4(0);
}
)";
static const char kMirrorMixFs[] = R"(#version 330 core
out vec4 o; uniform sampler2D uTex, uAux; uniform float uPx;
void main() {
  float much = texelFetch(uAux, ivec2(gl_FragCoord.xy), 0).g * 0.5;
  if (much < 0.01) discard;
  o = texelFetch(uTex, ivec2(gl_FragCoord.xy / uPx), 0) * much;
}
)";
// Ambient occlusion from view depth
static const char kAoFs[] = R"(#version 330 core
in vec2 uv; out vec4 o;
uniform sampler2D uAux; uniform vec2 uTan;
float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
vec3 pos(vec2 q) { return vec3((q * 2.0 - 1.0) * uTan, 1.0) * texture(uAux, q).r; }
void main() {
  vec3 p = pos(uv), n = cross(dFdy(p), dFdx(p));
  n /= max(length(n), 1e-9);
  float radius = 14.0, sum = 0.0, a = hash(gl_FragCoord.xy) * 6.283;
  for (int i = 0; i < 10; i++) {
    float r = (float(i) + 0.5) / 10.0, t = a + float(i) * 2.39996;
    vec3 d = pos(uv + vec2(cos(t), sin(t)) * r * radius / p.z / uTan * 0.5) - p;
    float l = length(d);
    sum += max(dot(d, n) / (l + 0.01) - 0.12, 0.0) * smoothstep(radius * 1.6, 0.0, l);
  }
  o = vec4(1.0 - clamp(sum / 10.0 * 2.6, 0.0, 0.75));
}
)";
static const char kBlurFs[] = R"(#version 330 core
in vec2 uv; out vec4 o; uniform sampler2D uTex; uniform vec2 uStep;
void main() {
  o = texture(uTex, uv) * 0.227;
  o += (texture(uTex, uv + uStep * 1.385) + texture(uTex, uv - uStep * 1.385)) * 0.316;
  o += (texture(uTex, uv + uStep * 3.231) + texture(uTex, uv - uStep * 3.231)) * 0.0703;
}
)";
static const char kBrightFs[] = R"(#version 330 core
in vec2 uv; out vec4 o; uniform sampler2D uTex; uniform float uFrom;
void main() {
  // Only what is brighter than anything the sun can light up shines: fire, magic, glints. The day itself does not.
  vec3 c = clamp(texture(uTex, uv).rgb, 0.0, 60.0); float l = max(c.r, max(c.g, c.b)), past = max(l - uFrom, 0.0);
  o = vec4(c / max(l, 0.001) * min(past * past / (past + 0.35), 3.0), 1);
}
)";
// Depth of field: gathers a disc whose size follows the distance to the focus plane.
// Runs at half size; alpha says how much of it to use over the sharp picture.
static const char kDofFs[] = R"(#version 330 core
in vec2 uv; out vec4 o; uniform sampler2D uTex, uAux, uAo; uniform float uFocus, uAspect, uStrength;
float coc(float z) {
  float d = (z - uFocus) / uFocus;
  return clamp((abs(d) - (d < 0.0 ? 0.19 : 0.17)) * (d < 0.0 ? 2.0 : 1.7), 0.0, 1.0);
}
void main() {
  float z = texture(uAux, uv).r, c = coc(z);
  vec4 sum = vec4(texture(uTex, uv).rgb * texture(uAo, uv).r, 1);
  float r = 0.0085 * uStrength, near = 0.0;
  if (c <= 0.0) {  // the sharp middle of the picture: nothing to do, unless something blurred stands close by
    float most = 0.0;
    for (int i = 0; i < 6; i++) most = max(most, coc(texture(uAux, uv + vec2(cos(float(i) * 1.047) / uAspect, sin(float(i) * 1.047)) * r).r));
    if (most <= 0.0) { o = vec4(sum.rgb, 0); return; }
  }
  for (int i = 1; i < 24; i++) {
    float d = sqrt(float(i) / 24.0), t = float(i) * 2.39996;
    vec2 q = uv + vec2(cos(t) / uAspect, sin(t)) * d * r;
    float qz = texture(uAux, q).r, qc = coc(qz);
    float w = smoothstep(d - 0.15, d + 0.1, qz > z ? min(qc, max(c, 0.001)) : qc);
    vec3 s = texture(uTex, q).rgb * texture(uAo, q).r;
    w *= 1.0 + 1.5 * smoothstep(0.7, 1.6, max(s.r, max(s.g, s.b)));
    if (qz < z) near += min(w, 1.0);
    sum += vec4(s, 1) * w;
  }
  o = vec4(sum.rgb / sum.a, max(c, near / 23.0 * 1.6));
}
)";
// The way through the mirror: every line of the picture is moved to the side, in whole pixels.
static const char kWarpFs[] = R"(#version 330 core
in vec2 uv; layout(location=0) out vec4 color; layout(location=1) out vec4 aux;
uniform sampler2D uTex, uAux; uniform float uWave[30]; uniform vec4 uRing;
void main() {
  ivec2 size = textureSize(uTex, 0), at = ivec2(gl_FragCoord.xy);
  float line = clamp((1.0 - (float(at.y) + 0.5) / float(size.y)) * 27.0, 0.0, 28.0); int i = int(line);
  at.x += int(round(mix(uWave[i], uWave[i + 1], fract(line)) * float(size.y) / 224.0));
  // The edge of the ring bends what lies behind it.
  vec2 off = gl_FragCoord.xy - uRing.xy; float d = length(off), past = (d - uRing.z) / (float(size.y) * 0.09);
  at -= ivec2(round(off / max(d, 1.0) * uRing.w * past * exp(-past * past) * float(size.y) / 224.0));
  at.y = clamp(at.y, 0, size.y - 1);
  at.x = at.x < 0 ? -at.x : at.x >= size.x ? 2 * size.x - 2 - at.x : at.x;
  color = vec4(texelFetch(uTex, at, 0).rgb, 0); aux = texelFetch(uAux, at, 0);
}
)";
static const char kFinalFs[] = R"(#version 330 core
)" HD2D_REFINE_GLSL R"(
in vec2 uv; out vec4 o;
uniform sampler2D uTex, uBloom, uHud, uFlat, uSharp, uAo; uniform float uBrightness, uMix, uAspect, uHudOn, uHudTop, uFlatAspect, uFilters, uWhite, uExposure; uniform vec2 uSize; uniform vec4 uGlow; uniform vec3 uIris;
vec3 tone(vec3 x) { x *= 0.92; return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
void main() {
  vec3 c;
  if (uFilters > 0.5) {
  vec4 soft = texture(uTex, uv);
  c = mix(texture(uSharp, uv).rgb * texture(uAo, uv).r, soft.rgb, smoothstep(0.03, 0.22, soft.a)) * uExposure;
  // Each colour keeps its hue and the drawing its contrast: mostly the brightness is bent, not every channel on its own.
  float bright = max(dot(c, vec3(0.30, 0.59, 0.11)), 1e-4);
  c = mix(tone(c), min(c * tone(vec3(bright)).r / bright, vec3(1.0)), 0.65);
  vec3 shine = texture(uBloom, uv).rgb; shine /= 1.0 + 0.8 * max(shine.r, max(shine.g, shine.b));
  c += shine * 0.75 * (1.0 - 0.75 * c);  // where the picture is bright already it adds little
  c = pow(c, vec3(1.0 / 2.2));
  float l = dot(c, vec3(0.299, 0.587, 0.114));
  c = mix(vec3(l), c, 0.96);
  c = mix(c, c * mix(vec3(0.90, 0.97, 1.10), vec3(1.06, 1.01, 0.93), smoothstep(0.15, 0.75, l)), 0.7);
  vec2 q = uv - 0.5; c *= 1.0 - smoothstep(0.35, 0.95, length(q * vec2(1.0, 0.95))) * 0.55;
  } else {
    c = pow(clamp(texture(uSharp, uv).rgb, 0.0, 1.0), vec3(1.0 / 2.2));
  }
  if (uWhite >= 0.0) {
    // The light comes in from all sides to Link, and from him the new world opens in a ring. He himself stays as he is.
    float dot = max(floor(uSize.y / 224.0), 1.0), far = length((floor((gl_FragCoord.xy - uGlow.xy) / dot) + 0.5) * dot) / uGlow.z;
    float w = uGlow.w < 0.5 ? smoothstep(0.0, 1.0, (far - 1.0 + uWhite * 1.7) / 0.7) : smoothstep(0.0, 1.0, 1.0 + (far - (1.0 - uWhite) * 1.5) / 0.4);
    c = mix(c, vec3(1), w * (1.0 - clamp(texture(uSharp, uv).a, 0.0, 1.0)));
  }
  // Hearts, rupees and texts: whole screen pixels as well.
  float hs = max(floor(uSize.y / 224.0), 1.0);
  vec2 h = (vec2(gl_FragCoord.x, uSize.y - gl_FragCoord.y) - floor((uSize - vec2(256, 224) * hs) * 0.5)) / hs, part = fract(h);
  h = floor(h);
  // The counters go to the upper left corner and the hearts to the upper right one. Texts and the menu stay in the
  // middle. uHudTop: the row in which the counters begin, it moves when the menu opens.
  float row = h.y + 8.0 - uHudTop;
  if (row >= 0.0 && row < 72.0) {
    float wide = floor(uSize.x / hs), left = floor(gl_FragCoord.x / hs), right = wide - 1.0 - left;
    if (left < wide * 0.5) h.x = left + 14.0 < 160.0 ? left + 14.0 : -1.0;
    else h.x = 247.0 - right >= 160.0 ? 247.0 - right : -1.0;
    h.y += 8.0, part.x = fract(gl_FragCoord.x / hs);
  } else if (h.y + 0.5 > uHudTop && h.y < uHudTop + 72.0) h.x = -1.0;
  if (uHudOn > 0.5 && h.x >= 0.0 && h.x < 256.0 && h.y >= 0.0 && h.y < 224.0) {
    vec4 t;
    if (uRefine > 0 && uHudTop < 999.0) t = refine(uHud, h + part, vec4(0, 0, 256, 224)), c = c * (1.0 - t.a) + t.rgb;
    else t = texelFetch(uHud, ivec2(h), 0), c = mix(c, t.rgb, t.a);
  }
  c *= uBrightness;
  if (uIris.z >= 0.0 && length((floor((gl_FragCoord.xy - uIris.xy) / hs) + 0.5) * hs) >= uIris.z) c = vec3(0);
  vec2 f = uAspect > uFlatAspect ? vec2((uv.x - 0.5) * uAspect / uFlatAspect + 0.5, uv.y) : vec2(uv.x, (uv.y - 0.5) * uFlatAspect / uAspect + 0.5);
  vec3 flat2d = all(greaterThan(f, vec2(0))) && all(lessThan(f, vec2(1))) ? (uRefine > 0 && textureSize(uFlat, 0).y < 400 ? refine(uFlat, vec2(f.x, 1.0 - f.y) * vec2(textureSize(uFlat, 0)), vec4(0, 0, textureSize(uFlat, 0))) : texture(uFlat, vec2(f.x, 1.0 - f.y))).rgb : vec3(0);
  o = vec4(mix(flat2d, c, uMix), 1);
  ivec2 fps = ivec2(floor(gl_FragCoord.xy / hs)) - 4;  // the frame rate in the lower left corner, whatever happens. It lies below the texts.
  if (fps.x >= 0 && fps.y >= 0 && fps.x < 256 && fps.y < 16) { vec4 t = texelFetch(uHud, ivec2(fps.x, 239 - fps.y), 0); o.rgb = mix(o.rgb, t.rgb, t.a); }
}
)";
// Link below the magic cape: glass that bends what is behind it, a rim of light, a gleam that runs over him.
// Everything in whole pixels of the figure. uOn: how far the cape has taken effect, he dissolves pixel by pixel.
static const char kCloakVs[] = R"(#version 330 core
layout(location=1) in vec2 aUV; layout(location=2) in vec3 aPlace; layout(location=3) in float aMat;
out vec2 uv;
void main() { uv = aUV, gl_Position = vec4(aPlace, 1); }
)";
// The dark trail of a boomerang or an arrow, over the picture of the world. aLean: how dense it is.
static const char kShadeVs[] = R"(#version 330 core
layout(location=1) in vec2 aUV; layout(location=2) in vec3 aPlace; layout(location=4) in float aLean;
out vec2 uv; flat out float dense;
void main() { uv = aUV, dense = aLean, gl_Position = vec4(aPlace, 1); }
)";
static const char kShadeFs[] = R"(#version 330 core
in vec2 uv; flat in float dense; layout(location=0) out vec4 color; uniform sampler2D uSprites;
void main() {
  vec4 own = texelFetch(uSprites, ivec2(floor(uv)), 0);
  if (own.a < 0.5) discard;
  color = vec4(pow(own.rgb, vec3(2.2)) * 0.10 + vec3(0.004, 0.004, 0.012), dense);
}
)";
static const char kCloakFs[] = R"(#version 330 core
in vec2 uv; layout(location=0) out vec4 color;
uniform sampler2D uBehind, uSprites; uniform vec2 uFrom; uniform float uTime, uDot, uOn, uFilters, uMoves;
float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
void main() {
  ivec2 at = ivec2(floor(uv)), from = ivec2(uFrom);
  vec4 own = texelFetch(uSprites, at, 0);
  if (own.a < 0.5) discard;
  vec2 p = vec2(at - from);
  float light = uFilters > 0.5 ? 1.25 : 1.0;
  vec3 link = pow(own.rgb, vec3(2.2)) * light;
  float turn = hash(p + 7.0);
  if (turn > uOn) { color = vec4(turn - uOn < 0.12 && uOn > 0.01 ? vec3(0.75, 0.95, 1.2) * light : link, 1); return; }
  int open = 0;
  for (int k = 0; k < 4; k++) {
    ivec2 q = at + ivec2(k == 0 ? 1 : k == 1 ? -1 : 0, k == 2 ? 1 : k == 3 ? -1 : 0) - from;
    if (any(lessThan(q, ivec2(0))) || any(greaterThan(q, ivec2(63))) || texelFetch(uSprites, q + from, 0).a < 0.5) open++;
  }
  float step8 = floor(uTime * 12.0) / 12.0;
  vec2 bend = vec2(sin(p.y * 0.55 + step8 * 3.0) * 2.2 + sin(p.x * 0.9 - step8 * 2.0), cos(p.x * 0.6 + step8 * 2.4) * 1.6);
  if (open > 0) bend *= 1.8;
  ivec2 size = textureSize(uBehind, 0);
  vec3 c = texelFetch(uBehind, clamp(ivec2(gl_FragCoord.xy + round(bend) * uDot), ivec2(0), size - 1), 0).rgb;
  float shape = dot(own.rgb, vec3(0.3, 0.59, 0.11));
  // A trace of his face and clothes: the drawn lines darken the glass, the light places brighten it.
  c = c * vec3(0.72, 0.84, 0.98) * (shape < 0.12 ? 0.62 : 1.0) + max(shape - 0.25, 0.0) * vec3(0.20, 0.27, 0.34) * light;
  float run = p.x * 0.55 + p.y - step8 * 34.0, band = mod(run, 74.0);        // the gleam comes back every two seconds
  float gleam = band < 3.0 ? 0.55 : band < 7.0 ? 0.25 : 0.0;
  float rim = open > 0 ? 0.26 + 0.20 * uMoves + 0.18 * floor(2.0 * hash(floor(p / 3.0) + floor(uTime * 5.0))) : 0.0;
  float spark = hash(p * 1.7 + floor(uTime * 7.0)) > 0.988 ? 0.7 : 0.0;
  c += (gleam * (open > 0 ? 1.5 : 1.0) + rim + spark) * vec3(0.62, 0.90, 1.05) * light;
  color = vec4(max(c, vec3(0)), 1);
}
)";
// Rain: small rectangles of whole pixels, set up in Renderer::DrawRain.
static const char kRainVs[] = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec2 aOffset; layout(location=2) in vec4 aColor;
uniform mat4 uViewProj; uniform vec2 uPixel;
out vec4 color;
void main() {
  vec4 p = uViewProj * vec4(aPos, 1);
  p.xy = (floor(p.xy / p.w / uPixel + 0.5) + aOffset) * uPixel * p.w;
  p.z -= 0.0015 * p.w;  // a little to the front, or the ground hides the near side of a ring
  gl_Position = p, color = aColor;
}
)";
static const char kRainFs[] = R"(#version 330 core
in vec4 color; layout(location=0) out vec4 o; uniform vec3 uTint = vec3(1);
void main() { o = vec4(color.rgb * uTint, color.a); }
)";
static const char kMoteVs[] = R"(#version 330 core
layout(location=0) in vec4 aSeed;
uniform mat4 uViewProj; uniform float uTime, uSize; uniform vec3 uCenter;
out float fade;
void main() {
  vec3 box = vec3(420, 90, 340);
  vec3 p = aSeed.xyz * box + vec3(uTime * (3.0 + 5.0 * aSeed.w), sin(uTime * 0.6 + aSeed.w * 40.0) * 4.0, uTime * 2.0);
  p = mod(p - uCenter, box) - box * 0.5 + uCenter; p.y = mod(p.y, 90.0) + 4.0;
  gl_Position = uViewProj * vec4(p, 1);
  gl_PointSize = uSize * (0.6 + aSeed.w) / gl_Position.w;
  fade = 0.35 + 0.65 * pow(0.5 + 0.5 * sin(uTime * (0.7 + aSeed.w) + aSeed.x * 50.0), 2.0);
}
)";
static const char kMoteFs[] = R"(#version 330 core
in float fade; layout(location=0) out vec4 o; uniform vec3 uColor;
void main() { float d = length(gl_PointCoord - 0.5) * 2.0; o = vec4(uColor * fade * smoothstep(1.0, 0.2, d), 0); }
)";

}  // namespace hd2d
