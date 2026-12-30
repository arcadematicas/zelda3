// What is in the air of a place: fog, will-o'-wisps, sunbeams, fireflies, falling leaves. Independent of the
// filters, and made of the same hard pixels as the figures. Part of renderer.cpp.
#pragma once

static const char kSheetVs[] = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec2 aUv; layout(location=2) in vec4 aColor;
uniform mat4 uViewProj; out vec3 world; out vec2 uv; out vec4 color;
void main() { world = aPos; uv = aUv; color = aColor; gl_Position = uViewProj * vec4(aPos, 1); }
)";
// uKind 0: a layer of fog, uv is its place on the ground, color.a tells the layers apart.
// 1: a sunbeam, uv is the place beside and above the front of the spot it falls on, color.a: half of the width of
// that spot / 100, negative where it has to fade out before the ground. 2: that spot, uv is the place from its middle.
static const char kSheetFs[] = R"(#version 330 core
in vec3 world; in vec2 uv; in vec4 color; layout(location=0) out vec4 o;
uniform vec3 uTint = vec3(1); uniform float uTime, uKind, uStrength, uStorm; uniform vec3 uLink; uniform vec4 uRect;
float hash(vec2 p) { p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p); f = f * f * (3 - 2 * f);
  return mix(mix(hash(i), hash(i + vec2(1,0)), f.x), mix(hash(i + vec2(0,1)), hash(i + vec2(1,1)), f.x), f.y);
}
void paint() {
  float a;
  if (uKind > 4.5) {  // 5: a round shine that faces us, uv is the place from its middle, color.a its radius / 100
    float far = length(floor(uv) + 0.5) / (color.a * 100.0);
    if (far >= 1.0) discard;
    a = 1.0 - far;
    o = vec4(color.rgb, (0.46 * a * a + 0.42 * a * a * a * a * a) * uStrength);
    return;
  }
  if (uKind < 0.5) {
    vec2 q = floor(uv), wind = vec2(uTime * 5.0, uTime * 1.2);
    float layer = color.a * 91.0;
    a = 0.62 * noise((q + wind) * vec2(0.012, 0.026) + layer) + 0.38 * noise((q + wind * 1.7) * vec2(0.035, 0.075) - layer);
    a = smoothstep(0.42, 0.80, a);
    vec2 in_rect = min(q - uRect.xy, uRect.zw - q);
    a *= clamp(min(in_rect.x, in_rect.y) / 40.0, 0.0, 1.0);
    a *= 0.25 + 0.75 * smoothstep(22.0, 80.0, distance(world.xz, uLink.xz));  // Link and what is close to him stay clear
    a = floor(a * 5.0 + 0.5) / 5.0;
  } else if (uKind > 3.5) {  // 4: mist that lies low over the swamp. color: how much of it, layer
    vec2 q = floor(uv), wind = vec2(uTime * 4.0, uTime * 0.9);
    float layer = color.g * 91.0;
    a = 0.60 * noise((q + wind) * vec2(0.011, 0.030) + layer) + 0.40 * noise((q + wind * 1.8) * vec2(0.034, 0.085) - layer);
    a = smoothstep(0.36, 0.74, a) * color.r;
    vec2 in_rect = min(q - uRect.xy, uRect.zw - q);
    a *= clamp(min(in_rect.x, in_rect.y) / 40.0, 0.0, 1.0) * (0.25 + 0.75 * smoothstep(20.0, 74.0, distance(world.xz, uLink.xz)));
    a = floor(a * 5.0 + 0.5) / 5.0;
    if (a <= 0.0) discard;
    o = vec4(mix(vec3(0.34, 0.46, 0.36), vec3(0.50, 0.58, 0.44), color.g), a * uStrength);
    if (color.b > 0.5) o.rgb = mix(vec3(0.42, 0.56, 0.70), vec3(0.72, 0.82, 0.92), color.g);  // over the ice
    return;
  } else if (uKind > 2.5) {  // 3: clouds that drift below the mountain, in shells. color: edge, shell, 1 over the chasm, dark world
    vec2 q = floor(uv), wind = vec2(uTime * 7.0, uTime * 1.6);
    vec2 p = floor(q - wind);
    float turn = uTime * 0.05;
    float n = 0.55 * noise(p / vec2(74.0, 44.0) + turn) + 0.29 * noise(p / vec2(27.0, 18.0) - turn) + 0.16 * noise(p / 8.0);
    vec2 s = p + vec2(-5.0, -5.0);
    float m = 0.55 * noise(s / vec2(74.0, 44.0) + turn) + 0.29 * noise(s / vec2(27.0, 18.0) - turn) + 0.16 * noise(s / 8.0);
    float over = n - mix(0.42, 0.60, color.g) - 0.30 * (1.0 - color.r);
    a = over > 0.018 ? 1.0 : over > 0.0 ? 0.5 : 0.0;  // hard pixels, with one step at the rim
    float light = floor(clamp(0.45 + (n - m) * 3.2 + 0.35 * color.g, 0.0, 1.0) * 3.0 + 0.5) / 3.0;
    vec3 c;
    if (color.a < 0.5) c = color.b > 0.5 ? mix(vec3(0.42, 0.51, 0.66), vec3(0.88, 0.93, 0.98), light) : mix(vec3(0.62, 0.74, 0.90), vec3(1.0), light);
    else {
      c = color.b > 0.5 ? mix(vec3(0.09, 0.03, 0.05), vec3(0.34, 0.13, 0.13), light) : mix(vec3(0.11, 0.07, 0.14), vec3(0.42, 0.25, 0.36), light);
      float glow = (1.0 - smoothstep(0.0, 0.17, n - 0.40)) * (0.65 + 0.35 * sin(uTime * 0.8 + q.x * 0.02 + q.y * 0.03));
      c = mix(c, vec3(1.0, 0.32, 0.06), floor(glow * 4.0 + 0.5) / 4.0 * (1.0 - color.g) * (color.b > 0.5 ? 0.85 : 0.45));
      c += uStorm * vec3(0.32, 0.27, 0.52) * (0.4 + 0.6 * light) * smoothstep(0.35, 0.7, noise(q / 90.0 + floor(uTime / 11.0) * 7.0));
    }
    if (a <= 0.0) discard;
    o = vec4(pow(c, vec3(2.2)), a * uStrength);
    return;
  } else if (uKind < 1.5) {
    vec2 q = floor(uv) + 0.5;
    float wide = abs(color.a) * 100.0, deep = wide * 0.62, y = q.y / 150.0;
    vec2 e = vec2(q.x, q.y - deep);  // from the middle of the spot, an ellipse on the screen; the beam leans by 0.52
    float side = e.x + 0.52 * e.y, x = side / length(vec2(wide, 0.52 * deep));
    bool lit = dot(e / vec2(wide, deep), e / vec2(wide, deep)) < 1.0 || e.y / (deep * deep) > 0.52 * e.x / (wide * wide);
    a = lit ? max(1.0 - x * x, 0.0) * (0.55 + 0.45 * noise(vec2(side * 0.28 + uTime * 0.25, wide * 0.7))) * (1.0 - smoothstep(0.35, 1.0, y)) : 0.0;
    if (color.a < 0.0) a *= smoothstep(0.0, 0.3, y);
    a = floor(a * 7.0 + 0.5) / 7.0;
  } else {
    vec2 q = (floor(uv) + 0.5) / (color.a * 100.0 * vec2(1.0, 0.9));
    a = 0.75 * (1.0 - smoothstep(0.35, 1.05, length(q)));
    a = length(q) < 1.0 ? floor(a * 6.0 + 0.5) / 6.0 : 0.0;
  }
  if (a <= 0.0) discard;
  o = vec4(color.rgb, a * uStrength);
}
void main() { paint(); o.rgb *= uTint; }
)";

// With the smoothing filter on: each animal, light and leaf is put together as a small picture of its own first, so that
// it can be refined like the drawings of the game. aFine: from the place in the figure to the one in the texture, and its cover.
static const char kFineVs[] = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec2 aOffset; layout(location=2) in vec4 aFine;
uniform mat4 uViewProj; uniform vec2 uPixel;
out vec2 uv; flat out float cover;
void main() {
  vec4 p = uViewProj * vec4(aPos, 1);
  p.xy = (floor(p.xy / p.w / uPixel + 0.5) + aOffset) * uPixel * p.w;
  p.z -= 0.0015 * p.w;
  gl_Position = p, uv = aOffset + aFine.xy, cover = aFine.w;
}
)";
static const char kFineFs[] = R"(#version 330 core
in vec2 uv; flat in float cover; layout(location=0) out vec4 o;
uniform sampler2D uTex; uniform vec3 uTint; uniform float uShines;
)" HD2D_REFINE_GLSL R"(
void main() {
  vec4 t = refine(uTex, uv, vec4(0, 0, textureSize(uTex, 0)));
  if (t.a < 0.01) discard;
  t.rgb = pow(max(t.rgb / t.a, vec3(0)), vec3(2.2));
  o = uShines > 0.5 ? vec4(t.rgb, 1) : vec4(t.rgb * uTint, t.a * cover);
}
)";

class Effects {
public:
  void Init(Shader *dots, GLuint vao, GLuint vbo) { dots_ = dots, sheet_ = new Shader(kSheetVs, kSheetFs), vao_ = vao, vbo_ = vbo; }

