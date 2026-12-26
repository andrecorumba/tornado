// Tipos compartilhados do renderizador.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include "math.hpp"
#include "timeline.hpp"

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

// ---- etapas do quadro ----
struct VolLayer { Image rgb; Plane trans; int div = 2; };

vec3 hazeColor(const FrameState& fs, vec3 dir);
void renderSky(const FrameState& fs, Image& sky);
void addLightning(const FrameState& fs, PrimList& out);
void renderTornado(const FrameState& fs, VolLayer& vol);
void addTornadoDebris(const FrameState& fs, PrimList& out, bool mirror);
void renderScene(const FrameState& fs, Image& out);  // céu + tornado + chão + objetos + capô

class Windshield {
public:
    Windshield();
    ~Windshield();
    void step(const FrameState& fs);                               // simulação, 1/30 s, sequencial
    void apply(const FrameState& fs, const Image& in, Image& out);  // refração, limpadores, trinca
private:
    struct Impl;
    std::unique_ptr<Impl> p;
};

void postProcess(const FrameState& fs, const Image& in, std::vector<uint8_t>& rgb);
int glyphRow(char c, int row);  // fonte 5x7: bits da linha

void downsample(const Image& in, Image& out, int div);
void blur(Image& img, float sigma);

bool writeAudio(const std::string& path, double from, double to);
