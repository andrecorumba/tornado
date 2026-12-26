// Para-brisa: gotas persistentes com refração, limpadores, embaçamento, granizo e trinca.
// Simulação em coordenadas de 1280x720, passo fixo de 1/30 s, uma única thread.
#include "render.hpp"

namespace {
constexpr float RW = 1280, RH = 720;
constexpr int TW = 640, TH = 360, ABINS = 720;

struct Drop { float x, y, r, vx, vy, trail; uint32_t id; float age; bool moving; };
struct Arm { float px, py, r0, r1, a0, a1; };  // pivô, alcance da palheta, ângulo de repouso e fim de curso
const Arm ARMS[2] = {{430, 792, 150, 700, 3.03f, 1.36f}, {1015, 800, 120, 560, 3.04f, 1.30f}};
float armAngle(const Arm& a, float k) { return mix(a.a0, a.a1, k); }

struct Crack { vec2 a, b; float t0, w; };
const vec2 HIT{845, 236};
}  // namespace

struct Windshield::Impl {
    std::vector<Drop> drops;
    Plane wet;                          // rastros d'água (persistente)
    std::vector<float> wiped[2];        // instante da última passagem por ângulo
    float prevK = 0;
    uint32_t nextId = 1;
    std::vector<Crack> cracks;
    struct Chip { float x, y, r, t; };
    std::vector<Chip> chips;
    Plane ang[2], rad[2];
    Plane field;
    Image s4, s4b;

    Impl() {
        wet.resize(TW, TH);
        for (auto& w : wiped) w.assign(ABINS, -100.f);
        drops.reserve(8000);
        // gotas já presentes no início
        Rng r(99);
        for (int i = 0; i < 300; i++) drops.push_back({r.u() * RW, r.u() * RH * .9f, .9f + 4.4f * std::pow(r.u(), 5.f), 0, 0, 0, nextId++, r.u() * 9, false});
        buildCracks();
        Rng q(717);
        for (int i = 0; i < 9; i++) chips.push_back({q.range(150, 1150), q.range(60, 520), q.range(3.f, 7.5f), q.range(HAIL_START + .6f, 45.5f)});
    }
    void buildCracks() {
        Rng r(4242);
        const int N = 15;
        std::vector<std::vector<vec2>> rays(N);
        for (int i = 0; i < N; i++) {
            float a = (i + r.range(-.32f, .32f)) * TAU / N, L = 70 + 340 * sqr(r.u()), t0 = CRACK_TIME;
            vec2 p = HIT;
            rays[i].push_back(p);
            int n = int(L / 11);
            for (int k = 0; k < n; k++) {
                a += r.gauss() * .085f;
                vec2 q = p + vec2{std::cos(a), std::sin(a)} * 11;
                float q01 = float(k) / n;
                // estalo inicial e, depois, avanço lento aos solavancos
                float t = q01 < .55f ? t0 + q01 * .06f : t0 + 1.2f + std::floor((q01 - .55f) * 9) * 1.7f + i * .21f;
                cracks.push_back({p, q, t, 1.25f * (1 - .7f * q01)});
                if (r.u() < .045f && k > 3) {
                    float a2 = a + (r.u() < .5f ? -1 : 1) * r.range(.35f, .8f);
                    vec2 b = q;
                    for (int m = 0; m < 9; m++) { a2 += r.gauss() * .1f; vec2 c = b + vec2{std::cos(a2), std::sin(a2)} * 10; cracks.push_back({b, c, t + .02f * m, .65f}); b = c; }
                }
                p = q;
                rays[i].push_back(p);
            }
        }
        for (int ring = 0; ring < 5; ring++) {
            float R = 9 + 13.f * ring + 5.f * ring * ring;
            for (int i = 0; i < N; i++) {
                if (r.u() < .12f + .11f * ring) continue;
                auto at = [&](int j) { auto& v = rays[size_t(j % N)]; float k = R * (1 + .16f * (hash1(j % N, ring) - .5f)) / 11; size_t q = std::min(size_t(k), v.size() - 2); return v[q] + (v[q + 1] - v[q]) * sat(k - q); };
                cracks.push_back({at(i), at(i + 1), CRACK_TIME + .02f, .9f - .1f * ring});
            }
        }
    }
    void stamp(float x, float y, float r, float v) {
        float sx = x * TW / RW, sy = y * TH / RH, sr = std::max(.7f, r * TW / RW);
        for (int j = std::max(0, int(sy - sr - 1)); j <= std::min(TH - 1, int(sy + sr + 1)); j++)
            for (int i = std::max(0, int(sx - sr - 1)); i <= std::min(TW - 1, int(sx + sr + 1)); i++) {
                float c = sat(sr + .5f - std::hypot(i - sx, j - sy));
                wet.at(i, j) = std::max(wet.at(i, j), v * c);
            }
    }

