// Threads, ruído, filtros de imagem, rasterizador de primitivas e sprites procedurais de vegetação.
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include "render.hpp"

// ---------------------------------------------------------------- threads
namespace {
struct Pool {
    std::vector<std::thread> th;
    std::mutex m;
    std::condition_variable go, done;
    const std::function<void(int, int)>* fn = nullptr;
    std::atomic<int> next{0};
    int n = 0, grain = 1, busy = 0;
    uint64_t gen = 0;
    bool quit = false;

    void work() {
        for (;;) {
            int a = next.fetch_add(grain);
            if (a >= n) return;
            (*fn)(a, std::min(n, a + grain));
        }
    }
    void start(int k) {
        for (int i = 1; i < k; i++)
            th.emplace_back([this] {
                uint64_t seen = 0;
                for (;;) {
                    std::unique_lock l(m);
                    go.wait(l, [&] { return quit || gen != seen; });
                    if (quit) return;
                    seen = gen;
                    l.unlock();
                    work();
                    l.lock();
                    if (--busy == 0) done.notify_one();
                }
            });
    }
    ~Pool() {
        { std::lock_guard l(m); quit = true; }
        go.notify_all();
        for (auto& t : th) t.join();
    }
    void run(int cnt, int g, const std::function<void(int, int)>& f) {
        {
            std::lock_guard l(m);
            fn = &f; n = cnt; grain = std::max(1, g); next = 0;
            busy = int(th.size());
            gen++;
        }
        go.notify_all();
        work();
        std::unique_lock l(m);
        done.wait(l, [&] { return busy == 0; });
    }
};
int gThreads = 0;
Pool& pool() {
    static Pool p;
    static bool init = [] {
        int k = gThreads > 0 ? gThreads : int(std::thread::hardware_concurrency());
        p.start(std::max(1, k));
        return true;
    }();
    (void)init;
    return p;
}
}  // namespace
void setThreads(int n) { gThreads = n; }
void parallelRows(int n, int grain, const std::function<void(int, int)>& fn) { pool().run(n, grain, fn); }

