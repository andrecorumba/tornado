// Corumbá-MS, porto: estado do mundo em função do tempo. Tudo aqui é função pura de t.
// Mundo em metros: x à direita, y para cima (y = 0 é o nível do rio), z para longe da câmera.
#pragma once
#include "../src/core.hpp"

constexpr double DURATION = 54.0;
constexpr int FPS = 30;
constexpr float CLOUD = 330.f, CAM_H = 9.f;
constexpr float SUN_AZ = -.13f;                       // o sol se põe atrás do arco, como na foto
constexpr float IR_ON = 38.2f, IR_OFF = 45.4f;        // sem luz no porto a câmera passa para infravermelho
constexpr float LOST = 52.6f;

// ---------------- clima e luz ----------------
inline float storm(float t) { return curve(t, {{0, 0}, {5, .10f}, {17, 1}, {42, 1}, {50, .72f}}); }
inline float dayl(float t) { return curve(t, {{0, 1}, {9, .86f}, {20, .56f}, {31, .40f}, {40, .27f}, {46, .36f}, {52, .40f}}); }
inline float strip(float t) { return curve(t, {{0, 1}, {12, .95f}, {24, .72f}, {31, .56f}, {40, .36f}, {46, .60f}, {52, .66f}}); }
inline float rainAt(float t) { return curve(t, {{14, 0}, {20, .22f}, {27, .5f}, {33, .9f}, {40, 1}, {44, .5f}, {49, .16f}}); }
inline float windAt(float t) {
    return curve(t, {{0, -1.5f}, {8, -3}, {16, -10}, {26, -17}, {33, -27}, {37, -24}, {39, 22}, {43, 17}, {52, 7}}) * (1 + .3f * noise1(t * 1.2f, 9));
}
inline float chop(float t) { return curve(t, {{0, .22f}, {9, .35f}, {17, .8f}, {30, 1.5f}, {39, 1.8f}, {52, .7f}}); }

// ---------------- tromba d'água / tornado ----------------
struct Tornado {
    float x, z, tip, rg, cond, spray, t;
    vec2 axis(float y) const {
        float k = y / CLOUD, A = 13;
        return {x + 46 * k * k + 14 * k + std::sin(k * 5.1f - t * .85f) * A * k + std::sin(k * 10.3f + t * 1.4f) * 4 * k,
                z + 24 * k + std::cos(k * 4.3f - t * .7f) * A * k};
    }
    float radius(float y) const {
        float k = sat(y / CLOUD), r = rg * (.70f + 1.05f * k + 3.0f * k * k * k * k);
        r *= 1 + .08f * std::sin(y * .085f - t * 2.6f) + .06f * std::sin(y * .21f + t * 4.1f);
        return tip > 0 ? r * std::sqrt(sat((y - tip) / 95)) : r;
    }
};
inline Tornado tornadoAt(float t) {
    Tornado o;
    o.t = t;
    o.x = spline(t, {{0, 520}, {10, 500}, {18, 350}, {25, 205}, {30.4f, 92}, {33, 48}, {35.6f, -22}, {38.6f, -108}, {42, -215}, {47, -330}, {54, -420}});
    o.z = spline(t, {{0, 1750}, {10, 1600}, {18, 1000}, {25, 560}, {30.4f, 316}, {33, 286}, {35.6f, 262}, {38.6f, 290}, {42, 420}, {47, 700}, {54, 960}});
    o.tip = curve(t, {{9, CLOUD + 40}, {13, 190}, {15, 150}, {19, 0}});
    o.rg = curve(t, {{9, 7}, {15, 10}, {20, 13}, {28, 16}, {35, 17}, {42, 14}, {47, 9}, {54, 5}});
    o.cond = curve(t, {{9, .2f}, {14, .55f}, {20, .95f}, {25, 1}, {44, 1}, {54, .72f}});
    o.spray = curve(t, {{17, 0}, {20.5f, .5f}, {26, .9f}, {31, 1.1f}, {38, 1.1f}, {44, .7f}, {52, .4f}});
    return o;
}

// ---------------- ponte de captação ----------------
// Eixo parametrizado por s (m): pilar 1 em s=0, pilar 2 em s=132, casa de bombas em torno de s=184.
constexpr vec3 BR_O{-75, 0, 235}, BR_U{.90914f, 0, .41648f}, BR_P{.41648f, 0, -.90914f};  // origem, direção, lado voltado à câmera
constexpr float SPAN = 132.f, HOUSE = 184.f;
inline float deckY(float s) {
    return spline(s, {{-150, 7.4f}, {-72, 7.8f}, {-56, 9.0f}, {-30, 14.4f}, {0, 21.0f}, {22, 24.6f}, {46, 26.0f}, {70, 26.2f}, {96, 25.6f}, {116, 23.8f}, {132, 20.6f}, {150, 14.6f}, {168, 9.2f}, {180, 8.3f}, {200, 8.3f}});
}
inline vec3 bridgeAt(float s, float y, float lat = 0) { return BR_O + BR_U * s + BR_P * lat + vec3(0, y, 0); }
constexpr float T_ROOF = 30.3f, T_WALLS = 31.1f, T_RAMP = 31.9f, T_ARCH = 33.1f, T_SLIP = 34.6f, T_PIER = 34.9f;

