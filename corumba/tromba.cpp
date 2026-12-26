// Tornado sobre o rio: funil volumétrico em contraluz, saia de água pulverizada e destroços em órbita.
#include "cena.hpp"

namespace {
struct Field {
    const Tornado& T;
    float hd, rd, ph[2], wph[2], off[2];
    Field(const Frame& f) : T(f.tor) {
        hd = (17 + 17 * T.spray) * sat(T.spray * 2.5f);
        rd = T.rg * 1.75f * (.65f + .5f * T.spray);
        const float P = 2.0f;  // duas fases com crossfade: gira sem esticar o ruído indefinidamente
        for (int i = 0; i < 2; i++) {
            float x = f.t / P + i * .5f, fr = fract(x);
            ph[i] = (fr - .5f) * P; wph[i] = 1 - std::fabs(fr * 2 - 1); off[i] = std::floor(x) * .317f + i * .5f;
        }
    }
    float swirl(float dx, float y, float dz, float w, float sc, bool bill, float up) const {
        float o = 0;
        for (int i = 0; i < 2; i++) {
            if (wph[i] < .02f) continue;
            float a = w * ph[i] + y * .024f, s = std::sin(a), c = std::cos(a);
            vec3 q((dx * c - dz * s) * sc + off[i], (y - up * ph[i]) * sc * .5f + off[i] * 1.7f, (dx * s + dz * c) * sc);
            o += wph[i] * (bill ? gBill(q) : gFbm(q));
        }
        return o;
    }
    struct S { float d = 0, wet = 0; };
    S density(vec3 p, bool hi) const {
        S o;
        if (p.y < 0) return o;
        vec2 ax = T.axis(p.y);
        float dx = p.x - ax.x, dz = p.z - ax.y, r = std::sqrt(dx * dx + dz * dz), R = T.radius(p.y);
        if (p.y > T.tip - 10 && R > .4f && r < R * 2.1f + 6) {
            float q = r / R, w = 3.0f / (.45f + q * q) * (15 / (T.rg + 5));
            float n = swirl(dx, p.y, dz, w, 1 / (R * 2.6f + 14), false, 16), fi = hi ? swirl(dx, p.y, dz, w * 1.15f, 1 / (R * .8f + 6), true, 22) - .5f : 0;
            float body = 1.02f + (n - .5f) * 1.35f + fi * .62f - q;
            o.d = sat((body - mix(.50f, 0, T.cond) * (1 - .6f * sat(p.y / CLOUD))) * (2.4f + 1.4f * T.cond)) * (.35f + .65f * T.cond);
            o.d = std::max(o.d, sat((n - .56f + .5f * fi) * 4) * sat(1.9f - q) * .20f * T.cond);
            if (T.tip > 3 && p.y < T.tip + 34) o.d *= smooth(T.tip - 10, T.tip + 34, p.y);
        }
        if (hd > 1 && p.y < hd * 1.8f) {
            float k = p.y / hd, Rd = rd * (.80f + .45f * std::sqrt(k) + .2f * k) * (1 + .12f * std::sin(std::atan2(dz, dx) * 3 + T.t * 2.1f));
            if (r < Rd * 1.8f) {
                float q = r / Rd, w = 1.5f / (.5f + q);
                float n = swirl(dx, p.y, dz, w, 1 / (T.rg * 2.6f + 8), true, 12), fi = hi ? swirl(dx, p.y, dz, w * 1.1f, 1 / (T.rg * .9f + 4), false, 15) - .5f : 0;
                float d = sat((1 + (n - .5f) * 1.9f + fi * 1.1f - q - .8f * k * k) * 2.4f) * (1 - .4f * sat(k)) * sat(T.spray * 1.1f) * smooth(1.8f, .6f, k);
                if (d > .001f) { o.wet = d / (o.d + d); o.d += d * (1 - o.d); }
            }
        }
        if (p.y > CLOUD - 30) o.d *= smooth(CLOUD + 60, CLOUD - 30, p.y);
        return o;
    }
    float gap(vec3 p) const {
        vec2 ax = T.axis(p.y);
        float r = std::hypot(p.x - ax.x, p.z - ax.y), g = r - (T.radius(p.y) * 2 + 5);
        return hd > 1 ? std::min(g, std::max(r - rd * 2.4f, p.y - hd * 1.8f)) : g;
    }
};
}  // namespace