// ---------------------------------------------------------------- ruído 3D
Tex3 gFbm, gBill;
namespace {
float gradDot(uint32_t h, float x, float y, float z) {
    switch (h % 12) {
        case 0: return x + y; case 1: return x - y; case 2: return -x + y; case 3: return -x - y;
        case 4: return x + z; case 5: return x - z; case 6: return -x + z; case 7: return -x - z;
        case 8: return y + z; case 9: return y - z; case 10: return -y + z; default: return -y - z;
    }
}
uint32_t cellHash(int x, int y, int z, int f, uint32_t s) {
    return hashu(uint32_t((x % f + f) % f) + 131u * uint32_t((y % f + f) % f) + 17161u * uint32_t((z % f + f) % f), s + uint32_t(f));
}
float perlin(float x, float y, float z, int f, uint32_t seed) {
    int ix = int(x), iy = int(y), iz = int(z);
    x -= ix; y -= iy; z -= iz;
    auto s = [](float t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    float u = s(x), v = s(y), w = s(z), r[2];
    for (int k = 0; k < 2; k++) {
        auto g = [&](int i, int j) { return gradDot(cellHash(ix + i, iy + j, iz + k, f, seed), x - i, y - j, z - k); };
        r[k] = mix(mix(g(0, 0), g(1, 0), u), mix(g(0, 1), g(1, 1), u), v);
    }
    return mix(r[0], r[1], w);
}
float worley(float x, float y, float z, int f, uint32_t seed) {
    int ix = int(x), iy = int(y), iz = int(z);
    float best = 9;
    for (int k = -1; k <= 1; k++)
        for (int j = -1; j <= 1; j++)
            for (int i = -1; i <= 1; i++) {
                uint32_t h = cellHash(ix + i, iy + j, iz + k, f, seed);
                float dx = ix + i + u01(h) - x, dy = iy + j + u01(hashu(h)) - y, dz = iz + k + u01(hashu(h + 7)) - z;
                best = std::min(best, dx * dx + dy * dy + dz * dz);
            }
    return 1 - std::min(1.f, std::sqrt(best));
}
}  // namespace
void initNoise() {
    constexpr int N = Tex3::N;
    std::vector<float> a(size_t(N) * N * N), b(a.size());
    parallelRows(N, 2, [&](int z0, int z1) {
        for (int z = z0; z < z1; z++)
            for (int y = 0; y < N; y++)
                for (int x = 0; x < N; x++) {
                    size_t i = size_t(z) * N * N + y * N + x;
                    float p = 0, w = 0, am = 1;
                    for (int f = 4, o = 0; o < 4; o++, f *= 2, am *= .52f) {
                        float s = float(f) / N;
                        p += am * perlin(x * s, y * s, z * s, f, 100 + o);
                        if (o < 3) w += am * worley(x * s, y * s, z * s, f, 200 + o);
                    }
                    a[i] = p; b[i] = w;
                }
    });
    auto norm = [](std::vector<float>& v, Tex3& t, float spread) {
        double m = 0, s = 0;
        for (float f : v) m += f;
        m /= double(v.size());
        for (float f : v) s += (f - m) * (f - m);
        float sd = float(std::sqrt(s / double(v.size())));
        t.d.resize(v.size());
        for (size_t i = 0; i < v.size(); i++) t.d[i] = uint16_t(65535 * sat(.5f + (v[i] - float(m)) / sd * spread));
    };
    norm(a, gFbm, .165f);
    norm(b, gBill, .165f);
}

// ---------------------------------------------------------------- filtros
void downsample(const Image& in, Image& out, int k) {
    out.resize((in.w + k - 1) / k, (in.h + k - 1) / k);
    parallelRows(out.h, 8, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < out.w; x++) {
                vec3 s;
                int c = 0;
                for (int j = y * k; j < std::min(in.h, y * k + k); j++)
                    for (int i = x * k; i < std::min(in.w, x * k + k); i++) { s += in.at(i, j); c++; }
                out.at(x, y) = s * (1.f / c);
            }
    });
}
void blur(Image& img, float sigma) {
    int r = std::max(1, int(sigma * 2.6f));
    std::vector<float> k(r + 1);
    float sum = 0;
    for (int i = 0; i <= r; i++) { k[i] = std::exp(-.5f * sqr(i / sigma)); sum += i ? 2 * k[i] : k[i]; }
    for (float& v : k) v /= sum;
    Image tmp;
    tmp.resize(img.w, img.h);
    parallelRows(img.h, 8, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < img.w; x++) {
                vec3 s = img.at(x, y) * k[0];
                for (int i = 1; i <= r; i++) s += (img.at(std::max(0, x - i), y) + img.at(std::min(img.w - 1, x + i), y)) * k[i];
                tmp.at(x, y) = s;
            }
    });
    parallelRows(img.h, 8, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < img.w; x++) {
                vec3 s = tmp.at(x, y) * k[0];
                for (int i = 1; i <= r; i++) s += (tmp.at(x, std::max(0, y - i)) + tmp.at(x, std::min(img.h - 1, y + i))) * k[i];
                img.at(x, y) = s;
            }
    });
}