struct Splash { float t, x, z, m; };
const std::vector<Splash>& splashes();   // derivados da geometria do colapso (ponte.cpp)

// ---------------- eventos de luz ----------------
struct Bolt { float t; bool ground; float x, z; uint32_t seed; float power; int strikes; };
inline const std::vector<Bolt>& bolts() {
    static const std::vector<Bolt> b = {
        {7.2f, false, 700, 2600, 11, .7f, 2},   {11.6f, true, 860, 2500, 12, .9f, 3},   {14.8f, false, 250, 1500, 13, 1, 3},
        {18.3f, true, -420, 2100, 14, 1, 4},    {21.6f, false, 300, 1100, 15, .9f, 2},  {23.9f, true, 640, 1500, 16, 1.1f, 3},
        {27.4f, false, 60, 800, 17, 1, 3},      {29.1f, true, -260, 1250, 18, 1.1f, 4}, {32.2f, false, 160, 600, 19, .8f, 2},
        {35.4f, true, 330, 1000, 20, 1.1f, 3},  {39.3f, true, 120, 900, 21, 1.3f, 4},   {41.2f, false, -200, 700, 22, 1.2f, 3},
        {43.1f, true, 40, 640, 23, 1.5f, 4},    {46.9f, false, -420, 1300, 24, .8f, 3}, {50.2f, true, -90, 2300, 25, .9f, 3},
    };
    return b;
}
inline float boltEnv(const Bolt& b, float t) {
    float dt = t - b.t, e = 0, tk = 0;
    if (dt < -.001f || dt > 1.2f) return 0;
    for (int k = 0; k < b.strikes; k++) {
        float d = dt - tk;
        if (d >= 0) e += (.65f + .5f * hash1(b.seed, k, 1)) * (std::exp(-d / .034f) + .18f * std::exp(-d / .13f));
        tk += .045f + .055f * hash1(b.seed, k, 2);
    }
    return e * b.power;
}
struct Arc { float t, s, dur; };  // curto-circuitos na ponte
inline const std::vector<Arc>& arcs() {
    static const std::vector<Arc> a = {{30.55f, 186, .55f}, {31.35f, 178, .8f}, {33.12f, 66, .35f}};
    return a;
}
inline float arcEnv(const Arc& a, float t) {
    float d = t - a.t;
    if (d < 0 || d > a.dur + .25f) return 0;
    return smooth(0, .03f, d) * (1 - smooth(a.dur * .6f, a.dur + .25f, d)) * (.55f + .45f * noise1(t * 47, uint32_t(a.s)));
}
inline float lampsAt(float t) {  // iluminação da ponte: fotocélula liga no escuro, curto apaga
    if (t < 12.f || t > 31.35f) return 0;
    if (t < 13.6f) return hash1(uint32_t(t * 15), 4) < (t - 12) / 1.6f ? 1.f : .15f;
    if (t > 30.55f) return hash1(uint32_t(t * 30), 5) < .5f ? .9f : .08f;
    return 1;
}
inline bool irMode(float t) { return t >= IR_ON && t < IR_OFF; }

struct Light { vec3 pos, col; float range2; bool cloud; };
struct Frame {
    int n, W, H;
    float S, t, day, strip, storm, rain, wind, flash, exposure;
    bool ir;
    Camera cam;
    Tornado tor;
    std::vector<Light> lights;
};
Frame makeFrame(int n, int W, int H);

struct Vol { Image rgb; Plane tr; };

vec3 horizonColor(const Frame& f, float az);                 // cor da faixa clara junto ao horizonte
void renderSky(const Frame& f, Image& sky);
void addLightning(const Frame& f, PrimList& out);
void renderTornado(const Frame& f, Vol& v);
void addOrbit(const Frame& f, PrimList& out, bool mirror);
void addBridge(const Frame& f, PrimList& out, bool mirror);
void renderScene(const Frame& f, Image& out);
void lensDrops(const Frame& f, const Image& in, Image& out);
void postProcess(const Frame& f, const Image& in, std::vector<uint8_t>& rgb);
bool writeAudio(const std::string& path, double from, double to);

vec3 shade(const Frame& f, vec3 P, vec3 N, vec3 alb);        // iluminação de superfícies sólidas
vec3 haze(const Frame& f, vec3 c, vec3 P);
// caixa orientada: centro e três semieixos; recorta no nível do rio (e espelha, para o reflexo)
void addBox(const Frame& f, PrimList& out, vec3 c, vec3 a, vec3 b, vec3 d, vec3 alb, bool mirror, float zBias = 0);
void addBar(const Frame& f, PrimList& out, vec3 a, vec3 b, float r, vec3 alb, bool mirror, float zBias = 0);
