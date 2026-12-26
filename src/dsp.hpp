// Blocos de síntese: filtro, ruído, faixa estéreo, impacto modal, reverberação e saída WAV.
#pragma once
#include <cstdio>
#include <string>
#include "math.hpp"

constexpr int SR = 48000;

struct Svf {  // filtro de estado variável (TPT)
    float a = 0, b = 0, lp = 0, bp = 0, hp = 0;
    void run(float x, float fc, float q) {
        float g = std::tan(PI * std::min(fc, 20000.f) / SR), k = 1 / q, h = 1 / (1 + g * (g + k));
        hp = (x - (g + k) * a - b) * h;
        bp = g * hp + a; a = g * hp + bp;
        lp = g * bp + b; b = g * bp + lp;
    }
};
struct White {
    uint32_t s;
    explicit White(uint32_t k) : s(hashu(k) | 1) {}
    float operator()() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(int32_t(s)) * (1.f / 2147483648.f); }
};
struct Track {
    std::vector<float> l, r;
    explicit Track(size_t n) : l(n), r(n) {}
    void add(size_t i, float v, float pan) {  // pan -1..1, potência constante
        if (i >= l.size()) return;
        float a = (pan + 1) * PI * .25f;
        l[i] += v * std::cos(a) * 1.414f; r[i] += v * std::sin(a) * 1.414f;
    }
};
// impacto modal: soma de senoides amortecidas + ruído de ataque
inline void hit(Track& T, float at, float amp, float pan, std::initializer_list<vec3> modes, float noiseAmt, float noiseDec, float noiseFc, uint32_t seed) {
    size_t i0 = size_t(at * SR);
    float mx = noiseDec * 6;
    for (vec3 m : modes) mx = std::max(mx, m.y * 6);
    White n(seed);
    Svf f;
    for (size_t k = 0; k < size_t(mx * SR); k++) {
        float t = float(k) / SR, s = 0;
        for (vec3 m : modes) s += m.z * std::sin(TAU * m.x * t) * std::exp(-t / m.y);
        f.run(n(), noiseFc, .7f);
        s += f.bp * noiseAmt * std::exp(-t / noiseDec);
        T.add(i0 + k, s * amp * std::min(1.f, t * 4000), pan);
    }
}

inline void reverb(Track& T, float wet) {  // Schroeder curto: interior do carro + campo aberto
    const int cb[4] = {2473, 3181, 3769, 4513}, ap[2] = {557, 179};
    for (int ch = 0; ch < 2; ch++) {
        std::vector<float>& x = ch ? T.r : T.l;
        std::vector<float> sum(x.size(), 0.f);
        for (int c : cb) {
            int L = c + ch * 37;
            std::vector<float> b(size_t(L), 0.f);
            float lp = 0;
            for (size_t i = 0; i < x.size(); i++) { float& q = b[i % size_t(L)]; float y = q; lp += (y - lp) * .32f; q = x[i] + lp * .80f; sum[i] += y * .25f; }
        }
        for (int L : ap) {
            std::vector<float> b(size_t(L), 0.f);
            size_t i = 0;
            for (float& v : sum) { float& q = b[i++ % size_t(L)]; float y = q - v * .5f; q = v + y * .5f; v = y; }
        }
        for (size_t i = 0; i < x.size(); i++) x[i] += sum[i] * wet;
    }
}

inline bool writeWav(const std::string& path, const Track& T, double from, double to) {
    const size_t N = T.l.size();
    // compressor/limitador estéreo com antecipação de 4 ms, como o ganho automático de uma câmera barata
    const size_t LA = SR / 250;
    std::vector<float> pk(N);
    for (size_t i = 0; i < N; i++) pk[i] = std::max(std::fabs(T.l[i]), std::fabs(T.r[i])) * 1.35f;
    float g = 1;
    std::vector<int16_t> pcm;
    size_t i0 = std::min(N, size_t(from * SR)), i1 = std::min(N, size_t(to * SR));
    pcm.reserve((i1 - i0) * 2);
    for (size_t i = 0; i < i1; i++) {
        float p = pk[std::min(N - 1, i + LA)], want = p > .55f ? (.55f + (p - .55f) * .22f) / p : 1.f;
        g += (want - g) * (want < g ? .02f : .00006f);
        if (i < i0) continue;
        auto q = [&](float v) { v *= 1.35f * g; return int16_t(32767 * .94f * std::tanh(v * 1.05f)); };
        pcm.push_back(q(T.l[i])); pcm.push_back(q(T.r[i]));
    }
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::perror(path.c_str()); return false; }
    uint32_t bytes = uint32_t(pcm.size() * 2);
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(SR); u32(SR * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    bool ok = std::fwrite(pcm.data(), 2, pcm.size(), f) == pcm.size();
    return std::fclose(f) == 0 && ok;
}