// ---------------------------------------------------------------- sprites
namespace {
struct Mip { int w, h; std::vector<float> a, s; };  // alfa e luz pré-multiplicada
struct Sprite {
    std::vector<Mip> m;
    void sample(float u, float v, float lod, float& a, float& s) const {
        const Mip& t = m[size_t(clampf(std::floor(lod), 0, float(m.size() - 1)))];
        float x = u * t.w - .5f, y = v * t.h - .5f;
        int ix = int(std::floor(x)), iy = int(std::floor(y));
        float fx = x - ix, fy = y - iy;
        a = s = 0;
        for (int j = 0; j < 2; j++)
            for (int i = 0; i < 2; i++) {
                int px = ix + i, py = iy + j;
                if (px < 0 || py < 0 || px >= t.w || py >= t.h) continue;
                float w = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
                a += w * t.a[size_t(py) * t.w + px];
                s += w * t.s[size_t(py) * t.w + px];
            }
    }
};
std::vector<Sprite> gSprites;
int gFirst[5];

struct Canvas {  // coordenadas: x em [-.5,.5]*aspecto, y de 0 (chão) a 1 (topo)
    int w, h;
    std::vector<float> a, s;
    Canvas(int W, int H) : w(W), h(H), a(size_t(W) * H), s(size_t(W) * H) {}
    void disc(float x, float y, float r, float shade, float sq = 1) {
        float cx = w * .5f + x * h, cy = h - 2 - y * h, R = r * h;
        for (int j = std::max(0, int(cy - R - 1)); j <= std::min(h - 1, int(cy + R + 1)); j++)
            for (int i = std::max(0, int(cx - R - 1)); i <= std::min(w - 1, int(cx + R + 1)); i++) {
                float d = std::sqrt(sqr(i + .5f - cx) + sqr((j + .5f - cy) / sq));
                float c = sat(R - d + .5f);
                if (c <= 0) continue;
                size_t k = size_t(j) * w + i;
                s[k] = mix(s[k], shade, c);
                a[k] = mix(a[k], 1.f, c);
            }
    }
    void line(float x0, float y0, float x1, float y1, float r0, float r1, float shade) {
        int n = std::max(2, int(std::hypot(x1 - x0, y1 - y0) * h / std::max(.6f, std::min(r0, r1) * h * .6f)));
        for (int i = 0; i <= n; i++) {
            float k = float(i) / n;
            disc(mix(x0, x1, k), mix(y0, y1, k), std::max(.55f / h, mix(r0, r1, k)), shade);
        }
    }
};
void tuft(Canvas& c, Rng& r, float x, float y, float R, int n, float base) {
    for (int i = 0; i < n; i++) {
        float a = r.u() * TAU, d = std::sqrt(r.u()) * R;
        float dx = std::cos(a) * d, dy = std::sin(a) * d * .55f;
        c.disc(x + dx, y + dy, R * r.range(.10f, .24f), sat(base + dy / R * .9f + r.range(-.15f, .15f)), .7f);
    }
}
// Araucária adulta: fuste limpo e copa em taça.
void araucaria(Canvas& c, Rng& r) {
    float lean = r.range(-.025f, .025f), wide = r.range(.27f, .36f);
    c.line(0, 0, lean, .80f, .0125f, .006f, .2f);
    int tiers = 4 + int(r.u() * 2);
    for (int t = 0; t < tiers; t++) {
        float k = float(t) / (tiers - 1), y0 = mix(.57f, .76f, k);
        int nb = 7 + int(r.u() * 4);
        for (int b = 0; b < nb; b++) {
            float side = (b + r.range(-.3f, .3f)) / (nb - 1) * 2 - 1;
            float L = side * wide * (1 - .35f * k) * r.range(.8f, 1.05f);
            float rise = .05f + .12f * std::fabs(side) * (1 - .4f * k) + r.range(0, .03f);
            float x0 = lean * y0, px = x0, py = y0;
            for (int s = 1; s <= 7; s++) {
                float q = s / 7.f, x = x0 + L * q, y = y0 + rise * (q * q * 1.1f) - .012f * std::sin(q * PI);
                c.line(px, py, x, y, .004f * (1.2f - q), .003f * (1.2f - q), .18f);
                if (s >= 4) tuft(c, r, x + r.range(-.012f, .012f), y + r.range(0, .015f), r.range(.022f, .038f), 26, .45f);
                px = x; py = y;
            }
        }
    }
    for (int i = 0; i < 12; i++) tuft(c, r, lean + r.range(-.6f, .6f) * wide, .85f + r.range(-.03f, .06f), .032f, 24, .6f);
}
// Árvore de bosque: alta e fina, tufos espaçados.
void grove(Canvas& c, Rng& r) {
    float lean = r.range(-.05f, .05f), start = r.range(.40f, .55f);
    c.line(0, 0, lean, .97f, .008f, .004f, .15f);
    int n = 15 + int(r.u() * 9);
    for (int i = 0; i < n; i++) {
        float y = mix(start, .96f, (i + r.u()) / n);
        float L = r.range(-1, 1) * .13f * (1.15f - .55f * (y - start) / (1 - start));
        float x = lean * y;
        c.line(x, y - .02f, x + L, y + .018f, .0035f, .002f, .15f);
        tuft(c, r, x + L, y + .02f, r.range(.022f, .045f), 32, .38f);
        if (r.u() < .6f) tuft(c, r, x + L * .5f, y + .008f, r.range(.018f, .03f), 18, .3f);
    }
}
void bush(Canvas& c, Rng& r) {
    int lobes = 9 + int(r.u() * 6);
    for (int l = 0; l < lobes; l++) {
        float x = r.range(-.85f, .85f), top = .78f * std::sqrt(std::max(0.f, 1 - sqr(x / 1.0f))) * r.range(.55f, 1.f);
        c.line(x * .3f, 0, x, top * .7f, .012f, .006f, .1f);
        for (int i = 0; i < 230; i++) {
            float a = r.u() * TAU, d = std::sqrt(r.u()), R = .25f;
            float px = x + std::cos(a) * d * R, py = top * .72f + std::sin(a) * d * R * .8f;
            if (py < .0f) continue;
            c.disc(px, py, r.range(.012f, .034f), sat(.12f + py * .6f + r.range(-.12f, .12f)), .8f);
        }
        for (int i = 0; i < 60; i++) c.disc(x + r.range(-.25f, .25f), r.range(0, top * .7f), r.range(.03f, .07f), .08f);
    }
}
void grassTuft(Canvas& c, Rng& r) {
    int n = 70;
    for (int i = 0; i < n; i++) {
        float x = r.gauss() * .30f, h = r.range(.3f, .97f) * (1 - .5f * std::fabs(x)), bend = r.range(-.35f, .35f) * h;
        float px = x, py = 0, sh = r.range(.25f, .95f);
        for (int s = 1; s <= 5; s++) {
            float q = s / 5.f, nx = x + bend * q * q, ny = h * q;
            c.line(px, py, nx, ny, .011f * (1.15f - q), .011f * (1.0f - q) + .002f, sh * (.35f + .65f * q));
            px = nx; py = ny;
        }
    }
}
}  // namespace

