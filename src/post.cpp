// Câmera de dashcam: óptica, exposição, ruído, compressão, HUD, glitch e perda de sinal.
#include <cstdio>
#include <cstring>
#include "render.hpp"

namespace {
using Buf = std::vector<uint8_t>;
void hud(const FrameState& fs, Buf& b, bool lost) {
    const float S = fs.S, px = 2.45f * S;
    const int W = fs.W, H = fs.H;
    vec3 c(203, 208, 200);
    bool blink = fract(fs.t) < .55f;
    if (fs.t > GLITCH_START) blink = hash1(uint32_t(fs.t * 15), 3) < .5f;
    if (!lost && (fs.t < GLITCH_START || blink)) text(b, W, H, 41 * S, 24 * S, px, "REC", c);
    if (!lost && blink) {
        float cx = 104 * S, cy = 34.5f * S, r = 6.2f * S;
        for (int y = int(cy - r - 2); y <= int(cy + r + 2); y++)
            for (int x = int(cx - r - 2); x <= int(cx + r + 2); x++) blend(b, W, H, x, y, vec3(214, 38, 30), sat(r - std::hypot(x - cx, y - cy) + .5f) * .92f);
    }
    int sec = 17 * 3600 + 41 * 60 + 52 + int(std::min(fs.t, SIGNAL_LOST));
    char d[64];
    std::snprintf(d, sizeof d, "23/12/2026 %02d:%02d:%02d", sec / 3600, sec / 60 % 60, sec % 60);
    text(b, W, H, 17 * S, 678 * S, px, d, c);
    if (lost) std::snprintf(d, sizeof d, "--- KM/H");
    else std::snprintf(d, sizeof d, "%03d KM/H", int(fs.speed * 3.6f + .5f));
    text(b, W, H, 353 * S, 678 * S, px, d, c);
    text(b, W, H, W - 17 * S - 10 * 6 * px, 678 * S, px, "CPP-CAM 17", c);
}
void noSignal(const FrameState& fs, Buf& b) {
    const int W = fs.W, H = fs.H;
    float a = fs.t - SIGNAL_LOST;
    float burst = std::exp(-a / .13f), roll = fract(fs.t * .55f) * H;
    parallelRows(H, 16, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++) {
            float bar = std::exp(-sqr((y - roll) / (38 * fs.S))), ln = hash1(uint32_t(y), uint32_t(fs.frame), 5);
            for (int x = 0; x < W; x++) {
                float n = hash1(uint32_t(x / 2) + uint32_t(y / 2) * 4096u, uint32_t(fs.frame), 6);
                float v = 9 + 13 * n + 26 * bar * n + burst * 190 * n * (ln < .7f) + (y % 3 == 0 ? -4 : 0);
                float vg = 1 - .35f * (sqr(2.f * x / W - 1) + sqr(2.f * y / H - 1)) * .5f;
                uint8_t* p = &b[(size_t(y) * W + x) * 3];
                p[0] = uint8_t(clampf(v * vg * .88f, 0, 255)); p[1] = uint8_t(clampf(v * vg, 0, 255)); p[2] = uint8_t(clampf(v * vg * 1.12f + 5, 0, 255));
            }
        }
    });
    if (a > .16f) {
        std::string s = "NO SIGNAL";
        float px = 7 * fs.S, j = hash1(uint32_t(fs.frame), 9) < .12f ? (hash1(uint32_t(fs.frame), 10) - .5f) * 26 * fs.S : 0;
        text(b, W, H, W * .5f - px * (s.size() * 6 - 1) * .5f + j, H * .44f, px, s, vec3(214, 220, 216));
    }
    hud(fs, b, true);
}
void glitch(const FrameState& fs, Buf& b) {
    const int W = fs.W, H = fs.H;
    float g = smooth(GLITCH_START, SIGNAL_LOST, fs.t);
    // soluço breve logo após a trinca
    if (fs.t > CRACK_TIME + .03f && fs.t < CRACK_TIME + .17f) g = .28f;
    if (g <= 0) return;
    Buf src = b;
    uint32_t F = uint32_t(fs.frame), F2 = F / 2;
    int bs = std::max(4, int(16 * fs.S));
    for (int by = 0; by * bs < H; by++) {
        float rowJ = hash1(uint32_t(by / 2), F2, 41) < g * .55f ? (hash1(uint32_t(by / 2), F2, 42) - .5f) * 230 * g * fs.S : 0;
        for (int bx = 0; bx * bs < W; bx++) {
            uint32_t cl = hashu(uint32_t(bx / 5), uint32_t(by / 2), F2);
            int dx = int(rowJ), dy = 0, mode = 0;
            if (u01(cl) < g * .46f) { dx += int((u01(hashu(cl + 1)) - .5f) * 340 * fs.S); dy = int((u01(hashu(cl + 2)) - .5f) * 150 * fs.S); mode = int(u01(hashu(cl + 3)) * (fs.t < GLITCH_START ? 4 : 6)); }
            int rgbs = int(7 * g * fs.S + (mode == 1 ? 12 * fs.S : 0));
            for (int y = by * bs; y < std::min(H, by * bs + bs); y++)
                for (int x = bx * bs; x < std::min(W, bx * bs + bs); x++) {
                    int sx = x + dx, sy = y + dy;
                    if (mode == 2) { sx = sx / bs * bs + bs / 2; sy = sy / bs * bs + bs / 2; }  // DCT só com DC
                    if (mode == 3) sx = bx * bs + dx;                                          // arrasto horizontal
                    auto get = [&](int X, int c) { X = ((X % W) + W) % W; int Y = std::clamp(sy, 0, H - 1); return src[(size_t(Y) * W + X) * 3 + c]; };
                    uint8_t* p = &b[(size_t(y) * W + x) * 3];
                    p[0] = get(sx + rgbs, 0); p[1] = get(sx, 1); p[2] = get(sx - rgbs, 2);
                    if (mode == 4) { p[0] = uint8_t(p[0] * .45f); p[2] = uint8_t(std::min(255, p[2] + 24)); }
                    if (mode == 5) p[1] = uint8_t(std::min(255, p[1] + 22));
                }
        }
    }
}
}  // namespace