  Vec3 eye_{ 0, 0, 0 };  // where the camera is
  void SetTint(const Vec3 &t) { tint_ = t; }  // the light of the time of day, on everything that does not shine itself
  float rain_ = 0, clouds_ = 0, wind_ = 0;  // of the showers, see weather.h
  float autumn_ = 0, winter_ = 0;  // how much of it there is, for what lives and grows in the other seasons
private:
  struct Tint;
public:
  // A blast throws up a fallen leaf that lay at x, y; from: the middle of the blast.
  void Whirl(float x, float y, float from_x, float from_y, float wild, float time) {
    if (strays_.size() < 420) strays_.push_back({ x, y, from_x, from_y, wild, time, stray_id_++ });
  }
  bool petals_ = false;
  // Somebody ran into a tree: snow slides out of its crown, or some leaves come down.
  void Shed(const Terrain::Treetop &t, float time) { shed_[shed_next_] = { t, time, true }, shed_next_ = (shed_next_ + 1) % 4; }
  // Somebody breathes out into the cold. high: his mouth above the ground; to: where he looks, 0 right, 1 left, 2 down, 3 up.
  // foot, sink: where his figure is put on the ground, and how far it reaches below that place. His mirror image begins there.
  void Breathe(float x, float y, float high, int to, float size, float time, float foot, float sink) {
    if (puffs_.size() < 48) puffs_.push_back({ x, y, high, size, time, to, puff_id_++, foot, sink });
  }
  static bool Mountain(float x, float y) { return x > 1536 && y < 1024; }  // nothing grows there
  static bool Sands(float x, float y) { return x < 1024 && y > 3072; }  // the desert knows no seasons
  // What the season brings, everywhere outside. An object of its own does this, beside the one for the mood of the place.
  void DrawSeason(const Hd2dScene &s, const Terrain &terrain, const Mat4 &vp, const Vec3 &at, float time, int rw, int rh, bool filters, const float (&area)[4], const Season &season) {
    const bool gloom = s.dark_world && wind_ > 0.02f;
    if (season.spring + season.autumn + season.winter < 0.02f && !gloom) { full_ = 1; return; }
    float now = 0, full = 1;
    for (int i = 32; i < 128; i++)
      for (int k = 0; k < 15; k += 5) now += s.cgram[i] >> k & 31, full += s.full_colours[i] >> k & 31;
    full_ = full = std::max(full, full_);
    const float picture = std::min(std::max(now / full * 1.25f - 0.15f, 0.0f), 1.0f);
    terrain_ = &terrain, time_ = time, at_ = at, glow_ = filters ? 2.4f : 1.0f;
    link_ = { s.focus_x, 0, s.focus_y + terrain.GroundAt(s.focus_x, s.focus_y) }, link_y_ = s.focus_y;
    for (int k = 0; k < 4; k++) rect_[k] = area[k];
    glEnable(GL_BLEND), glDepthMask(GL_FALSE), glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    if ((strength_ = Mountain(s.focus_x, s.focus_y) ? 0 : picture * season.spring) > 0.02f) {
      const float all = strength_;
      if ((strength_ *= Dry()) > 0.02f) Seeds(), Pollen(), Butterflies(12);
      strength_ = all, petals_ = true, Leaves(9), petals_ = false;
    }
    if ((strength_ = Mountain(s.focus_x, s.focus_y) ? 0 : picture * season.autumn) > 0.02f) {
      autumn_ = 1, Leaves(30);
      if ((strength_ *= std::min(wind_ * 1.5f, 1.0f)) > 0.02f) Gale(260);  // the wind takes more of them along
      autumn_ = 0;
    }
    if (gloom && (strength_ = picture * std::min(wind_ * 1.5f, 1.0f)) > 0.02f) Gale(240, true);
    if ((strength_ = picture * season.winter) > 0.02f) Flakes(), Breaths(time);
    if ((strength_ = picture * season.autumn) > 0.02f) Strays(time);
    for (int k = 0; k < 4; k++) {
      const float old = time - shed_[k].since;
      if (!shed_[k].on || old < 0 || old > 6) { shed_[k].on = false; continue; }
      if ((strength_ = picture * season.winter) > 0.02f) Lumps(shed_[k], k, old);
      if ((strength_ = picture * season.autumn) > 0.02f) Foliage(shed_[k], k, old);
    }
    Show(vp, rw, rh);
    glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE), glDepthMask(GL_TRUE), glDisable(GL_BLEND);
  }
  struct Puff { float x, y, high, size, since; int to; uint32_t id; float foot, sink; };
  std::vector<Puff> puffs_;
  uint32_t puff_id_ = 0;
  static constexpr float kPuffLife = 1.5f;
  float breath_seen_ = 0;  // how strong it was in the last picture
  // Every little cloud of breath there is: f(puff, behind his head, x, y, radius, how dense), in pixels of the picture from where he stands.
  template <typename F> void EachBreath(float time, F f) const {
    for (const Puff &b : puffs_) {
      if (Sands(b.x, b.y)) continue;
      for (int i = 0; i < 4; i++) {  // it leaves the mouth little by little, gets slower, wider and thinner, and rises
        const float t = time - b.since - 0.11f * i, part = t / kPuffLife;
        if (t < 0 || part >= 1) continue;
        const float out = (3.5f + (9 - 1.2f * i) * (1 - std::exp(-2.6f * t))) * b.size, side = ((b.id + i) & 1 ? 1.4f : -1.4f) * part - 0.8f * part * part;
        // In pixels of the picture from where he stands, like his figure: the camera looks a little askew at what is high above the ground.
        const bool away = b.to == 3;  // then it comes up behind his head
        const int x = (int)std::lround(b.to == 0 ? out + side : b.to == 1 ? side - out : side);
        const int y = (int)std::lround(b.high + 4.5f * part * part + (away ? 4 + 9 * std::sqrt(part) : b.to == 2 ? -0.25f * out : 0.4f * side));
        const int r = 1 + (int)std::lround((0.6f + 2.6f * std::sqrt(part)) * b.size);
        f(b, away, x, y, r, breath_seen_ * std::min(t * 9, 1.0f) * (1 - part) * (1 - part) * 0.21f);
      }
    }
  }
  void Breaths(float time) {
    puffs_.erase(std::remove_if(puffs_.begin(), puffs_.end(), [&](const Puff &p) { return time < p.since || time - p.since > kPuffLife + 0.4f; }), puffs_.end());
    breath_seen_ = strength_;
    EachBreath(time, [&](const Puff &b, bool away, int x, int y, int r, float a) {
        Vec3 foot = Spot(b.x, away ? b.y - 5 : b.y, 0.5f);
        if (!away) {  // before his face, on the line to the camera
          const Vec3 to = Normalize({ eye_.x - foot.x, eye_.y - foot.y, eye_.z - foot.z });
          foot = { foot.x + to.x * 24, foot.y + to.y * 24, foot.z + to.z * 24 };
        }
        Disc(solid_, foot, r, { 0.80f, 0.88f, 0.98f }, a, x, y);
        if (r > 2) Disc(solid_, foot, r - 1, { 1.0f, 1.0f, 1.0f }, a * 0.8f, x, y);
    });
  }
  struct Shedding { Terrain::Treetop tree; float since; bool on; };
  Shedding shed_[4] = {};
  int shed_next_ = 0;
  // Where piece i sits on the crown, and how high above the ground.
  static float Perch(const Shedding &d, uint32_t i, uint32_t own, float *x, float *y) {
    const float a = 6.2832f * Noise(i, own), out = std::sqrt(0.08f + 0.92f * Noise(i, own + 1));
    *x = d.tree.x + d.tree.radius * out * std::sin(a), *y = d.tree.y + d.tree.radius * out * std::cos(a);
    return d.tree.low + (d.tree.high - d.tree.low) * std::sqrt(std::max(1 - out * out, 0.0f)) + 1;
  }
  void Lumps(const Shedding &d, int k, float old) {
    const uint32_t own = 731 + 10 * k + 7 * (uint32_t)(d.since * 10);
    for (int i = 0; i < (int)(d.tree.radius * 2.2f); i++) {  // they slide off, fall ever faster and lie there for a moment
      float x, y;
      const float high = Perch(d, i, own, &x, &y), t = old - 0.45f * Noise(i, own + 2);
      if (t < 0) continue;
      const float down = std::sqrt(2 * high / 150), fall = std::min(t, down), rest = t - fall, dx = x - d.tree.x, dy = y - d.tree.y;
      if (rest > 1.6f) continue;
      x += dx * 0.45f * fall, y += dy * 0.45f * fall;
      const float h = d.tree.g + std::max(high - 75 * fall * fall, 0.0f) + 0.7f;
      const Vec3 p{ x, h * kStretch, y + h };
      const int size = 1 + (int)(3 * Noise(i, own + 3)), flat = rest > 0 && size > 1 ? size - 1 : size;
      const Tint c = i % 3 ? Tint{ 0.93f, 0.96f, 1.0f } : Tint{ 0.74f, 0.82f, 0.95f };
      const float a = Clear(x, y, p) * std::min((1.6f - rest) / 0.8f, 1.0f);
      if (size == 3 && flat == 3) Box(solid_, p, -1, 1, 2, 2, c, a), Box(solid_, p, 0, 0, 1, 1, c, a), Box(solid_, p, 0, 2, 1, 3, c, a);  // round
      else if (size == 3) Box(solid_, p, -1, 0, 2, 1, c, a), Box(solid_, p, 0, 1, 1, 2, c, a);                                            // a little heap
      else Box(solid_, p, -(size / 2), 0, size - size / 2, flat, c, a);
    }
    for (int i = 0; i < (int)(d.tree.radius * 1.4f); i++) {  // and fine powder drifts after them
      float x, y;
      const float high = Perch(d, i + 100, own, &x, &y), t = old - 0.3f * Noise(i, own + 5), life = 1.6f + 1.6f * Noise(i, own + 6);
      if (t < 0 || t > life) continue;
      x += 5 * std::sin(t * 2 + i) - 7 * t;
      const float h = d.tree.g + std::max(high + 4 - (12 + 9 * Noise(i, own + 7)) * t, 0.7f);
      const Vec3 p{ x, h * kStretch, y + h };
      Box(solid_, p, 0, 0, 1, 1, { 0.96f, 0.98f, 1.0f }, 0.8f * Clear(x, y, p) * std::min((life - t) * 1.6f, 1.0f));
    }
  }
  void Foliage(const Shedding &d, int k, float old) {
    const Tint fallen[4] = { { 0.72f, 0.34f, 0.03f }, { 0.66f, 0.47f, 0.05f }, { 0.55f, 0.13f, 0.03f }, { 0.36f, 0.18f, 0.05f } };
    const uint32_t own = 831 + 10 * k + 7 * (uint32_t)(d.since * 10);
    for (int i = 0; i < (int)(d.tree.radius * 0.6f); i++) {
      float x, y;
      const float high = Perch(d, i, own, &x, &y), t = old - 0.7f * Noise(i, own + 2);
      if (t < 0) continue;
      const float down = high / (15 + 11 * Noise(i, own + 3)), fall = std::min(t, down), rest = t - fall, left = down - fall, turn = 6.28f * Noise(i, own + 4);
      if (rest > 1.4f) continue;
      x += 7 * (std::sin(left * 2.6f + turn) - std::sin(down * 2.6f + turn)) + 0.25f * (x - d.tree.x) * std::min(fall, 1.0f);
      const float h = d.tree.g + high * (left / down) + 0.7f;
      const Vec3 p{ x, h * kStretch, y + h };
      Leaf(p, fallen[(int)(Noise(i, own + 5) * 4) & 3], left > 0 ? (int)(left * 5 + turn) & 3 : 0, Clear(x, y, p) * std::min(t * 6, 1.0f) * std::min((1.4f - rest) / 0.7f, 1.0f));
    }
  }
  struct Stray { float x, y, from_x, from_y, wild, since; uint32_t own; };
  std::vector<Stray> strays_;
  uint32_t stray_id_ = 0;
  void Strays(float time) {
    const Tint fallen[4] = { { 0.72f, 0.34f, 0.03f }, { 0.66f, 0.47f, 0.05f }, { 0.55f, 0.13f, 0.03f }, { 0.36f, 0.18f, 0.05f } };
    strays_.erase(std::remove_if(strays_.begin(), strays_.end(), [&](const Stray &l) { return time - l.since > 9 || time < l.since; }), strays_.end());
    for (const Stray &l : strays_) {  // up in a moment, slowed down by the air, and then slowly down in the breeze
      const float t = time - l.since, turn = 6.28f * Noise(l.own, 921), k = 3.2f, slow = (1 - std::exp(-k * t)) / k;
      const float up = (90 + 130 * Noise(l.own, 922)) * l.wild, sinks = 15 + 11 * Noise(l.own, 923), down = up / k / sinks, air = std::min(t, down);
      const float rest = t - down, dx = l.x - l.from_x, dy = l.y - l.from_y, far = std::hypot(dx, dy) + 0.1f, out = (60 + 110 * Noise(l.own, 924)) * l.wild * slow;
      if (rest > 1.6f) continue;
      const float a = std::atan2(dy, dx) + 1.3f * slow * k * (Noise(l.own, 925) - 0.3f);  // it whirls
      const float x = l.from_x + (far + out) * std::cos(a) + 6 * (std::sin(air * 2.5f + turn) - std::sin(turn)), y = l.from_y + 0.8f * (far + out) * std::sin(a);
      const float h = terrain_->GroundAt(x, y) + (rest > 0 ? 0 : std::max(up * slow - sinks * t, 0.0f)) + 0.7f;
      const Vec3 p{ x, h * kStretch, y + h };
      Tint c = fallen[(int)(Noise(l.own, 926) * 4) & 3];
      if (rest < 0) c.r *= 1.35f, c.g *= 1.35f;
      Leaf(p, c, rest > 0 ? 0 : (int)(t * (t < 0.8f ? 14 : 5) + turn) & 3, Clear(x, y, p) * std::min((1.6f - rest) / 0.8f, 1.0f));
    }
  }
  void Leaf(const Vec3 &p, Tint c, int pose, float a) {
    if (pose == 2) c.r *= 1.5f, c.g *= 1.5f, c.b *= 1.5f;  // its light side
    if (pose == 0) Box(solid_, p, -2, 0, 2, 1, c, a), Box(solid_, p, -1, 1, 1, 2, c, a);
    else if (pose == 1) Box(solid_, p, -1, 0, 0, 2, c, a), Box(solid_, p, 0, 1, 1, 3, c, a);
    else if (pose == 2) Box(solid_, p, -1, 0, 1, 2, c, a), Box(solid_, p, 1, 1, 2, 2, c, a);
    else Box(solid_, p, 0, 0, 1, 2, c, a), Box(solid_, p, -1, 1, 0, 3, c, a);
  }
  void Flakes() {  // a quiet fall of snow
    for (int i = 0; i < 150; i++) {
      const float kFall = 9 + 4 * Noise(i, 711), t = time_ / kFall + Noise(i, 712);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, left = (1 - part) * kFall, own = 6.28f * Noise(i, turn + 713);
      float x, y;
      Place(i + 6000, turn, &x, &y);
      if (Sands(x, y)) continue;
      x += 8 * std::sin(left * 0.9f + own) - 4 * left, y += 4 * std::sin(left * 0.7f + own);
      const Vec3 p = Spot(x, y, 0.7f + 125 * (1 - part));
      const float a = Clear(x, y, p) * std::min(std::min(part * 8, (1 - part) * 14), 1.0f);
      const int size = 1 + (i % 4 == 0);
      Box(solid_, p, 0, 0, size, size, { 0.95f, 0.97f, 1.0f }, 0.9f * a);
    }
  }
  void Pollen() {  // golden dust in the sun
    for (int i = 0; i < 40; i++) {
      const float kLife = 8, t = time_ / kLife + Noise(i, 721);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, old = part * kLife, own = 6.28f * Noise(i, turn + 722);
      float x, y;
      Place(i + 7000, turn, &x, &y);
      if (Sands(x, y)) continue;
      x += 6 * old + 4 * std::sin(old * 0.8f + own), y += 4 * std::sin(old * 0.7f + own * 2);
      const Vec3 p = Spot(x, y, 6 + 30 * Noise(i, turn + 723) + 5 * std::sin(old * 0.9f + own));
      Box(solid_, p, 0, 0, 1, 1, { 1.0f, 0.90f, 0.42f }, 0.75f * Clear(x, y, p) * std::sin(part * 3.1416f));
    }
  }
  void Draw(const Hd2dScene &s, const Terrain &terrain, const Mat4 &vp, const Vec3 &at, float time, float dt, int rw, int rh, bool filters, const float (&area)[4]) {
    // In winter these are gone.
    auto warm = [&](auto live) { const float all = strength_; strength_ *= 1 - winter_; if (winter_ < 0.98f) live(); strength_ = all; };
    auto dry = [&](auto live) { const float all = strength_; strength_ *= (1 - winter_) * Dry(); if (strength_ > 0.02f * all) live(); strength_ = all; };  // and these in the rain too
    // Into the next area: what floats over the old one fades out before that of the new one comes.
    const bool yard = (mood_ == kHd2dMood_Graves || mood_ == kHd2dMood_Chapel) && (s.mood == kHd2dMood_Graves || s.mood == kHd2dMood_Chapel);
    const bool leaving = mood_ && s.mood != mood_ && !yard && strength_ > 0 && (s.crossing || s.open_world || leave_ < 1) && !getenv("INSTANT") && (leave_ -= std::min(dt, 0.05f) / 0.4f) > 0;
    if (!leaving) leave_ = 1;
    if (s.mood != mood_ && !leaving) {
      const bool same = (mood_ == kHd2dMood_Graves || mood_ == kHd2dMood_Chapel) && (s.mood == kHd2dMood_Graves || s.mood == kHd2dMood_Chapel);
      if (!same) strength_ = 0, falls_.clear(), frogs_.clear();
      mood_ = s.mood, full_ = 1;
    }
    strength_ = getenv("INSTANT") ? 1 : std::min(strength_ + std::min(dt, 0.05f) / 1.5f, 1.0f);
    if (!mood_) return;
    // When the game fades the picture out or in, they go with it.
    float now = 0, full = 1;
    for (int i = 32; i < 128; i++)  // without the counters, these stay
      for (int k = 0; k < 15; k += 5) now += s.cgram[i] >> k & 31, full += s.full_colours[i] >> k & 31;
    full_ = full = std::max(full, full_);  // on the way out the game empties these before the picture is dark
    const float grown = strength_;
    strength_ *= leaving ? leave_ : std::min(std::max(now / full * 1.25f - 0.15f, 0.0f), 1.0f);
    terrain_ = &terrain, time_ = time, at_ = at, glow_ = filters ? 2.4f : 1.0f;
    link_ = { s.focus_x, 0, s.focus_y + terrain.GroundAt(s.focus_x, s.focus_y, s.below) };
    link_y_ = s.focus_y;
    const float left = (float)(s.x0 + kHd2dMargin * 8), top = (float)(s.y0 + kHd2dMargin * 8);
    grove_ = mood_ >= kHd2dMood_GroveFog;
    for (int k = 0; k < 4; k++) rect_[k] = area[k];
    if (!leaving) home_[0] = left, home_[1] = top, home_[2] = left + (s.w - 2 * kHd2dMargin) * 8, home_[3] = top + (s.h - 2 * kHd2dMargin) * 8;
    const int palace = mood_ >= kHd2dMood_Palace && mood_ <= kHd2dMood_PalaceLast ? mood_ - kHd2dMood_Palace : -1;
    if (palace >= 0) rect_[0] = at.x - 900, rect_[1] = at.z - 900, rect_[2] = at.x + 900, rect_[3] = at.z + 900;
    dark_ = s.dark;
    if (grove_) rect_[3] = top + 490;  // no fog inside of the stump at the entrance
    middle_ = { left + 120, 0, top + 150 };
    const bool fog = mood_ == kHd2dMood_WoodsFog || mood_ == kHd2dMood_GroveFog;
    const bool hazy = Hd2d_Shows(kHd2dFx_Fog), weather = Hd2d_Shows(kHd2dFx_Weather), animals = Hd2d_Shows(kHd2dFx_Animals), drift = Hd2d_Shows(kHd2dFx_Drift), details = Hd2d_Shows(kHd2dFx_Details);

    glEnable(GL_BLEND), glDepthMask(GL_FALSE), glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    sheet_->Use(), sheet_->Set("uViewProj", vp), sheet_->Set("uTime", time), sheet_->Set("uRect", rect_), sheet_->Set("uLink", link_), sheet_->Set("uTint", tint_);
    if (fog && hazy) {
      const float ground = grove_ ? 0 : at.y / g_stretch;
      const int layers = grove_ ? 2 : 3;
      for (int k = 0; k < layers; k++) {
        const float h = ground + (k == 0 ? (grove_ ? 2.2f : 7.0f) : k == 1 ? (grove_ ? 3.4f : 15.0f) : 27.0f), dim = 1 - 0.12f * k;
        const float c[4] = { 0.26f * dim, 0.39f * dim, 0.50f * dim, 0.13f + 0.29f * k };
        const float x0 = at.x - 420, x1 = at.x + 420, z0 = at.z - 420, z1 = at.z + 300;
        const float p[4][2] = { { x0, z0 }, { x0, z1 }, { x1, z1 }, { x1, z0 } };
        for (int i : { 0, 1, 2, 0, 2, 3 }) Push(faces_, { p[i][0], Up(h, 0), p[i][1] }, p[i][0], p[i][1] - h, c);
      }
      sheet_->Set("uKind", 0.0f), sheet_->Set("uStrength", strength_ * (grove_ ? 0.26f : 0.36f));
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), Flush(faces_);
    }
    if (hazy && (mood_ == kHd2dMood_Graves || mood_ == kHd2dMood_Chapel)) {  // it lies low between the stones, in both areas alike
      const float kYard[4] = { 1726, 1112, 2560, 1476 }, ground = terrain.GroundAt(mood_ == kHd2dMood_Graves ? 2350 : 1888, mood_ == kHd2dMood_Graves ? 1384 : 1400);
      const float yard[4] = { std::max(rect_[0], kYard[0]), std::max(rect_[1], kYard[1]), std::min(rect_[2], kYard[2]), std::min(rect_[3], kYard[3]) };
      sheet_->Set("uRect", yard);
      for (int k = 0; k < 3; k++) Layer(ground + 3 + 5.5f * k, { 0.44f, 0.56f, 0.64f }, 0.21f + 0.23f * k);
      sheet_->Set("uKind", 0.0f), sheet_->Set("uStrength", strength_ * 0.27f);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), Flush(faces_), sheet_->Set("uRect", rect_);
    }
    if (hazy && mood_ == kHd2dMood_Village) {  // the haze of a warm morning
      const float ground = at.y / g_stretch;
      Layer(ground + 20, { 0.98f, 0.93f, 0.76f }, 0.17f), Layer(ground + 38, { 0.98f, 0.95f, 0.84f }, 0.47f);
      sheet_->Set("uKind", 0.0f), sheet_->Set("uStrength", strength_ * 0.11f);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), Flush(faces_);
    }
    if (hazy && palace >= 0) PalaceHaze(palace);
    if (mood_ == kHd2dMood_Chapel && Hd2d_Shows(kHd2dFx_Beams)) ChapelLight();
    if (hazy && (mood_ == kHd2dMood_Peak || mood_ == kHd2dMood_DarkPeak)) {
      sheet_->Set("uKind", 3.0f), sheet_->Set("uStrength", strength_ * 0.94f), sheet_->Set("uStorm", weather ? Flash(time) : 0.0f);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      Clouds();
    }
    if (hazy && mood_ == kHd2dMood_Meadow) {  // a breath of haze over the ponds
      sheet_->Set("uKind", 4.0f), sheet_->Set("uStrength", strength_ * 0.13f);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      Mist(0);
    }
    if (hazy && mood_ == kHd2dMood_Skull) {  // violet fog between the bones
      const float ground = at.y / g_stretch;
      Layer(ground + 6, { 0.17f, 0.085f, 0.25f }, 0.13f), Layer(ground + 14, { 0.145f, 0.075f, 0.22f }, 0.42f), Layer(ground + 26, { 0.125f, 0.065f, 0.19f }, 0.71f);
      sheet_->Set("uKind", 0.0f), sheet_->Set("uStrength", strength_ * 0.34f);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), Flush(faces_);
    }
    if (hazy && mood_ == kHd2dMood_Outcasts) {  // stale haze
      const float ground = at.y / g_stretch;
      Layer(ground + 12, { 0.30f, 0.23f, 0.15f }, 0.21f), Layer(ground + 30, { 0.26f, 0.21f, 0.16f }, 0.57f);
      sheet_->Set("uKind", 0.0f), sheet_->Set("uStrength", strength_ * 0.24f);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), Flush(faces_);
    }
    if (mood_ == kHd2dMood_Mire || mood_ == kHd2dMood_Ice) {
      float x, y;
      if (lake_of_ != home_[0] * 3 + home_[1] && Find(8800, 400, &x, &y, [&](float px, float py) { return terrain_->WaterAt(px, py) && terrain_->WaterAt(px + 16, py) && terrain_->WaterAt(px - 16, py); })) lake_ = terrain_->GroundAt(x, y), lake_of_ = home_[0] * 3 + home_[1];
      const bool ice = mood_ == kHd2dMood_Ice;
      sheet_->Set("uKind", 4.0f), sheet_->Set("uStrength", strength_ * (ice ? 0.24f : s.rain ? 0.07f : 0.05f));
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      if (hazy) Mist(ice ? 0.0f : 0.6f, lake_, ice);
    }
    if (mood_ == kHd2dMood_Pyramid) Beam(2048, 1660, 30, 0.9f), Beam(1960, 1900, 16, 0.35f), Beam(2136, 1900, 16, 0.35f);  // a last light on the golden land
    // The sky has opened. While the entrance appears the rain comes and goes, that is too short for the sun.
    cleared_ = s.rain ? 0 : getenv("INSTANT") || mood_ != kHd2dMood_Mire ? 1.0f : std::min(cleared_ + dt * 0.35f, 1.0f);
    if (mood_ == kHd2dMood_Mire && cleared_ > 0.3f) {
      const float sun = (cleared_ - 0.3f) / 0.7f;
      const float kStep = 104, middle = at.z - lake_;
      for (int cy = (int)std::floor((middle - 330) / kStep); cy <= (int)std::floor((middle + 300) / kStep); cy++)
        for (int cx = (int)std::floor((at.x - 330) / kStep); cx <= (int)std::floor((at.x + 330) / kStep); cx++) {
          const uint32_t own = (uint32_t)(cx * 97 + cy * 1013 + 90000);
          if (Noise(own, 1) < 0.6f) Beam((cx + Noise(own, 3)) * kStep, (cy + Noise(own, 4)) * kStep, 14 + 18 * Noise(own, 5), 1.1f * sun * (0.8f + 0.2f * std::sin(time * 0.3f + Noise(own, 2) * 6.28f)));
        }
    }
    if (mood_ == kHd2dMood_Swamp) {
      sheet_->Set("uKind", 4.0f), sheet_->Set("uStrength", strength_ * 0.40f);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      if (hazy) Mist(0.72f);
      const float kStep = 170;  // a few pale beams
      for (int cy = (int)std::floor((at.z - 330) / kStep); cy <= (int)std::floor((at.z + 300) / kStep); cy++)
        for (int cx = (int)std::floor((at.x - 330) / kStep); cx <= (int)std::floor((at.x + 330) / kStep); cx++) {
          const uint32_t own = (uint32_t)(cx * 97 + cy * 1013 + 70000);
          if (Noise(own, 1) < 0.5f) Beam((cx + Noise(own, 3)) * kStep, (cy + Noise(own, 4)) * kStep, 10 + 14 * Noise(own, 5), 0.42f * (0.55f + 0.45f * std::sin(time * 0.3f + Noise(own, 2) * 6.28f)));
        }
    }
    if (grove_) {
      Beam(middle_.x, middle_.z + 6, 34, 0.95f, 6);  // onto the platform, around the pedestal
      if (!fog) Beam(middle_.x - 62, middle_.z + 70, 16, 0.6f), Beam(middle_.x + 74, middle_.z + 130, 20, 0.6f), Beam(middle_.x - 30, middle_.z + 210, 18, 0.55f);
    } else if (mood_ == kHd2dMood_WoodsClear) {
      const float kStep = 128;
      for (int cy = (int)std::floor((at.z - 330) / kStep); cy <= (int)std::floor((at.z + 260) / kStep); cy++)
        for (int cx = (int)std::floor((at.x - 330) / kStep); cx <= (int)std::floor((at.x + 330) / kStep); cx++) {
          const uint32_t own = (uint32_t)(cx * 97 + cy * 1013 + 50000);
          if (Noise(own, 1) > 0.62f) continue;
          const float slow = 0.6f + 0.4f * std::sin(time * 0.35f + Noise(own, 2) * 6.28f);
          Beam((cx + Noise(own, 3)) * kStep, (cy + Noise(own, 4)) * kStep, 9 + 15 * Noise(own, 5), 0.75f * slow);
        }
    }
    sheet_->Set("uKind", 1.0f), sheet_->Set("uStrength", strength_ * (filters ? 0.17f : 0.4f));
    glBlendFunc(GL_SRC_ALPHA, GL_ONE), Flush(faces_);
    sheet_->Set("uKind", 2.0f), Flush(spots_);

    if (drift) {
      if (mood_ == kHd2dMood_WoodsFog) Wisps(24, 17);
      if (mood_ == kHd2dMood_Graves) Wisps(15, 13);
      if (mood_ == kHd2dMood_Village) warm([&] { Leaves(26); });
      if (mood_ == kHd2dMood_Flute) dry([&] { Seeds(); }), warm([&] { Leaves(8); });
      if (mood_ == kHd2dMood_Meadow) dry([&] { Seeds(); });
    }
    if (animals) {
      if (mood_ == kHd2dMood_Village) dry([&] { Butterflies(44); });
      if (mood_ == kHd2dMood_Flute) Birds();
      if (mood_ == kHd2dMood_Lake) dry([&] { Dragonflies(16); });
      if (mood_ == kHd2dMood_Falls) dry([&] { Dragonflies(22); });
      if (mood_ == kHd2dMood_Meadow) dry([&] { Butterflies(14); });
    }
    if (details && mood_ == kHd2dMood_Village) Smoke();
    if (details && mood_ == kHd2dMood_Flute) Music();
    if (mood_ == kHd2dMood_Falls && Hd2d_Shows(kHd2dFx_Beams)) Rainbows();
    const size_t mine = solid_.size();
    // In this order they lie over each other: what belongs to the ground first.
    if (details) {
      if (mood_ == kHd2dMood_Meadow) warm([&] { WaterLilies(); }), Dam();
      if (mood_ == kHd2dMood_Peak) Rocks(s);
      if (mood_ == kHd2dMood_DarkPeak) Rocks(s), Vents(), DarkTower(), TurtleRock(s.turtle);
      if (mood_ == kHd2dMood_Swamp) Bubbles(), Dam();
      if (mood_ == kHd2dMood_Desert) Trickles();
      if (mood_ == kHd2dMood_Outcasts) DarkSmoke();
      if (mood_ == kHd2dMood_Mire) Bubbles();
      if (mood_ == kHd2dMood_Ice) Floes(), Breath();
    }
    if (weather) {
      if (mood_ == kHd2dMood_Peak) Wind();
      if (mood_ == kHd2dMood_DarkPeak) Ash(), Bolts();
      if (mood_ == kHd2dMood_Desert) SandWind(), DustDevil(), Tumbleweed();
      if (mood_ == kHd2dMood_Mire) Thunder(s);
      if (mood_ == kHd2dMood_Ice) Snow();
    }
    if (animals) {
      if (mood_ == kHd2dMood_Lake || mood_ == kHd2dMood_Falls || mood_ == kHd2dMood_Meadow || mood_ == kHd2dMood_Swamp) warm([&] { Frogs(); });
      if (mood_ == kHd2dMood_Meadow) warm([&] { Fishes(); });
      if (mood_ == kHd2dMood_Peak) Eagles();
      if (mood_ == kHd2dMood_Swamp) dry([&] { Midges(); });
      if (mood_ == kHd2dMood_Mire && cleared_ >= 1) warm([&] { Midges(); });
      if (mood_ == kHd2dMood_Desert) Vultures();
      if (mood_ == kHd2dMood_Skull) Eyes();
      if (mood_ == kHd2dMood_Outcasts) Flies(), Crows();
    }
    if (drift) {
      if (mood_ == kHd2dMood_Meadow) Sparkle();
      if (mood_ == kHd2dMood_DarkPeak) Embers();
      if (mood_ == kHd2dMood_Desert) Glitter();
      if (mood_ == kHd2dMood_Skull) Spores();
      if (mood_ == kHd2dMood_Outcasts) Motes(14, 0);
      if (mood_ == kHd2dMood_Pyramid) GoldDust(), Motes(26, 0);
      if (mood_ == kHd2dMood_Ice) Frost();
      if (mood_ == kHd2dMood_Dark) Motes(38, 3);
    }
    if (palace >= 0) PalaceAir(palace, drift, details);
    if (palace >= 0 && details) Burst();
    if (mine < solid_.size())  // their colours are given as one sees them
      for (size_t k = mine; k < solid_.size(); k += 9)
        for (int c = 5; c < 8; c++) solid_[k + c] = std::pow(solid_[k + c], 2.2f);
    if (animals && mood_ == kHd2dMood_WoodsClear) dry([&] { Fireflies(34); });
    if (drift && mood_ == kHd2dMood_WoodsClear) warm([&] { Leaves(30); });
    if (grove_ && drift) Sparks(), Leaves(fog ? 5 : 14);
    if (grove_ && animals) Fairies();
    if (grove_) Pendants(s);
    if (animals && mood_ == kHd2dMood_GroveClear) warm([&] { Fireflies(10); });
    Show(vp, rw, rh);
    glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    strength_ = grown;
  }

  // What flies off when a spell bursts or burns. kind 0: glowing splinters that fall down again, 1: embers that rise,
  // 2: splinters of ice, 3: crumbs of earth.
  // 4: light that stays where the blade was, 5: light that the blade draws in, 6: smoke, 7: cold mist, 8: splinters of
  // magic, 12: like 4, but in its pure colour, for many on top of each other, 9: glitter that sinks slowly, 10: dust along the ground. 4, 5, 8 and 9 have the colour given.
  // One dot of a trail in the plane of Link's picture: up from his feet, in its pixels. ground: how high he stands.
  // plain: the smear of an ordinary blow. Without it the dot shines and glitters, as a charged one does.
  void Trail(float x, float foot_y, float ground, float up, const Vec3 &colour, float plain = 0) {
    if (sparks_.size() >= 900) return;
    x -= 1, up -= 1;  // a dot is drawn from its corner on, 3 pixels wide at first
    // Low ones float in front of him instead of being half in the ground, seen at the same place.
    const float low = std::max(up, 9.0f);
    sparks_.push_back({ { x, ground + low / (std::cos(g_pitch) * kStretch), foot_y + ground + (low - up) / std::sin(g_pitch) }, {}, 0, plain > 0 ? 0.11f : 0.16f + 0.16f * Noise(spark_id_++, 403), plain > 0 ? 21 : 4 });
    sparks_.back().colour = plain > 0 ? Vec3{ plain, 0, 0 } : colour;
  }
  // One dot of the wake of a blade: it stands where it is and fades. The colour says how strong it is.
  void Wake(const Terrain &terrain, float x, float y, float h, const Vec3 &colour, float life) {
    if (sparks_.size() >= 2400) return;
    const float g = terrain.GroundAt(x, y);
    sparks_.push_back({ { x, g + h, y + g }, {}, 0, life, 22 });
    sparks_.back().colour = colour;
  }
  void Burst(const Terrain &terrain, float x, float y, float h, int count, int kind, const Vec3 &colour = { 1, 1, 1 }, float wild = 1) {
    for (int i = 0; i < count && sparks_.size() < 900; i++) {
      const uint32_t own = spark_id_++;
      const float a = 6.2832f * Noise(own, 401), wide = Noise(own, 402), up = Noise(own, 403);
      Spark s{ { x, terrain.GroundAt(x, y) + h, y + terrain.GroundAt(x, y) }, {}, 0, 0.6f + 0.8f * Noise(own, 404), kind };
      const float out = kind == 1 ? 14 * wide : (kind == 3 ? 35 : 40) + 95 * wide;
      s.v = Vec3{ out * std::cos(a), kind == 1 ? 26 + 50 * up : 50 + 120 * up, out * std::sin(a) } * wild, s.colour = colour;
      if (kind == 4 || kind == 12) s.v = { 0, 0, 0 }, s.life = 0.16f + 0.16f * up;
      if (kind == 5) {
        const float far = 16 + 16 * wide;
        s.life = 0.30f + 0.18f * up;
        const Vec3 off{ far * std::cos(a), 5 + 14 * up, far * std::sin(a) };
        s.p = s.p + off, s.v = off * (-1 / s.life);
      }
      if (kind == 6) s.v = { (10 + 26 * wide) * std::cos(a) * wild, 16 + 26 * up, (8 + 20 * wide) * std::sin(a) * wild }, s.p = s.p + s.v * 0.25f, s.life = 0.7f + 0.9f * Noise(own, 404);
      if (kind == 9) s.v = { 22 * wide * std::cos(a), -4 - 9 * up, 14 * wide * std::sin(a) }, s.p.x += 7 * std::cos(a * 3), s.p.y += 8 * up, s.life = 0.7f + 0.8f * up;
      if (kind == 10) s.v = { (45 + 25 * wide) * std::cos(a) * wild, 5 + 7 * up, (45 + 25 * wide) * std::sin(a) * wild }, s.life = 0.35f + 0.25f * up;
      if (kind == 7) s.v = { 7 * std::cos(a), 3 + 8 * up, 7 * std::sin(a) }, s.p.x += 4 * std::sin(a * 3), s.p.y += 5 * wide - 2, s.life = 0.35f + 0.4f * up;
      if (kind == 1) s.p.x += 9 * wild * std::sin(a * 3), s.p.z += 5 * wild * std::cos(a * 5), s.life *= 1.7f;
      sparks_.push_back(s);
    }
  }
  void Rise(const Vec3 &p) {  // a spark out of a fire
    const uint32_t own = spark_id_++;
    if (sparks_.size() < 900) sparks_.push_back({ p, { 8 * Noise(own, 421) - 4, 13 + 12 * Noise(own, 422), 1 }, 0, 0.7f + 1.0f * Noise(own, 423), 11, p.y });
  }
  void DrawSparks(const Terrain &terrain, const Mat4 &vp, float time, float dt, int rw, int rh, bool filters) {
    if (sparks_.empty()) return;
    terrain_ = &terrain, time_ = time, glow_ = filters ? 2.4f : 1.0f;
    size_t kept = 0;
    for (Spark &s : sparks_) {
      s.old += dt;
      const float g = terrain.GroundAt(s.p.x, s.p.z - s.ground);
      if (s.ground == 0) s.ground = s.p.y;
      if (s.old > s.life) continue;
      if (s.kind == 1) s.v.x += 60 * dt * std::sin(time * 5 + s.p.y * 0.2f), s.v.y *= 1 - 0.5f * dt;
      else if (s.kind == 11) s.v.x += 26 * dt * std::sin(time * 4 + s.life * 40);
      else if (s.kind == 6 || s.kind == 7 || s.kind == 10) s.v = s.v * (1 - (s.kind == 10 ? 4.5f : 1.6f) * dt), s.v.y += (s.kind == 10 ? 2 : 10) * dt;
      else if (s.kind != 4 && s.kind != 12 && s.kind != 5 && s.kind != 9 && s.kind != 21 && s.kind != 22) s.v.y -= 210 * dt;
      s.p = s.p + s.v * dt;
      if (s.kind != 1 && (s.kind < 4 || s.kind == 8 || s.kind == 9) && s.v.y < 0 && s.p.y < g + 1) s.p.y = g + 1, s.v = { s.v.x * 0.45f, -s.v.y * 0.35f, s.v.z * 0.45f };
      const float part = s.old / s.life, a = std::min((1 - part) * 2.5f, 1.0f);
      const Vec3 at{ s.p.x, Up(g, s.p.y - g), s.p.z }, was{ s.p.x - s.v.x * 0.022f, Up(g, s.p.y - s.v.y * 0.022f - g), s.p.z - s.v.z * 0.022f };
      if (s.kind == 1) Ember(at, 1 - part, a);
      else if (s.kind == 11) {
        const Tint hot = part < 0.35f ? Tint{ 1.0f, 0.70f, 0.26f } : part < 0.7f ? Tint{ 1.0f, 0.40f, 0.07f } : Tint{ 0.75f, 0.13f, 0.02f };
        Box(light_, at, 0, 0, 1, 1, { hot.r * glow_, hot.g * glow_, hot.b * glow_ }, a);
      }
      else if (s.kind == 22) { const float k = 1 + (glow_ - 1) * 0.25f; Box(light_, at, 0, 0, 2, 2, { s.colour.x * k, s.colour.y * k, s.colour.z * k }, 1 - part); }
      else if (s.kind == 21) Box(solid_, at, 0, 0, 2, 2, { 0.72f, 0.76f, 0.82f }, s.colour.x * (1 - part));
      else if (s.kind == 6) {
        const int r = 2 + (int)(5 * std::sqrt(part));
        const float grey = 0.035f + 0.05f * part;
        Disc(solid_, at, r, { grey * 1.15f, grey, grey * 0.95f }, 0.42f * std::min((1 - part) * 1.6f, 1.0f));
      } else if (s.kind == 10) {
        Disc(solid_, at, part < 0.5f ? 2 : 3, { 0.42f, 0.36f, 0.26f }, 0.5f * std::min((1 - part) * 1.5f, 1.0f));
      } else if (s.kind == 9) {
        const float on = 0.35f + 0.65f * std::max(std::sin(time * 14 + s.p.x * 1.7f + s.life * 40), 0.0f);
        Box(light_, at, 0, 0, on > 0.8f ? 2 : 1, on > 0.8f ? 2 : 1, { s.colour.x * glow_, s.colour.y * glow_, s.colour.z * glow_ }, a * on);
      } else if (s.kind == 7) {
        Disc(light_, at, part < 0.4f ? 2 : 3, { 0.20f, 0.42f, 0.70f }, 0.40f * a), Box(light_, at, 0, 0, 1, 1, { 0.7f * glow_, 0.9f * glow_, 1.0f * glow_ }, a * (0.4f + 0.6f * std::sin(time * 30 + s.p.x)));
      } else if (s.kind == 4 || s.kind == 12 || s.kind == 5 || s.kind == 8) {
        const float white = s.kind == 12 ? 0 : s.kind == 5 ? part : 1 - part;
        const Tint c{ (s.colour.x + (1 - s.colour.x) * 0.4f * white) * glow_, (s.colour.y + (1 - s.colour.y) * 0.4f * white) * glow_, (s.colour.z + (1 - s.colour.z) * 0.4f * white) * glow_ };
        const int size = s.kind == 4 || s.kind == 12 ? (part < 0.35f ? 3 : part < 0.7f ? 2 : 1) : part < 0.5f ? 2 : 1;
        Box(light_, at, 0, 0, size, size, c, s.kind == 5 ? std::min(part * 3, 1.0f) : a);
        if (s.kind != 4 && s.kind != 12) Box(light_, was, 0, 0, 1, 1, c, 0.6f * a);
      } else if (s.kind == 3) Box(solid_, at, 0, 0, 2, 2, { 0.09f, 0.055f, 0.03f }, a);
      else {
        const Tint hot = s.kind == 2 ? Tint{ 0.65f, 0.88f, 1.0f } : part < 0.3f ? Tint{ 1.0f, 0.88f, 0.50f } : part < 0.65f ? Tint{ 1.0f, 0.50f, 0.10f } : Tint{ 0.85f, 0.16f, 0.03f };
        const Tint c{ hot.r * glow_, hot.g * glow_, hot.b * glow_ };
        Box(light_, at, 0, 0, part < 0.5f ? 2 : 1, part < 0.5f ? 2 : 1, c, a), Box(light_, was, 0, 0, 1, 1, c, 0.6f * a);
      }
      sparks_[kept++] = s;
    }
    sparks_.resize(kept);
    glEnable(GL_BLEND), glDepthMask(GL_FALSE), glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    Show(vp, rw, rh);
    glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  }

 private:
  struct Spark { Vec3 p, v; float old, life; int kind; float ground = 0; Vec3 colour{ 1, 1, 1 }; };
  std::vector<Spark> sparks_;
  uint32_t spark_id_ = 0;
  void Show(const Mat4 &vp, int rw, int rh) {
    const float px = std::max(std::round(rh / (2 * kTanHalfFov * kDistance)), 1.0f);  // like the pixels of the figures
    dots_->Use(), dots_->Set("uViewProj", vp), dots_->Set("uPixel", 2 * px / rw, 2 * px / rh);
    if (g_hd2d_prefs.refine) {
      if (!fine_) fine_ = new Shader(kFineVs, kFineFs), fine_tex_ = MakeTexture(GL_NEAREST);
      fine_->Use(), fine_->Set("uViewProj", vp), fine_->Set("uPixel", 2 * px / rw, 2 * px / rh), fine_->Set("uTint", tint_), fine_->Set("uTex", 0), fine_->Set("uRefine", g_hd2d_prefs.refine);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), FlushFine(solid_, false);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE), FlushFine(light_, true);
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA), dots_->Use(), dots_->Set("uTint", tint_), Flush(solid_), dots_->Set("uTint", Vec3{ 1, 1, 1 });
    glBlendFunc(GL_SRC_ALPHA, GL_ONE), Flush(light_);
  }
 public:

  // Lightning far away: every now and then the clouds light up twice, softly.
  static float Flash(float time) {
    const float kPeriod = 11, t = time / kPeriod;
    const uint32_t turn = (uint32_t)std::floor(t);
    const float now = (t - turn) * kPeriod - 2 - 6 * Noise(turn, 211);
    auto beat = [&](float from, float size) { const float d = now - from; return d < 0 ? 0 : size * std::min(d / 0.09f, 1.0f) * std::exp(-std::max(d - 0.09f, 0.0f) * 4.5f); };
    return std::max(beat(0, 0.75f), beat(0.55f, 1.0f));
  }

  static float Gust(float time) {  // 0 calm, 1 the strongest wind
    const float w = 0.5f + 0.5f * std::sin(time * 0.62f) * std::sin(time * 0.23f + 1.1f) + 0.22f * std::sin(time * 1.7f);
    return std::min(std::max(w * 1.7f - 0.75f, 0.0f), 1.0f);
  }