int spriteCount(int kind) { return gFirst[kind + 1] - gFirst[kind]; }
int spriteIndex(int kind, int v) { return gFirst[kind] + v % spriteCount(kind); }
void initSprites() {
    struct K { int n, w, h; void (*fn)(Canvas&, Rng&); };
    const K kinds[4] = {{5, 512, 560, araucaria}, {6, 256, 640, grove}, {6, 512, 210, bush}, {5, 200, 128, grassTuft}};
    int tot = 0;
    for (int k = 0; k < 4; k++) { gFirst[k] = tot; tot += kinds[k].n; }
    gFirst[4] = tot;
    gSprites.resize(tot);
    parallelRows(tot, 1, [&](int i0, int i1) {
        for (int i = i0; i < i1; i++) {
            int k = 0;
            while (i >= gFirst[k + 1]) k++;
            Canvas c(kinds[k].w, kinds[k].h);
            Rng r(4000 + i * 31);
            kinds[k].fn(c, r);
            Mip m{c.w, c.h, c.a, c.s};
            for (size_t q = 0; q < m.a.size(); q++) m.s[q] *= m.a[q];
            auto& ms = gSprites[i].m;
            ms.push_back(m);
            while (ms.back().w > 3 && ms.back().h > 3) {
                const Mip& s = ms.back();
                Mip d{s.w / 2, s.h / 2, {}, {}};
                d.a.resize(size_t(d.w) * d.h); d.s.resize(d.a.size());
                for (int y = 0; y < d.h; y++)
                    for (int x = 0; x < d.w; x++) {
                        size_t q = size_t(y) * 2 * s.w + x * 2;
                        d.a[size_t(y) * d.w + x] = (s.a[q] + s.a[q + 1] + s.a[q + s.w] + s.a[q + s.w + 1]) * .25f;
                        d.s[size_t(y) * d.w + x] = (s.s[q] + s.s[q + 1] + s.s[q + s.w] + s.s[q + s.w + 1]) * .25f;
                    }
                ms.push_back(std::move(d));
            }
        }
    });
}

