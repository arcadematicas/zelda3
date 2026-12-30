// Draws what stage.h describes. Part of renderer.cpp.

// ------------------------------------------------------------- the map as a relief --
static const char kReliefVs[] = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aColor;
uniform mat4 uViewProj; out vec3 c; out vec3 at;
void main() { c = aColor.rgb, at = aPos, gl_Position = uViewProj * vec4(aPos, 1); }
)";
static const char kReliefFs[] = R"(#version 330 core
in vec3 c; in vec3 at; out vec4 o;
uniform sampler2D uClouds; uniform float uSky, uTime, uBright;
void main() {
  vec3 x = c;
  if (uSky > 0.5) {
    x = texture(uClouds, (floor(at.xz + vec2(uTime * 1.6, 0)) + 0.5) / 512.0).rgb;
    float far = length((at.xz - vec2(256, 262)) * vec2(1.0, 1.0));
    x = mix(x, x * vec3(0.80, 0.88, 1.0), smoothstep(150.0, 420.0, far));
  }
  o = vec4(x * uBright, 1);
}
)";

// ------------------------------------------------------------- pictures and bodies --
static const char kGoldVs[] = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aColor; out vec4 c;
void main() { c = aColor, gl_Position = vec4(aPos.xy, 0, 1); }
)";
static const char kGoldFs[] = R"(#version 330 core
in vec4 c; out vec4 o; void main() { o = c; }
)";
// One layer over all of the picture, in whole pixels of the original.
static const char kLayerFs[] = R"(#version 330 core
)" HD2D_REFINE_GLSL R"(
in vec2 uv; out vec4 o;
uniform sampler2D uTex; uniform vec2 uSize, uShift; uniform float uDot, uBright, uMode, uTime, uZoom; uniform vec3 uGold[4]; uniform float uGolds;
vec4 at(ivec2 p) { return p.x < 0 || p.y < 0 || p.x > 255 || p.y > 223 ? vec4(0) : texelFetch(uTex, p, 0); }
int fold(int x) {  // the hall is wider than the original picture: its outermost folds go on
  if (x >= 0 && x < 256) return x;
  bool right = x > 255; int d = right ? x - 256 : -1 - x;
  d %= 48; if (d > 23) d = 47 - d;
  return right ? 255 - d : d;
}
void main() {
  vec2 px = vec2(gl_FragCoord.x, uSize.y - gl_FragCoord.y);
  vec2 q = (px - floor(uSize * 0.5)) / (uDot * uZoom) + vec2(128, 112) + uShift;
  ivec2 p = ivec2(floor(q));
  if (uMode > 4.5) {                                                // the map of a dungeon, its wall goes on to all sides
    p = clamp(p, ivec2(0), ivec2(255, 223));
    vec4 c = at(p);
    if (uRefine > 0 && p == ivec2(floor(q))) c = refine(uTex, q, vec4(0, 0, 256, 224)), c.rgb /= max(c.a, 0.01);
    o = vec4(c.rgb * uBright, 1);
    return;
  }
  if (uMode > 3.5) { o = vec4(0, 0, 0, uBright); return; }          // dims all behind it
  if (uMode > 0.5 && uMode < 2.5) {                                 // the hall
    p.x = fold(p.x), p.y = clamp(p.y, 0, 223);
    vec4 c = at(p);
    if (uRefine > 0 && p == ivec2(floor(q))) c = refine(uTex, q, vec4(0, 0, 256, 224)), c.rgb /= max(c.a, 0.01);
    if (c.a < 0.5) discard;
    vec3 shine = vec3(0);
    for (int i = 0; i < int(uGolds); i++) {
      vec2 d = (vec2(floor(q)) - uGold[i].xy) / vec2(62, 54);
      shine += vec3(1.0, 0.74, 0.25) * uGold[i].z * exp(-dot(d, d));
    }
    vec3 lit = c.rgb * (0.85 + 1.9 * shine) + shine * 0.05;
    o = vec4(lit * uBright, uMode > 1.5 ? 0.55 : 1.0);
    return;
  }
  vec4 c = at(p);
  if (uRefine > 0 && all(greaterThanEqual(p, ivec2(0))) && p.x < 256 && p.y < 224) {
    vec4 fine = refine(uTex, q, vec4(0, 0, 256, 224));
    if (fine.a > 0.5) c = vec4(fine.rgb / fine.a, 1);
    else if (uMode < 2.5) c = fine;
  }
  if (c.a > 0.5) { o = vec4(c.rgb * uBright, 1); return; }
  if (uMode > 2.5 && c.r > 0.001) { o = vec4(vec3(0.015, 0.02, 0.05) * uBright, 0.66); return; }  // a pane of the menu
  if (uMode > 2.5) discard;
  // A dark rim keeps what is written readable before any land.
  float rim = 0.0;
  for (int k = 0; k < 8; k++) rim = max(rim, at(p + ivec2(k < 3 ? -1 : k < 5 ? 0 : 1, k == 0 || k == 3 || k == 5 ? -1 : k == 1 || k == 6 ? 0 : 1)).a * 0.62);
  rim = max(rim, at(p - ivec2(2, 2)).a * 0.45);
  if (rim < 0.01) discard;
  o = vec4(0, 0, 0, rim * uShift.x * 0.0 + rim);
}
)";
static const char kSparkFs[] = R"(#version 330 core
in vec4 c; out vec4 o; void main() { o = vec4(c.rgb * c.a, 1); }
)";