private:
  Vec3 tint_{ 1, 1, 1 };
  using Floats = std::vector<float>;
  struct Tint { float r, g, b; };
 public:
#include "hd2d/dungeons.h"
 private:

  static float Noise(uint32_t a, uint32_t b) {
    uint32_t h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xffffff) / 16777216.0f;
  }
  static void Push(Floats &out, const Vec3 &p, float u, float v, const float *c) { out.insert(out.end(), { p.x, p.y, p.z, u, v, c[0], c[1], c[2], c[3] }); }
  // A rectangle of whole pixels around a point.
  static void Box(Floats &out, const Vec3 &p, int x0, int y0, int x1, int y1, const Tint &t, float alpha) {
    if (alpha < 0.02f) return;
    const float c[4] = { t.r, t.g, t.b, std::min(alpha, 1.0f) };
    for (int k : { 0, 1, 2, 0, 2, 3 }) Push(out, p, (float)(k == 1 || k == 2 ? x1 : x0), (float)(k > 1 ? y1 : y0), c);
  }
  // A round one, made of rows of pixels.
  static void Disc(Floats &out, const Vec3 &p, int r, const Tint &t, float alpha, int x = 0, int y0 = 0) {
    auto half = [&](int y) { return (int)std::lround(std::sqrt(r * r - (y + 0.5f) * (y + 0.5f))); };
    for (int y = 0, e; y < r; y = e) {
      const int w = half(y);
      for (e = y + 1; e < r && half(e) == w;) e++;
      if (y == 0) Box(out, p, x - w, y0 - e, x + w, y0 + e, t, alpha);
      else Box(out, p, x - w, y0 + y, x + w, y0 + e, t, alpha), Box(out, p, x - w, y0 - e, x + w, y0 - y, t, alpha);
    }
  }
  // A shine that gets weaker towards its rim.
  static void Shine(Floats &out, const Vec3 &p, int r, const Tint &t, float alpha) {
    for (int k = r; k > 2; k -= 2) Disc(out, p, k, t, alpha * 2 / r);
  }
  // The same place on the screen but closer, so that the ground does not cut a round shine off.
  static Vec3 Nearer(const Vec3 &p, float by) { return { p.x, p.y + by * std::sin(g_pitch), p.z + by * std::cos(g_pitch) }; }
  void Flush(Floats &v) {
    if (v.empty()) return;
    glBindVertexArray(vao_), glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(float), v.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(v.size() / 9));
    v.clear();
  }
  // The boxes that follow each other at the same point are one figure. They are laid on top of each other like the
  // screen would do it, in a texture that holds all figures of the picture with some space between them.
  void FlushFine(Floats &v, bool shines) {
    const size_t kBox = 6 * 9;
    const int kWide = 1024, kSpace = 3;
    if (v.empty()) return;
    struct Cell { size_t from, to; int x0, y0, w, h, x, y; };
    std::vector<Cell> cells;
    int x = 0, y = 0, row = 0;
    for (size_t i = 0, end; i < v.size(); i = end) {
      Cell c{ i, 0, 9999, 9999, 0, 0, 0, 0 };
      int x1 = -9999, y1 = -9999;
      for (end = i; end < v.size() && !memcmp(&v[end], &v[i], 3 * sizeof(float)); end += kBox)
        c.x0 = std::min(c.x0, (int)v[end + 3]), c.y0 = std::min(c.y0, (int)v[end + 4]), x1 = std::max(x1, (int)v[end + 2 * 9 + 3]), y1 = std::max(y1, (int)v[end + 2 * 9 + 4]);
      c.to = end, c.w = std::min(x1 - c.x0, kWide - 2 * kSpace), c.h = std::min(y1 - c.y0, 512);
      if (c.w <= 0 || c.h <= 0) continue;
      if (x + c.w + 2 * kSpace > kWide) x = 0, y += row, row = 0;
      c.x = x + kSpace, c.y = y + kSpace, x += c.w + 2 * kSpace, row = std::max(row, c.h + 2 * kSpace);
      cells.push_back(c);
    }
    const int high = y + row;
    if (cells.empty() || high > 4096) return;  // then they are drawn as they are
    atlas_.assign((size_t)kWide * high * 4, 0.0f);
    fine_v_.clear();
    for (const Cell &c : cells) {
      float most = shines ? 1.0f : 0.0f;
      for (size_t i = c.from; i < c.to; i += kBox) {
        const float *b = &v[i], *e = &v[i + 2 * 9], a = b[8];
        const int bx1 = std::min((int)e[3] - c.x0, c.w), by1 = std::min((int)e[4] - c.y0, c.h);
        for (int py = (int)b[4] - c.y0; py < by1; py++) {
          float *d = &atlas_[((size_t)(c.y + py) * kWide + c.x + (int)b[3] - c.x0) * 4];
          for (int px = (int)b[3] - c.x0; px < bx1; px++, d += 4) {
            const float under = shines ? 1 : 1 - a;
            for (int k = 0; k < 3; k++) d[k] = d[k] * under + b[5 + k] * a;
            d[3] = d[3] * under + a;
            if (!shines) most = std::max(most, d[3]);
          }
        }
      }
      if (most <= 0) continue;
      for (int py = 0; py < c.h; py++)
        for (int px = 0; px < c.w; px++) {
          float *d = &atlas_[((size_t)(c.y + py) * kWide + c.x + px) * 4];
          if (d[3] <= 0) continue;
          for (int k = 0; k < 3; k++) d[k] = std::pow(std::max(shines ? d[k] : d[k] / d[3], 0.0f), 1 / 2.2f);
          d[3] /= most;
        }
      const float to[4] = { (float)(c.x - c.x0), (float)(c.y - c.y0), 0, most };
      const Vec3 p{ v[c.from], v[c.from + 1], v[c.from + 2] };
      for (int k : { 0, 1, 2, 0, 2, 3 }) Push(fine_v_, p, (float)(k == 1 || k == 2 ? c.x0 + c.w + 1 : c.x0 - 1), (float)(k > 1 ? c.y0 + c.h + 1 : c.y0 - 1), to);
    }
    if (shines) for (size_t i = 3; i < atlas_.size(); i += 4) atlas_[i] = 1;  // no light is black
    BindTex(0, fine_tex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, kWide, high, 0, GL_RGBA, GL_FLOAT, atlas_.data());
    fine_->Set("uShines", shines ? 1.0f : 0.0f);
    Flush(fine_v_), v.clear();
  }
  // Points of a box around the camera that repeats, so everything keeps its place while the camera moves.
  void Place(int i, uint32_t turn, float *x, float *y) const {
    const float far = std::max(kUsualPitch / g_pitch, 1.0f), kWide = 560 * far, kLong = 440 * far, left = at_.x - kWide / 2, top = at_.z - kLong * 0.6f;
    *x = Noise(i, turn * 2 + 11) * kWide, *y = Noise(i, turn * 2 + 12) * kLong;
    *x += std::ceil((left - *x) / kWide) * kWide, *y += std::ceil((top - *y) / kLong) * kLong;
  }
  Vec3 Spot(float x, float y, float h) const {
    const float g = terrain_->GroundAt(x, y);
    return { x, Up(g, h), y + g };
  }
  float Edge(float x, float y) const { return std::min(std::min(x - rect_[0], rect_[2] - x), std::min(y - rect_[1], rect_[3] - y)); }
  // Fades at the edge of the area and a little close to Link.
  float Clear(float x, float y, const Vec3 &p) const {
    const float dx = p.x - link_.x, dz = p.z - link_.z, d = std::sqrt(dx * dx + dz * dz);
    return strength_ * std::min(std::max(Edge(x, y) / 24, 0.0f), 1.0f) * std::min(0.3f + d / 40, 1.0f);
  }

  void Beam(float x, float y, float half, float light, float ground = -1) {
    if (!Hd2d_Shows(kHd2dFx_Beams)) return;
    if (Edge(x, y) < 0) return;
    light *= 1 - std::min(clouds_ * 1.2f, 1.0f);  // no sun behind the clouds
    const float g = ground < 0 ? terrain_->GroundAt(x, y) : ground, high = 150, deep = 0.9f * half;
    bool even = true;  // the spot of light needs flat ground
    for (int k = 0; k < 8 && ground < 0; k++)
      even = even && std::fabs(terrain_->GroundAt(x + half * std::cos(k * 0.7854f), y + deep * std::sin(k * 0.7854f)) - g) < 1;
    const float c[4] = { 1.0f * light, 0.80f * light, 0.38f * light, half / 100 }, soft[4] = { c[0], c[1], c[2], -c[3] };
    // It stands on the front of the spot, so what is inside of it is lit as well.
    const Vec3 low{ x, Up(g, 0.5f), y + g + deep }, up{ x - 78, Up(g, high), y + g + deep - 8 };
    const float wide = half * 1.4f;
    for (int k : { 0, 1, 2, 0, 2, 3 }) {
      const float side = k == 1 || k == 2 ? wide : -wide;
      Vec3 p = k > 1 ? up : low;
      p.x += side;
      Push(faces_, p, p.x - x, k > 1 ? high : 0, even ? c : soft);
      const float z = k > 1 ? -deep : deep;
      if (even) Push(spots_, { x + (side > 0 ? half : -half), Up(g, 0.4f), y + g + z }, side > 0 ? half : -half, z, c);
    }
  }

  // Pale lights that wander between the trees, go out and appear somewhere else.
  void Wisps(int count, float high) {
    const Tint core{ 0.75f * glow_, 1.0f * glow_, 1.0f * glow_ }, ring{ 0.10f, 0.55f, 0.85f };
    for (int i = 0; i < count; i++) {
      const float period = 9 + 7 * Noise(i, 1), t = time_ / period + Noise(i, 2);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, life = std::min(std::min(part, 1 - part) * 6, 1.0f);
      float x0, y0, x, y;
      Place(i + 300, turn, &x0, &y0);
      auto where = [&](float when) {
        x = x0 + 26 * std::sin(when * 0.45f + i * 2.1f) + 9 * std::sin(when * 1.1f + i), y = y0 + 15 * std::sin(when * 0.38f + i * 1.3f);
        return Spot(x, y, high + 5 * std::sin(when * 1.6f + i * 0.7f));
      };
      for (int k = 6; k > 0; k -= 2) {  // its tail
        const Vec3 p = where(time_ - 0.13f * k);
        Disc(light_, p, k > 4 ? 1 : 2, ring, life * Clear(x, y, p) * (0.6f - 0.08f * k));
      }
      const Vec3 p = where(time_);
      const float a = life * Clear(x, y, p) * (0.85f + 0.15f * std::sin(time_ * 9 + i * 5));
      Shine(light_, p, 13, ring, 0.40f * a), Disc(light_, p, 5, ring, 0.25f * a);
      Disc(light_, p, 2, core, a), Box(light_, p, -1, 2, 1, 3, core, 0.7f * a);
      const int lick = (int)(time_ * 7 + i) & 1;
      Box(light_, p, -lick, 3, 1 - lick, 4 + lick, core, 0.5f * a);
      const Vec3 g = Spot(x, y, 0.5f);  // and its light on the ground
      for (int r = 10; r > 3; r -= 3)
        for (int k = -r / 2; k < r / 2; k++) {
          const int w = (int)std::lround(std::sqrt(r * r - (2 * k + 1.0f) * (2 * k + 1.0f)));
          Box(light_, g, -w, k, w, k + 1, ring, 0.07f * a);
        }
    }
  }

  void Fireflies(int count) {
    const Tint core{ 1.0f * glow_, 0.95f * glow_, 0.35f * glow_ }, ring{ 0.55f, 0.75f, 0.08f };
    for (int i = 0; i < count; i++) {
      float x, y;
      Place(i + 100, 0, &x, &y);
      const float own = 6.28f * Noise(i, 21);
      x += 16 * std::sin(time_ * 0.5f + own) + 7 * std::sin(time_ * 1.3f + own * 2), y += 11 * std::sin(time_ * 0.43f + own * 3) + 5 * std::sin(time_ * 1.1f + own);
      const Vec3 p = Spot(x, y, 7 + 16 * Noise(i, 22) + 4 * std::sin(time_ * 0.9f + own));
      const float beat = std::max(std::sin(time_ * (0.9f + 0.7f * Noise(i, 23)) + own * 4), 0.0f), a = Clear(x, y, p) * std::min(beat * 1.6f, 1.0f);
      Disc(light_, p, 5, ring, 0.10f * a), Disc(light_, p, 3, ring, 0.28f * a), Box(light_, p, -1, -1, 1, 1, core, a);
    }
  }

  float Dry() const { return 1 - std::min(std::max(rain_ * 4, (wind_ - 0.25f) * 2.5f), 1.0f); }  // what flies does not do so in the rain or a storm
  // Leaves in a storm: low over the ground, in long waves, they turn quickly.
  void Gale(int count, bool gloom = false) {
    const Tint withered[4] = { { 0.48f, 0.21f, 0.06f }, { 0.64f, 0.47f, 0.14f }, { 0.42f, 0.13f, 0.36f }, { 0.07f, 0.04f, 0.05f } };  // of the dark world
    const Tint fallen[4] = { { 0.86f, 0.30f, 0.02f }, { 0.95f, 0.66f, 0.08f }, { 0.60f, 0.06f, 0.02f }, { 0.20f, 0.08f, 0.02f } };
    for (int i = 0; i < count; i++) {
      const float life = 2.6f + 1.8f * Noise(i, 881), t = time_ / life + Noise(i, 882);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, old = part * life, own = 6.28f * Noise(i, turn + 883);
      float x, y;
      Place(i + 9000, turn, &x, &y);
      x += (70 + 45 * Noise(i, turn + 884)) * (old - life / 2), y += 9 * std::sin(old * 1.6f + own) + 10 * (old - life / 2);
      if (!gloom && Sands(x, y)) continue;
      const Vec3 p = Spot(x, y, 5 + 34 * Noise(i, turn + 885) + 9 * std::sin(old * 2.3f + own * 2));
      const float a = Clear(x, y, p) * std::min(std::min(part, 1 - part) * 6, 1.0f);
      const Tint c = (gloom ? withered : fallen)[(int)(Noise(i, turn + 886) * 4) & 3];
      if (!terrain_->WaterAt(x, y)) Box(solid_, Spot(x, y, 0.6f), -1, 0, 1, 1, { 0, 0, 0 }, a * 0.28f);  // its shadow on the ground
      const int pose = (int)(old * 9 + own) & 3;
      if (pose == 0) Box(solid_, p, -2, 0, 2, 1, c, a), Box(solid_, p, -1, 1, 1, 2, c, a);
      else if (pose == 1) Box(solid_, p, -1, 0, 0, 2, c, a), Box(solid_, p, 0, 1, 1, 3, c, a);
      else if (pose == 2) Box(solid_, p, -1, 0, 1, 2, c, a), Box(solid_, p, 1, 1, 2, 2, c, a);
      else Box(solid_, p, 0, 0, 1, 2, c, a), Box(solid_, p, -1, 1, 0, 3, c, a);
    }
  }
  void Leaves(int count) {
    const Tint tints[4] = { { 0.10f, 0.36f, 0.07f }, { 0.24f, 0.50f, 0.09f }, { 0.55f, 0.40f, 0.06f }, { 0.50f, 0.20f, 0.05f } };
    const Tint fallen[4] = { { 0.72f, 0.34f, 0.03f }, { 0.66f, 0.47f, 0.05f }, { 0.55f, 0.13f, 0.03f }, { 0.36f, 0.18f, 0.05f } };
    for (int i = 0; i < count; i++) {
      const float kFall = 7.5f, kRest = 3, period = kFall + kRest + 3 * Noise(i, 31), t = time_ / period + Noise(i, 32);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float now = (t - turn) * period, fall = std::min(now / kFall, 1.0f);
      if (now > kFall + kRest) continue;
      float x, y;
      Place(i + 500, turn, &x, &y);
      const float own = 6.28f * Noise(i, turn + 33), left = (1 - fall) * kFall;
      x += 11 * std::sin(left * 1.7f + own) - 9 * left;
      const Vec3 p = Spot(x, y, 0.7f + 105 * (1 - fall) + (fall < 1 ? 2.5f * std::sin(left * 3.4f + own * 2) * std::min(left, 1.0f) : 0));
      const float a = Clear(x, y, p) * std::min(now, 1.0f) * std::min(kFall + kRest - now, 1.0f);
      if (Sands(x, y) && !mood_) continue;
      Tint c = (autumn_ > 0.5f ? fallen : tints)[(int)(Noise(i, turn + 34) * 4)];
      if (petals_) c = i % 3 ? Tint{ 0.92f, 0.56f, 0.68f } : Tint{ 0.95f, 0.90f, 0.92f };
      if (mood_ == kHd2dMood_Village && i % 5 < 3 && autumn_ < 0.5f) c = { 0.86f, 0.42f, 0.55f };  // from the pink trees
      const int pose = fall < 1 ? (int)(left * 4 + own) & 3 : 0;
      if (pose == 2) c.r *= 1.5f, c.g *= 1.5f, c.b *= 1.5f;  // its light side
      if (pose == 0) Box(solid_, p, -2, 0, 2, 1, c, a), Box(solid_, p, -1, 1, 1, 2, c, a);
      else if (pose == 1) Box(solid_, p, -1, 0, 0, 2, c, a), Box(solid_, p, 0, 1, 1, 3, c, a);
      else if (pose == 2) Box(solid_, p, -1, 0, 1, 2, c, a), Box(solid_, p, 1, 1, 2, 2, c, a);
      else Box(solid_, p, 0, 0, 1, 2, c, a), Box(solid_, p, -1, 1, 0, 3, c, a);
    }
  }

  // One layer of fog, at this height above zero.
  void Layer(float h, const Tint &t, float own) {
    const float c[4] = { t.r, t.g, t.b, own }, x0 = at_.x - 420, x1 = at_.x + 420, z0 = at_.z - 420, z1 = at_.z + 300;
    const float p[4][2] = { { x0, z0 }, { x0, z1 }, { x1, z1 }, { x1, z0 } };
    for (int i : { 0, 1, 2, 0, 2, 3 }) Push(faces_, { p[i][0], Up(h, 0), p[i][1] }, p[i][0], p[i][1] - h, c);
  }

  // The windows and the door of the sanctuary shine, and it falls on the steps in front of them.
  void ChapelLight() {
    const float x = 1536 + 352, foot = 1024 + 97, g = terrain_->GroundAt(x, foot), calm = 0.9f + 0.1f * std::sin(time_ * 1.3f) * std::sin(time_ * 0.7f);
    const Tint warm{ 1.0f, 0.56f, 0.16f }, core{ 1.0f, 0.80f, 0.42f };
    auto pool = [&](float px, float py, float half, float light) {
      const float c[4] = { warm.r * light, warm.g * light, warm.b * light, half / 100 }, deep = 0.9f * half, h = terrain_->GroundAt(px, py);
      for (int k : { 0, 1, 2, 0, 2, 3 }) {
        const float u = k == 1 || k == 2 ? half : -half, v = k > 1 ? -deep : deep;
        Push(spots_, { px + u, (h + 0.5f) * kStretch, py + h + v }, u, v, c);
      }
    };
    pool(x, foot + 20, 44, 0.75f * calm), pool(x, foot + 12, 24, 0.6f * calm), pool(x - 43, foot + 14, 18, 0.4f * calm), pool(x + 43, foot + 14, 18, 0.4f * calm);
    auto face = [&](float px, float drawn) { return Vec3{ px, Up(g, foot - drawn), foot + g + 1 }; };
    for (int side = -1; side < 2; side += 2) {
      const Vec3 p = face(x + 43 * side, 1024 + 73);
      Shine(light_, p, 20, warm, 0.42f * strength_ * calm), Shine(light_, p, 12, core, 0.44f * strength_ * calm);
    }
    const Vec3 door = face(x, 1024 + 74);
    Shine(light_, door, 30, warm, 0.45f * strength_ * calm), Shine(light_, door, 16, core, 0.30f * strength_ * calm);
    Shine(light_, face(x, 1024 + 54), 16, warm, 0.30f * strength_ * calm);
    for (int i = 0; i < 16; i++) {  // and golden dust in it
      const float period = 5 + 4 * Noise(i, 141), t = time_ / period + Noise(i, 142);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, a = strength_ * std::min(std::min(part, 1 - part) * 4, 1.0f) * (0.6f + 0.4f * std::sin(time_ * 4 + i * 3));
      const Vec3 p = Spot(x + 96 * (Noise(i, turn * 3 + 143) - 0.5f), foot + 4 + 40 * Noise(i, turn * 3 + 144), 3 + 34 * part);
      Disc(light_, p, 2, warm, 0.25f * a), Box(light_, p, 0, 0, 1, 1, { core.r * glow_, core.g * glow_, core.b * glow_ }, a);
    }
  }

  // Out of the flues that are drawn on the roofs of Kakariko.
  void Smoke() {
    static const short kFlues[][2] = { { 230, 317 }, { 598, 124 }, { 708, 124 }, { 870, 381 }, { 380, 604 }, { 660, 604 }, { 816, 596 }, { 848, 596 }, { 678, 796 } };
    const int kPuffs = 13;
    const float kLife = 6.5f;
    for (int n = 0; n < (int)(sizeof(kFlues) / sizeof(kFlues[0])); n++) {
      const float x = (float)kFlues[n][0], y = 1536.0f + kFlues[n][1];
      float high;
      if (std::fabs(x - at_.x) > 380 || std::fabs(y - at_.z) > 380 || !terrain_->TopAt(x, y, &high)) continue;
      const float lazy = 0.75f + 0.25f * std::sin(time_ * 0.21f + n * 2.4f);
      for (int k = 0; k < kPuffs; k++) {
        const float t = time_ / kLife + (float)k / kPuffs + n * 0.37f;
        const uint32_t own = (uint32_t)std::floor(t) * kPuffs + k + n * 1000;
        const float part = t - std::floor(t), old = part * kLife;
        const Vec3 p{ x + (2.2f * old + 1.3f * old * old) * lazy + 2.5f * std::sin(old * 1.3f + n + 2 * Noise(own, 151)) * part, (high + 1 + 11 * old - 0.75f * old * old) * kStretch, y + high + 0.5f };
        const int r = 2 + (int)(7 * std::sqrt(part) + 1.5f * Noise(own, 152));
        const float a = strength_ * std::min(part * 12, 1.0f) * (1 - part) * 0.50f * lazy;
        Disc(solid_, p, r, { 0.58f, 0.60f, 0.66f }, a);
        if (r > 3) Disc(solid_, { p.x - 1, p.y + 1.2f, p.z + 0.1f }, r - 2, { 0.88f, 0.88f, 0.88f }, a * 0.8f);
      }
    }
  }

  // Pixels of a small animal, one letter for each colour, '.' for none.
  template <class F> void Picture(const Vec3 &p, const char *const *rows, int high, bool flip, float a, F tint) {
    const int wide = (int)strlen(rows[0]);
    for (int r = 0; r < high; r++)
      for (int k = 0; k < wide; k++)
        if (rows[r][k] != '.') {
          const int u = flip ? wide - 1 - k - wide / 2 : k - wide / 2;
          Box(solid_, p, u, high / 2 - r, u + 1, high / 2 + 1 - r, tint(rows[r][k]), a);
        }
  }

  void Butterflies(int count) {
    static const char *const kLook[3][6] = { { "WW...WW", "WoW.WoW", ".WWBWW.", ".oWBWo.", "..W.W..", "......." }, { ".W...W.", ".oW.Wo.", "..WBW..", "..WBW..", "..W.W..", "......." }, { "...W...", "...Wo..", "..BWW..", "...BW..", "...W...", "......." } };
    static const Tint kWings[5] = { { 0.95f, 0.95f, 0.98f }, { 1.0f, 0.85f, 0.15f }, { 0.30f, 0.55f, 1.0f }, { 1.0f, 0.45f, 0.10f }, { 0.95f, 0.50f, 0.80f } };
    static const Tint kSpots[5] = { { 0.55f, 0.60f, 0.75f }, { 0.85f, 0.40f, 0.05f }, { 0.08f, 0.15f, 0.55f }, { 0.35f, 0.08f, 0.03f }, { 0.55f, 0.12f, 0.45f } };
    for (int i = 0; i < count; i++) {
      float x, y, top;
      Place(i + 900, 0, &x, &y);
      const float own = 6.28f * Noise(i, 161), t = time_ * (0.8f + 0.4f * Noise(i, 162));
      const float dx = 22 * std::sin(t * 0.5f + own) + 9 * std::sin(t * 1.7f + own * 2), dy = 15 * std::sin(t * 0.41f + own * 3) + 6 * std::sin(t * 1.4f + own);
      if (terrain_->TopAt(x, y, &top) || terrain_->WaterAt(x, y)) continue;
      x += dx, y += dy;
      if (terrain_->TopAt(x, y, &top)) continue;
      const Vec3 p = Spot(x, y, 11 + 5 * std::sin(t * 1.1f + own) + 1.6f * std::sin(t * 7 + own)), g = Spot(x, y, 0.6f);
      const float a = strength_ * std::min(std::max(Edge(x, y) / 24, 0.0f), 1.0f);
      Box(solid_, g, -2, 0, 2, 1, { 0.02f, 0.08f, 0.03f }, 0.35f * a);
      static const int kBeat[4] = { 0, 1, 2, 1 };
      const Tint w = kWings[i % 5], o = kSpots[i % 5];
      Picture(p, kLook[kBeat[(int)(t * 11 + i) & 3]], 6, std::cos(t * 0.5f + own) < 0, a, [&](char k) { return k == 'W' ? w : k == 'o' ? o : Tint{ 0.08f, 0.05f, 0.05f }; });
    }
  }

  // Dandelion seeds on the wind.
  void Seeds() {
    for (int i = 0; i < 34; i++) {
      const float kLife = 11, t = time_ / kLife + Noise(i, 171);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, old = part * kLife, own = 6.28f * Noise(i, turn + 172);
      float x, y;
      Place(i + 1100, turn, &x, &y);
      x += 13 * (old - kLife / 2) + 5 * std::sin(old * 0.9f + own), y += 4 * std::sin(old * 0.6f + own);
      const Vec3 p = Spot(x, y, 10 + 26 * Noise(i, turn + 173) + 7 * std::sin(old * 0.8f + own));
      const float a = Clear(x, y, p) * std::min(std::min(old, kLife - old), 1.0f) * 0.95f;
      const Tint c{ 0.96f, 0.98f, 0.92f };
      const int sway = std::sin(old * 1.6f + own) > 0 ? 1 : 0;
      for (int k = -2; k < 3; k += 2) Box(solid_, p, k, k ? 2 : 3, k + 1, k ? 3 : 4, c, a);
      Box(solid_, p, -1, 1, 2, 2, c, 0.55f * a), Box(solid_, p, 0, 0, 1, 1, c, 0.7f * a), Box(solid_, p, -sway, -2, 1 - sway, 0, { 0.75f, 0.70f, 0.55f }, 0.8f * a);
    }
  }

  // ---- Death Mountain ----
  // Shells of clouds over everything that lies below the mountain. They follow its edge and stay beneath the paths.
  void Clouds() {
    const float kStep = 16, dark = mood_ == kHd2dMood_DarkPeak;
    const int x0 = (int)std::floor((at_.x - 330) / kStep), x1 = (int)std::ceil((at_.x + 330) / kStep), kRows = 44;
    const int y0 = (int)std::floor((at_.z - at_.y / g_stretch - 420) / kStep);
    struct Point { float h, edge; int kind; };
    std::vector<Point> grid((x1 - x0 + 1) * (kRows + 1));
    for (int y = 0; y <= kRows; y++)
      for (int x = x0; x <= x1; x++) {
        const float wx = x * kStep, wy = (y0 + y) * kStep;
        const float edge = terrain_->DepthEdge(wx, wy) * std::min(std::max(Edge(wx, wy) / 20, 0.0f), 1.0f);
        grid[y * (x1 - x0 + 1) + x - x0] = { terrain_->GroundAt(wx, wy), edge, terrain_->DepthAt(wx, wy) };
      }
    for (int shell = 0; shell < 5; shell++) {
      for (int y = 0; y < kRows; y++)
        for (int x = x0; x < x1; x++) {
          const Point *p = &grid[y * (x1 - x0 + 1) + x - x0], *q[4] = { p, p + (x1 - x0 + 1), p + (x1 - x0 + 2), p + 1 };
          if (q[0]->edge + q[1]->edge + q[2]->edge + q[3]->edge <= 0) continue;
          for (int i : { 0, 1, 2, 0, 2, 3 }) {
            const float wx = (x + (i > 1)) * kStep, wy = (y0 + y + (i == 1 || i == 2)) * kStep, h = q[i]->h + 2 + 3.2f * shell;
            const float c[4] = { q[i]->edge, shell / 4.0f, (y0 + y) * kStep >= 512 ? 1.0f : 0.0f, dark };
            Push(faces_, { wx, h * kStretch, wy + h }, wx, wy, c);
          }
        }
      Flush(faces_);
    }
  }

  void Wind() {
    const float gust = Gust(time_);
    for (int i = 0; i < 26; i++) {  // streaks of air
      const float kLife = 1.5f, t = time_ / kLife + Noise(i, 221);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, strong = Gust(time_ - part * kLife);
      if (strong * 1.1f < Noise(i, turn + 222)) continue;
      float x, y;
      Place(i + 1500, turn, &x, &y);
      x += 210 * (part - 0.5f);
      const float a = strength_ * strong * std::sin(part * 3.1416f) * 0.42f, own = 6.28f * Noise(i, turn + 223), high = terrain_->GroundAt(x, y) + 12 + 40 * Noise(i, turn + 224);
      for (int k = 0; k < 9; k++) {
        const float u = x - 6 * k, bend = 3.2f * std::sin(u * 0.035f + own);
        Box(solid_, { u, (high + bend) * kStretch, y + high }, -6, 0, 0, 1, { 0.94f, 0.98f, 1.0f }, a * (1 - k / 9.0f));
      }
    }
    for (int i = 0; i < 46; i++) {  // blades of grass and dust along the ground
      const float kLife = 3.2f, t = time_ / kLife + Noise(i, 231);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, old = part * kLife, own = 6.28f * Noise(i, turn + 232);
      if (0.25f + gust < Noise(i, turn + 233)) continue;
      float x, y;
      Place(i + 1600, turn, &x, &y);
      x += (46 + 60 * Noise(i, 234)) * (old - kLife / 2), y += 5 * std::sin(old * 1.4f + own);
      if (terrain_->DepthAt(x, y)) continue;
      const Vec3 p = Spot(x, y, 2 + 12 * std::fabs(std::sin(old * 2.1f + own)));
      const float a = Clear(x, y, p) * std::min(std::min(part, 1 - part) * 6, 1.0f);
      if (i % 3) {
        const Tint c = i % 2 ? Tint{ 0.62f, 0.66f, 0.18f } : Tint{ 0.42f, 0.44f, 0.12f };
        const int pose = (int)(old * 8 + own) & 3;
        if (pose == 0) Box(solid_, p, -2, 0, 2, 1, c, a);
        else if (pose == 2) Box(solid_, p, 0, -2, 1, 2, c, a);
        else for (int k = -1; k < 2; k++) Box(solid_, p, k, pose == 1 ? k : -k, k + 1, (pose == 1 ? k : -k) + 1, c, a);
      } else Disc(solid_, p, 3 + (int)(4 * part), { 0.66f, 0.56f, 0.40f }, 0.20f * a);
    }
  }

  // Birds of prey circle over the slopes. One pixel after the other is turned into their flight direction.
  void Eagles() {
    static const short kNests[4][2] = { { 1800, 300 }, { 2330, 420 }, { 2860, 330 }, { 3400, 560 } };  // their circles stay where they are
    for (int i = 0; i < 4; i++) {
      const float turn = time_ * (0.30f + 0.05f * i) * (i & 1 ? -1 : 1) + i * 2.4f, way = i & 1 ? -1.0f : 1.0f;
      const float rx = 105 + 14 * i, ry = 66 + 9 * i, x = kNests[i][0] + rx * std::cos(turn), y = kNests[i][1] + ry * std::sin(turn);
      if (Edge(x, y) < 0) continue;
      const float fx = -rx * std::sin(turn) * way, fy = ry * std::cos(turn) * way, len = std::sqrt(fx * fx + fy * fy), c = fx / len, s = fy / len;
      const float flap = std::sin(time_ * 0.7f + i * 2) > 0.72f ? 0.72f + 0.28f * std::sin(time_ * 13) : 1.0f;  // mostly it glides
      auto part = [&](float u, float v) {  // u: forward, v: to the side; 0 nothing, 1 body, 2 wing, 3 its dark rim, 4 tail and head
        const float side = std::fabs(v) / flap;
        if (side < 1.8f && u > 4.2f && u < 7.2f) return 4;
        if (side < 1.9f && u > -5 && u <= 4.2f) return 1;
        if (u <= -5 && u > -9.5f && side < 1.2f - 0.36f * (u + 5)) return 3;
        const float lead = 3.6f - 0.022f * side * side, rear = -2.4f - 0.13f * side + (side > 9 ? 0.55f * (side - 9) : 0);
        if (side < 14.5f && u < lead && u > rear) return u < rear + 1.5f || side > 11.5f ? 3 : 2;
        return 0;
      };
      const float g = terrain_->GroundAt(x, y), a = strength_ * std::min(Edge(x, y) / 24, 1.0f);
      const Vec3 p{ x, Up(g, 64 + 5 * std::sin(time_ * 0.6f + i)), y + g }, low = Nearer(Spot(x, y, 0.8f), 18);
      const bool ground = !terrain_->DepthAt(x, y);
      for (int py = -12; py < 13; py++)
        for (int px = -16; px < 17; px++) {
          const float dy = -(py + 0.5f) / 0.72f, dx = px + 0.5f, u = dx * c + dy * s, v = -dx * s + dy * c;
          const int k = part(u, v);
          if (!k) continue;
          static const Tint kLook[5] = { {}, { 0.36f, 0.22f, 0.12f }, { 0.48f, 0.31f, 0.17f }, { 0.20f, 0.12f, 0.08f }, { 0.94f, 0.92f, 0.86f } };
          Box(solid_, p, px, py, px + 1, py + 1, kLook[k], a);
          if (ground && !(px & 1) && !(py & 1)) Box(solid_, low, px, py, px + 2, py + 2, { 0.03f, 0.03f, 0.02f }, 0.34f * a);
        }
    }
  }

  // Where a boulder hits the slope there is dust, and chips of stone fly off.
  void Rocks(const Hd2dScene &s) {
    for (int i = 0; i < s.num_stones; i++) {
      const Hd2dStone &b = s.stones[i];
      if (!b.ball || b.height > 4) continue;
      bool known = false;
      for (const Fall &f : falls_) known = known || (std::fabs(f.x - b.x) < 20 && std::fabs(f.y - b.y) < 26 && time_ - f.at < 0.25f);
      if (!known) falls_.push_back({ b.x, b.y, time_ });
    }
    falls_.erase(std::remove_if(falls_.begin(), falls_.end(), [&](const Fall &f) { return time_ - f.at > 1.4f || time_ < f.at; }), falls_.end());
    const bool dark = mood_ == kHd2dMood_DarkPeak;
    const Tint dust = dark ? Tint{ 0.42f, 0.36f, 0.32f } : Tint{ 0.72f, 0.60f, 0.44f }, chip = dark ? Tint{ 0.28f, 0.24f, 0.16f } : Tint{ 0.42f, 0.25f, 0.13f };
    for (const Fall &f : falls_) {
      const float old = time_ - f.at;
      const uint32_t own = (uint32_t)(f.at * 60);
      const Vec3 g = Spot(f.x, f.y + 8, 1);
      for (int k = 0; k < 11; k++) {
        const float angle = 6.28f * (k + Noise(own, k)) / 11, far = (9 + 26 * std::sqrt(old)) * (0.7f + 0.5f * Noise(own, k + 20));
        Disc(solid_, { g.x + far * std::cos(angle), g.y + (3 + 12 * old) * Noise(own, k + 40) * kStretch, g.z + 0.5f * far * std::sin(angle) + 2 }, 3 + (int)(5 * old), dust, strength_ * 0.72f * std::max(1 - old / 1.2f, 0.0f));
      }
      for (int k = 0; k < 9; k++) {
        const float angle = 6.28f * Noise(own, k + 60), v = 34 + 44 * Noise(own, k + 80), up = (52 + 40 * Noise(own, k + 100)) * old - 135 * old * old;
        if (up < 0) continue;
        Box(solid_, { g.x + v * old * std::cos(angle), g.y + up, g.z + 0.6f * v * old * std::sin(angle) }, 0, 0, 1 + k % 3, 1 + k % 2, chip, strength_);
      }
    }
  }

  // ---- its dark twin ----
  void Ash() {
    for (int i = 0; i < 130; i++) {
      const float kFall = 10 + 5 * Noise(i, 261), t = time_ / kFall + Noise(i, 262);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, left = (1 - part) * kFall, own = 6.28f * Noise(i, turn + 263);
      float x, y;
      Place(i + 2100, turn, &x, &y);
      x += 9 * std::sin(left * 0.8f + own) - 5 * left, y += 4 * std::sin(left * 0.6f + own);
      const Vec3 p = Spot(x, y, 0.6f + 105 * (1 - part));
      const float a = Clear(x, y, p) * std::min(std::min(part * 8, (1 - part) * 9), 1.0f), grey = 0.34f + 0.34f * Noise(i, 264);
      const bool wide = std::sin(left * 2.3f + own) > 0;
      Box(solid_, p, 0, 0, wide ? 2 : 1, wide ? 1 : 2, { grey, grey * 0.94f, grey * 0.95f }, 0.9f * a);
    }
  }

  void Ember(const Vec3 &p, float heat, float a) {
    const Tint core = heat > 0.6f ? Tint{ 1.0f, 0.86f, 0.40f } : heat > 0.3f ? Tint{ 1.0f, 0.50f, 0.10f } : Tint{ 0.85f, 0.18f, 0.04f };
    Shine(light_, Nearer(p, 6), 6, { 0.90f, 0.24f, 0.03f }, 0.55f * a), Box(light_, p, 0, 0, heat > 0.45f ? 2 : 1, heat > 0.45f ? 2 : 1, { core.r * glow_, core.g * glow_, core.b * glow_ }, a);
  }

  // Sparks rise from the depth, and here and there from the ground.
  void Embers() {
    for (int i = 0; i < 150; i++) {
      const float kLife = 4 + 3 * Noise(i, 271), t = time_ / kLife + Noise(i, 272);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, old = part * kLife, own = 6.28f * Noise(i, turn + 273);
      float x, y;
      Place(i + 2300, turn, &x, &y);
      if (!terrain_->DepthAt(x, y) && i % 5) continue;
      const float g = terrain_->GroundAt(x, y), a = strength_ * std::min(std::max(Edge(x, y) / 24, 0.0f), 1.0f) * std::min(part * 8, 1.0f) * std::min((1 - part) * 3, 1.0f) * (0.7f + 0.3f * std::sin(time_ * 11 + own));
      Ember({ x + 11 * std::sin(old * 1.1f + own) + 6 * old, Up(g, 3 + 19 * old), y + g + 4 * std::sin(old * 0.9f + own) }, 1 - part, a);
    }
  }

  // Cracks that glow and smoke: on the stumps of rock in the chasm, and on the plains.
  void Vents() {
    static const short kStumps[][2] = { { 2808, 527 }, { 2743, 591 }, { 2822, 753 }, { 2889, 813 }, { 2822, 1009 }, { 2519, 986 }, { 2583, 986 }, { 3014, 992 }, { 3078, 877 }, { 3046, 934 } };
    const int kStumpCount = (int)(sizeof(kStumps) / sizeof(kStumps[0])), kPlain = 26;
    static const char *const kCrack[5] = { "..o......", ".oOo..oo.", "oO.OOOOo.", "o...oO.oo", ".....o..." };
    for (int n = 0; n < kStumpCount + kPlain; n++) {
      float x, y;
      const bool stump = n < kStumpCount;
      if (stump) x = kStumps[n][0], y = kStumps[n][1];
      else {
        bool found = false;
        for (int k = 0; k < 8 && !found; k++) {
          x = 1560 + 2500 * Noise(n + 2600, k * 2), y = 40 + 960 * Noise(n + 2600, k * 2 + 1);
          if (std::fabs(x - at_.x) > 330 || std::fabs(y + at_.y / g_stretch - at_.z) > 330) { found = true; continue; }  // out of sight anyway
          float top;
          const float g = terrain_->GroundAt(x, y);
          found = !terrain_->DepthAt(x, y) && g > -100;
          for (int d = 0; d < 9 && found; d++) {
            const float dx = 11.0f * (d % 3 - 1), dy = 11.0f * (d / 3 - 1);
            found = !terrain_->TopAt(x + dx, y + dy, &top) && std::fabs(terrain_->GroundAt(x + dx, y + dy) - g) < 0.5f;
          }
        }
        if (!found) continue;
      }
      if (Edge(x, y) < 0 || std::fabs(x - at_.x) > 330 || std::fabs(y + at_.y / g_stretch - at_.z) > 330) continue;
      const float beat = 0.75f + 0.25f * std::sin(time_ * 1.7f + n * 2.1f), a = strength_ * beat;
      const Vec3 g = Spot(x, y, 0.7f);
      Shine(light_, Nearer(g, 20), stump ? 15 : 11, { 0.85f, 0.22f, 0.03f }, 0.42f * a);
      if (!stump)
        for (int r = 0; r < 5; r++)
          for (int k = 0; k < 9; k++) {
            const char w = kCrack[r][n & 1 ? 8 - k : k];
            if (w != '.') Box(solid_, g, k - 4, 2 - r, k - 3, 3 - r, w == 'O' ? Tint{ 1.0f, 0.72f, 0.22f } : Tint{ 0.80f, 0.22f, 0.04f }, a);
          }
      const int kPuffs = 9;
      const float kLife = 4.6f;
      for (int k = 0; k < kPuffs; k++) {
        const float t = time_ / kLife + (float)k / kPuffs + n * 0.37f, part = t - std::floor(t), old = part * kLife;
        const uint32_t own = (uint32_t)std::floor(t) * kPuffs + k + n * 1000;
        const Vec3 p{ g.x + 1.6f * old * old - 3.0f * std::sin(old * 1.2f + n) * part, g.y + (13 * old - 0.7f * old * old) * kStretch, g.z + 0.3f };
        const int r = 1 + (int)(6 * std::sqrt(part) + 1.5f * Noise(own, 281));
        const float hot = std::max(1 - part * 4, 0.0f);
        Disc(solid_, p, r, { 0.25f + 0.55f * hot, 0.21f + 0.13f * hot, 0.24f }, strength_ * std::min(part * 10, 1.0f) * (1 - part) * 0.48f);
      }
      for (int k = 0; k < 2; k++) {
        const float t = time_ / 1.9f + 0.5f * k + n * 0.21f, part = t - std::floor(t), own = 6.28f * Noise(n * 7 + k, (uint32_t)std::floor(t) + 282);
        Ember({ g.x + (5 + 9 * part) * std::cos(own), g.y + (2 + 38 * part) * kStretch, g.z + 1 }, 1 - part, strength_ * (1 - part));
      }
    }
  }

  // A violet spell lies over the tower: its light on the ground and sparks that go around it.
  void DarkTower() {
    const float cx = 2304, cy = 120;
    if (std::fabs(cx - at_.x) > 520 || cy + 420 < at_.z - at_.y / g_stretch - 200) return;
    const float base = terrain_->GroundAt(cx, 215), calm = 0.8f + 0.2f * std::sin(time_ * 1.1f);
    const Tint ring{ 0.50f, 0.10f, 0.90f }, core{ 0.90f * glow_, 0.62f * glow_, 1.0f * glow_ };
    for (int i = 0; i < 64; i++) {
      const float speed = 0.34f + 0.22f * Noise(i, 291), angle = time_ * speed + 6.28f * Noise(i, 292), r = 150 + 34 * Noise(i, 293), rise = std::fmod(time_ * 0.07f + Noise(i, 294), 1.0f);
      for (int k = 0; k < 4; k++) {  // each with its tail
        const float w = angle - 0.045f * k, x = cx + r * std::cos(w), y = cy + 0.62f * r * std::sin(w), h = base + 6 + 105 * rise + 5 * std::sin(time_ * 1.4f + i);
        const Vec3 p{ x, h * kStretch, y + base };
        const float a = strength_ * std::min(std::min(rise, 1 - rise) * 6, 1.0f) * (1 - 0.23f * k);
        if (!k) Shine(light_, Nearer(p, 11), 9, ring, 0.34f * a), Box(light_, p, -1, -1, 1, 1, core, a);
        else Disc(light_, p, 2, ring, 0.55f * a);
      }
    }
    for (int k = 0; k < 7; k++) {  // it glimmers along the foot of the tower
      const Vec3 p = Spot(cx - 126 + 42 * k, 196 - 6 * std::fabs(k - 3.0f), 9);
      Shine(light_, Nearer(p, 32), 27, ring, 0.30f * strength_ * calm * (0.8f + 0.2f * std::sin(time_ * 2.3f + k * 1.9f)));
    }
  }

  // The stone turtle is awake: its eyes glow, and warm air rises around it.
  void TurtleRock(float opened) {
    const float cx = 3856, foot = 356;
    if (std::fabs(cx - at_.x) > 420) return;
    const float g = terrain_->GroundAt(cx, foot + 12), beat = 0.55f + 0.45f * std::pow(0.5f + 0.5f * std::sin(time_ * 1.2f), 2.0f);
    if (opened > 0 && opened < 1) {  // dust and stones while its mouth becomes an entrance
      const float much = std::min(1.0f, 2.2f * std::sin(opened * 3.1416f));
      for (int i = 0; i < 90; i++) {
        const float kLife = 0.9f, t = time_ / kLife + Noise(i, 311);
        const uint32_t turn = (uint32_t)std::floor(t);
        const float part = t - turn, up = 52 * Noise(i, turn + 313);
        const Vec3 p{ cx + 74 * (Noise(i, turn + 312) - 0.5f) * (1 + 0.5f * part), Up(g, (i & 1 ? up * (1 - part * part) : up + 10 * part)), foot + g + 6 + 10 * part };
        const int r = i & 1 ? 1 + i % 3 : 5 + (int)(9 * part);
        const float light = i & 1 ? 0.10f + 0.10f * Noise(i, 314) : 0.30f + 0.12f * Noise(i, 314), a = strength_ * much * (i & 1 ? 1.0f : 0.85f * (1 - part));
        if (i & 1) Box(solid_, p, -r, -r, r, r, { light * glow_, light * 0.85f * glow_, light * 0.55f * glow_ }, a);
        else for (int k = -r; k < r; k += 2) {
          const int w = (int)std::lround(std::sqrt((float)(r * r - k * k)) / 2) * 2;
          Box(solid_, p, -w, k, w, k + 2, { light * glow_, light * 0.85f * glow_, light * 0.6f * glow_ }, a);
        }
      }
    }
    for (int side = -1; side < 2 && opened < 0.5f; side += 2) {  // the eyes
      const float drawn = 331;
      const Vec3 p{ cx + side * 16.0f, Up(g, foot - drawn), foot + g + 3 };
      Shine(light_, p, 13, { 0.95f, 0.16f, 0.02f }, 0.75f * strength_ * beat);
      Box(light_, p, -2, -1, 2, 1, { 1.0f * glow_, 0.55f * glow_, 0.12f * glow_ }, strength_ * beat);
    }
    for (int i = 0; i < 34; i++) {
      const float kLife = 2.6f, t = time_ / kLife + Noise(i, 301);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, x = cx + 210 * (Noise(i, turn + 302) - 0.5f), y = 250 + 150 * Noise(i, turn + 303);
      const Vec3 p = Spot(x, y, 3 + 44 * part);
      const float a = strength_ * std::sin(part * 3.1416f) * 0.17f;
      for (int k = 0; k < 8; k++) {  // heat, a wavering line
        const int u = (int)std::lround(2.4f * std::sin(time_ * 5 + k * 0.9f + i));
        Box(light_, p, u, k * 2, u + 2, k * 2 + 2, { 1.0f, 0.55f, 0.22f }, a);
      }
    }
  }

  // Now and then a thin bolt in the clouds behind the mountain.
  void Bolts() {
    const float flash = Flash(time_);
    if (flash < 0.12f) return;
    const uint32_t turn = (uint32_t)std::floor(time_ / 11);
    for (int n = 0; n < 6; n++) {
      float x = at_.x + 460 * (Noise(turn, 311 + n) - 0.5f);
      const float y = at_.z - at_.y / g_stretch - 40 - 210 * Noise(turn, 331 + n);
      if (y > 512 || Edge(x, y) < 0 || terrain_->DepthAt(x, y) != 1 || terrain_->DepthEdge(x, y) < 0.8f) continue;
      const Vec3 g = Spot(x, y, 6);
      int u = 0, v = 62;
      for (int k = 0; v > 0; k++) {
        const int step = 3 + (int)(5 * Noise(turn * 31 + n, k)), side = (int)(9 * Noise(turn * 37 + n, k)) - 4, to = u + side;
        Box(light_, g, std::min(u, to), v, std::max(u, to) + 2, v + 1, { 0.80f, 0.74f, 1.0f }, strength_ * flash);
        Box(light_, g, to, v - step, to + 2, v, { 0.90f, 0.86f, 1.0f }, strength_ * flash), Box(light_, g, to - 2, v - step, to + 4, v, { 0.45f, 0.30f, 0.90f }, 0.35f * strength_ * flash);
        u = to, v -= step;
      }
      break;
    }
  }

  // ---- the great swamp ----
  bool InSight(float x, float y) const { return std::fabs(x - at_.x) < 340 && std::fabs(y + terrain_->GroundAt(x, y) - at_.z) < 330; }
  // A place in the area that stays the same, or false. fits: is it a good one?
  template <class F> bool Find(int own, int tries, float *x, float *y, F fits) const {
    for (int k = 0; k < tries; k++) {
      *x = home_[0] + (home_[2] - home_[0]) * Noise(own, k * 2 + 1), *y = home_[1] + (home_[3] - home_[1]) * Noise(own, k * 2 + 2);
      if (fits(*x, *y)) return true;
    }
    return false;
  }
  void Ring(float x, float y, float r, const Tint &t, float a) {
    const int n = std::max((int)(r * 2.4f), 6);
    for (int k = 0; k < n; k++) Box(solid_, Spot(x, y, 0.6f), (int)std::lround(r * std::cos(6.2832f * k / n)) - 1, (int)std::lround(0.62f * r * std::sin(6.2832f * k / n)), (int)std::lround(r * std::cos(6.2832f * k / n)) + 1, (int)std::lround(0.62f * r * std::sin(6.2832f * k / n)) + 1, t, a);
  }

  void Mist(float dry, float level = -84, bool cold = false) {  // dry: how much of it lies on the land. level: all of the swamp lies on it
    const float kStep = 16, kLevel = level;
    const int x0 = (int)std::floor((at_.x - 330) / kStep), x1 = (int)std::ceil((at_.x + 330) / kStep), kRows = 42, wide = x1 - x0 + 1;
    const int y0 = (int)std::floor((at_.z - kLevel - 370) / kStep);
    std::vector<float> much(wide * (kRows + 1));
    for (int y = 0; y <= kRows; y++)
      for (int x = 0; x < wide; x++) {
        const float wx = (x0 + x) * kStep, wy = (y0 + y) * kStep, g = terrain_->GroundAt(wx, wy);
        much[y * wide + x] = g < kLevel - 8 || g > kLevel + 6 ? 0 : terrain_->WaterAt(wx, wy) ? 1.0f : dry;
      }
    std::vector<float> soft = much;  // it ends before the rock, or the layers would show where they cut into it
    for (int y = 0; y <= kRows; y++)
      for (int x = 0; x < wide; x++)
        for (int k = 0; k < 9; k++) {
          const int cx = x + k % 3 - 1, cy = y + k / 3 - 1;
          if (cx >= 0 && cy >= 0 && cx < wide && cy <= kRows) soft[y * wide + x] = std::min(soft[y * wide + x], much[cy * wide + cx]);
        }
    much.swap(soft);
    for (int layer = 0; layer < 3; layer++) {
      const float h = kLevel + 2.5f + 5.5f * layer;
      for (int y = 0; y < kRows; y++)
        for (int x = 0; x + 1 < wide; x++) {
          const float *m = &much[y * wide + x], q[4] = { m[0], m[wide], m[wide + 1], m[1] };
          if (q[0] + q[1] + q[2] + q[3] <= 0) continue;
          for (int i : { 0, 1, 2, 0, 2, 3 }) {
            const float wx = (x0 + x + (i > 1)) * kStep, wy = (y0 + y + (i == 1 || i == 2)) * kStep, c[4] = { q[i] * (1 - 0.22f * layer), 0.15f + 0.35f * layer, cold ? 1.0f : 0.0f, 1 };
            Push(faces_, { wx, h * kStretch, wy + h }, wx, wy, c);
          }
        }
      Flush(faces_);
    }
  }

  void Bubbles() {
    const Tint rim{ 0.66f, 0.80f, 0.78f }, skin{ 0.40f, 0.56f, 0.52f };
    for (int i = 0; i < 90; i++) {
      const float period = 2.6f + 3.4f * Noise(i, 401), t = time_ / period + Noise(i, 402), now = (t - std::floor(t)) * period;
      const uint32_t turn = (uint32_t)std::floor(t);
      float x, y;
      if (!Find(9000 + i * 7 + (int)(turn % 5) * 911, 9, &x, &y, [&](float px, float py) { return terrain_->WaterAt(px, py) && terrain_->WaterAt(px - 7, py) && terrain_->WaterAt(px + 7, py) && terrain_->WaterAt(px, py + 6); })) continue;
      if (!InSight(x, y)) continue;
      const float a = strength_ * std::min(std::max(Edge(x, y) / 16, 0.0f), 1.0f), kGrow = 1.1f;
      if (now < kGrow) {
        const int r = 1 + (int)((1.4f + 1.6f * Noise(i, 403)) * now / kGrow);
        const Vec3 p = Spot(x, y, 0.8f + 0.4f * r);
        Disc(solid_, p, r, skin, 0.75f * a), Box(solid_, p, -r + 1, r - 1, -r + 2, r, { 0.95f, 1.0f, 0.96f }, a);
      } else if (now < kGrow + 1.2f) {
        const float old = now - kGrow;
        Ring(x, y, 2 + 8 * old, rim, 0.62f * a * (1 - old / 1.2f));
        if (old > 0.25f) Ring(x, y, 1 + 6 * (old - 0.25f), rim, 0.45f * a * (1 - old / 1.2f));
        if (old < 0.14f) for (int k = -1; k < 2; k++) Box(solid_, Spot(x, y, 3), 3 * k, 1 - std::abs(k), 3 * k + 1, 2 - std::abs(k), rim, a);
      }
    }
  }

  // Leaves on the ponds, some with a flower. They give way to Link.
  void WaterLilies() {
    static const char *const kLeaf[5] = { "...LGGG...", ".LGGGGGGG.", "LGGGGGG...", ".GGGGGGGD.", "...DDDD..." };
    static const char *const kFlower[5] = { "..w.w..", ".wPwPw.", "wPwywPw", ".PwywP.", "..PPP.." };
    for (int i = 0; i < 22; i++) {
      float x, y;
      if (!Find(9200 + i / 3, 40, &x, &y, [&](float px, float py) {
            bool all = true, shore = false;
            for (int d = 0; d < 8; d++) all = all && terrain_->WaterAt(px + 11 * std::cos(d * 0.7854f), py + 9 * std::sin(d * 0.7854f)), shore = shore || !terrain_->WaterAt(px + 44 * std::cos(d * 0.7854f), py + 44 * std::sin(d * 0.7854f));
            return all && shore;
          })) continue;
      x += 15 * (i % 3) - 13 + 1.2f * std::sin(time_ * 0.5f + i), y += 11 * (Noise(i, 481) - 0.5f) + 0.8f * std::sin(time_ * 0.4f + i * 2);
      const float dx = x - link_.x, dy = y - link_y_, far = std::sqrt(dx * dx + dy * dy) + 0.01f, push = std::max(16 - far, 0.0f);
      x += dx / far * push, y += dy / far * push;
      if (!InSight(x, y) || !terrain_->WaterAt(x - 5, y) || !terrain_->WaterAt(x + 5, y)) continue;
      const float a = strength_ * std::min(std::max(Edge(x, y) / 16, 0.0f), 1.0f);
      const Vec3 p = Nearer(Spot(x, y, 0.6f), 3);
      Picture(p, kLeaf, 5, i % 2, a, [&](char k) { return k == 'L' ? Tint{ 0.62f, 0.84f, 0.32f } : k == 'G' ? Tint{ 0.32f, 0.62f, 0.22f } : Tint{ 0.12f, 0.32f, 0.20f }; });
      if (i % 3 == 1) {
        const bool pink = i % 2;
        Picture(Nearer(Spot(x + 1, y, 2.6f), 4), kFlower, 5, false, a, [&](char k) { return k == 'y' ? Tint{ 1.0f, 0.84f, 0.25f } : k == 'w' ? Tint{ 1.0f, 0.96f, 0.97f } : pink ? Tint{ 0.96f, 0.58f, 0.76f } : Tint{ 0.80f, 0.86f, 0.95f }; });
      }
    }
  }

  // Now and then a fish jumps.
  void Fishes() {
    static const char *const kFish[3][7] = { { ".....BB.", "....BBeB", "...BBBww", "..BBBww.", "DDBBw...", ".DD.....", ".D......" }, { "........", "D..BBB..", "DDBBBBeB", "DDBBwwww", "D..www..", "........", "........" }, { ".D......", ".DD.....", "DDBBB...", "..BBBB..", "...wBBB.", "....wBeB", ".....ww." } };
    for (int i = 0; i < 9; i++) {
      const float period = 8 + 7 * Noise(i, 491), t = time_ / period + Noise(i, 492), now = (t - std::floor(t)) * period, kAir = 0.75f;
      const uint32_t turn = (uint32_t)std::floor(t);
      if (now > kAir + 1.6f) continue;
      float x, y;
      const float way = Noise(i, turn + 493) < 0.5f ? -1.0f : 1.0f;
      if (!Find(9300 + i * 5 + (int)(turn % 7) * 613, 40, &x, &y, [&](float px, float py) { return terrain_->WaterAt(px, py) && terrain_->WaterAt(px - 24, py) && terrain_->WaterAt(px + 24, py) && terrain_->WaterAt(px, py + 7) && terrain_->WaterAt(px, py - 7); }) || !InSight(x, y)) continue;
      const float a = strength_ * std::min(std::max(Edge(x, y) / 16, 0.0f), 1.0f), part = now / kAir;
      const Tint foam{ 0.80f, 0.90f, 0.97f };
      auto splash = [&](float px, float old) {
        if (old < 0 || old > 1.5f) return;
        Ring(px, y, 2 + 9 * old, foam, 0.75f * a * (1 - old / 1.5f)), Ring(px, y, 1 + 5 * old, foam, 0.6f * a * (1 - old / 1.5f));
        for (int k = 0; k < 5 && old < 0.4f; k++) Box(solid_, Spot(px + (k - 2) * 18 * old, y, 1 + (30 + 8 * (k % 2)) * old - 95 * old * old), 0, 0, 1, 2, foam, a);
      };
      splash(x - 13 * way, now), splash(x + 13 * way, now - kAir);
      if (part >= 1) continue;
      const Vec3 p = Spot(x + way * (26 * part - 13), y, 3 + 19 * std::sin(part * 3.1416f));
      Picture(p, kFish[part < 0.33f ? 0 : part < 0.67f ? 1 : 2], 7, way < 0, a, [&](char k) { return k == 'B' ? Tint{ 0.52f, 0.62f, 0.74f } : k == 'D' ? Tint{ 0.30f, 0.38f, 0.52f } : k == 'w' ? Tint{ 0.92f, 0.95f, 0.96f } : Tint{ 0.05f, 0.05f, 0.08f }; });
    }
  }

  // The sun on the ponds.
  void Sparkle() {
    for (int i = 0; i < 90; i++) {
      const float period = 1.1f + 1.3f * Noise(i, 501), t = time_ / period + Noise(i, 502);
      const uint32_t turn = (uint32_t)std::floor(t);
      float x, y;
      Place(i + 3100, turn, &x, &y);
      if (!terrain_->WaterAt(x, y) || Edge(x, y) < 4) continue;
      const Vec3 p = Spot(x, y, 0.9f);
      const float a = strength_ * std::pow(std::sin((t - turn) * 3.1416f), 3.0f);
      const Tint c{ 1.0f * glow_, 0.97f * glow_, 0.80f * glow_ };
      Box(light_, p, 0, 0, 1, 1, c, a), Box(light_, p, -1, 0, 2, 1, c, 0.5f * a), Box(light_, p, 0, -1, 1, 2, c, 0.5f * a);
      if (i % 3 == 0) Box(light_, p, -2, 0, 3, 1, c, 0.35f * a), Box(light_, p, 0, -2, 1, 3, c, 0.35f * a);
    }
  }

  void Midges() {
    for (int i = 0; i < 5; i++) {
      float x, y;
      if (!Find(9900 + i, 14, &x, &y, [&](float px, float py) { return Edge(px, py) > 20 && (terrain_->WaterAt(px, py) || terrain_->WaterAt(px + 14, py) || terrain_->WaterAt(px, py - 14)); }) || !InSight(x, y)) continue;
      x += 13 * std::sin(time_ * 0.31f + i * 2.3f), y += 8 * std::sin(time_ * 0.24f + i);
      for (int k = 0; k < 19; k++) {
        const float own = 6.28f * Noise(i * 31 + k, 411), fast = 2.2f + 2.6f * Noise(i * 31 + k, 412);
        const float dx = 10 * std::sin(time_ * fast + own) * std::cos(time_ * 0.7f + own * 3), dh = 7 * std::cos(time_ * fast * 1.3f + own * 2), dy = 5 * std::sin(time_ * fast * 0.8f + own * 5);
        const Vec3 p = Spot(x + dx, y + dy, 17 + dh);
        Box(solid_, p, 0, 0, 1, 1, { 0.10f, 0.10f, 0.08f }, 0.85f * Clear(x, y, p));
      }
    }
  }

  // They sit on the shore, jump into the water when Link comes close, and return when he is far away.
  void Frogs() {
    static const char *const kSits[2][6] = { { "..e...e..", ".GGGGGGG.", "GGGGGGGGG", "GDwwwwwDG", "DG.www.GD", "DD.....DD" }, { ".........", "..e...e..", ".GGGGGGG.", "GGGGGGGGG", "GDwwwwwDG", "DD.www.DD" } };
    static const char *const kLeaps[6] = { "......e..", "..GGGGGG.", ".GGGGGGGG", "DDGGwwww.", "D.D...G.G", "D........" };
    if (frogs_.empty() || frogs_of_ != home_[0] * 3 + home_[1]) {
      frogs_.clear(), frogs_of_ = home_[0] * 3 + home_[1];
      int shift = 0, again = 0;
      bool apart = true;
      for (int i = 0; i < 5; i++) {
        apart = true;
        Frog f{ 0, 0, 0, 0, 0, -1 };
        const bool found = Find(9400 + i + shift, 500, &f.x, &f.y, [&](float px, float py) {
          float top;
          if (std::min(std::min(px - home_[0], home_[2] - px), std::min(py - home_[1], home_[3] - py)) < 24 || terrain_->WaterAt(px, py) || terrain_->TopAt(px, py, &top) || std::fabs(terrain_->GroundAt(px, py) - terrain_->GroundAt(px, py - 7)) > 5) return false;
          if (terrain_->WaterAt(px, py - 18) && terrain_->GroundAt(px, py + 26) < terrain_->GroundAt(px, py) - 12) return false;  // the lip of a waterfall
          for (int d = -9; d <= 9; d += 6)  // level ground, not the face of a rock
            if (!terrain_->WaterAt(px + d, py) && std::fabs(terrain_->GroundAt(px + d, py) - terrain_->GroundAt(px, py)) > 3) return false;
          for (int d = 0; d < 8; d++) {
            const float c = std::cos(d * 0.7854f), s = std::sin(d * 0.7854f);
            if (terrain_->WaterAt(px + 15 * c, py + 15 * s) && terrain_->WaterAt(px + 28 * c, py + 28 * s) && std::fabs(terrain_->GroundAt(px + 15 * c, py + 15 * s) - terrain_->GroundAt(px, py)) < 12) { f.wx = px + 25 * c, f.wy = py + 25 * s; return true; }
          }
          return false;
        });
        for (const Frog &o : frogs_) apart = apart && std::fabs(o.x - f.x) + std::fabs(o.y - f.y) > 60;
        if (found && !apart && ++again < 40) { shift += 31; i--; continue; }  // they do not sit in a heap
        if (found) f.state = 0, frogs_.push_back(f);
      }
      if (frogs_.empty()) frogs_.push_back({ 0, 0, 0, 0, 0, -1 });
    }
    const float kJump = 0.55f;
    for (size_t i = 0; i < frogs_.size(); i++) {
      Frog &f = frogs_[i];
      if (f.state < 0 || !InSight(f.x, f.y)) continue;
      const float dx = f.x - link_.x, dy = f.y - link_y_, far = std::sqrt(dx * dx + dy * dy), old = time_ - f.at;
      if (f.state == 0 && far < 46) f.state = 1, f.at = time_;
      else if (f.state == 1 && old > kJump) f.state = 2, f.at = time_;
      else if (f.state == 2 && old > 5 && far > 105) f.state = 3, f.at = time_;
      else if (f.state == 3 && old > kJump) f.state = 0, f.at = time_;
      const float a = strength_ * std::min(std::max(Edge(f.x, f.y) / 16, 0.0f), 1.0f), now = time_ - f.at;
      if (f.state == 2) {
        if (now < 1.4f) Ring(f.wx, f.wy, 2 + 11 * now, { 0.72f, 0.86f, 0.90f }, 0.75f * a * (1 - now / 1.4f)), Ring(f.wx, f.wy, 1 + 7 * now, { 0.72f, 0.86f, 0.90f }, 0.6f * a * (1 - now / 1.4f));
        for (int k = 0; k < 6 && now < 0.45f; k++) Box(solid_, Spot(f.wx + (k - 2.5f) * 16 * now, f.wy, 1 + (34 + 9 * (k % 3)) * now - 95 * now * now), 0, 0, 1 + k % 2, 2, { 0.80f, 0.92f, 0.96f }, a);
        continue;
      }
      const bool leaps = f.state != 0;
      const float part = !leaps ? 0 : f.state == 1 ? std::min(now / kJump, 1.0f) : 1 - std::min(now / kJump, 1.0f);
      const float x = f.x + (f.wx - f.x) * part, y = f.y + (f.wy - f.y) * part;
      const float g = terrain_->GroundAt(f.x, f.y) * (1 - part) + terrain_->GroundAt(f.wx, f.wy) * part;
      const Vec3 p{ x, Up(g, 3 + 15 * std::sin(part * 3.1416f)), y + g };
      const Vec3 q = Nearer(p, 3);
      if (!leaps) Box(solid_, Nearer(Spot(f.x, f.y, 0.5f), 1.5f), -5, -1, 6, 1, { 0.02f, 0.05f, 0.02f }, 0.35f * a);
      const bool croaks = !leaps && std::fmod(time_ * 0.31f + i * 0.37f, 1.0f) < 0.22f && (int)(time_ * 7) % 2;
      const Tint coat = i % 3 == 2 ? Tint{ 0.55f, 0.50f, 0.20f } : Tint{ 0.38f, 0.66f, 0.20f };
      Picture(q, leaps ? kLeaps : kSits[croaks], 6, (f.wx < f.x) == (f.state != 3), a, [&](char k) {
        return k == 'G' ? coat : k == 'D' ? Tint{ coat.r * 0.5f, coat.g * 0.5f, coat.b * 0.6f } : k == 'w' ? Tint{ 0.86f, 0.90f, 0.62f } : Tint{ 0.05f, 0.05f, 0.04f };
      });
    }
  }

  // Water drips from the old weir, and fine spray hangs beside it.
  void Dam() {
    if (rect_[0] > 1920 || rect_[2] < 1930 || rect_[1] > 3800 || rect_[3] < 3850 || !InSight(1920, 3850)) return;
    for (int i = 0; i < 26; i++) {
      const float x = i & 1 ? 1884 - 5 * Noise(i, 421) : 1957 + 5 * Noise(i, 421), y = 3790 + 95 * Noise(i, 422);
      if (!terrain_->WaterAt(x, y)) continue;
      const float period = 1.1f + 1.7f * Noise(i, 423), t = time_ / period + Noise(i, 424), now = (t - std::floor(t)) * period;
      const float high = 24 - 60 * now * now;
      if (high > 0) Box(solid_, Spot(x, y, high), 0, 0, 1, 3, { 0.75f, 0.90f, 0.98f }, 0.9f * strength_);
      else {
        const float old = now - 0.632f;
        if (old < 0.6f) Ring(x, y, 1 + 9 * old, { 0.72f, 0.86f, 0.90f }, 0.6f * strength_ * (1 - old / 0.6f));
      }
    }
    for (int i = 0; i < 22; i++) {
      const float t = time_ / 5 + Noise(i, 425), part = t - std::floor(t), side = i & 1 ? -1.0f : 1.0f;
      const float x = 1920 + side * (40 + 16 * Noise(i, 426) + 10 * part), y = 3785 + 100 * Noise(i, (uint32_t)std::floor(t) + 427);
      if (terrain_->WaterAt(x, y)) Disc(solid_, Spot(x, y, 3 + 15 * part), 3 + (int)(5 * part), { 0.80f, 0.90f, 0.92f }, 0.20f * strength_ * std::sin(part * 3.1416f));
    }
  }

  // ---- the desert ----
  bool Level(float x, float y, float g) const {
    float top;
    return Edge(x, y) > 8 && !terrain_->TopAt(x, y, &top) && std::fabs(terrain_->GroundAt(x, y) - g) < 2;
  }

  void SandWind() {
    const Tint pale{ 0.90f, 0.81f, 0.52f }, sand{ 0.74f, 0.64f, 0.36f };
    for (int i = 0; i < 44; i++) {  // veils that fly low
      const float kLife = 1.7f, t = time_ / kLife + Noise(i, 431);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, strong = 0.18f + Gust(time_ - part * kLife);
      if (strong < Noise(i, turn + 432)) continue;
      float x, y;
      Place(i + 2600, turn, &x, &y);
      x += 190 * (part - 0.5f);
      const float g = terrain_->GroundAt(x, y), own = 6.28f * Noise(i, turn + 433), high = 1.5f + 9 * Noise(i, turn + 434), a = strength_ * std::min(std::max(Edge(x, y) / 24, 0.0f), 1.0f) * std::min(strong, 1.0f) * std::sin(part * 3.1416f) * 0.55f;
      for (int k = 0; k < 8; k++) Box(solid_, { x - 6 * k, Up(g, high + 1.8f * std::sin((x - 6 * k) * 0.05f + own)), y + g }, -6, 0, 0, 1 + (k < 3 && i % 3 == 0), pale, a * (1 - k / 8.0f));
    }
    for (int i = 0; i < 90; i++) {  // and single grains
      const float kLife = 1.5f, t = time_ / kLife + Noise(i, 441);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, old = part * kLife, own = 6.28f * Noise(i, turn + 442);
      if (0.25f + Gust(time_) < Noise(i, turn + 443)) continue;
      float x, y;
      Place(i + 2700, turn, &x, &y);
      x += (90 + 60 * Noise(i, 444)) * (old - kLife / 2);
      const Vec3 p = Spot(x, y, 1 + 6 * std::fabs(std::sin(old * 5 + own)));
      Box(solid_, p, 0, 0, 1 + (i & 1), 1, i % 3 ? pale : sand, Clear(x, y, p) * std::min(std::min(part, 1 - part) * 6, 1.0f));
    }
  }

  // Fine sand runs down from the edges of the rock.
  void Trickles() {
    for (int i = 0; i < 110; i++) {
      float x, y;
      if (!Find(9600 + i, 24, &x, &y, [&](float px, float py) {
            const float g = terrain_->GroundAt(px, py);
            return g - terrain_->GroundAt(px, py - 10) < 1.5f && g - terrain_->GroundAt(px, py - 10) > -1.5f && g - terrain_->GroundAt(px, py + 14) > 7;
          }) || !InSight(x, y)) continue;
      const float flow = std::min(std::max(std::sin(time_ * (0.25f + 0.2f * Noise(i, 451)) + 6.28f * Noise(i, 452)) * 2 + 0.7f, 0.0f), 1.0f);
      if (flow <= 0) continue;
      const float a = strength_ * std::min(std::max(Edge(x, y) / 24, 0.0f), 1.0f);
      float foot = 6;  // how far it is to the ground below
      while (foot < 70 && terrain_->GroundAt(x, y + foot) - terrain_->GroundAt(x, y + foot + 6) > 2) foot += 4;
      const int count = 10 + (int)(foot / 3);
      for (int k = 0; k < count; k++) {
        const float t = time_ * 26 / foot + (float)k / count, part = t - std::floor(t);
        if (Noise(i * 41 + k, (uint32_t)std::floor(t) + 453) > flow) continue;
        const float px = x + (3 + 4 * part) * (Noise(i * 43 + k, (uint32_t)std::floor(t) + 454) - 0.5f);
        Box(solid_, Spot(px, y + foot * part, 1.4f), 0, 0, 1 + (k % 3 == 0), 2, k & 1 ? Tint{ 0.86f, 0.76f, 0.46f } : Tint{ 0.72f, 0.62f, 0.34f }, 0.9f * a * std::min((1 - part) * 5, 1.0f));
      }
      const float puff = time_ / 1.8f + Noise(i, 455), part = puff - std::floor(puff);
      Disc(solid_, Spot(x + 5 * std::sin(i + std::floor(puff)), y + foot + 1, 2 + 4 * part), 2 + (int)(4 * part), { 0.80f, 0.70f, 0.42f }, 0.30f * a * flow * (1 - part));
    }
  }

  // A small whirl of sand wanders through every now and then.
  void DustDevil() {
    const float kPeriod = 17, kLife = 11, t = time_ / kPeriod + 0.8f;
    const uint32_t turn = (uint32_t)std::floor(t);
    const float now = (t - turn) * kPeriod;
    if (now > kLife) return;
    const float old = now - kLife / 2;
    if (turn != devil_turn_) {  // a free place close to Link
      devil_turn_ = turn, devil_x_ = -9999;
      for (int k = 0; k < 16 && devil_x_ < -9000; k++) {
        const float px = link_.x + 190 * (Noise(turn * 13 + k, 461) - 0.5f), py = link_y_ + 130 * (Noise(turn * 13 + k, 462) - 0.6f), level = terrain_->GroundAt(px, py);
        bool free = true;
        for (int d = -4; d <= 4 && free; d++) free = Level(px + 15 * d, py, level) && Level(px + 15 * d, py + 12, level) && Level(px + 15 * d, py - 12, level) && terrain_->SandAt(px + 15 * d, py);
        if (free) devil_x_ = px, devil_y_ = py;
      }
    }
    if (devil_x_ < -9000) return;
    const float sx = devil_x_, sy = devil_y_, g = terrain_->GroundAt(sx, sy);
    const float way = turn & 1 ? 1.0f : -1.0f, x = sx + way * 10 * old + 6 * std::sin(now * 1.3f), y = sy + 9 * std::sin(now * 0.9f);
    const float a = strength_ * std::min(std::min(now, kLife - now) * 0.8f, 1.0f);
    for (int k = 0; k < 9; k++) Disc(solid_, { x + 8 * std::sin(now * 5 + k * 2.1f), Up(g, 1 + 2.0f * (k % 3)), y + g + 5 * std::cos(now * 5 + k * 2.1f) }, 4 + k % 3, { 0.78f, 0.68f, 0.40f }, 0.22f * a);
    for (int k = 0; k < 260; k++) {
      const float rise = std::fmod(now * (0.35f + 0.25f * Noise(k, 463)) + Noise(k, 464), 1.0f), h = 56 * rise, r = (2 + 11 * rise * rise + 2.5f * rise) * (0.8f + 0.4f * Noise(k, 465));
      const float angle = now * (9.5f - 4 * rise) + 6.28f * Noise(k, 466), lean = 4 * rise * std::sin(now * 2.1f + rise * 3);
      const float back = std::sin(angle);
      const Tint c = back < 0 ? Tint{ 0.66f, 0.56f, 0.31f } : Tint{ 0.90f, 0.81f, 0.52f };
      Box(solid_, { x + lean + r * std::cos(angle), Up(g, 1 + h), y + g + 0.6f * r * back }, -1, 0, 2 + k % 2, 1 + (k % 3 == 0), c, a * std::min((1 - rise) * 3, 1.0f) * 0.92f);
    }
  }

  void Tumbleweed() {
    const float kPeriod = 23, kLife = 9, t = time_ / kPeriod + 0.45f;
    const uint32_t turn = (uint32_t)std::floor(t);
    const float now = (t - turn) * kPeriod;
    if (now > kLife) return;
    if (turn != weed_turn_) {  // it rolls through, past Link, where the way is free
      weed_turn_ = turn, weed_x_ = -9999;
      for (int k = 0; k < 16 && weed_x_ < -9000; k++) {
        const float y = link_y_ + (k & 1 ? -1 : 1) * (22 + 6 * (k / 2)), g = terrain_->GroundAt(link_.x, y);
        int free = 0;
        for (int d = -12; d <= 12; d++) free += Level(link_.x + 16 * d, y, g);
        if (free >= 23) weed_x_ = link_.x, weed_y_ = y;
      }
    }
    if (weed_x_ < -9000) return;
    const float x = weed_x_ + 46 * (now - kLife / 2), y = weed_y_ + 3 * std::sin(now * 1.1f), g = terrain_->GroundAt(x, y), a = strength_ * std::min(std::max(Edge(x, y) / 16, 0.0f), 1.0f) * std::min(std::min(now, kLife - now) * 2, 1.0f);
    const float hop = 9 * std::fabs(std::sin(now * 3.1f)) * (0.5f + 0.5f * std::sin(now * 0.9f)), spin = now * 6.5f;
    Box(solid_, Spot(x, y, 0.6f), -6, -1, 6, 1, { 0.12f, 0.09f, 0.03f }, 0.4f * a);
    const Vec3 p{ x, Up(g, 7 + hop), y + g + 1 };
    for (int py = -7; py < 7; py++)
      for (int px = -7; px < 7; px++) {
        const float u = px + 0.5f, v = py + 0.5f, r = std::sqrt(u * u + v * v), w = std::atan2(v, u) + spin;
        if (r > 7) continue;
        const bool twig = r > 5.7f ? std::sin(w * 5) > -0.55f : std::fabs(std::sin(w * 2 + r * 0.8f)) < 0.5f || std::fabs(std::sin(w * 3 - r * 0.6f)) < 0.22f;
        if (twig) Box(solid_, p, px, py, px + 1, py + 1, u - v > 3 ? Tint{ 0.24f, 0.15f, 0.06f } : v - u > 2 ? Tint{ 0.66f, 0.46f, 0.20f } : Tint{ 0.42f, 0.27f, 0.11f }, a);
      }
  }

  // Of these only the large shadows are seen.
  void Vultures() {
    static const short kNests[3][2] = { { 620, 3480 }, { 330, 3880 }, { 760, 3860 } };
    for (int i = 0; i < 3; i++) {
      const float turn = time_ * (0.26f + 0.04f * i) * (i & 1 ? -1 : 1) + i * 2.1f, way = i & 1 ? -1.0f : 1.0f, rx = 118 + 12 * i, ry = 80;
      const float x = kNests[i][0] + rx * std::cos(turn), y = kNests[i][1] + ry * std::sin(turn);
      if (!InSight(x, y)) continue;
      const float fx = -rx * std::sin(turn) * way, fy = ry * std::cos(turn) * way, len = std::sqrt(fx * fx + fy * fy), c = fx / len, s = fy / len;
      const float flap = std::sin(time_ * 0.6f + i * 2) > 0.75f ? 0.75f + 0.25f * std::sin(time_ * 9) : 1.0f;
      const Vec3 low = Nearer(Spot(x, y, 0.8f), 30);  // it falls on what stands there as well
      for (int py = -17; py < 17; py++)
        for (int px = -26, from = -99; px <= 26; px++) {  // whole rows at once
          const float dx = px + 0.5f, dy = -(py + 0.5f) / 0.68f, u = (dx * c + dy * s) / 1.5f, v = std::fabs(-dx * s + dy * c) / 1.5f / flap;
          const bool body = (v < 2 && u > -5 && u < 5) || (v < 1.2f && u >= 5 && u < 7.5f) || (u <= -5 && u > -9 && v < 1.4f - 0.4f * (u + 5));
          const bool wing = v < 16 && u < 3.8f - 0.02f * v * v && u > -2.6f - 0.12f * v + (v > 10 ? 0.6f * (v - 10) : 0);
          const bool in = px < 26 && (body || wing);
          if (in && from < -90) from = px;
          if (!in && from > -90) Box(solid_, low, from, py, px, py + 1, { 0.10f, 0.07f, 0.03f }, 0.36f * strength_ * std::min(std::max(Edge(x, y) / 24, 0.0f), 1.0f)), from = -99;
        }
    }
  }

  void Glitter() {
    for (int i = 0; i < 60; i++) {
      const float period = 1.4f + 1.6f * Noise(i, 471), t = time_ / period + Noise(i, 472);
      const uint32_t turn = (uint32_t)std::floor(t);
      float x, y;
      Place(i + 2900, turn, &x, &y);
      if (!terrain_->SandAt(x, y) || Edge(x, y) < 4) continue;
      const Vec3 p = Spot(x, y, 0.9f);
      const float a = strength_ * std::pow(std::sin((t - turn) * 3.1416f), 3.0f);
      const Tint c{ 1.0f * glow_, 0.86f * glow_, 0.45f * glow_ };
      Box(light_, p, 0, 0, 1, 1, c, a);
      if (i % 3 == 0) Box(light_, p, -1, 0, 2, 1, c, 0.5f * a), Box(light_, p, 0, -1, 1, 2, c, 0.5f * a);
    }
  }

  // ---- the dark world ----
  // Dark specks that rise everywhere, and rarely a golden spark, what is left of the golden land.
  void Motes(int count, int sparks) {
    for (int i = 0; i < count + sparks; i++) {
      const bool gold = i >= count;
      const float kLife = 7 + 4 * Noise(i, 601), t = time_ / kLife + Noise(i, 602);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, old = part * kLife, own = 6.28f * Noise(i, turn + 603);
      float x, y;
      Place(i + 4000, turn, &x, &y);
      x += 8 * std::sin(old * 0.7f + own) + 5 * old, y += 4 * std::sin(old * 0.5f + own);
      const Vec3 p = Spot(x, y, 3 + 6.5f * old);
      const float a = Clear(x, y, p) * std::min(std::min(part, 1 - part) * 5, 1.0f);
      if (gold) Shine(light_, Nearer(p, 7), 7, { 0.95f, 0.62f, 0.12f }, 0.40f * a), Box(light_, p, 0, 0, 2, 2, { 1.0f * glow_, 0.86f * glow_, 0.42f * glow_ }, a);
      else {
        const int size = 1 + (Noise(i, 604) > 0.55f);
        Box(solid_, p, 0, 0, size, size, { 0.16f, 0.09f, 0.20f }, 0.75f * a);
      }
    }
  }

  // Skeleton forest: spores float up from the ground, violet and a sick green. Some of them glow.
  void Spores() {
    for (int i = 0; i < 110; i++) {
      const float kLife = 8 + 5 * Noise(i, 611), t = time_ / kLife + Noise(i, 612);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, old = part * kLife, own = 6.28f * Noise(i, turn + 613);
      float x, y;
      Place(i + 4200, turn, &x, &y);
      x += 10 * std::sin(old * 0.6f + own) + 2 * old, y += 6 * std::sin(old * 0.45f + own * 2);
      const Vec3 p = Spot(x, y, 2 + 5.5f * old + 2 * std::sin(old * 1.3f + own));
      const float a = Clear(x, y, p) * std::min(std::min(part, 1 - part) * 5, 1.0f);
      const Tint c = i % 4 == 0 ? Tint{ 0.62f, 0.80f, 0.36f } : i % 2 ? Tint{ 0.72f, 0.50f, 0.86f } : Tint{ 0.56f, 0.50f, 0.58f };
      if (i % 5 == 0) Shine(light_, Nearer(p, 5), 6, { c.r * 0.6f, c.g * 0.6f, c.b * 0.6f }, 0.35f * a * (0.6f + 0.4f * std::sin(time_ * 1.7f + own)));
      const bool wide = std::sin(old * 1.9f + own) > 0;
      Box(solid_, p, 0, 0, wide ? 2 : 1, wide ? 1 : 2, c, 0.9f * a);
    }
  }

  // Pairs of eyes under the trees. They blink, look around, and close when Link comes too near.
  void Eyes() {
    static const Tint kIris[3] = { { 1.0f, 0.80f, 0.12f }, { 0.95f, 0.18f, 0.08f }, { 0.70f, 0.95f, 0.25f } };
    for (int i = 0; i < 64; i++) {
      const float period = 7 + 6 * Noise(i, 621), t = time_ / period + Noise(i, 622), now = (t - std::floor(t)) * period, kOpen = 4.6f;
      const uint32_t turn = (uint32_t)std::floor(t);
      if (now > kOpen) continue;
      float x, y;
      if (!Find(9500 + i * 3 + (int)(turn % 3) * 401, 90, &x, &y, [&](float px, float py) {  // just in front of the trunk, in the shade of the crown
            float top;
if (Edge(px, py) < 10 || terrain_->TopAt(px, py, &top) || terrain_->TopAt(px, py + 12, &top)) return false;
            return terrain_->TopAt(px, py - 10, &top) || terrain_->TopAt(px, py - 18, &top);
          }) || !InSight(x, y)) continue;
      const float dx = x - link_.x, dy = y - link_y_, far = std::sqrt(dx * dx + dy * dy);
      if (far < 44) continue;
      const float blink = std::fmod(now + 3 * Noise(i, turn + 623), 1.9f);
      const int open = now < 0.12f || now > kOpen - 0.12f || blink < 0.07f ? 1 : blink < 0.14f ? 2 : 3;
      if (blink < 0.04f) continue;
      const int look = std::fabs(dx) < 20 ? 0 : dx < 0 ? 1 : -1, gap = 2 + i % 2;  // they follow him
      const Tint c = kIris[i % 3];
      const Vec3 p = Nearer(Spot(x, y, 9 + 5 * Noise(i, 624)), 8);
      const float a = strength_ * std::min(now * 6, 1.0f) * std::min((kOpen - now) * 6, 1.0f) * std::min((far - 44) / 16, 1.0f);
      Disc(solid_, p, 8, { 0.05f, 0.03f, 0.07f }, 0.40f * a);
      for (int side = -1; side < 2; side += 2) {
        const int u = side < 0 ? -gap - 3 : gap;
        Box(solid_, p, u, 0, u + 3, open, c, a);
        if (open > 1) Box(solid_, p, u + 1 + look, 0, u + 2 + look, open, { 0.05f, 0.02f, 0.02f }, a);
        if (open == 3) Box(solid_, p, side < 0 ? u : u + 2, 2, side < 0 ? u + 1 : u + 3, 3, { 0.05f, 0.03f, 0.07f }, a);  // slanted
      }
      Shine(light_, p, 9, { c.r * 0.55f, c.g * 0.45f, c.b * 0.35f }, 0.30f * a);
    }
  }

  // Village of outcasts: dirty smoke from the roofs, and the burnt ruins still smoulder.
  void DarkSmoke() {
    static const short kFrom[][3] = { { 228, 315, 0 }, { 827, 379, 0 }, { 867, 395, 0 }, { 811, 588, 0 }, { 852, 604, 0 }, { 421, 653, 1 }, { 676, 879, 1 }, { 395, 616, 1 }, { 668, 634, 1 }, { 660, 826, 1 } };
    const int kPuffs = 14;
    const float kLife = 6.5f;
    for (int n = 0; n < (int)(sizeof(kFrom) / sizeof(kFrom[0])); n++) {
      const float x = (float)kFrom[n][0], y = 1536.0f + kFrom[n][1];
      const bool burnt = kFrom[n][2];
      float high;
      if (std::fabs(x - at_.x) > 380 || std::fabs(y - at_.z) > 380) continue;
      if (!terrain_->TopAt(x, y, &high)) high = terrain_->GroundAt(x, y);
      const Vec3 from{ x, (high + 1) * kStretch, y + high + 0.5f };
      if (burnt) {
        const float glow = 0.55f + 0.30f * std::sin(time_ * 2.1f + n) + 0.15f * std::sin(time_ * 7.3f + n * 3);
        Shine(light_, Nearer(from, 16), 13, { 0.90f, 0.28f, 0.04f }, 0.42f * strength_ * glow);
        for (int k = 0; k < 6; k++) Box(solid_, from, (int)(15 * Noise(n * 9 + k, 631)) - 7, (int)(8 * Noise(n * 9 + k, 632)) - 4, (int)(15 * Noise(n * 9 + k, 631)) - 5, (int)(8 * Noise(n * 9 + k, 632)) - 3, k % 2 ? Tint{ 1.0f, 0.62f, 0.16f } : Tint{ 0.86f, 0.24f, 0.05f }, strength_ * (0.45f + 0.55f * glow));
        for (int k = 0; k < 2; k++) {
          const float t = time_ / 2.4f + 0.5f * k + n * 0.21f, part = t - std::floor(t), own = 6.28f * Noise(n * 7 + k, (uint32_t)std::floor(t) + 633);
          Ember({ from.x + (4 + 14 * part) * std::cos(own), from.y + 46 * part, from.z + 1 }, 1 - part, strength_ * (1 - part));
        }
      }
      for (int k = 0; k < kPuffs; k++) {
        const float t = time_ / kLife + (float)k / kPuffs + n * 0.37f;
        const uint32_t own = (uint32_t)std::floor(t) * kPuffs + k + n * 1000;
        const float part = t - std::floor(t), old = part * kLife;
        const Vec3 p{ x + 1.8f * old + 1.2f * old * old + 3 * std::sin(old * 1.3f + n + 2 * Noise(own, 634)) * part, from.y + (10 * old - 0.7f * old * old) * kStretch, from.z };
        const int size = 2 + (int)((burnt ? 5.5f : 7.5f) * std::sqrt(part) + 1.5f * Noise(own, 635));
        const float a = strength_ * std::min(part * 12, 1.0f) * (1 - part) * (burnt ? 0.40f : 0.55f);
        Disc(solid_, p, size, { 0.24f, 0.20f, 0.17f }, a);
        if (size > 3) Disc(solid_, { p.x - 1, p.y + 1.2f, p.z + 0.1f }, size - 2, { 0.42f, 0.37f, 0.29f }, a * 0.75f);
      }
    }
  }

  // Over the empty stalls of the market and what lies around there.
  void Flies() {
    static const short kWhere[6][2] = { { 352, 442 }, { 400, 506 }, { 352, 474 }, { 192, 728 }, { 336, 794 }, { 512, 480 } };
    for (int i = 0; i < 6; i++) {
      const float x = kWhere[i][0], y = 1536.0f + kWhere[i][1];
      if (!InSight(x, y)) continue;
      for (int k = 0; k < 9; k++) {
        const float own = 6.28f * Noise(i * 31 + k, 641), fast = 1.5f + 1.7f * Noise(i * 31 + k, 642);
        const float sit = std::sin(time_ * 0.35f + own * 4) > 0.55f ? 0.0f : 1.0f;  // now and then one sits down
        const float dx = 13 * std::sin(time_ * fast * sit + own) + 4 * std::sin(time_ * 5.1f * sit + own * 2), dy = 8 * std::cos(time_ * fast * 0.8f * sit + own * 3), h = 14 + sit * (6 + 5 * std::sin(time_ * fast * 1.4f + own));
        const Vec3 p = Nearer(Spot(x + dx, y + dy, h), 4);
        const float a = strength_ * 0.95f;
        Box(solid_, p, 0, 0, 2, 1, { 0.07f, 0.07f, 0.09f }, a);
        if (sit > 0 && ((int)(time_ * 24 + k) & 1)) Box(solid_, p, 0, 1, 2, 2, { 0.70f, 0.74f, 0.78f }, 0.55f * a);
      }
    }
  }

  // Crows hop around between the houses and fly off when Link comes close.
  void Crows() {
    static const char *const kSits[2][8] = { { "......BB..", ".....BBeB.", ".....BBByy", "..BBBBBB..", ".BsBsBBB..", "BBBBBBB...", "DD..l.l...", "....l.l..." }, { "..........", "..........", "DD........", "BBBBBBB...", ".BsBsBBBB.", "..BBBBBeB.", "....l.lByy", "....l.l..." } };
    static const char *const kFlies[2][8] = { { "...BB.......", "...BBB......", "....BBB.....", "....sBBBBB..", "DDBBBBBBBeyy", ".DDBBBBBB...", "............", "............" }, { "............", "............", "............", ".........B..", "DDBBBBBBBeyy", ".DDBsBBBB...", "....BBB.....", "...BBB......" } };
    auto draw = [&](const Vec3 &p, bool flies, bool flip, int pose, float a) {
      Picture(p, flies ? kFlies[pose] : kSits[pose], 8, flip, a, [&](char k) { return k == 'B' ? Tint{ 0.13f, 0.12f, 0.18f } : k == 's' ? Tint{ 0.30f, 0.30f, 0.44f } : k == 'e' ? Tint{ 0.92f, 0.25f, 0.12f } : k == 'D' ? Tint{ 0.07f, 0.06f, 0.10f } : k == 'y' ? Tint{ 0.62f, 0.54f, 0.34f } : Tint{ 0.36f, 0.30f, 0.24f }; });
    };
    for (int i = 0; i < 12; i++) {
      float x, y;
      if (!Find(9700 + i, 40, &x, &y, [&](float px, float py) {
            float top;
            bool good = !terrain_->WaterAt(px, py) && Edge(px, py) > 30 && px < 940;
            for (int d = 0; d < 9 && good; d++) good = !terrain_->TopAt(px + 15 * (d % 3 - 1), py + 13 * (d / 3 - 1), &top) && std::fabs(terrain_->GroundAt(px + 15 * (d % 3 - 1), py + 13 * (d / 3 - 1)) - terrain_->GroundAt(px, py)) < 2;
            return good;
          }) || !InSight(x, y)) continue;
      const float beat = 1.6f + Noise(i, 651), t = time_ / beat + 7 * Noise(i, 652);
      const uint32_t turn = (uint32_t)std::floor(t);
      auto hop = [&](uint32_t n, float *hx, float *hy) { *hx = x + 22 * (Noise(i + 1700, n / 2 * 2) - 0.5f), *hy = y + 15 * (Noise(i + 1700, n / 2 * 2 + 1) - 0.5f); };
      float x0, y0, x1, y1;
      hop(turn, &x0, &y0), hop(turn + 1, &x1, &y1);
      const float part = std::min((t - turn) * beat / 0.30f, 1.0f);
      float bx = x0 + (x1 - x0) * part, by = y0 + (y1 - y0) * part, h = x1 != x0 ? 4 * std::sin(part * 3.1416f) : 0;
      const float fx = bx - link_.x, fy = by - link_y_, far = std::sqrt(fx * fx + fy * fy), flee = std::min(std::max((66 - far) / 40, 0.0f), 1.0f);
      bool flip = x1 < x0 || (x1 == x0 && (turn / 2 + i) % 2);
      if (flee > 0) {
        const float k = flee * flee * (3 - 2 * flee), way = fx < 0 ? -1.0f : 1.0f;
        bx += way * 50 * k + 10 * k * std::sin(time_ * 1.7f + i), by += 6 * k * std::sin(time_ * 1.3f + i * 2), h += 56 * k + 2 * k * std::sin(time_ * 5 + i), flip = way < 0;
      }
      const Vec3 g = Spot(bx, by, 0.6f);
      Box(solid_, g, -4, 0, 4, 1, { 0.04f, 0.03f, 0.02f }, 0.45f * strength_);
      const bool pecks = (turn + i) % 3 == 0 && std::fmod(time_ * 2.4f + i, 1.0f) < 0.5f;
      draw({ g.x, g.y + h * kStretch + 4, g.z }, flee > 0.02f, flip, flee > 0.02f ? (int)(time_ * 9 + i) & 1 : pecks, strength_);
    }
    for (int i = 0; i < 2; i++) {  // a few cross the sky
      const float period = 19 + 6 * i, t = time_ / period + 0.45f * i;
      const uint32_t turn = (uint32_t)std::floor(t);
      const bool back = Noise(i, turn + 661) < 0.5f;
      const float part = (t - turn) * period / 9;
      if (part > 1) continue;
      for (int k = 0; k < 3 + i; k++) {
        const float x = 512 + (back ? -1 : 1) * (1000 * (part - 0.5f) - 21 * k), y = 1700 + 640 * Noise(i, turn + 662) + 13 * (k % 2) + 5 * k, a = strength_ * std::min(std::max(Edge(x, y) / 24, 0.0f), 1.0f);
        const float g = terrain_->GroundAt(x, y);
        Box(solid_, Spot(x, y, 0.6f), -4, 0, 4, 1, { 0.04f, 0.03f, 0.02f }, 0.28f * a);
        draw({ x, Up(g, 88 + 4 * std::sin(time_ * 1.6f + k * 2)), y + g }, true, back, std::sin(time_ * 1.3f + k) > 0.6f ? 1 : (int)(time_ * 8 + k * 0.7f) & 1, a);
      }
    }
  }

  // Pyramid of power: gold rises from its stones, the more the closer to the top.
  void GoldDust() {
    for (int i = 0; i < 150; i++) {
      const float kLife = 5 + 4 * Noise(i, 671), t = time_ / kLife + Noise(i, 672);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, old = part * kLife, own = 6.28f * Noise(i, turn + 673);
      float x, y;
      Place(i + 4600, turn, &x, &y);
      const float side = std::fabs(x - 2048) / 420, down = (y - 1610) / 640;
      if (side > 1 || down < 0 || down > 1.1f || Noise(i, turn + 674) > 1.1f - 0.75f * down || terrain_->WaterAt(x, y)) continue;
      const Vec3 g = Spot(x, y, 2);
      const Vec3 p{ g.x + 6 * std::sin(old * 0.9f + own), g.y + 9.5f * old * kStretch, g.z + 3 * std::cos(old * 0.7f + own) };
      const float a = Clear(x, y, p) * std::min(part * 6, 1.0f) * std::min((1 - part) * 2.5f, 1.0f) * (0.75f + 0.25f * std::sin(time_ * 6 + own));
      Shine(light_, Nearer(p, 6), 5, { 0.90f, 0.55f, 0.10f }, 0.42f * a);
      Box(light_, p, 0, 0, i % 3 ? 1 : 2, i % 3 ? 1 : 2, { 1.0f * glow_, 0.84f * glow_, 0.40f * glow_ }, a);
    }
  }

  // Swamp of evil: with the thunder of the game a bolt strikes the water, never close to Link.
  void Thunder(const Hd2dScene &s) {
    const bool lit = s.rain && !s.cover_half;
    if (lit && !lit_ && time_ - bolt_at_ > 0.9f) bolts_++, bolt_at_ = time_;
    lit_ = lit;
    const float old = time_ - bolt_at_;
    if (old < 0 || old > 0.9f) return;
    float x = 0, y = 0;
    bool found = false;
    for (int k = 0; k < 30 && !found; k++) {
      x = at_.x + 300 * (Noise(bolts_, 681 + k * 2) - 0.5f), y = at_.z - at_.y / g_stretch - 130 + 210 * Noise(bolts_, 682 + k * 2);
      const float dx = x - link_.x, dy = y - link_y_;
      found = dx * dx + dy * dy > 80 * 80 && Edge(x, y) > 12 && terrain_->WaterAt(x, y);
    }
    if (!found) return;
    const Tint core{ 0.92f, 0.94f, 1.0f }, rim{ 0.45f, 0.40f, 0.95f }, foam{ 0.80f, 0.92f, 0.90f };
    const float flash = old < 0.07f ? 1.0f : old < 0.12f ? 0.25f : old < 0.20f ? 0.9f : std::max(1 - (old - 0.20f) / 0.15f, 0.0f);
    if (flash > 0.02f) {
      const Vec3 g = Nearer(Spot(x, y, 1), 4);
      Shine(light_, Nearer(g, 24), 26, rim, 0.6f * strength_ * flash);
      for (int branch = 0; branch < 3; branch++) {
        int u = 0, v = 0;
        const int from = branch * 38, to = branch ? from + 34 : 210;
        for (int k = 0; v < to; k++) {
          const int step = 4 + (int)(7 * Noise(bolts_ * 31, k)), side = (int)(11 * Noise(bolts_ * 37, k)) - 5;
          if (branch && v >= from) break;
          const int next = u + side;
          if (!branch) {
            Box(light_, g, std::min(u, next), v + step, std::max(u, next) + 2, v + step + 1, core, strength_ * flash);
            Box(light_, g, u, v, u + 2, v + step, core, strength_ * flash), Box(light_, g, u - 2, v, u + 4, v + step, rim, 0.40f * strength_ * flash);
          }
          u = next, v += step;
        }
        const int way = branch == 1 ? -1 : 1;
        for (int k = 0; branch && k < 7; k++) {  // a thin arm that points down
          const int next = u + way * (3 + (int)(4 * Noise(bolts_ * 41 + branch, k)));
          Box(light_, g, std::min(u, next), v, std::max(u, next) + 1, v + 1, core, 0.8f * strength_ * flash), Box(light_, g, next, v - 4, next + 1, v, core, 0.8f * strength_ * flash);
          u = next, v -= 4;
        }
      }
    }
    Ring(x, y, 3 + 26 * old, foam, 0.7f * strength_ * (1 - old / 0.9f)), Ring(x, y, 1 + 15 * old, foam, 0.6f * strength_ * (1 - old / 0.9f));
    for (int k = 0; k < 9; k++) {
      const float angle = 0.7f * k, h = (38 + 30 * Noise(k, 691)) * old - 110 * old * old;
      if (h > 0) Box(solid_, Spot(x + 26 * old * std::cos(angle), y + 14 * old * std::sin(angle), h), 0, 0, 1, 2, foam, strength_);
    }
  }

  // Lake of ice: it snows, small floes drift, the ice glitters, and Link's breath can be seen.
  static float Chill(float x, float y) {  // 1 at the palace, 0 far away
    const float dx = x - 3264, dy = y - 3520;
    return std::min(std::max(1.45f - std::sqrt(dx * dx + dy * dy) / 480, 0.0f), 1.0f);
  }
  void Snow() {
    const float gust = Gust(time_);
    for (int i = 0; i < 230; i++) {
      const float kFall = 7 + 3 * Noise(i, 701), t = time_ / kFall + Noise(i, 702);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, left = (1 - part) * kFall, own = 6.28f * Noise(i, turn + 703);
      float x, y;
      Place(i + 5000, turn, &x, &y);
      if (Noise(i, turn + 704) > 0.25f + 0.75f * Chill(x, y)) continue;
      x += 7 * std::sin(left * 1.1f + own) - 7 * left - 5 * gust * left * part, y += 4 * std::sin(left * 0.8f + own);
      const Vec3 p = Spot(x, y, 0.7f + 115 * (1 - part));
      const float a = Clear(x, y, p) * std::min(std::min(part * 8, (1 - part) * 14), 1.0f);
      const int size = 1 + (i % 3 == 0);
      Box(solid_, p, 0, 0, size, size, { 0.92f, 0.96f, 1.0f }, 0.95f * a);
      if (i % 9 == 0) Box(solid_, p, -1, 0, 3, 1, { 0.80f, 0.88f, 0.98f }, 0.8f * a), Box(solid_, p, 0, -1, 1, 3, { 0.80f, 0.88f, 0.98f }, 0.8f * a);
    }
  }
  void Floes() {
    static const char *const kFloe[3][5] = { { "...tttttt...", ".tttttttttt.", "tttttttttttt", "ssttttttttss", ".dssssssssd." }, { "..ttttt..", "ttttttttt", "sttttttts", ".sssssss.", "..ddddd.." }, { "..tttttttt.", ".tttttttttt", "tttttttttts", "sstttttsss.", ".dsssssdd.." } };
    for (int i = 0; i < 30; i++) {
      float x, y;
      if (!Find(9800 + i, 40, &x, &y, [&](float px, float py) {
            bool all = Noise((uint32_t)px, 711) < 0.15f + Chill(px, py);
            for (int d = 0; d < 8 && all; d++) all = terrain_->WaterAt(px + 26 * std::cos(d * 0.7854f), py + 20 * std::sin(d * 0.7854f));
            return all;
          })) continue;
      x += 9 * std::sin(time_ * 0.13f + i * 2), y += 5 * std::sin(time_ * 0.11f + i);
      const float dx = x - link_.x, dy = y - link_y_, far = std::sqrt(dx * dx + dy * dy) + 0.01f, push = std::max(19 - far, 0.0f);
      x += dx / far * push, y += dy / far * push;
      if (!InSight(x, y) || !terrain_->WaterAt(x - 7, y) || !terrain_->WaterAt(x + 7, y)) continue;
      const float bob = 0.5f * std::sin(time_ * 1.1f + i);
      Picture(Nearer(Spot(x, y, 1 + bob), 3), kFloe[i % 3], 5, i % 2, strength_ * std::min(std::max(Edge(x, y) / 16, 0.0f), 1.0f), [&](char k) { return k == 't' ? Tint{ 0.44f, 0.58f, 0.69f } : k == 's' ? Tint{ 0.66f, 0.85f, 0.92f } : Tint{ 0.14f, 0.27f, 0.34f }; });
    }
  }
  void Frost() {
    for (int i = 0; i < 150; i++) {
      const float period = 1.2f + 1.6f * Noise(i, 721), t = time_ / period + Noise(i, 722);
      const uint32_t turn = (uint32_t)std::floor(t);
      float x, y;
      Place(i + 5400, turn, &x, &y);
      if (terrain_->WaterAt(x, y) || Edge(x, y) < 4 || Noise(i, turn + 723) > Chill(x, y)) continue;
      const Vec3 p = Nearer(Spot(x, y, 0.9f), 3);
      const float a = strength_ * std::pow(std::sin((t - turn) * 3.1416f), 3.0f);
      const Tint c{ 0.75f * glow_, 0.92f * glow_, 1.0f * glow_ };
      Box(light_, p, 0, 0, 1, 1, c, a), Box(light_, p, -1, 0, 2, 1, c, 0.6f * a), Box(light_, p, 0, -1, 1, 2, c, 0.6f * a);
      if (i % 3 == 0) Box(light_, p, -3, 0, 4, 1, c, 0.4f * a), Box(light_, p, 0, -3, 1, 4, c, 0.4f * a);
    }
  }
  void Breath() { LinkBreath(Chill(link_.x, link_y_)); }
  void LinkBreath(float cold) {
    const float kPeriod = 3.2f, t = time_ / kPeriod, old = (t - std::floor(t)) * kPeriod;
    if (old > 1.3f || cold < 0.1f) return;
    for (int k = 0; k < 4; k++) {
      const float now = old - 0.09f * k;
      if (now <= 0) continue;
      const Vec3 p{ link_.x + 3 + (9 + 2 * k) * now, link_.y + (17 + 8 * now) * kStretch, link_.z + 9 };
      Disc(solid_, p, 1 + (int)(3 * now) + (k == 1), { 0.90f, 0.95f, 1.0f }, 0.42f * strength_ * cold * std::max(1 - now / 1.2f, 0.0f));
    }
  }

  // Small birds look for food in the grass and fly up when Link comes close. Others cross the clearing.
  void Birds() {
    static const char *const kSits[2][6] = { { "...BB..", "..BBeBy", "BBBBBB.", ".BwwwB.", "..www..", "..l.l.." }, { ".......", "BBB....", ".BBBBB.", ".BwwBeB", "..wwBBy", "..l.l.." } };
    static const char *const kFlies[2][7] = { { "..DD.....", "..DDD....", "...DDDBB.", "BBBBBBeBy", "..BwwwB..", ".........", "........." }, { ".........", ".........", "......BB.", "BBBBBBeBy", "..DDDwB..", "..DDD....", ".DD......" } };
    static const Tint kCoats[4] = { { 0.18f, 0.42f, 0.90f }, { 0.85f, 0.25f, 0.12f }, { 0.92f, 0.70f, 0.12f }, { 0.45f, 0.30f, 0.18f } };
    auto draw = [&](const Vec3 &p, int i, bool flies, bool flip, int pose, float a) {
      const Tint c = kCoats[i & 3];
      Picture(p, flies ? kFlies[pose] : kSits[pose], flies ? 7 : 6, flip, a, [&](char k) {
        return k == 'B' ? c : k == 'D' ? Tint{ c.r * 0.6f, c.g * 0.6f, c.b * 0.6f } : k == 'w' ? Tint{ 0.95f, 0.92f, 0.82f } : k == 'e' ? Tint{ 0.02f, 0.02f, 0.03f } : Tint{ 0.95f, 0.55f, 0.08f };
      });
    };
    for (int i = 0; i < 15; i++) {
      float x = 0, y = 0, top;
      bool found = false;
      for (int k = 0; k < 10 && !found; k++) {  // a home on the open grass around the stump
        x = 1264 + 330 * (Noise(i + 1300, k * 2) - 0.5f), y = 2810 + 250 * (Noise(i + 1300, k * 2 + 1) - 0.5f);
        found = true;
        for (int d = 0; d < 9; d++) found = found && !terrain_->TopAt(x + 14 * (d % 3 - 1), y + 14 * (d / 3 - 1), &top);
      }
      if (!found) continue;
      const float beat = 1.4f + Noise(i, 181), t = time_ / beat + 7 * Noise(i, 182);
      const uint32_t turn = (uint32_t)std::floor(t);
      auto hop = [&](uint32_t n, float *hx, float *hy) { *hx = x + 20 * (Noise(i + 1400, n / 2 * 2) - 0.5f), *hy = y + 14 * (Noise(i + 1400, n / 2 * 2 + 1) - 0.5f); };
      float x0, y0, x1, y1;
      hop(turn, &x0, &y0), hop(turn + 1, &x1, &y1);
      const float part = std::min((t - turn) * beat / 0.28f, 1.0f);
      float bx = x0 + (x1 - x0) * part, by = y0 + (y1 - y0) * part, h = x1 != x0 ? 3.5f * std::sin(part * 3.1416f) : 0;
      const float fx = bx - link_.x, fy = by - link_y_, far = std::sqrt(fx * fx + fy * fy), flee = std::min(std::max((62 - far) / 40, 0.0f), 1.0f);
      bool flip = x1 < x0 || (x1 == x0 && (turn / 2 + i) % 2);
      if (flee > 0) {
        const float s = flee * flee * (3 - 2 * flee), way = fx < 0 ? -1.0f : 1.0f;
        bx += way * 46 * s + 9 * s * std::sin(time_ * 1.9f + i), by += 5 * s * std::sin(time_ * 1.5f + i * 2), h += 52 * s + 2 * s * std::sin(time_ * 5 + i), flip = way < 0;
      }
      const Vec3 g = Spot(bx, by, 0.6f);
      const float ground = g.y / kStretch - 0.6f;
      const Vec3 p{ bx, (ground + h) * kStretch + 3, g.z };
      Box(solid_, g, -3, 0, 3, 1, { 0.02f, 0.08f, 0.03f }, 0.4f * strength_);
      const bool pecks = (turn + i) % 3 == 0 && std::fmod(time_ * 3.0f + i, 1.0f) < 0.5f;
      draw(p, i, flee > 0.02f, flip, flee > 0.02f ? (int)(time_ * 13 + i) & 1 : pecks, strength_);
    }
    for (int i = 0; i < 5; i++) {
      const float period = 15 + 7 * Noise(i, 191), t = time_ / period + Noise(i, 192);
      const uint32_t turn = (uint32_t)std::floor(t);
      const bool back = Noise(i, turn + 193) < 0.5f;
      const float part = (t - turn) * period / 7;  // seven seconds across, then a break
      if (part > 1) continue;
      for (int k = 0; k < 2 + (i & 1); k++) {
        const float x = 1264 + (back ? -1 : 1) * (620 * (part - 0.5f) - 17 * k), y = 2700 + 230 * Noise(i, turn + 194) + 11 * k + 26 * std::sin(part * 4 + i);
        const float a = strength_ * std::min(std::max(Edge(x, y) / 24, 0.0f), 1.0f);
        const float g = terrain_->GroundAt(x, y);
        const Vec3 p{ x, Up(g, 78 + 4 * std::sin(time_ * 2 + k * 2 + i)), y + g };
        Box(solid_, Spot(x, y, 0.6f), -3, 0, 3, 1, { 0.02f, 0.08f, 0.03f }, 0.25f * a);
        const bool glides = std::sin(time_ * 1.6f + k + i * 2) > 0.6f;
        draw(p, i + k * (i & 2), true, back, glides ? 1 : (int)(time_ * 11 + k * 0.7f) & 1, a);
      }
    }
  }

  // What is left of the melody: notes and sparks of light rise from the stump where the boy used to play.
  void Music() {
    static const char *const kNotes[3][8] = { { "...Hh..", "...H.h.", "...H.h.", "...H...", ".HHH...", "HHHH...", ".HH....", "......." }, { "..HHHHH", "..H...H", "..H...H", "..H...H", ".HH..HH", "HHH.HHH", ".H...H.", "......." }, { "...H...", "...H...", "...H...", "...H...", ".HHH...", "HHHH...", ".HH....", "......." } };
    static const Tint kTints[4] = { { 1.0f, 0.75f, 0.25f }, { 0.35f, 0.85f, 1.0f }, { 1.0f, 0.50f, 0.75f }, { 0.55f, 1.0f, 0.45f } };
    const float cx = 1264, cy = 2800;
    if (std::fabs(cx - at_.x) > 420 || std::fabs(cy - at_.z) > 420) return;
    for (int i = 0; i < 9; i++) {
      const float kLife = 6.3f, t = time_ / kLife + i / 9.0f;
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, angle = 6.28f * Noise(i, turn + 201) + 2.2f * part, r = 5 + 38 * part;
      const float g = terrain_->GroundAt(cx, cy + 12), y = cy + 0.6f * r * std::sin(angle);
      const Vec3 p{ cx + r * std::cos(angle), Up(g, 14 + 58 * part + 2.5f * std::sin(time_ * 2.6f + i * 2)), y + g };
      const float a = strength_ * std::min(part * 7, 1.0f) * std::min((1 - part) * 2.5f, 1.0f);
      const Tint c = kTints[(turn + i) & 3];
      Shine(light_, p, 9, c, 0.28f * a);
      Picture(p, kNotes[(turn * 5 + i) % 3], 8, false, a, [&](char k) { const float d = k == 'h' ? 0.75f : 1; return Tint{ (0.35f + 0.65f * c.r) * d, (0.35f + 0.65f * c.g) * d, (0.35f + 0.65f * c.b) * d }; });
    }
    middle_ = { cx, 0, cy + 4 };
    Sparks();
  }

  // Around the pedestal of the sword light rises slowly.
  void Sparks() {
    const Tint core{ 1.0f * glow_, 0.78f * glow_, 0.30f * glow_ }, ring{ 0.85f, 0.50f, 0.08f };
    for (int i = 0; i < 30; i++) {
      const float period = 4 + 4 * Noise(i, 41), t = time_ / period + Noise(i, 42);
      const uint32_t turn = (uint32_t)std::floor(t);
      const float part = t - turn, r = 58 * Noise(i, turn * 3 + 43), angle = 6.28f * Noise(i, turn * 3 + 44) + 0.4f * part;
      const float x = middle_.x + r * std::cos(angle), y = middle_.z + 0.75f * r * std::sin(angle);
      const Vec3 p = Spot(x, y, 2 + 52 * part);
      const float a = strength_ * std::min(std::min(part, 1 - part) * 4, 1.0f) * (0.6f + 0.4f * std::sin(time_ * 5 + i * 3));
      Disc(light_, p, 2, ring, 0.25f * a), Box(light_, p, 0, 0, 1, 1, core, a);
      if (i % 3 == 0) Box(light_, p, -1, 0, 2, 1, core, 0.6f * a), Box(light_, p, 0, -1, 1, 2, core, 0.6f * a);
    }
  }

  // A wide soft shine around each of the three pendants, and sparks that rise from them.
  void Pendants(const Hd2dScene &s) {
    static const Tint kGlow[3] = { { 1.0f, 0.10f, 0.08f }, { 0.12f, 0.28f, 1.0f }, { 0.10f, 0.95f, 0.22f } };
    for (int i = 0; i < 3; i++) {
      const float power = s.pendants[i].power;
      if (power <= 0) continue;
      const Vec3 p = Nearer({ s.pendants[i].x, 9 * kStretch, s.pendants[i].y + 9 }, 10);
      const float half = 60, c[4] = { kGlow[i].r * power, kGlow[i].g * power, kGlow[i].b * power, half / 100 };
      for (int k : { 0, 1, 2, 0, 2, 3 }) {
        const float x = k == 1 || k == 2 ? half : -half, y = k > 1 ? half : -half;
        Push(faces_, { p.x + x, p.y + y * std::cos(g_pitch), p.z - y * std::sin(g_pitch) }, x, y, c);
      }
      for (int k = 0; k < 9; k++) {
        const float t = time_ * (0.45f + 0.03f * k) + k * 0.37f + i * 0.21f, age = t - std::floor(t);
        const uint32_t own = (uint32_t)(std::floor(t) * 13 + k * 101 + i * 977);
        const Vec3 q{ p.x + (Noise(own, 1) - 0.5f) * 30, p.y + (age * 34 - 10) * kStretch, p.z + (Noise(own, 2) - 0.5f) * 8 };
        Box(light_, q, 0, 0, 1, 1, { kGlow[i].r * glow_, kGlow[i].g * glow_, kGlow[i].b * glow_ }, strength_ * std::min(power, 1.0f) * (1 - age));
      }
    }
    if (faces_.empty()) return;
    sheet_->Use(), sheet_->Set("uKind", 5.0f), sheet_->Set("uStrength", strength_);
    glDisable(GL_DEPTH_TEST), glBlendFunc(GL_SRC_ALPHA, GL_ONE), Flush(faces_), glEnable(GL_DEPTH_TEST);
  }

  void Fairies() {
    static const char *const kLook[2][6] = { { "W.....W", "WW...WW", ".WWHWW.", "..WBW..", "...B...", "...B..." }, { ".......", "...H...", ".WWBWW.", "WWWBWWW", "WW.B.WW", "......." } };
    const Tint glow[3] = { { 0.85f, 0.35f, 0.60f }, { 0.30f, 0.60f, 0.95f }, { 0.75f, 0.75f, 0.25f } };
    for (int i = 0; i < 3; i++) {
      auto where = [&](float t) {
        const float x = middle_.x + (46 + 10 * i) * std::sin(t * (0.42f + 0.07f * i) + i * 2.1f) + 7 * std::sin(t * 1.7f + i);
        const float y = middle_.z + (32 + 8 * i) * std::cos(t * (0.36f + 0.05f * i) + i * 2.6f);
        return Vec3{ x, (30 + 6 * std::sin(t * 1.5f + i * 2)) * kStretch, y + 6 };  // steadily, whatever lies below
      };
      for (int k = 1; k < 7; k++) {  // dust that sinks behind them
        const float then = (std::floor(time_ / 0.16f) - k + 1) * 0.16f, old = time_ - then;
        Vec3 p = where(then);
        p.y -= 7 * old * old + 2 * old, p.x += 2.5f * Noise(i, (uint32_t)(then * 25)) - 1.2f;
        Box(light_, p, 0, 0, 1, 1, { glow[i].r * glow_, glow[i].g * glow_, glow[i].b * glow_ }, strength_ * std::max(1 - old, 0.0f));
      }
      const Vec3 p = where(time_);
      Shine(light_, p, 11, glow[i], 0.36f * strength_);
      const char *const *look = kLook[(int)(time_ * 11 + i) & 1];
      for (int r = 0; r < 6; r++)
        for (int c = 0; c < 7; c++) {
          const char k = look[r][c];
          if (k == '.') continue;
          const Tint t = k == 'W' ? Tint{ 0.72f, 0.90f, 1.0f } : k == 'H' ? Tint{ 1.0f, 0.80f, 0.35f } : Tint{ 0.5f + 0.5f * glow[i].r, 0.4f + 0.5f * glow[i].g, 0.4f + 0.5f * glow[i].b };
          Box(solid_, p, c - 3, 2 - r, c - 2, 3 - r, t, k == 'W' ? 0.75f * strength_ : strength_);
        }
    }
  }

  // In the spray of every waterfall stands a small rainbow. It is brighter at one time than at another.
  void Rainbows() {
    static const Tint kBands[6] = { { 1.0f, 0.10f, 0.08f }, { 1.0f, 0.38f, 0.05f }, { 1.0f, 0.90f, 0.12f }, { 0.12f, 0.80f, 0.16f }, { 0.10f, 0.50f, 1.0f }, { 0.45f, 0.14f, 0.85f } };
    std::vector<Terrain::Foot> feet(terrain_->feet());
    std::sort(feet.begin(), feet.end(), [](const Terrain::Foot &a, const Terrain::Foot &b) { return a.z != b.z ? a.z < b.z : a.x < b.x; });
    for (size_t i = 0, end; i < feet.size(); i = end) {
      for (end = i + 1; end < feet.size() && feet[end].z == feet[i].z && feet[end].x == feet[end - 1].x + 8;) end++;
      const float wide = (end - i) * 8.0f, x = feet[i].x + wide * 0.5f, y = feet[i].z + 5;
      if (wide < 48 || Edge(x, y) < 0 || std::fabs(x - at_.x) > 420 || std::fabs(y - at_.z) > 420) continue;
      const int r = std::min(std::max((int)(wide * 0.33f), 22), 44);
      const Vec3 p{ x, (feet[i].y + 1) * kStretch, y + feet[i].y };
      const float own = feet[i].x * 0.37f + feet[i].z, light = strength_ * (0.47f + 0.13f * std::sin(time_ * 0.5f + own));
      for (int v = 0; v < r; v++)
        for (int u = -r; u < r; u++) {
          const float far = std::sqrt((u + 0.5f) * (u + 0.5f) + (v + 0.5f) * (v + 0.5f));
          const int band = r - 1 - (int)std::floor(far);
          if (band < 0 || band > 5) continue;
          const float low = std::min((v + 1) / (0.45f * r), 1.0f);  // it comes out of the foam
          const float drift = 0.80f + 0.20f * std::sin(u * 0.19f - time_ * 1.3f + own) * std::sin(v * 0.23f + time_ * 0.9f);
          Box(solid_, p, u, v, u + 1, v + 1, kBands[band], light * std::floor(low * drift * 6 + 0.5f) / 6);
        }
    }
  }

  // They stand in the air over the water, then dart to another place.
  void Dragonflies(int count) {
    static const char *const kLook[2][7] = {
      { "....W...W...", "....WW.WW...", ".....WWWW...", "tstststbbbHe", ".....WWWW...", "....WW.WW...", "....W...W..." },
      { "............", "...WW.WW....", "....WWWWW...", "tstststbbbHe", "....WWWWW...", "...WW.WW....", "............" } };
    static const Tint kTints[4] = { { 0.95f, 0.16f, 0.06f }, { 0.08f, 0.85f, 0.62f }, { 1.0f, 0.62f, 0.05f }, { 0.45f, 0.85f, 0.10f } };
    const float left = rect_[0], top = rect_[1], wide = rect_[2] - left, high = rect_[3] - top;
    for (int i = 0; i < count; i++) {
      float hx = 0, hy = 0;
      bool found = false;
      for (int k = 0; k < 12 && !found; k++) {  // it lives over water that is wide enough
        hx = left + wide * Noise(i + 700, k * 2 + 1), hy = top + high * Noise(i + 700, k * 2 + 2);
        found = terrain_->WaterAt(hx, hy) && terrain_->WaterAt(hx - 20, hy) && terrain_->WaterAt(hx + 20, hy) && terrain_->WaterAt(hx, hy + 16) && terrain_->WaterAt(hx, hy - 16);
      }
      if (!found || std::fabs(hx - at_.x) > 330 || std::fabs(hy - at_.z) > 330) continue;
      const float period = 1.5f + 1.3f * Noise(i, 71), t = time_ / period + 9 * Noise(i, 72);
      const uint32_t turn = (uint32_t)std::floor(t);
      auto stop = [&](uint32_t n, float *x, float *y) {
        *x = hx + 104 * (Noise(i + 800, n * 2) - 0.5f), *y = hy + 76 * (Noise(i + 800, n * 2 + 1) - 0.5f);
        if (!terrain_->WaterAt(*x, *y)) *x = hx + 14 * (Noise(i + 800, n * 2) - 0.5f), *y = hy;
      };
      float x0, y0, x1, y1;
      stop(turn, &x0, &y0), stop(turn + 1, &x1, &y1);
      float part = std::min((t - turn) * period / 0.42f, 1.0f);
      const bool darts = part < 1;
      part = part * part * (3 - 2 * part);
      const float x = x0 + (x1 - x0) * part + (darts ? 0 : 1.6f * std::sin(time_ * 2.3f + i)), y = y0 + (y1 - y0) * part;
      const float h = 13 + 7 * Noise(i, 73) + 1.8f * std::sin(time_ * 3.1f + i * 1.7f), own = Edge(x, y);
      const float a = strength_ * std::min(std::max(own / 16, 0.0f), 1.0f);
      const Vec3 p = Spot(x, y, h), g = Spot(x, y, 0.6f);
      Box(solid_, g, -5, 0, 5, 1, { 0.01f, 0.03f, 0.10f }, 0.42f * a);
      const bool flip = x1 < x0;
      const char *const *look = kLook[(int)(time_ * 22 + i) & 1];
      const Tint c = kTints[i & 3];
      for (int r = 0; r < 7; r++)
        for (int k = 0; k < 12; k++) {
          const char w = look[r][k];
          if (w == '.') continue;
          const float dark = w == 's' ? 0.18f : w == 't' ? 0.75f : 1;
          const Tint tint = w == 'W' ? Tint{ 0.80f, 0.93f, 1.0f } : w == 'e' ? Tint{ 0.02f, 0.02f, 0.03f } : Tint{ c.r * dark, c.g * dark, c.b * dark };
          const int u = flip ? 6 - k : k - 6;
          Box(solid_, p, u, 3 - r, u + 1, 4 - r, tint, w == 'W' ? (r == 2 || r == 4 ? 0.85f : 0.6f) * a : a);
        }
    }
  }

  Shader *dots_ = nullptr, *sheet_ = nullptr, *fine_ = nullptr;
  GLuint fine_tex_ = 0;
  Floats atlas_, fine_v_;
  GLuint vao_ = 0, vbo_ = 0;
  const Terrain *terrain_ = nullptr;
  int mood_ = 0;
  float leave_ = 1;  // how much is left of the old mood on the way to the next area
  bool grove_ = false;
  float cleared_ = 1;
  float strength_ = 0, full_ = 1, time_ = 0, glow_ = 1, rect_[4] = {};
  float home_[4] = {};  // the area he is in, rect_ is what is shown of the map
  float link_y_ = 0;  // his place on the map
  struct Fall { float x, y, at; };
  uint32_t devil_turn_ = 0xffffffff, weed_turn_ = 0xffffffff;
  float devil_x_ = -9999, devil_y_ = 0, weed_x_ = -9999, weed_y_ = 0;
  struct Frog { float x, y, wx, wy, at; int state; };  // where it sits, where it jumps to, since when; 0 sits, 1 jumps in, 2 is gone, 3 comes back, -1 none
  std::vector<Frog> frogs_;
  float frogs_of_ = 0;
  float lake_ = -84, lake_of_ = -1;  // how high the water of this area lies
  bool lit_ = false;        // the sky is bright from lightning
  uint32_t bolts_ = 0;
  float bolt_at_ = -99;
  std::vector<Fall> falls_;  // boulders that have just hit the ground
  Vec3 at_{}, link_{}, middle_{};
  Floats faces_, spots_, solid_, light_;
};