// ---------------------------------------------------------------- rasterizador
Prim capsule(vec2 a, float ra, vec2 b, float rb, vec3 c, float alpha, float z, bool add) {
    Prim p;
    // traços finos: largura mínima com opacidade proporcional
    float m = std::max(ra, rb);
    constexpr float MINR = .55f;
    if (m < MINR) { alpha *= m / MINR; ra = rb = MINR; }
    p.type = PT::Capsule; p.add = add; p.z = z; p.a = alpha; p.c = c;
    p.p[0] = a.x; p.p[1] = a.y; p.p[2] = ra; p.p[3] = b.x; p.p[4] = b.y; p.p[5] = rb;
    return p;
}
Prim glow(vec2 q, float r, vec3 c, float z) {
    Prim p;
    p.type = PT::Glow; p.add = true; p.z = z; p.c = c;
    p.p[0] = q.x; p.p[1] = q.y; p.p[2] = p.p[3] = r;
    return p;
}
Prim puff(vec2 q, float rx, float ry, vec3 c, float a, float seed, float z) {
    Prim p;
    p.type = PT::Puff; p.z = z; p.c = c; p.a = a;
    p.p[0] = q.x; p.p[1] = q.y; p.p[2] = rx; p.p[3] = ry; p.p[4] = seed;
    return p;
}