void renderTornado(const Frame& f, Vol& v) {
    const int W = (f.W + 1) / 2, H = (f.H + 1) / 2;
    v.rgb.resize(W, H); v.tr.resize(W, H);
    const Field V(f);
    const Tornado& T = f.tor;
    const vec3 C = f.cam.pos, toSun{std::sin(SUN_AZ), .10f, std::cos(SUN_AZ)};
    parallelRows(H, 4, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                v.rgb.at(x, y) = vec3(); v.tr.at(x, y) = 1;
                if (f.t < 9) continue;
                vec3 d = f.cam.ray(x * 2 + .5f, y * 2 + .5f);
                float hz = std::hypot(d.x, d.z), sc = ((T.x + 25 - C.x) * d.x + (T.z + 10 - C.z) * d.z) / (hz * hz);
                float cx = C.x + d.x * sc - T.x - 25, cz = C.z + d.z * sc - T.z - 10, R = 150, m2 = cx * cx + cz * cz;
                if (m2 > R * R) continue;
                float half = std::sqrt(R * R - m2) / hz, s = std::max(sc - half, 5.f), end = sc + half;
                if (d.y > 0) end = std::min(end, (CLOUD + 60 - C.y) / d.y);
                if (d.y < 0) end = std::min(end, C.y / -d.y);
                float jit = hash1(uint32_t(x), uint32_t(y), uint32_t(f.n) + 9000), Tr = 1;
                vec3 acc;
                bool first = true;
                const vec3 hzc = horizonColor(f, std::atan2(d.x, d.z));
                for (int i = 0; i < 120 && s < end && Tr > .015f; i++) {
                    vec3 p = C + d * s;
                    float g = V.gap(p);
                    if (g > 3) { s += std::max(g * .8f, 2.5f); first = true; continue; }
                    float st = clampf(T.radius(p.y) * .15f, 1.4f, 6.f);
                    if (first) { s += st * jit; p = C + d * s; first = false; }
                    Field::S q = V.density(p, true);
                    if (q.d > .004f) {
                        float Rl = std::min(T.radius(p.y) * .6f + 3, 30.f), h = sat(p.y / CLOUD);
                        float o1 = V.density(p + toSun * Rl, false).d, o2 = V.density(p + toSun * (Rl * 2.4f), false).d;
                        float sh = std::exp(-(o1 * 1.5f + o2 * 1.3f));
                        float left = std::exp(-1.6f * V.density(p + vec3(-Rl, 0, 0), false).d);
                        vec3 lit = vec3(.034f, .040f, .050f) * (f.day * mix(1.2f, .6f, h)) + vec3(.12f, .085f, .075f) * (f.day * left * mix(1.f, .35f, h));
                        // contraluz: a borda e a água pulverizada acendem com a faixa do poente
                        lit += (mix(vec3(luma(hzc)), hzc, .60f) * mix(.20f, .42f, sat(q.wet)) + vec3(.05f, .03f, .02f) * f.strip) * (sh * mix(1.f, .30f, smooth(.05f, .35f, h)));
                        lit += vec3(.16f, .18f, .24f) * f.flash;
                        for (const Light& L : f.lights) {
                            vec3 w = L.pos - p;
                            float r2 = dot(w, w);
                            lit += L.col * (L.cloud ? .5f * std::exp(-std::sqrt(r2) / 420) / (1 + r2 / sqr(260.f)) : 1 / (1 + r2 / L.range2));
                        }
                        vec3 alb = mix(vec3(.34f, .33f, .33f), vec3(.86f, .84f, .82f), sat(q.wet));
                        vec3 c = alb * lit;
                        c = mix(c, hzc * mix(.42f, .06f, smooth(.02f, .20f, d.y)), .8f * (1 - std::exp(-std::max(0.f, s - 150) / 2600)));
                        float a = 1 - std::exp(-q.d * st * mix(.42f, .20f, sat(q.wet)));
                        acc += c * (a * Tr);
                        Tr *= 1 - a;
                    }
                    s += st;
                }
                v.rgb.at(x, y) = acc; v.tr.at(x, y) = Tr;
            }
    });
    // dissolve o grão do jitter
    static Image c2;
    static Plane t2;
    c2.resize(W, H); t2.resize(W, H);
    parallelRows(H, 8, [&](int y0, int y1) {
        static const float k[3] = {.25f, .5f, .25f};
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                vec3 c;
                float t = 0;
                for (int j = -1; j <= 1; j++)
                    for (int i = -1; i <= 1; i++) {
                        int X = std::clamp(x + i, 0, W - 1), Y = std::clamp(y + j, 0, H - 1);
                        float w = k[i + 1] * k[j + 1];
                        c += v.rgb.at(X, Y) * w; t += v.tr.at(X, Y) * w;
                    }
                c2.at(x, y) = c; t2.at(x, y) = t;
            }
    });
    std::swap(c2.d, v.rgb.d);
    std::swap(t2.d, v.tr.d);
}

