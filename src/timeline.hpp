// Estado do mundo em função do tempo. Tudo aqui é função pura de t.
// Mundo: x para a direita, y para cima, z para a frente (metros). Eixo da pista em x = 0.
#pragma once
#include <initializer_list>
#include "math.hpp"

constexpr double DURATION = 48.0;
constexpr int FPS = 30;
constexpr float SIGNAL_LOST = 46.75f;
constexpr float GLITCH_START = 45.72f;
constexpr float CRACK_TIME = 36.05f;
constexpr float HAIL_START = 40.0f;
constexpr float CLOUD_BASE = 540.f;
constexpr float POLE_X = 8.6f, POLE_STEP = 44.f;

struct Key { float t, v; };
inline float curve(float t, std::initializer_list<Key> k) {  // smoothstep entre chaves
    auto a = k.begin();
    if (t <= a->t) return a->v;
    for (auto b = a + 1; b != k.end(); a = b++)
        if (t < b->t) return mix(a->v, b->v, smooth(a->t, b->t, t));
    return a->v;
}
inline float spline(float t, std::initializer_list<Key> k) {  // Hermite com tangentes finitas
    const Key* p = k.begin();
    int n = int(k.size());
    if (t <= p[0].t) return p[0].v;
    if (t >= p[n - 1].t) return p[n - 1].v;
    int i = 0;
    while (t >= p[i + 1].t) i++;
    auto tan = [&](int j) {
        int a = std::max(j - 1, 0), b = std::min(j + 1, n - 1);
        return (p[b].v - p[a].v) / (p[b].t - p[a].t);
    };
    float h = p[i + 1].t - p[i].t, s = (t - p[i].t) / h, s2 = s * s, s3 = s2 * s;
    return p[i].v * (2 * s3 - 3 * s2 + 1) + tan(i) * h * (s3 - 2 * s2 + s) + p[i + 1].v * (3 * s2 - 2 * s3) +
           tan(i + 1) * h * (s3 - s2);
}

// ---------------- carro ----------------
inline float speedKmh(float t) {
    float v = curve(t, {{0, 91}, {15, 92}, {17, 88}, {20, 84}, {24, 62}, {29.5f, 59}, {36.4f, 0}});
    return t < 29 ? v + .8f * noise1(t * .6f, 77) : v;
}
float carZ(float t);  // integral pré-tabelada da velocidade (main.cpp)

// ---------------- clima ----------------
inline float rainAmount(float t) {
    float gust = .86f + .14f * noise1(t * .9f, 5);
    return gust * curve(t, {{0, .10f}, {8, .15f}, {13, .24f}, {17, .38f}, {21, .85f}, {30, 1.f}, {38, .8f}, {41, .5f}, {47, .55f}});
}
inline float hailAmount(float t) { return curve(t, {{HAIL_START - .5f, 0}, {42, .7f}, {44, 1}, {47, 1}}); }
inline float windX(float t) {  // vento lateral, m/s
    return curve(t, {{0, -1}, {10, -3}, {18, -7}, {24, -11}, {31, -17}, {34.5f, -24}, {37, 20}, {41, 11}, {48, 7}}) *
           (1 + .35f * noise1(t * 1.3f, 9));
}
inline float gloom(float t) { return curve(t, {{0, 1}, {10, .92f}, {18, .78f}, {28, .60f}, {35, .50f}, {41, .50f}, {47, .42f}}); }

// ---------------- limpadores ----------------
inline float wiperPhase(float t) {
    if (t < 11.6f) return 0;
    if (t < 12.9f) return (t - 11.6f) / 1.3f;
    if (t < 17.6f) return 1;
    if (t < 26.f) return 1 + (t - 17.6f) / 1.2f;
    return 8 + (t - 26.f) / .84f;
}
inline float wiperAngle(float t) {  // 0 = repouso, 1 = fim de curso
    float x = fract(wiperPhase(t));
    return .5f - .5f * std::cos(TAU * x);
}
inline bool wiperOn(float t) { float p = wiperPhase(t); return p > 0 && p != 1.f; }

// ---------------- tornado ----------------
struct Tornado {
    float x, z;      // base
    float H;         // altura em que encontra a nuvem
    float tip;       // altura da ponta do funil (desce até 0)
    float rg;        // raio junto ao solo
    float cond;      // condensação: 0 = fiapos, 1 = denso
    float dust;      // nuvem de detritos
    float wall;      // rebaixamento da wall cloud
    float t;
    vec2 axis(float y) const {
        float k = y / H;
        float A = 16 + 10 * sat((t - 40) / 6);
        float sx = std::sin(k * 5.1f - t * .75f) * A * k + std::sin(k * 9.3f + t * 1.25f) * 5 * k;
        float sz = std::cos(k * 4.3f - t * .62f) * A * k;
        return {x + 95 * k * k + 26 * k + sx, z + sz + 40 * k};
    }
    float radius(float y) const {
        float k = sat(y / H);
        float r = rg * (.72f + .95f * k + 2.6f * k * k * k * k);
        r *= 1 + .09f * std::sin(y * .045f - t * 2.3f) + .06f * std::sin(y * .11f + t * 3.7f);
        if (tip > 0) r *= std::sqrt(sat((y - tip) / 170));
        return r;
    }
};
inline Tornado tornadoAt(float t) {
    Tornado o;
    o.t = t;
    o.x = spline(t, {{0, -420}, {8, -410}, {18, -300}, {24, -215}, {30, -118}, {34.8f, 6}, {38, 78}, {42, 130}, {48, 175}});
    o.z = spline(t, {{0, 1880}, {8, 1840}, {18, 1540}, {24, 1235}, {30, 1050}, {34.8f, 968}, {38, 985}, {42, 1075}, {48, 1210}});
    o.H = CLOUD_BASE;
    o.tip = curve(t, {{8.6f, CLOUD_BASE + 60}, {12, 330}, {14, 265}, {18.6f, 0}});
    o.rg = curve(t, {{8, 11}, {14, 15}, {19, 25}, {25, 40}, {31, 47}, {38, 46}, {43, 33}, {48, 22}});
    o.cond = curve(t, {{8, .15f}, {13, .5f}, {19, .9f}, {24, 1}});
    o.dust = curve(t, {{15.5f, 0}, {19, .45f}, {23, .85f}, {30, 1.05f}, {38, 1}, {48, .75f}});
    o.wall = curve(t, {{3, 0}, {9, .55f}, {15, 1}});
    return o;
}