void postProcess(const FrameState& fs, const Image& in, std::vector<uint8_t>& rgb) {
    const int W = fs.W, H = fs.H;
    const float S = fs.S;
    rgb.resize(size_t(W) * H * 3);
    if (fs.t >= SIGNAL_LOST) { noSignal(fs, rgb); return; }
    // ---- bloom e smear vertical do sensor
    static Image q, wide, smear;
    downsample(in, q, 4);
    const float ex = fs.exposure;
    for (vec3& c : q.d) { float l = luma(c) * ex, k = smooth(.85f, 2.2f, l); c = c * k; float m = std::max({c.x, c.y, c.z}); if (m > 9) c *= 9 / m; }
    wide.resize(q.w, q.h);
    wide.d = q.d;
    smear.resize(q.w, q.h);
    std::vector<vec3> col(size_t(q.w));
    for (int y = 0; y < q.h; y++) for (int x = 0; x < q.w; x++) { vec3 c = q.at(x, y); if (luma(c) * ex > 2.4f) col[size_t(x)] += c * (1.f / q.h); }
    blur(q, 2.6f * S + .2f);
    blur(wide, 14 * S);
    for (int y = 0; y < q.h; y++) for (int x = 0; x < q.w; x++) smear.at(x, y) = col[size_t(x)];
    // ---- luz do relâmpago varrendo as linhas (rolling shutter)
    std::vector<float> rowGain(size_t(H), 1.f);
    {
        auto env = [&](float t) { float e = 0; for (const Bolt& b : bolts()) e += boltEnvelope(b, t) * (b.ground ? 1.f : .7f); for (const PowerFlash& f : powerFlashes()) e += flashEnvelope(f, t) * .5f; return e; };
        float e0 = env(fs.t);
        for (int y = 0; y < H; y++) {
            float e = env(fs.t + (float(y) / H - .5f) * .024f);
            rowGain[size_t(y)] = clampf((1 + .55f * e) / (1 + .55f * e0), .62f, 1.7f);
        }
    }
    const uint32_t F = uint32_t(fs.frame);
    parallelRows(H, 8, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++) {
            float band = 1 + .010f * std::sin(y / S * .045f + fs.t * 9) + .008f * (hash1(uint32_t(y), F, 12) - .5f);
            for (int x = 0; x < W; x++) {
                float u = (x + .5f) / W * 2 - 1, v = (y + .5f) / H * 2 - 1, r2 = (u * u * 1.0f + v * v * .5625f);
                float k = .955f + .045f * r2 / 1.0f * .64f;  // barril leve com folga de enquadramento
                float ca = .0016f * r2;
                auto sx = [&](float m) { return (u * m + 1) * .5f * W - .5f; };
                auto sy = [&](float m) { return (v * m + 1) * .5f * H - .5f; };
                vec3 c = in.bil(sx(k), sy(k));
                c.x = in.bil(sx(k + ca), sy(k + ca)).x;
                c.z = in.bil(sx(k - ca), sy(k - ca)).z;
                float bx = (sx(k) + .5f) / 4 - .5f, by = (sy(k) + .5f) / 4 - .5f;
                c += q.bil(bx, by) * .30f + wide.bil(bx, by) * .22f + smear.bil(bx, by) * vec3(.13f, .13f, .18f);
                c *= ex * rowGain[size_t(y)] * band;
                c *= 1 - .40f * smooth(.35f, 1.55f, r2);
                // curva de filme + gradação esverdeada
                vec3 o;
                o.x = 1 - std::exp(-1.30f * c.x); o.y = 1 - std::exp(-1.30f * c.y); o.z = 1 - std::exp(-1.30f * c.z);
                float l = luma(o);
                o = mix(vec3(l), o, .92f) * vec3(.975f, 1.015f, .965f);
                auto gam = [](float a) { return std::pow(std::max(a, 0.f), 1 / 2.2f); };
                o = {gam(o.x), gam(o.y), gam(o.z)};
                o = o * .972f + vec3(.018f, .022f, .021f);
                // ruído de sensor: maior nas sombras, com croma mais grosso
                float a = .017f * (1.25f - sat(luma(o))) * (1 + .7f * (1 - fs.gloom));
                float n = hash1(uint32_t(x) + uint32_t(y) * 8192u, F, 1) + hash1(uint32_t(x) + uint32_t(y) * 8192u, F, 2) - 1;
                float n2 = hash1(uint32_t(x / 2) + uint32_t(y / 2) * 8192u, F, 3) - .5f, n3 = hash1(uint32_t(x / 2) + uint32_t(y / 2) * 8192u, F, 4) - .5f;
                o += vec3(n + n2 * .8f, n, n + n3 * .9f) * a;
                uint8_t* p = &rgb[(size_t(y) * W + x) * 3];
                float dth = hash1(uint32_t(x) + uint32_t(y) * 8192u, F, 5);
                p[0] = uint8_t(clampf(o.x * 255 + dth, 0, 255)); p[1] = uint8_t(clampf(o.y * 255 + dth, 0, 255)); p[2] = uint8_t(clampf(o.z * 255 + dth, 0, 255));
            }
        }
    });
    // ---- blocagem leve nas sombras
    parallelRows((H + 7) / 8, 4, [&](int b0, int b1) {
        for (int by = b0; by < b1; by++)
            for (int bx = 0; bx < (W + 7) / 8; bx++) {
                int s[3] = {}, n = 0;
                for (int y = by * 8; y < std::min(H, by * 8 + 8); y++)
                    for (int x = bx * 8; x < std::min(W, bx * 8 + 8); x++, n++)
                        for (int c = 0; c < 3; c++) s[c] += rgb[(size_t(y) * W + x) * 3 + c];
                float m = (s[0] + s[1] + s[2]) / (3.f * n), k = .30f * smooth(70, 20, m);
                if (k < .01f) continue;
                for (int y = by * 8; y < std::min(H, by * 8 + 8); y++)
                    for (int x = bx * 8; x < std::min(W, bx * 8 + 8); x++)
                        for (int c = 0; c < 3; c++) { uint8_t& p = rgb[(size_t(y) * W + x) * 3 + c]; p = uint8_t(mix(p, float(s[c]) / n, k)); }
            }
    });
    hud(fs, rgb, false);
    glitch(fs, rgb);
}