void rasterize(Image& img, const PrimList& list, int yMin, int yMax) {
    yMin = std::max(yMin, 0); yMax = std::min(yMax, img.h);
    if (yMax <= yMin || list.empty()) return;
    struct Box { float x0, y0, x1, y1; };
    std::vector<Box> bb(list.size());
    for (size_t i = 0; i < list.size(); i++) {
        const Prim& p = list[i];
        const float* q = p.p;
        Box b{};
        switch (p.type) {
            case PT::Capsule: {
                float r = std::max(q[2], q[5]) + 1;
                b = {std::min(q[0], q[3]) - r, std::min(q[1], q[4]) - r, std::max(q[0], q[3]) + r, std::max(q[1], q[4]) + r};
                break;
            }
            case PT::Poly:
                b = {1e9f, 1e9f, -1e9f, -1e9f};
                for (int k = 0; k < p.n; k++) {
                    b.x0 = std::min(b.x0, q[k * 2] - 1); b.x1 = std::max(b.x1, q[k * 2] + 1);
                    b.y0 = std::min(b.y0, q[k * 2 + 1] - 1); b.y1 = std::max(b.y1, q[k * 2 + 1] + 1);
                }
                break;
            case PT::Sprite: {
                float ex = q[2] * .5f + std::fabs(q[4]) * std::fabs(q[3]);
                b = {q[0] - ex, std::min(q[1], q[1] - q[3]), q[0] + ex, std::max(q[1], q[1] - q[3])};
                break;
            }
            default: {
                float k = p.type == PT::Glow ? 3.2f : 1.f;
                b = {q[0] - q[2] * k, q[1] - q[3] * k, q[0] + q[2] * k, q[1] + q[3] * k};
            }
        }
        bb[i] = b;
    }
    parallelRows(yMax - yMin, 12, [&](int r0, int r1) {
        r0 += yMin; r1 += yMin;
        for (size_t i = 0; i < list.size(); i++) {
            const Box& b = bb[i];
            if (b.y1 < r0 || b.y0 >= r1 || b.x1 < 0 || b.x0 >= img.w) continue;
            const Prim& p = list[i];
            const float* q = p.p;
            int x0 = int(clampf(b.x0, 0, float(img.w))), x1 = int(clampf(b.x1 + 2, 0, float(img.w)));
            int y0 = int(clampf(b.y0, float(r0), float(r1))), y1 = int(clampf(b.y1 + 2, float(r0), float(r1)));
            auto put = [&](int x, int y, vec3 c, float a) {
                vec3& d = img.at(x, y);
                if (p.add) d += c * a;
                else d = mix(d, c, a);
            };
            switch (p.type) {
                case PT::Capsule: {
                    vec2 A{q[0], q[1]}, D{q[3] - q[0], q[4] - q[1]};
                    float dd = dot(D, D), inv = dd > 1e-6f ? 1 / dd : 0;
                    float rm = std::max(q[2], q[5]) + 1;
                    for (int y = y0; y < y1; y++) {
                        int xa = x0, xb = x1;
                        if (std::fabs(D.y) > 4) {  // recorte por linha: evita varrer a caixa de fios longos
                            float k0 = (y - rm - A.y) / D.y, k1 = (y + rm - A.y) / D.y;
                            if (k0 > k1) std::swap(k0, k1);
                            k0 = sat(k0); k1 = sat(k1);
                            float u = A.x + D.x * k0, v = A.x + D.x * k1;
                            xa = std::max(xa, int(clampf(std::min(u, v) - rm - 1, 0, float(img.w))));
                            xb = std::min(xb, int(clampf(std::max(u, v) + rm + 2, 0, float(img.w))));
                        }
                        for (int x = xa; x < xb; x++) {
                            vec2 v{x - A.x, y - A.y};
                            float k = sat(dot(v, D) * inv);
                            float dist = length(v - D * k), c = sat(mix(q[2], q[5], k) - dist + .5f);
                            if (c > 0) put(x, y, p.c, c * p.a);
                        }
                    }
                    break;
                }
                case PT::Poly: {
                    float nx[6], ny[6], nd[6], area = 0;
                    for (int k = 0; k < p.n; k++) {
                        int j = (k + 1) % p.n;
                        area += q[k * 2] * q[j * 2 + 1] - q[j * 2] * q[k * 2 + 1];
                    }
                    float sg = area > 0 ? 1.f : -1.f;
                    for (int k = 0; k < p.n; k++) {
                        int j = (k + 1) % p.n;
                        float ex = q[j * 2] - q[k * 2], ey = q[j * 2 + 1] - q[k * 2 + 1], l = std::max(1e-5f, std::hypot(ex, ey));
                        nx[k] = -ey / l * sg; ny[k] = ex / l * sg;
                        nd[k] = -(nx[k] * q[k * 2] + ny[k] * q[k * 2 + 1]);
                    }
                    for (int y = y0; y < y1; y++)
                        for (int x = x0; x < x1; x++) {
                            float d = 1e9f;
                            for (int k = 0; k < p.n; k++) d = std::min(d, nx[k] * x + ny[k] * y + nd[k]);
                            float c = sat(d + .62f);
                            if (c > 0) put(x, y, p.c, c * p.a);
                        }
                    break;
                }
                case PT::Sprite: {
                    const Sprite& s = gSprites[size_t(p.tex)];
                    float w = q[2], h = q[3], lod = std::log2(std::max(1.f, s.m[0].h / std::max(1.f, std::fabs(h)))) + .15f;
                    for (int y = y0; y < y1; y++) {
                        float v = 1 - (q[1] - y) / h;
                        if (v < 0 || v > 1) continue;
                        float sh = q[4] * sqr(1 - v) * std::fabs(h);
                        for (int x = x0; x < x1; x++) {
                            float u = (x - q[0] - sh) / w + .5f;
                            if (u < -.02f || u > 1.02f) continue;
                            float a, l;
                            s.sample(q[5] < 0 ? 1 - u : u, v, lod, a, l);
                            if (a < .004f) continue;
                            put(x, y, mix(p.c, p.c2, l / a), a * p.a);
                        }
                    }
                    break;
                }
                case PT::Puff: {
                    for (int y = y0; y < y1; y++)
                        for (int x = x0; x < x1; x++) {
                            float u = (x - q[0]) / q[2], v = (y - q[1]) / q[3], d2 = u * u + v * v;
                            if (d2 >= 1) continue;
                            float n = gFbm(u * .20f + q[4], v * .20f + q[4] * 1.7f, q[4] * .31f);
                            float a = sqr(1 - d2) * sat(.5f + (n - .42f) * 2.4f);
                            put(x, y, p.c, a * p.a);
                        }
                    break;
                }
                case PT::Glow: {
                    float ir = 1 / (q[2] * q[2]);
                    for (int y = y0; y < y1; y++)
                        for (int x = x0; x < x1; x++) {
                            float d2 = (sqr(x - q[0]) + sqr(y - q[1])) * ir;
                            if (d2 < 10) img.at(x, y) += p.c * (std::exp(-d2) * (1 - d2 * .1f));
                        }
                    break;
                }
            }
        }
    });
}