// ---------------- relâmpagos ----------------
struct Bolt { float t; bool ground; float x, z; uint32_t seed; float power; int strikes; };
inline const std::vector<Bolt>& bolts() {  // posições absolutas no mundo
    static const std::vector<Bolt> b = {
        {2.7f, false, 900, 3300, 11, .7f, 2},   {6.2f, false, -500, 2900, 12, .9f, 3},
        {10.4f, true, 640, 3350, 13, 1.f, 3},   {13.3f, false, -420, 2150, 14, 1.f, 3},
        {15.9f, true, -1250, 2700, 15, 1.f, 4}, {19.1f, false, 300, 1900, 16, 1.f, 2},
        {21.7f, true, 520, 1950, 17, 1.1f, 3},  {24.6f, false, -300, 1500, 18, 1.f, 3},
        {27.2f, true, -560, 1700, 19, 1.1f, 4}, {30.2f, false, 250, 1500, 20, .8f, 2},
        {32.7f, true, 330, 1480, 21, 1.1f, 3},  {37.6f, true, -330, 1500, 22, 1.2f, 4},
        {39.4f, false, 100, 1300, 23, .9f, 2},  {41.5f, true, -210, 1250, 24, 1.2f, 3},
        {43.6f, false, 200, 1250, 25, 1.f, 3},  {45.42f, true, -21, 792, 26, 3.0f, 3},
    };
    return b;
}
inline float boltEnvelope(const Bolt& b, float t) {
    float dt = t - b.t, e = 0, tk = 0;
    if (dt < -.001f || dt > 1.2f) return 0;
    for (int k = 0; k < b.strikes; k++) {
        float d = dt - tk;
        if (d >= 0) e += (.65f + .5f * hash1(b.seed, k, 1)) * (std::exp(-d / .034f) + .18f * std::exp(-d / .13f));
        tk += .045f + .055f * hash1(b.seed, k, 2);
    }
    return e * b.power;
}

// ---------------- rede elétrica ----------------
struct PowerFlash { float t; int pole; float dur; };
inline const std::vector<PowerFlash>& powerFlashes() {
    static const std::vector<PowerFlash> f = {
        {30.9f, 25, .30f}, {32.15f, 23, .45f}, {33.0f, 22, .55f}, {33.8f, 20, .35f}, {34.45f, 19, .5f}, {35.2f, 18, .8f}, {36.75f, 17, .6f}};
    return f;
}
inline float flashEnvelope(const PowerFlash& f, float t) {
    float d = t - f.t;
    if (d < 0 || d > f.dur + .25f) return 0;
    float buzz = .55f + .45f * noise1(t * 47, uint32_t(f.pole) + 40);
    return smooth(0, .03f, d) * (1 - smooth(f.dur * .6f, f.dur + .25f, d)) * buzz;
}
inline float poleZ(int i) { return 26 + i * POLE_STEP; }
inline float poleFallTime(int i) {  // sequência de queda; 1e9 = continua em pé
    switch (i) {
case 25: return 31.2f; case 24: return 32.0f; case 23: return 32.5f; case 22: return 33.2f;
        case 21: return 33.6f; case 20: return 34.0f; case 19: return 34.65f; case 18: return 35.35f; case 17: return 36.95f; default: return 1e9f;
    }
}
inline float poleTilt(int i, float t) {  // radianos
    float d = t - poleFallTime(i), fin = 1.05f + .45f * hash1(uint32_t(i), 88);
    if (d <= 0) return -.004f * windX(t) * .15f + .02f * (hash1(uint32_t(i), 5) - .5f);
    float a = fin * std::min(1.f, sqr(d / 1.15f));
    if (d > 1.15f) a -= .07f * std::exp(-(d - 1.15f) * 4) * std::fabs(std::sin((d - 1.15f) * 13));
    return a;
}

// ---------------- estado consolidado por quadro ----------------
struct Camera {
    vec3 pos, R, U, F;
    float f, cx, cy;
    vec3 ray(float px, float py) const { return normalize(R * ((px - cx) / f) + U * ((cy - py) / f) + F); }
    bool project(vec3 P, vec2& s, float& z) const {
        vec3 v = P - pos;
        z = dot(v, F);
        if (z < .15f) return false;
        s = {cx + f * dot(v, R) / z, cy - f * dot(v, U) / z};
        return true;
    }
};
struct Light { vec3 pos, col; float range2; bool cloud; };  // col já inclui a intensidade
struct FrameState {
    int frame, W, H;
    float S;  // escala em relação a 720p
    float t, speed, carZ, rain, hail, wind, gloom, vis;
    float flash;       // luz ambiente extra (relâmpagos e power flashes)
    float exposure;
    float shake;       // 0..1
    Camera cam;
    Tornado tor;
    std::vector<Light> lights;
};
FrameState makeFrame(int frame, int W, int H);