void addOrbit(const Frame& f, PrimList& out, bool mirror) {
    const Tornado& T = f.tor;
    if (T.spray < .08f) return;
    // antes da ponte só há água, galhos e camalotes; depois entram concreto, tijolo e telha
    const float solid = smooth(T_ROOF, T_ARCH + 1, f.t) * (1 - .75f * smooth(40, 48, f.t));
    const int N = mirror ? 300 : 3000;
    for (int i = 0; i < N; i++) {
        float kind = hash1(i, 3), big = std::pow(hash1(i, 4), 26.f);
        if (hash1(i, 9) > mix(.30f, 1.f, solid) * T.spray) continue;
        float life = 3.5f + 4 * hash1(i, 5), k = fract(f.t / life + hash1(i, 6)), a0 = hash1(i, 1) * TAU, rr = std::pow(hash1(i, 2), 1.4f);
        float top = mix(14, 120, sqr(hash1(i, 7))) * (1 - .35f * big);
        auto pos = [&](float t) {
            float kk = k + (t - f.t) / life, y = top * std::sin(kk * PI), r = T.rg * (1.05f + 2.6f * rr) * (.75f + .5f * kk), a = a0 - 40 / (r * .5f + 9) * t;
            vec2 c = T.axis(y);
            return vec3(c.x + std::cos(a) * r, std::max(y, .1f), c.y + std::sin(a) * r);
        };
        vec3 A = pos(f.t), B = pos(f.t + .017f);
        vec3 PA = A, PB = B;
        if (mirror) { PA.y = -PA.y; PB.y = -PB.y; }
        vec2 a, b;
        float za, zb;
        if (!f.cam.project(PA, a, za) || !f.cam.project(PB, b, zb)) continue;
        float size = (.07f + .22f * hash1(i, 8) + (.5f + 1.7f * solid) * big) * f.cam.f / za;
        if (size < .10f) continue;
        vec3 alb = kind < .4f ? vec3(.10f, .13f, .06f) : kind < .7f ? vec3(.33f, .31f, .29f) : vec3(.34f, .15f, .10f);
        vec3 c = haze(f, shade(f, A, {0, .3f, -.95f}, alb), A);
        if (big > .12f && !mirror) {
            float an = f.t * (4 + 5 * hash1(i, 11)) + i, fl = .25f + .75f * std::fabs(std::sin(f.t * 6 + i));
            vec2 u{std::cos(an) * size, std::sin(an) * size}, w{-std::sin(an) * size * fl * .6f, std::cos(an) * size * fl * .6f};
            Prim p;
            p.type = PT::Poly; p.n = 4; p.z = za; p.c = c * (.7f + .8f * fl); p.a = .94f;
            vec2 q[4] = {a + u + w, a + u - w, a - u - w, a - u + w};
            for (int j = 0; j < 4; j++) { p.p[j * 2] = q[j].x; p.p[j * 2 + 1] = q[j].y; }
            out.push_back(p);
        } else out.push_back(capsule(a, size * .5f, b, size * .4f, c, .85f, za));
    }
}