    void step(const FrameState& fs) {
        const float dt = 1.f / FPS;
        const float t = fs.t;
        const uint32_t F = uint32_t(fs.frame);
        // ---- novas gotas
        float rate = 60 * fs.rain * fs.rain + 5.5f * fs.rain + (fs.speed > 2 ? 4.f * fs.rain : 0);
        int n = int(rate) + (hash1(F, 3) < fract(rate));
        for (int i = 0; i < n; i++) {
            uint32_t h = hashu(F, uint32_t(i), 17);
            float r = .8f + 6.3f * std::pow(u01(hashu(h + 1)), 5.0f) * (.6f + .6f * fs.rain);
            drops.push_back({u01(h) * RW, u01(hashu(h + 2)) * RH, r, 0, 0, 0, nextId++, 0, false});
        }
        // ---- forças: gravidade, arrasto do ar e vento lateral
        float air = sqr(fs.speed / 25.3f);
        for (size_t i = 0; i < drops.size(); i++) {
            Drop& d = drops[i];
            d.age += dt;
            float ux = (d.x - RW * .5f) / (RW * .5f), uy = (d.y - RH * .95f) / RH;
            float gust = 1 + .5f * noise1(t * 2.5f + d.x * .004f, 33);
            float fx = air * ux * 1.5f * gust + fs.wind * .040f * gust + .5f * noise1(d.y * .035f + d.id * 1.7f, 34);
            float fy = 1.0f - air * (2.05f + uy * .3f) * gust;
            float mag = std::sqrt(fx * fx + fy * fy);
            float crit = 6.1f * (.75f + .6f * hash1(d.id, 7));
            bool go = d.r * std::sqrt(mag) > crit * (d.moving ? .62f : 1.f);
            if (go) {
                float stick = .35f + .65f * smooth(-.35f, .35f, noise1(t * 2.7f + d.id * 3.1f, 35));
                float vt = 11.5f * d.r * stick;
                float zig = noise1(d.y * .05f + d.x * .03f + d.id, 36) * .75f;
                float dx = fx / mag, dy = fy / mag;
                float tx = (dx - dy * zig) * vt * std::sqrt(mag), ty = (dy + dx * zig) * vt * std::sqrt(mag);
                d.vx += (tx - d.vx) * .22f; d.vy += (ty - d.vy) * .22f;
                float px = d.x, py = d.y;
                d.x += d.vx * dt; d.y += d.vy * dt;
                float dist = std::hypot(d.x - px, d.y - py);
                int ns = 1 + int(dist / 2);
                for (int s = 0; s <= ns; s++) stamp(mix(px, d.x, float(s) / ns), mix(py, d.y, float(s) / ns), d.r * .62f, 1.f);
                d.trail += dist;
                if (d.trail > d.r * (2.2f + 3.5f * hash1(d.id, F))) {  // microgotas no rastro
                    d.trail = 0;
                    float q = d.r * (.16f + .20f * hash1(d.id, F, 2));
                    d.r = std::cbrt(std::max(.1f, d.r * d.r * d.r - q * q * q * 2.4f));
                    if (q > .5f) drops.push_back({px + (hash1(d.id, F, 3) - .5f) * drops[i].r, py, q, 0, 0, 0, nextId++, 0, false});
                }
                drops[i].moving = true;
            } else { d.moving = false; d.vx *= .6f; d.vy *= .6f; }
        }
        merge();
        // ---- limpadores
        float k = wiperAngle(t);
        for (int w = 0; w < 2; w++) {
            const Arm& A = ARMS[w];
            float a0 = armAngle(A, prevK), a1 = armAngle(A, k), lo = std::min(a0, a1) - .004f, hi = std::max(a0, a1) + .004f;
            if (std::fabs(a1 - a0) < 1e-4f) continue;
            for (int b = 0; b < ABINS; b++) { float a = b * PI / ABINS; if (a >= lo && a <= hi) wiped[w][size_t(b)] = t; }
            for (Drop& d : drops) {
                float dx = d.x - A.px, dy = A.py - d.y, r = std::sqrt(dx * dx + dy * dy);
                if (r < A.r0 || r > A.r1) continue;
                float a = std::atan2(dy, dx);
                if (a >= lo && a <= hi) d.r = 0;
            }
            for (int j = 0; j < TH; j++)
                for (int i = 0; i < TW; i++) {
                    if (wet.at(i, j) <= 0) continue;
                    float dx = i * RW / TW - A.px, dy = A.py - j * RH / TH, r = std::sqrt(dx * dx + dy * dy);
                    if (r < A.r0 || r > A.r1) continue;
                    float a = std::atan2(dy, dx);
                    if (a >= lo && a <= hi) wet.at(i, j) = 0;
                }
        }
        prevK = k;
        // ---- limpeza: fora do vidro, evaporação das pequenas
        const float life = 16;
        std::erase_if(drops, [&](const Drop& d) {
            return d.r < .45f || d.x < -12 || d.x > RW + 12 || d.y < -12 || d.y > RH + 12 || (d.r < 3.2f && d.age > life * (.4f + .6f * hash1(d.id, 8)));
        });
        if (drops.size() > 5200) drops.erase(drops.begin(), drops.begin() + long(drops.size() - 5200));
        for (float& v : wet.d) v *= .945f;
    }
    void merge() {
        constexpr int C = 24, GW = int(RW) / C + 3, GH = int(RH) / C + 3;
        static std::vector<int> head(GW * GH), nxt;
        std::fill(head.begin(), head.end(), -1);
        nxt.assign(drops.size(), -1);
        auto cell = [&](float x, float y) { return std::clamp(int(y / C) + 1, 0, GH - 1) * GW + std::clamp(int(x / C) + 1, 0, GW - 1); };
        for (size_t i = 0; i < drops.size(); i++) { int c = cell(drops[i].x, drops[i].y); nxt[i] = head[c]; head[c] = int(i); }
        for (size_t i = 0; i < drops.size(); i++) {
            Drop& d = drops[i];
            if (d.r < 1.6f) continue;
            int c = cell(d.x, d.y);
            for (int oy = -1; oy <= 1; oy++)
                for (int ox = -1; ox <= 1; ox++) {
                    int q = c + oy * GW + ox;
                    if (q < 0 || q >= GW * GH) continue;
                    for (int j = head[q]; j >= 0; j = nxt[j]) {
                        Drop& e = drops[j];
                        if (size_t(j) == i || e.r <= 0 || e.r > d.r) continue;
                        if (sqr(d.x - e.x) + sqr(d.y - e.y) < sqr(d.r + e.r * .7f)) {
                            float m0 = d.r * d.r * d.r, m1 = e.r * e.r * e.r;
                            d.x = (d.x * m0 + e.x * m1) / (m0 + m1); d.y = (d.y * m0 + e.y * m1) / (m0 + m1);
                            d.r = std::min(15.f, std::cbrt(m0 + m1));
                            e.r = 0;
                        }
                    }
                }
        }
    }

