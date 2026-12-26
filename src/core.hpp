// Núcleo independente de cena: imagens, threads, primitivas 2D, câmera, texto e curvas de animação.
#pragma once
#include <functional>
#include <initializer_list>
#include <string>
#include "math.hpp"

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

struct Image {
    int w = 0, h = 0;
    std::vector<vec3> d;
    void resize(int W, int H) { if (w != W || h != H) { w = W; h = H; d.assign(size_t(W) * H, vec3()); } }
    vec3& at(int x, int y) { return d[size_t(y) * w + x]; }
    const vec3& at(int x, int y) const { return d[size_t(y) * w + x]; }
    // amostra bilinear; (x,y) em pixels, centro do pixel em inteiro
    vec3 bil(float x, float y) const {
        x = clampf(x, 0, w - 1.001f); y = clampf(y, 0, h - 1.001f);
        int ix = int(x), iy = int(y);
        float fx = x - ix, fy = y - iy;
        const vec3* p = &d[size_t(iy) * w + ix];
        return mix(mix(p[0], p[1], fx), mix(p[w], p[w + 1], fx), fy);
    }
};
struct Plane {  // mapa escalar
    int w = 0, h = 0;
    std::vector<float> d;
    void resize(int W, int H) { if (w != W || h != H) { w = W; h = H; d.assign(size_t(W) * H, 0.f); } }
    float& at(int x, int y) { return d[size_t(y) * w + x]; }
    float at(int x, int y) const { return d[size_t(y) * w + x]; }
    float bil(float x, float y) const {
        x = clampf(x, 0, w - 1.001f); y = clampf(y, 0, h - 1.001f);
        int ix = int(x), iy = int(y);
        float fx = x - ix, fy = y - iy;
        const float* p = &d[size_t(iy) * w + ix];
        return mix(mix(p[0], p[1], fx), mix(p[w], p[w + 1], fx), fy);
    }
};

// ---- paralelismo: faixas de linhas distribuídas por contador atômico ----
void setThreads(int n);
void parallelRows(int n, int grain, const std::function<void(int, int)>& fn);

// ---- primitivas 2D anti-serrilhadas, desenhadas na ordem da lista ----
enum class PT : uint8_t { Capsule, Poly, Sprite, Puff, Glow };
struct Prim {
    PT type = PT::Capsule;
    bool add = false;       // aditivo (luz) em vez de "over"
    uint8_t n = 0;          // vértices (Poly)
    int16_t tex = 0;        // índice do sprite
    float z = 0;            // distância, para ordenar
    float a = 1;            // opacidade
    float p[12] = {};       // Capsule: x0 y0 r0 x1 y1 r1 | Poly: xy... | Sprite: xc ybase w h shear flip | Puff/Glow: x y rx ry seed
    vec3 c;
    vec3 c2;                // Sprite: cor das partes iluminadas
};
using PrimList = std::vector<Prim>;
void rasterize(Image& img, const PrimList& list, int yMin, int yMax);
void initSprites();
int spriteCount(int kind);              // 0 araucária, 1 araucária de bosque, 2 arbusto, 3 capim
int spriteIndex(int kind, int variant);

Prim capsule(vec2 a, float ra, vec2 b, float rb, vec3 c, float alpha, float z, bool add = false);
Prim glow(vec2 p, float r, vec3 c, float z);
Prim puff(vec2 p, float rx, float ry, vec3 c, float a, float seed, float z);

void downsample(const Image& in, Image& out, int div);
void blur(Image& img, float sigma);

// ---- texto em matriz de pontos 5x7 ----
int glyphRow(char c, int row);  // fonte 5x7: bits da linha
void blend(std::vector<uint8_t>& b, int W, int H, int x, int y, vec3 c, float a);
void text(std::vector<uint8_t>& b, int W, int H, float x, float y, float px, const std::string& s, vec3 col);