class StageView {
 public:
  bool Draw(const Hd2dStage &s, GLuint target, int w, int h, float time, float dt, bool filters) {
    if (!relief_sh_) Init();
    glDisable(GL_CULL_FACE), glDisable(GL_SCISSOR_TEST), glDisable(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER, target), glViewport(0, 0, w, h);
    if (s.kind == kHd2dStage_Map) return Map(s, w, h, time, dt), true;
    near_ = -1;
    glDisable(GL_DEPTH_TEST);
    if (!s.land) glClearColor(0, 0, 0, 1), glClear(GL_COLOR_BUFFER_BIT);
    const float dot = std::max(std::floor(h / 224.0f), 1.0f);
    for (int i = 0; i < kHd2dLayers; i++)
      if (s.shown[i]) Upload(tex_[i], 256, 224, s.px[i]);
    if (s.kind == kHd2dStage_Floors) Layer(s, 0, 5, w, h, dot, 0, 0, 1, time);
    else if (s.kind == kHd2dStage_Triforce) {
      const float sway = std::sin(time * 0.35f), fill = h / 224.0f / dot * 1.03f;
      Layer(s, 1, 1, w, h, dot, sway * 1.6f, 0, fill, time);
      Dust(w, h, time, s.brightness);
      Gold(s, w, h, dot * fill, sway * -0.8f, 0, 1);
      glEnable(GL_BLEND), glBlendFunc(GL_SRC_ALPHA, GL_ONE);
      Layer(s, 0, 2, w, h, dot, sway * -2.6f, 0, fill, time);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      Layer(s, 3, 3, w, h, dot, sway * 1.0f, 0, fill, time);
      Layer(s, 2, 0, w, h, dot, 0, 0, 1, time);
      glDisable(GL_BLEND);
    } else if (s.kind == kHd2dStage_Title) {
      glEnable(GL_BLEND), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      Gold(s, w, h, dot, 0, 0, 1);
      if (s.shown[0]) Layer(s, 0, 0, w, h, dot, 0, 0, 1, time);
      if (s.shown[3]) Layer(s, 3, s.land ? 0 : 3, w, h, dot, 0, 0, 1, time);
      if (s.over) Upload(tex_[kHd2dLayers], 256, 224, s.front), Layer(s, kHd2dLayers, 3, w, h, dot, 0, 0, 1, time);
      if (s.shown[2]) Layer(s, 2, 0, w, h, dot, 0, 0, 1, time);
      glDisable(GL_BLEND);
    } else {
      glEnable(GL_BLEND), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      Layer(s, 0, 3, w, h, dot, 0, 0, 1, time);
      Layer(s, 2, 0, w, h, dot, 0, 0, 1, time);
      Layer(s, 3, 3, w, h, dot, 0, 0, 1, time);
      glDisable(GL_BLEND);
    }
    Notice(w, h, dot);
    glBindVertexArray(0);
    return true;
  }

 private:
  struct Point { float x, y, z; uint8_t c[4]; };