    // campo implícito das gotas: soma de núcleos, isolinha comum -> fusões orgânicas
    void rasterField(const FrameState& fs) {
        const float S = fs.S;
        field.resize(fs.W, fs.H);
        parallelRows(fs.H, 16, [&](int y0, int y1) {
            std::fill(field.d.begin() + long(y0) * fs.W, field.d.begin() + long(y1) * fs.W, 0.f);
            for (const Drop& d : drops) {
                float R = d.r * 1.5f * S, st = 1, sp = std::hypot(d.vx, d.vy);
                float dx = 0, dy = 1;
                if (d.moving && sp > 12) { st = 1 + std::min(.75f, sp / 190); dx = d.vx / sp; dy = d.vy / sp; }
                float ext = R * st * 1.25f + 1, cx = d.x * S, cy = d.y * S;
                if (cy + ext < y0 || cy - ext >= y1) continue;
                float p1 = hash1(d.id, 1) * TAU, p2 = hash1(d.id, 2) * TAU, w1 = .16f * hash1(d.id, 3), w2 = .11f * hash1(d.id, 4);
                float sqx = 1 - .22f * hash1(d.id, 6);
                for (int y = std::max(y0, int(cy - ext)); y <= std::min(y1 - 1, int(cy + ext)); y++)
                    for (int x = std::max(0, int(cx - ext)); x <= std::min(fs.W - 1, int(cx + ext)); x++) {
                        float ox = x - cx, oy = y - cy;
                        float al = ox * dx + oy * dy, pe = -ox * dy + oy * dx;
                        // em movimento: cabeça cheia, cauda afilada
                        float tail = al < 0 ? 1 / st : 1.f;
                        float a = al * tail / R, b = pe / (R * sqx) * (al < 0 && st > 1 ? 1 + .6f * sat(-al / (R * st)) : 1);
                        float q = a * a + b * b;
                        if (R > 2.4f) { float an = std::atan2(b, a); q *= 1 + w1 * std::sin(2 * an + p1) + w2 * std::sin(3 * an + p2); }
                        if (q < 1) field.at(x, y) += sqr(1 - q);
                    }
            }
        });
    }
    void buildPolar(const FrameState& fs) {
        if (ang[0].w == fs.W && ang[0].h == fs.H) return;
        for (int w = 0; w < 2; w++) {
            ang[w].resize(fs.W, fs.H); rad[w].resize(fs.W, fs.H);
            for (int y = 0; y < fs.H; y++)
                for (int x = 0; x < fs.W; x++) {
                    float dx = x / fs.S - ARMS[w].px, dy = ARMS[w].py - y / fs.S;
                    ang[w].at(x, y) = std::atan2(dy, dx);
                    rad[w].at(x, y) = std::sqrt(dx * dx + dy * dy);
                }
        }
    }

