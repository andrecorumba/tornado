// Câmera de segurança: exposição automática, bloom, modo infravermelho, ruído, compressão, OSD e perda de vídeo.
#include <cstdio>
#include "cena.hpp"

namespace {
using Buf = std::vector<uint8_t>;
void osd(const Frame& f, Buf& b, bool lost) {
    const float S = f.S, px = 2.3f * S;
    const int W = f.W, H = f.H;
    const vec3 c(214, 218, 214);
    auto right = [&](float y, const std::string& s, vec3 k) { text(b, W, H, W - 24 * S - s.size() * 6 * px, y, px, s, k); };
    int sec = 18 * 3600 + 21 * 60 + 8 + int(std::min(f.t, LOST));
    char d[64];
    std::snprintf(d, sizeof d, "26/12/2026 %02d:%02d:%02d", sec / 3600, sec / 60 % 60, sec % 60);
    text(b, W, H, 24 * S, 22 * S, px, d, c);
    right(22 * S, "CAM 03 - PORTO GERAL", c);
    text(b, W, H, 24 * S, H - 40 * S, px, "CORUMBA-MS  RIO PARAGUAI", c);
    right(H - 40 * S, "SIMULACAO CGI", vec3(240, 200, 90));
    if (lost) return;
    if (f.ir) text(b, W, H, 24 * S, 46 * S, px, "IR", c);
    if (f.t > 27.5f && f.t < 44 && fract(f.t * 1.4f) < .6f) right(46 * S, "ALARME MOVIMENTO", vec3(236, 92, 70));
}
}  // namespace

void postProcess(const Frame& f, const Image& in, Buf& rgb) {
    const int W = f.W, H = f.H;
    const float S = f.S, ex = f.exposure;
    const uint32_t F = uint32_t(f.n);
    rgb.resize(size_t(W) * H * 3);
    if (f.t >= LOST) {
        float a = f.t - LOST;
        parallelRows(H, 16, [&](int y0, int y1) {
            for (int y = y0; y < y1; y++)
                for (int x = 0; x < W; x++) {
                    float v = 10 + (8 + 170 * std::exp(-a / .10f)) * hash1(uint32_t(x / 2) + uint32_t(y / 2) * 4096u, F, 6);
                    uint8_t* p = &rgb[(size_t(y) * W + x) * 3];
                    p[0] = uint8_t(v * .9f); p[1] = uint8_t(v * .95f); p[2] = uint8_t(std::min(v * 1.2f + 6, 255.f));
                }
        });
        const std::string s = "PERDA DE VIDEO";
        const float px = 6 * S;
        if (a > .15f) text(rgb, W, H, W * .5f - px * (s.size() * 6 - 1) * .5f, H * .46f, px, s, vec3(214, 220, 216));
        osd(f, rgb, true);
        return;
    }
    static Image q, wide;
    downsample(in, q, 4);
    for (vec3& c : q.d) { float k = smooth(.9f, 2.4f, luma(c) * ex); c *= k; float m = std::max({c.x, c.y, c.z}); if (m > 8) c *= 8 / m; }
    wide.resize(q.w, q.h);
    wide.d = q.d;
    blur(q, 2.4f * S + .2f);
    blur(wide, 13 * S);
    // troca do filtro IR: dois quadros cegos e um estouro
    float sw = 0;
    for (float t0 : {IR_ON, IR_OFF}) { float d = f.t - t0; if (d >= 0 && d < .5f) sw = std::max(sw, std::exp(-d / .14f)); }
    const bool ir = f.ir;
    parallelRows(H, 8, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++) {
            float band = 1 + .010f * std::sin(y / S * .05f + f.t * 8) + .007f * (hash1(uint32_t(y), F, 12) - .5f);
            for (int x = 0; x < W; x++) {
                float u = (x + .5f) / W * 2 - 1, v = (y + .5f) / H * 2 - 1, r2 = u * u + v * v * .5625f, k = .952f + .034f * r2, ca = .0011f * r2;
                auto sx = [&](float m) { return (u * m + 1) * .5f * W - .5f; };
                auto sy = [&](float m) { return (v * m + 1) * .5f * H - .5f; };
                vec3 c = in.bil(sx(k), sy(k));
                c.x = in.bil(sx(k + ca), sy(k + ca)).x; c.z = in.bil(sx(k - ca), sy(k - ca)).z;
                float bx = (sx(k) + .5f) / 4 - .5f, by = (sy(k) + .5f) / 4 - .5f;
                c += q.bil(bx, by) * .30f + wide.bil(bx, by) * .20f;
                if (ir) c = vec3(c.x * .50f + c.y * .34f + c.z * .30f) * 1.12f;
                c *= ex * band * (1 + 2.6f * sw) * (1 - .36f * smooth(.35f, 1.5f, r2));
                vec3 o{1 - std::exp(-1.3f * c.x), 1 - std::exp(-1.3f * c.y), 1 - std::exp(-1.3f * c.z)};
                o = mix(vec3(luma(o)), o, ir ? 0.f : 1.02f);
                auto gam = [](float a) { return std::pow(std::max(a, 0.f), 1 / 2.2f); };
                o = vec3(gam(o.x), gam(o.y), gam(o.z)) * .965f + vec3(.022f);
                float a = (ir ? .042f : .014f + .012f * (1 - f.day)) * (1.25f - sat(luma(o)));
                uint32_t id = uint32_t(x) + uint32_t(y) * 8192u, i2 = uint32_t(x / 2) + uint32_t(y / 2) * 8192u;
                float n = hash1(id, F, 1) + hash1(id, F, 2) - 1, n2 = ir ? 0 : hash1(i2, F, 3) - .5f, n3 = ir ? 0 : hash1(i2, F, 4) - .5f, dth = hash1(id, F, 5);
                o += vec3(n + n2 * .8f, n, n + n3 * .9f) * a;
                uint8_t* p = &rgb[(size_t(y) * W + x) * 3];
                p[0] = uint8_t(clampf(o.x * 255 + dth, 0, 255)); p[1] = uint8_t(clampf(o.y * 255 + dth, 0, 255)); p[2] = uint8_t(clampf(o.z * 255 + dth, 0, 255));
            }
        }
    });
    // falhas de transmissão: faixas deslocadas nos curtos e no fim
    float g = .9f * smooth(LOST - .9f, LOST, f.t);
    for (const Arc& a : arcs()) if (f.t > a.t && f.t < a.t + .16f) g = std::max(g, .35f);
    if (f.t > T_ARCH + 1.7f && f.t < T_ARCH + 1.9f) g = std::max(g, .30f);
    if (g > 0) {
        Buf src = rgb;
        const int bs = std::max(4, int(16 * S));
        for (int y = 0; y < H; y++) {
            uint32_t r = uint32_t(y / bs);
            if (hash1(r / 2, F / 2, 41) > g * .6f) continue;
            int dx = int((hash1(r / 2, F / 2, 42) - .5f) * 260 * g * S);
            for (int x = 0; x < W; x++) {
                int s = ((x + dx) % W + W) % W;
                if (hash1(uint32_t(x / bs / 3), r, F / 2) < g * .3f) s = s / bs * bs;
                for (int c = 0; c < 3; c++) rgb[(size_t(y) * W + x) * 3 + c] = src[(size_t(y) * W + s) * 3 + c];
            }
        }
    }
    osd(f, rgb, false);
}