  void Init() {
    relief_sh_ = new Shader(kReliefVs, kReliefFs), gold_sh_ = new Shader(kGoldVs, kGoldFs), layer_sh_ = new Shader(kScreenVs, kLayerFs), spark_sh_ = new Shader(kGoldVs, kSparkFs);
    for (GLuint &t : tex_) t = MakeTexture(GL_NEAREST);
    clouds_ = MakeTexture(GL_NEAREST), notice_ = MakeTexture(GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, clouds_), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glGenVertexArrays(1, &empty_), glGenVertexArrays(1, &map_vao_), glGenVertexArrays(1, &loose_vao_), glGenBuffers(1, &map_vbo_), glGenBuffers(1, &loose_vbo_);
    for (int i = 0; i < 2; i++) {
      glBindVertexArray(i ? loose_vao_ : map_vao_), glBindBuffer(GL_ARRAY_BUFFER, i ? loose_vbo_ : map_vbo_);
      glEnableVertexAttribArray(0), glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Point), (void *)0);
      glEnableVertexAttribArray(1), glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Point), (void *)12);
    }
  }
  static void Upload(GLuint t, int w, int h, const uint32_t *px) {
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, t), glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  }
  void Layer(const Hd2dStage &s, int n, int mode, int w, int h, float dot, float sx, float sy, float zoom, float time) {
    layer_sh_->Use(), layer_sh_->Set("uTex", 0), layer_sh_->Set("uSize", (float)w, (float)h), layer_sh_->Set("uShift", sx, sy);
    layer_sh_->Set("uRefine", g_hd2d_prefs.refine), layer_sh_->Set("uDot", dot), layer_sh_->Set("uBright", s.brightness), layer_sh_->Set("uMode", (float)mode), layer_sh_->Set("uTime", time), layer_sh_->Set("uZoom", zoom);
    float gold[12] = {};
    for (int i = 0; i < s.num_gold; i++) gold[i * 3] = s.gold[i].x, gold[i * 3 + 1] = s.gold[i].y, gold[i * 3 + 2] = 0.55f * (1 - s.gold[i].far) * (0.92f + 0.08f * std::sin(time * 2 + i));
    layer_sh_->Set3("uGold", gold, 4), layer_sh_->Set("uGolds", (float)s.num_gold);
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, tex_[n]);
    glBindVertexArray(empty_), glDrawArrays(GL_TRIANGLES, 0, 3);
  }
  static uint8_t Byte(float v) { return (uint8_t)std::min(std::max(v * 255 + 0.5f, 0.0f), 255.0f); }
  void Loose(const std::vector<Point> &v, const Shader &sh) {
    if (v.empty()) return;
    glBindVertexArray(loose_vao_), glBindBuffer(GL_ARRAY_BUFFER, loose_vbo_), glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(Point), v.data(), GL_STREAM_DRAW);
    sh.Use(), glDrawArrays(GL_TRIANGLES, 0, (GLsizei)v.size());
  }
  // The pieces of the Triforce, turned as the game turns them, but as solid gold with light on it.
  void Gold(const Hd2dStage &s, int w, int h, float dot, float sx, float sy, float power) {
    static const float kAt[6][3] = { { 0, 40, 10 }, { 40, -40, 10 }, { -40, -40, 10 }, { 0, 40, -10 }, { -40, -40, -10 }, { 40, -40, -10 } };
    static const int kFaces[5][4] = { { 0, 1, 2, -1 }, { 3, 4, 5, -1 }, { 0, 3, 5, 1 }, { 1, 5, 4, 2 }, { 3, 0, 2, 4 } };
    std::vector<Point> v;
    for (int i = 0; i < s.num_gold; i++) {
      const Hd2dGold &g = s.gold[i];
      const float sb = std::sin(g.turn), cb = std::cos(g.turn), sa = std::sin(g.tilt), ca = std::cos(g.tilt), away = 128 + 510 * g.far;
      Vec3 at[6], turned[6];
      for (int k = 0; k < 6; k++) {
        const float *p = kAt[k], x = cb * p[0] - sb * p[2], y = sb * sa * p[0] + ca * p[1] + cb * sa * p[2], z = sb * ca * p[0] - sa * p[1] + cb * ca * p[2];
        turned[k] = { g.mirrored ? -x : x, y, z };
        const float size = 64 / (away + z * 0.8f);
        at[k] = { g.x + turned[k].x * size - sx, g.y - y * size - sy, z };
      }
      for (const int *f : kFaces) {
        Vec3 n = Normalize(Cross(turned[f[1]] - turned[f[0]], turned[f[2]] - turned[f[0]]));
        Vec3 mid = (turned[0] + turned[1] + turned[2] + turned[3] + turned[4] + turned[5]) * (1 / 6.0f);
        if (Dot(n, turned[f[0]] - mid) < 0) n = n * -1;
        const float area = (at[f[1]].x - at[f[0]].x) * (at[f[2]].y - at[f[0]].y) - (at[f[1]].y - at[f[0]].y) * (at[f[2]].x - at[f[0]].x);
        if (n.z > -0.02f || std::fabs(area) < 0.01f) continue;  // the far side
        const Vec3 light = Normalize({ -0.35f, 0.6f, -0.72f }), half = Normalize(light + Vec3{ 0, 0, -1 });
        const float d = std::max(Dot(n, light), 0.0f), shine = std::pow(std::max(Dot(n, half), 0.0f), 24.0f), b = s.brightness * power;
        const int order[6] = { 0, 1, 2, 0, 2, 3 }, count = f[3] < 0 ? 3 : 6;
        for (int k = 0; k < count; k++) {
          const Vec3 &p = at[f[order[k]]];
          const float up = 0.86f + 0.14f * std::min(std::max((g.y - p.y) / 24 + 0.5f, 0.0f), 1.0f);  // a little brighter above
          const float r = (0.56f + 0.62f * d) * up + shine * 0.5f, gr = (0.38f + 0.56f * d) * up + shine * 0.5f, bl = (0.02f + 0.07f * d) * up + shine * 0.45f;
          v.push_back({ ((p.x - 128) * dot + std::floor(w * 0.5f)) / w * 2 - 1, 1 - ((p.y - 112) * dot + std::floor(h * 0.5f)) / h * 2, 0, { Byte(r * b), Byte(gr * b), Byte(bl * b), 255 } });
        }
      }
    }
    Loose(v, *gold_sh_);
  }
  // Golden dust in the hall
  void Dust(int w, int h, float time, float bright) {
    std::vector<Point> v;
    const float dot = std::max(std::floor(h / 224.0f), 1.0f);
    for (int i = 0; i < 90; i++) {
      auto r = [&](int k) { const float f = std::sin(i * 12.9898f + k * 78.233f) * 43758.5453f; return f - std::floor(f); };
      const float x = std::floor((r(0) * w + std::sin(time * 0.4f + i) * 12 * dot) / dot) * dot, y0 = r(1) - time * (0.008f + 0.016f * r(2)), y = std::floor((y0 - std::floor(y0)) * h / dot) * dot;
      const float a = (0.25f + 0.75f * r(3)) * (0.5f + 0.5f * std::sin(time * (1 + r(4)) + i)) * bright;
      const uint8_t c[4] = { Byte(0.95f), Byte(0.72f), Byte(0.28f), Byte(a * 0.7f) };
      for (int k : { 0, 1, 2, 1, 3, 2 }) v.push_back({ (x + (k & 1) * dot) / w * 2 - 1, 1 - (y + (k >> 1) * dot) / h * 2, 0, { c[0], c[1], c[2], c[3] } });
    }
    glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE), Loose(v, *spark_sh_), glDisable(GL_BLEND);
  }
  void Notice(int w, int h, float dot) {
    static uint32_t px[256 * 224];
    memset(px, 0, sizeof(px));
    Hd2d_DrawNotice(px, 256, 224, 0);
    Hd2d_DrawFps(px, 256, 4, 205, 0);
    Upload(notice_, 256, 224, px);
    glEnable(GL_BLEND), glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    layer_sh_->Use(), layer_sh_->Set("uTex", 0), layer_sh_->Set("uSize", (float)w, (float)h), layer_sh_->Set("uShift", 0, 0), layer_sh_->Set("uDot", dot), layer_sh_->Set("uZoom", 1.0f);
    layer_sh_->Set("uRefine", 0), layer_sh_->Set("uBright", 1.0f), layer_sh_->Set("uMode", 3.0f), layer_sh_->Set("uGolds", 0.0f);
    glBindVertexArray(empty_), glDrawArrays(GL_TRIANGLES, 0, 3), glDisable(GL_BLEND);
  }

  // What the colours of the drawn map stand for. They have the same numbers in both worlds.
  enum { kCloud, kWater, kGrass, kBush, kWood, kEarth, kRim, kFace, kSide, kLine, kPeakTop, kPeakRim, kPeakFace, kStone, kTower, kRoof, kSlab, kPlank, kDark };
  static int Kind(int c) {
    switch (c) {
      case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x14: case 0x00: return kCloud;
      case 0x26: case 0x27: case 0x2a: case 0x3c: case 0x49: case 0x4a: case 0x69: case 0x19: return kWater;
      case 0x24: case 0x25: case 0x42: case 0x43: case 0x54: case 0x64: case 0x3b: case 0x5b: case 0x6b: case 0x53: case 0x4f: case 0x55: return kGrass;
      case 0x65: case 0x28: case 0x52: return kBush;
      case 0x61: case 0x62: case 0x63: case 0x02: case 0x03: case 0x4b: case 0x36: case 0x37: case 0x3a: return kWood;
      case 0x07: case 0x38: case 0x39: case 0x45: case 0x46: case 0x56: case 0x67: case 0x6d: return kEarth;
      case 0x48: case 0x58: return kRim;
      case 0x47: case 0x57: return kFace;
      case 0x44: case 0x66: case 0x6c: case 0x06: return kSide;
      case 0x41: return kLine;
      case 0x34: case 0x18: case 0x04: return kPeakTop;
      case 0x35: return kPeakRim;
      case 0x32: case 0x33: return kPeakFace;
      case 0x2c: case 0x2d: case 0x2e: case 0x2f: case 0x4e: case 0x3d: case 0x3e: case 0x3f: case 0x1a: case 0x1b: case 0x1c: return kStone;
      case 0x15: case 0x16: case 0x17: return kTower;
      case 0x5c: case 0x5d: case 0x5e: case 0x22: return kRoof;
      case 0x4c: case 0x4d: case 0x59: return kSlab;
      case 0x6e: return kPlank;
      default: return kDark;
    }
  }

  static float Grain(int x, int y, uint32_t own) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + own * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xffffff) / 16777216.0f;
  }
  static float Patches(float x, float y, uint32_t own) {  // soft, one patch is as large as 1
    const int cx = (int)std::floor(x), cy = (int)std::floor(y);
    float u = x - cx, v = y - cy;
    u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
    const float a = Grain(cx, cy, own), b = Grain(cx + 1, cy, own), c = Grain(cx, cy + 1, own), d = Grain(cx + 1, cy + 1, own);
    return (a + (b - a) * u) * (1 - v) + (c + (d - c) * u) * v;
  }
  // The colour of a dot of the map in this season. `up`: it faces the sky. `tree`: which tree or wood it belongs to, 0 none. `shore`: water beside the land.
  static void Tone(const Season &now, int kind, int x, int y, bool up, int tree, bool wood, bool shore, float *c) {
    const bool green = c[1] > c[0] + 0.03f && c[1] > c[2] + 0.03f, leaves = green && tree && (kind == kWood || kind == kBush || kind == kDark);
    const float ragged = 34 * (Patches(x / 11.0f, y / 11.0f, 41) - 0.5f) + 12 * (Patches(x / 3.0f, y / 3.0f, 42) - 0.5f);
    const float in = std::min(std::max((std::max(x - (green ? 172.0f : 194.0f + ragged), (green ? 330.0f : 318.0f + 0.4f * ragged) - y) + 5) / 10, 0.0f), 1.0f);  // the desert has none
    const bool peak = x > 224 && y < 192;
    const float spring = peak ? 0 : now.spring * in, autumn = peak ? 0 : now.autumn * in, winter = now.winter * in;
    if (spring + autumn + winter < 0.01f) return;
    const float light = 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2], fine = Grain(x, y, 5), broad = Patches(x / 9.0f, y / 9.0f, 3);
    auto mix = [&](float r, float g, float b, float much) { c[0] += (r - c[0]) * much, c[1] += (g - c[1]) * much, c[2] += (b - c[2]) * much; };
    if (spring > 0 && green) {
      if (leaves) {
        mix(c[0] * 1.5f + 0.05f, c[1] * 1.22f + 0.03f, c[2] * 1.05f, spring);
        const bool blooms = wood ? broad > 0.62f : Grain(tree, 0, 21) < 0.45f;
        if (blooms && fine < (wood ? 0.20f : 0.42f)) {
          const float shade = 0.80f + 0.35f * std::min(light * 2, 1.0f);
          if (Grain(wood ? (int)(broad * 40) : tree, 1, 22) < 0.6f) mix(0.98f * shade, 0.66f * shade, 0.80f * shade, spring); else mix(0.98f * shade, 0.93f * shade, 0.88f * shade, spring);
        }
      } else {
        mix(c[0] * 1.12f + 0.02f, c[1] * 1.06f, c[2] * 1.0f, spring);
        if (up && broad > 0.50f && fine < 0.09f) {
          if (fine < 0.03f) mix(1, 0.97f, 0.93f, spring); else if (fine < 0.06f) mix(1, 0.85f, 0.28f, spring); else mix(0.98f, 0.62f, 0.80f, spring);
        }
      }
    }
    if (autumn > 0 && green) {
      const float g = c[1];
      if (leaves) {  // every tree has its own colour, a wood many of them
        const float k = wood ? Patches(x / 7.0f, y / 7.0f, 31) * 1.3f - 0.15f + 0.22f * (fine - 0.5f) : Grain(tree, 0, 32);
        if (k < 0.20f) mix(g * 1.05f, g * 1.02f, g * 0.28f, autumn);
        else if (k < 0.48f) mix(g * 1.70f, g * 1.22f, g * 0.22f, autumn);
        else if (k < 0.76f) mix(g * 1.72f, g * 0.80f, g * 0.16f, autumn);
        else mix(g * 1.45f, g * 0.46f, g * 0.18f, autumn);
      } else {
        const float dry = 0.35f + 0.65f * broad;
        mix(g * (0.92f + 0.12f * dry), g * (0.93f - 0.08f * dry), g * 0.36f, 0.86f * autumn);
        if (up && fine < 0.05f) mix(fine < 0.02f ? 0.75f : 0.88f, fine < 0.02f ? 0.28f : 0.52f, 0.12f, 0.9f * autumn);
      }
    }
    if (winter > 0) {
      if (kind == kWater) {
        const float ice = shore ? 0.70f : 0;  // shallow water along the banks is frozen
        mix(light * 0.92f, light * 1.05f + 0.02f, light * 1.15f + 0.05f, 0.34f * winter);
        mix(0.66f, 0.82f, 0.93f, ice * winter);
        return;
      }
      float lies = up ? 0.93f : leaves ? 0.42f : 0.10f;
      if (up) switch (kind) {
        case kWood: case kBush: case kDark: lies = leaves ? wood ? 0.86f : 0.80f : green ? 0.80f : 0; break;
        case kEarth: case kLine: lies = 0.62f; break;
        case kStone: case kSlab: lies = 0.60f; break;
        case kTower: lies = 0.35f; break;
        case kRoof: lies = 0.80f; break;
        case kPlank: lies = 0.55f; break;
        case kSide: lies = 0.55f; break;
        case kFace: case kPeakFace: lies = 0.34f; break;
        case kPeakTop: case kPeakRim: lies = 0.88f; break;
        default: break;
      }
      lies *= 0.90f + 0.10f * std::min(broad * 2, 1.0f);
      if (kind == kEarth && fine < 0.16f) lies *= 0.45f;  // the paths show through
      // It comes and goes in patches
      lies *= std::min(std::max(winter * 2.2f - 1.2f * (0.7f * broad + 0.3f * fine), 0.0f), 1.0f);
      const float shape = std::min(std::max((light - 0.10f) / (green ? 0.42f : 0.50f), 0.0f), 1.0f), t = shape * shape * (3 - 2 * shape);
      mix(light * 0.94f, light * 0.97f, light * 1.04f, 0.28f * winter);
      mix(0.52f + 0.38f * t, 0.63f + 0.31f * t, 0.81f + 0.18f * t, lies);
    }
  }

  void Build(const Hd2dStage &s, const Season &season) {
    static uint8_t idx[512 * 512], kind[512 * 512];
    static int8_t height[512 * 512];
    static uint32_t px[512 * 512], sky[512 * 512];
    for (int i = 0; i < 512 * 512; i++) {
      const int x = i & 511, y = i >> 9;
      idx[i] = s.map_vram[((s.map_vram[(y >> 3) * 128 + (x >> 3)] & 255) * 64 + (y & 7) * 8 + (x & 7)) & 0x7fff] >> 8;
      px[i] = Rgba(s.cgram[idx[i]]), kind[i] = (uint8_t)Kind(idx[i]);
      sky[i] = kind[i] == kCloud ? px[i] : Rgba(s.cgram[0x0c]);
    }
    Upload(clouds_, 512, 512, sky);
    // Single trees and whole woods have the same greens. What hangs together and is large is a wood.
    static uint8_t wood[512 * 512];
    static uint16_t tree[512 * 512];  // what belongs together has the same number
    int trees = 0;
    memset(wood, 0, sizeof(wood)), memset(tree, 0, sizeof(tree));
    std::vector<int> open, all;
    auto green = [&](int i) { return kind[i] == kWood || kind[i] == kBush || kind[i] == kDark; };
    for (int i = 0; i < 512 * 512; i++) {
      if (wood[i] || kind[i] != kWood) continue;
      open = all = { i }, wood[i] = 1;
      int real = 0;
      while (!open.empty()) {
        const int p = open.back();
        open.pop_back(), real += kind[p] == kWood;
        for (int q : { p - 1, p + 1, p - 512, p + 512 }) if (q >= 0 && q < 512 * 512 && !wood[q] && green(q)) wood[q] = 1, open.push_back(q), all.push_back(q);
      }
      trees++;
      int x0 = 512, x1 = 0, y0 = 512, y1 = 0;
      for (int p : all) x0 = std::min(x0, p & 511), x1 = std::max(x1, p & 511), y0 = std::min(y0, p >> 9), y1 = std::max(y1, p >> 9);
      const bool strip = y1 - y0 >= 13 && (int)all.size() < 7 * (y1 - y0) && real < 120;  // no tree but the green shadow beside a cliff
      if (!strip) for (int p : all) tree[p] = (uint16_t)trees;
      if (real >= 120) for (int p : all) wood[p] = 2;
    }
    // The mountain is drawn from the south like everything in this game: each row of rock face is one step up.
    static int8_t peak[512 * 512];
    memset(peak, 0, sizeof(peak));
    auto rock = [&](int i) { return kind[i] == kPeakTop || kind[i] == kPeakRim || kind[i] == kPeakFace; };
    for (int x = 0; x < 512; x++)
      for (int y = 511, up = 0, gap = 99; y >= 0; y--) {
        const int i = y * 512 + x;
        if (rock(i)) gap = 0, up += kind[i] == kPeakFace;
        else if (++gap > 14) up = 0;
        peak[i] = (int8_t)std::min(up, 44);
      }
    for (int pass = 0; pass < 2; pass++)  // its slanted sides have no rows to count, their neighbours tell
      for (int y = 0; y < 512; y++) {
        int8_t row[512];
        for (int x = 0; x < 512; x++) {
          if (!rock(y * 512 + x)) { row[x] = peak[y * 512 + x]; continue; }
          int n = 0, v[21];
          for (int d = -10; d <= 10; d++) { const int q = x + d; if (q >= 0 && q < 512 && rock(y * 512 + q)) v[n++] = peak[y * 512 + q]; }
          std::sort(v, v + n), row[x] = (int8_t)v[n * 3 / 5];
        }
        memcpy(peak + y * 512, row, 512);
      }
    for (int x = 1; x < 511; x++)
      for (int y = 510, base = 0, rise = 0; y > 0; y--) {
        const int i = y * 512 + x, k = kind[i];
        int h = 4;
        if (rock(i)) h = 4 + peak[i] * 5 / 4, base = h;
        switch (k) {
          case kCloud: h = -20; break;
          case kWater: h = 2; break;
          case kBush: case kWood: case kDark: h = wood[i] == 2 ? (idx[i] == 0x63 || idx[i] == 0x03 ? 10 : idx[i] == 0x65 ? 11 : 9) : k == kDark ? 4 : 7; break;
          case kEarth: h = 5; break;
          case kRim: h = 10; break;
          case kFace: h = 8; break;
          case kSide: h = 7; break;
          case kLine: h = 5; break;
          case kStone: h = 9; break;
          case kRoof: h = 8; break;
          case kPlank: h = 7; break;
          default: break;
        }
        if ((k == kTower || (k == kDark && rise)) && !wood[i]) rise++, h = base + rise;
        else if (k == kDark && !wood[i] && base && rock(i + 512 * 1)) h = 4 + peak[i + 512] * 5 / 4;
        else if (k != kTower && k != kDark) rise = 0;
        if (!rock(i) && k == kPlank) h = std::max(h, (int)height[i + 512] > 14 ? (int)height[i + 512] : h);
        if (k == kGrass || k == kWater) base = 0;
        height[i] = (int8_t)std::min(h, 100);
      }
    std::vector<Point> v;
    v.reserve(900000);
    auto at = [&](int x, int y) { return x < 1 || y < 1 || x > 510 || y > 510 ? -20 : (int)height[y * 512 + x]; };
    for (int y = 100; y < 460; y++)
      for (int x = 80; x < 480; x++) {
        const int h = at(x, y);
        if (h <= -20) continue;
        float shade = 1;
        for (int k = 1; k < 26; k++) {  // the sun stands in the north-west
          const int to = at(x - k, y - k / 2);
          if (to > h + k * 0.85f) { shade = 0.62f; break; }
        }
        int open = 0;
        for (int d = 0; d < 8; d++) open += at(x + (d % 3 - 1) * 2, y + (d / 3 - 1) * 2) > h + 2;
        shade *= 1 - 0.045f * open;
        const int i = y * 512 + x;
        const uint32_t c = px[i];
        float tone[2][3];  // of what faces the sky, and of its sides
        for (int k = 0; k < 2; k++) {
          for (int n = 0; n < 3; n++) tone[k][n] = (c >> 8 * n & 255) / 255.0f;
          const bool shore = kind[i] == kWater && (kind[i - 1] != kWater || kind[i + 1] != kWater || kind[i - 512] != kWater || kind[i + 512] != kWater);
          Tone(season, kind[i], x, y, k == 0, tree[i], wood[i] == 2, shore, tone[k]);
        }
        auto quad = [&](Vec3 a, Vec3 b, Vec3 d, Vec3 e, float light, bool deep) {
          Point p{};
          for (int k = 0; k < 3; k++) p.c[k] = Byte(std::min(tone[a.y == b.y && b.y == d.y ? 0 : 1][k], 1.0f) * light);
          p.c[3] = 255;
          for (const Vec3 *q : { &a, &b, &d, &b, &e, &d }) {
            Point o = p;
            o.x = q->x, o.y = q->y, o.z = q->z;
            if (deep && q->y < 0) for (int k = 0; k < 3; k++) o.c[k] = (uint8_t)(o.c[k] * 0.45f);  // the land ends high above the clouds
            v.push_back(o);
          }
        };
        const float X = (float)x, Y = (float)h, Z = (float)y;
        quad({ X, Y, Z }, { X + 1, Y, Z }, { X, Y, Z + 1 }, { X + 1, Y, Z + 1 }, shade, false);
        const int south = at(x, y + 1), west = at(x - 1, y), east = at(x + 1, y);
        auto low = [](int n) { return (float)std::max(n, -14); };
        if (south < h) quad({ X, Y, Z + 1 }, { X + 1, Y, Z + 1 }, { X, low(south), Z + 1 }, { X + 1, low(south), Z + 1 }, 0.80f * (0.5f + 0.5f * shade), south < 0);
        if (west < h) quad({ X, Y, Z }, { X, Y, Z + 1 }, { X, low(west), Z }, { X, low(west), Z + 1 }, 0.94f * (0.5f + 0.5f * shade), west < 0);
        if (east < h) quad({ X + 1, Y, Z + 1 }, { X + 1, Y, Z }, { X + 1, low(east), Z + 1 }, { X + 1, low(east), Z }, 0.60f, east < 0);
      }
    map_count_ = (int)v.size();
    for (float y : { -14.0f })
      for (int k : { 0, 1, 2, 1, 3, 2 }) v.push_back({ (k & 1) ? 1900.0f : -1400.0f, y, (k >> 1) ? 1400.0f : -1900.0f, { 255, 255, 255, 255 } });
    glBindVertexArray(map_vao_), glBindBuffer(GL_ARRAY_BUFFER, map_vbo_), glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(Point), v.data(), GL_STATIC_DRAW);
    memcpy(height_, height, sizeof(height_));
  }

  void Map(const Hd2dStage &s, int w, int h, float time, float dt) {
    static uint16_t known[0x4000], colours[128];
    Season season = SeasonRun(dt);  // in steps, for each of them the map is built again
    if (!s.seasons) season = {};
    for (float *f : { &season.spring, &season.summer, &season.autumn, &season.winter }) *f = std::round(*f * 5) / 5;
    const bool turned = season.spring != season_.spring || season.autumn != season_.autumn || season.winter != season_.winter;
    // The game brings the map in over several frames. The picture is dark meanwhile.
    if (memcmp(known, s.map_vram, sizeof(known)) || memcmp(colours, s.cgram, sizeof(colours)) || !map_count_ || turned)
      memcpy(known, s.map_vram, sizeof(known)), memcpy(colours, s.cgram, sizeof(colours)), season_ = season, Build(s, season);
    const float to[3] = { s.map_x, s.map_y, s.map_near }, soft = near_ < 0 ? 1.0f : std::min(dt * 7, 1.0f);
    float *now[3] = { &x_, &y_, &near_ };
    for (int k = 0; k < 3; k++) *now[k] += (to[k] - *now[k]) * soft;
    const float aspect = (float)w / h, half = 0.26f, dist = 660 - 470 * near_, pitch = (58 - 14 * near_) * 3.14159f / 180;
    const Vec3 at{ x_, 4, y_ + 6 - 10 * near_ }, eye = at + Vec3{ 0, std::sin(pitch), std::cos(pitch) } * dist;
    const Mat4 vp = Mul(Perspective(half, aspect, 20, 2600, 0, 0), LookAt(eye, at, { 0, 1, 0 }));
    glClearColor(0, 0, 0, 1), glDepthMask(GL_TRUE), glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    // The picture on the screen has no depth of its own, so it is drawn on one that has.
    if (!fbo_) glGenFramebuffers(1, &fbo_), color_ = MakeTexture(GL_LINEAR), glGenRenderbuffers(1, &depth_);
    if (fw_ != w || fh_ != h) {
      fw_ = w, fh_ = h;
      glBindTexture(GL_TEXTURE_2D, color_), glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w * 2, h * 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
      glBindRenderbuffer(GL_RENDERBUFFER, depth_), glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w * 2, h * 2);
      glBindFramebuffer(GL_FRAMEBUFFER, fbo_), glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_, 0), glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
    }
    GLint target = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    if (target == (GLint)fbo_) target = target_;
    target_ = target;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_), glViewport(0, 0, w * 2, h * 2);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT), glEnable(GL_DEPTH_TEST), glDepthFunc(GL_LEQUAL);
    relief_sh_->Use(), relief_sh_->Set("uViewProj", vp), relief_sh_->Set("uTime", time), relief_sh_->Set("uBright", s.brightness), relief_sh_->Set("uClouds", 0);
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, clouds_), glBindVertexArray(map_vao_);
    relief_sh_->Set("uSky", 0.0f), glDrawArrays(GL_TRIANGLES, 0, map_count_);
    relief_sh_->Set("uSky", 1.0f), glDrawArrays(GL_TRIANGLES, map_count_, 6);
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_), glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    glBlitFramebuffer(0, 0, w * 2, h * 2, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, target), glViewport(0, 0, w, h);
    // What the game marks stands on pins, in whole pixels
    const float dot = std::max(std::floor(h / 224.0f), 1.0f);
    std::vector<Point> v;
    auto box = [&](float x0, float y0, float x1, float y1, uint32_t c) {
      for (int k : { 0, 1, 2, 1, 3, 2 })
        v.push_back({ (k & 1 ? x1 : x0) / w * 2 - 1, 1 - (k >> 1 ? y1 : y0) / h * 2, 0, { (uint8_t)((c & 255) * s.brightness), (uint8_t)((c >> 8 & 255) * s.brightness), (uint8_t)((c >> 16 & 255) * s.brightness), 255 } });
    };
    for (int i = s.num_markers - 1; i >= 0; i--) {
      const Hd2dMarker &m = s.markers[i];
      const int cx = std::min(std::max((int)m.x, 0), 511), cy = std::min(std::max((int)m.y, 0), 511);
      const float px = m.x + 0.5f, py = (float)std::max((int)height_[cy * 512 + cx], 0), pz = m.y + 0.5f;
      const float cw = vp.m[3] * px + vp.m[7] * py + vp.m[11] * pz + vp.m[15];
      if (cw < 1) continue;
      const float sx = ((vp.m[0] * px + vp.m[4] * py + vp.m[8] * pz + vp.m[12]) / cw * 0.5f + 0.5f) * w, sy = (0.5f - (vp.m[1] * px + vp.m[5] * py + vp.m[9] * pz + vp.m[13]) / cw * 0.5f) * h;
      const float fx = std::floor(sx), fy = std::floor(sy), pin = 6 * dot, x0 = std::floor(fx - m.size * dot / 2), y0 = fy - pin - m.size * dot;
      box(fx - dot, fy - pin, fx + dot, fy, 0xff202020), box(fx, fy - pin, fx + dot, fy, 0xffe8e8f0);
      for (int k = 0; k < 256; k++) if (m.px[k] >> 24) box(x0 + (k & 15) * dot, y0 + (k >> 4) * dot, x0 + ((k & 15) + 1) * dot, y0 + ((k >> 4) + 1) * dot, m.px[k]);
    }
    Loose(v, *gold_sh_);
    Notice(w, h, dot);
    glBindVertexArray(0);
  }

  Shader *relief_sh_ = nullptr, *gold_sh_ = nullptr, *layer_sh_ = nullptr, *spark_sh_ = nullptr;
  GLuint tex_[kHd2dLayers + 1] = {}, clouds_ = 0, notice_ = 0, empty_ = 0, map_vao_ = 0, map_vbo_ = 0, loose_vao_ = 0, loose_vbo_ = 0, fbo_ = 0, color_ = 0, depth_ = 0;
  GLint target_ = 0;
  Season season_{};  // the one the map was built for
  int map_count_ = 0, fw_ = 0, fh_ = 0;
  int8_t height_[512 * 512];
  float x_ = 0, y_ = 0, near_ = -1;
};