    void apply(const FrameState& fs, const Image& in, Image& out) {
        const int W = fs.W, H = fs.H;
        const float S = fs.S, t = fs.t;
        out.resize(W, H);
        rasterField(fs);
        buildPolar(fs);
        downsample(in, s4, 4);
        blur(s4, 1.3f * S + .3f);
        s4b.resize(s4.w, s4.h);
        s4b.d = s4.d;
        blur(s4b, 7 * S + .5f);
        const float ISO = .309f;  // (1 - 1/1.5²)²
        const float fogAll = .06f + .34f * smooth(16, 30, t) - .12f * smooth(36, 44, t);
        const float kNow = wiperAngle(t);
        parallelRows(H, 8, [&](int y0, int y1) {
            for (int y = y0; y < y1; y++)
                for (int x = 0; x < W; x++) {
                    float X = x / S, Y = y / S, ox = 0, oy = 0, haze = 0;
                    // --- película deixada pela palheta
                    float film = 0, dirt = 0;
                    for (int w = 0; w < 2; w++) {
                        float a = ang[w].at(x, y), r = rad[w].at(x, y);
                        const Arm& A = ARMS[w];
                        if (r < A.r0 - 6 || r > A.r1 + 9) continue;
                        if (a > 0 && a < PI && r > A.r0 && r < A.r1) {
                            float tw = wiped[w][size_t(a * ABINS / PI) % ABINS];
                            float f = std::exp(-(t - tw) / .20f) * sat((r - A.r0) / 20);
                            float st = gFbm(r * .021f, a * .12f, .3f + w * .2f) - .5f, st2 = gBill(r * .09f, a * .10f, .6f) - .5f;
                            ox += f * (st * 24 + st2 * 3) * std::cos(a) * .55f; oy -= f * (st * 24 + st2 * 3) * std::sin(a) * .55f;
                            film = std::max(film, f * sat(.55f + st2 * 2.2f));
                        }
                        if (fs.rain > .15f && t > 13) {  // sujeira acumulada no fim do curso
                            float e = std::exp(-sqr((a - A.a1 + .012f) / .010f)) * (r > A.r0 && r < A.r1);
                            float e2 = std::exp(-sqr((r - A.r1 - 1) / 2.6f)) * (a > A.a1 && a < A.a0);
                            dirt = std::max(dirt, std::max(e, e2) * sat(gFbm(r * .03f, a * 2.2f, .9f) * 2.6f - .75f));
                        }
                    }
                    // --- rastros
                    float wx = X * TW / RW, wy = Y * TH / RH;
                    float w0 = wet.bil(wx, wy);
                    if (w0 > .01f) {
                        ox -= (wet.bil(wx + 1.2f, wy) - wet.bil(wx - 1.2f, wy)) * 13;
                        oy -= (wet.bil(wx, wy + 1.2f) - wet.bil(wx, wy - 1.2f)) * 13;
                    }
                    vec3 c = in.bil(x + ox * S, y + oy * S);
                    // --- embaçado: bordas do vidro e vapor; some onde a palheta passou
                    float bx = std::fabs(X / RW * 2 - 1), by = 1 - Y / RH;
                    float rim = smooth(.70f, 1.12f, bx + .16f * (gFbm(X * .0011f, Y * .0011f, .2f) - .5f) * 2) + smooth(.80f, 1.08f, by) * .55f;
                    haze = sat(rim * fogAll * 1.7f + fogAll * .10f) * sat(1 - w0 * 1.4f) + film * .55f;
                    haze = sat(haze);
                    if (haze > .004f) {
                        vec3 b1 = s4.bil((x + .5f) / 4 - .5f, (y + .5f) / 4 - .5f), b2 = s4b.bil((x + .5f) / 4 - .5f, (y + .5f) / 4 - .5f);
                        c = mix(c, mix(b1, b2, haze) * 1.02f + vec3(.012f) * fs.gloom, haze);
                    }
                    if (dirt > .01f) c = mix(c, s4b.bil(x / 4.f, y / 4.f) * .72f, dirt * .42f);
                    // --- gotas
                    float f = field.at(x, y);
                    if (f > ISO * .45f) {
                        int xm = std::max(0, x - 1), xp = std::min(W - 1, x + 1), ym = std::max(0, y - 1), yp = std::min(H - 1, y + 1);
                        float gx = field.at(xp, y) - field.at(xm, y), gy = field.at(x, yp) - field.at(x, ym);
                        float gl = std::sqrt(gx * gx + gy * gy) + 1e-6f, cov = sat((f - ISO) / std::max(gl * .5f, .02f) + .5f);
                        if (cov > 0) {
                            float e = 1 - sat((f - ISO) / (1 - ISO)), q = std::sqrt(e);
                            float nx = -gx / gl * q, ny = -gy / gl * q;  // posição normalizada na lente
                            // lente: imagem invertida e reduzida da cena
                            float K = 215 * (q * .55f + .75f * q * q * q);
                            float u = X - nx * K, v = Y - ny * K;
                            if (u < 0) u = -u;
                            if (u > RW) u = 2 * RW - u;
                            v = v < 0 ? -v : std::min(v, RH * .82f);
                            vec3 L = s4.bil((u * S + .5f) / 4 - .5f, (v * S + .5f) / 4 - .5f);
                            L = L * (1.06f - .80f * smooth(.60f, 1.02f, e));                       // borda escura (reflexão total)
                            L += s4b.bil(x / 4.f, H * .10f) * (.35f * std::pow(sat(ny * .9f + .1f), 3.f) * (1 - smooth(.8f, 1.f, e)));  // cáustica no lado oposto à luz
                            float sp = std::exp(-(sqr(nx + .34f) + sqr(ny + .46f)) / .030f);
                            L += (hazeColor(fs, vec3(-.35f, 0, 1)) * .75f + vec3(.9f, 1.f, 1.2f) * (fs.flash * .7f)) * sp;
                            c = mix(c, L, cov * .95f);
                        }
                        // sombra macia em volta
                        else c *= 1 - .10f * sat(f / ISO);
                    }
                    out.at(x, y) = c;
                }
        });
        PrimList pl;
        // ---- marcas de granizo e trinca
        for (const Chip& ch : chips) {
            if (t < ch.t) continue;
            Rng r(uint32_t(ch.x * 13));
            float age = t - ch.t;
            for (int i = 0; i < 9; i++) {
                float a = r.u() * TAU, l = ch.r * r.range(.6f, 2.0f);
                vec2 p{ch.x * S, ch.y * S};
                pl.push_back(capsule(p, .55f * S, p + vec2{std::cos(a), std::sin(a)} * (l * S), .25f * S, vec3(.42f, .47f, .44f) * fs.gloom + vec3(.6f) * fs.flash, .65f, 1));
            }
            pl.push_back(capsule({ch.x * S, ch.y * S}, ch.r * .28f * S, {ch.x * S + 1, ch.y * S}, ch.r * .28f * S, vec3(.02f), .7f, 1));
            if (age < .12f) pl.push_back(capsule({ch.x * S, ch.y * S}, ch.r * 1.6f * S, {ch.x * S, ch.y * S}, ch.r * 1.6f * S, vec3(.75f, .8f, .78f) * fs.gloom, .8f * (1 - age / .12f), 1));
        }
        if (t >= CRACK_TIME) {
            for (const Crack& k : cracks) {
                if (t < k.t0) continue;
                vec2 a = k.a * S, b = k.b * S, d = b - a;
                float l = std::max(length(d), .01f);
                vec2 n{-d.y / l * S, d.x / l * S};
                float gl = .30f + .70f * sqr(std::fabs(d.x * .80f - d.y * .60f) / l);  // brilho depende da orientação
                float fresh = 1 + 1.5f * std::exp(-(t - k.t0) * 6);
                vec3 lum = hazeColor(fs, vec3(-.3f, 0, 1)) * (.85f * gl * fresh) + vec3(1.f) * (fs.flash * gl);
                pl.push_back(capsule(a + n * (.9f * k.w), .8f * k.w * S, b + n * (.9f * k.w), .8f * k.w * S, vec3(.008f), .55f, 1));
                pl.push_back(capsule(a, .52f * k.w * S, b, .52f * k.w * S, lum, .80f, 1));
            }
            vec2 h = HIT * S;
            Rng r(5);
            for (int i = 0; i < 46; i++) {  // ponto de impacto pulverizado
                float a = r.u() * TAU, q = std::sqrt(r.u()) * 13 * S;
                vec2 p{h.x + std::cos(a) * q, h.y + std::sin(a) * q};
                pl.push_back(capsule(p, r.range(.6f, 1.9f) * S, p + vec2{r.gauss(), r.gauss()} * (3 * S), .5f * S, hazeColor(fs, vec3(-.3f, 0, 1)) * r.range(.15f, .9f) + vec3(.7f) * fs.flash, .75f, 1));
            }
        }
        // ---- braços dos limpadores (fora de foco)
        if (wiperOn(t)) {
            float kv = std::fabs(wiperAngle(t + .012f) - wiperAngle(t - .012f));
            for (int w = 0; w < 2; w++) {
                const Arm& A = ARMS[w];
                float travel = kv * 1.7f * A.r1;
                int ns = 1 + int(travel / 5);
                for (int s = 0; s < ns; s++) {
                    float a = armAngle(A, sat(kNow + kv * ((s + .5f) / ns - .5f)));
                    vec2 dir{std::cos(a), -std::sin(a)}, nn{-dir.y, dir.x}, o{A.px, A.py};
                    vec3 dark = vec3(.007f, .008f, .008f) * (.5f + fs.gloom);
                    for (int soft = 0; soft < 4; soft++) {
                        float g = (3.0f + soft * 1.7f), al = .42f * clampf(16 / std::max(travel, 1.f), .10f, 1.f);
                        pl.push_back(capsule((o + dir * A.r0) * S, g * S, (o + dir * A.r1) * S, g * .8f * S, dark, al, 1));
                    }
                    pl.push_back(capsule((o + nn * 9.f) * S, 7 * S, (o + dir * (A.r1 * .58f) + nn * 5.f) * S, 4 * S, dark, .85f * clampf(12 / std::max(travel, 1.f), .06f, 1.f), 1));
                    pl.push_back(capsule((o + dir * A.r0 - nn * 3.f) * S, .7f * S, (o + dir * A.r1 - nn * 3.f) * S, .7f * S, hazeColor(fs, vec3(0, 0, 1)) * .30f, .5f / ns, 1));
                }
            }
        }
        rasterize(out, pl, 0, H);
    }
};

Windshield::Windshield() : p(std::make_unique<Impl>()) {}
Windshield::~Windshield() = default;
void Windshield::step(const FrameState& fs) { p->step(fs); }
void Windshield::apply(const FrameState& fs, const Image& in, Image& out) { p->apply(fs, in, out); }
