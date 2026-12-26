// Pôr do sol pantaneiro engolido por uma tempestade: gradiente, laje de nuvens iluminada por baixo e raios.
#include "cena.hpp"

vec3 horizonColor(const Frame& f, float az) {
    float d = az - SUN_AZ, g = std::exp(-sqr(d / .16f)), w = std::exp(-sqr(d / .55f));
    vec3 c = vec3(.34f, .115f, .070f) + vec3(.44f, .14f, .012f) * w + vec3(1.35f, .60f, .03f) * g;
    float e = f.strip;
    c = c * e;
    c.y *= mix(.72f, 1.f, e);  // fica mais vermelho ao escurecer
    c = mix(c, vec3(.10f, .085f, .085f), .55f * sat(f.rain) * (1 - .5f * g));
    return c + vec3(.45f, .52f, .75f) * (f.flash * .22f);
}

namespace {
struct Deck {
    const Frame& f;
    vec3 drift;
    vec2 wc;
    explicit Deck(const Frame& fr) : f(fr), drift(fr.t * 9.f, -fr.t * 1.2f, fr.t * 5.f), wc(fr.tor.axis(CLOUD)) {}
    float density(vec3 p, bool detail) const {
        // rotação do mesociclone
        float dx = p.x - wc.x, dz = p.z - wc.y, r2 = dx * dx + dz * dz, k = std::exp(-r2 / sqr(420.f));
        vec3 q = p;
        if (k > .004f) {
            float a = -k * (.3f + .045f * f.t), s = std::sin(a), c = std::cos(a);
            q = {wc.x + dx * c - dz * s, p.y, wc.y + dx * s + dz * c};
        }
        q += drift;
        float big = gFbm(q.x / 3600, .21f, q.z / 3600), base = CLOUD + 40 + (big - .5f) * 330 + 130 * (1 - f.storm);
        float core = smooth(330, 120, std::sqrt(r2)) * smooth(6, 11, f.t);
        if (core > .01f) base = mix(base, CLOUD - 70 + 90 * (gBill(q.x / 420, q.y / 500, q.z / 420) - .5f), core);
        float h = (p.y - base) / 400;
        if (h < -.12f || h > 1.1f) return 0;
        q += vec3(gFbm(q * (1 / 1500.f)) - .5f, 0, gFbm(q * (1 / 1500.f) + vec3(.37f, .11f, .73f)) - .5f) * 420;
        float n = gFbm(q.x / 1500, q.y / 900, q.z / 1500) * .6f + gBill(q.x / 1000, q.y / 700, q.z / 1000) * .4f;
        if (detail) n += (gBill(q * (1 / 560.f)) - .5f) * .20f + (gFbm(q * (1 / 380.f)) - .5f) * .12f;
        float dist = std::hypot(p.x, p.z);
        float az = p.x / std::max(dist, 1.f);
        // a tempestade avança a partir da direita e de cima; antes dela há só o cinturão esparso da foto
        float front = smooth(-.55f, .55f, f.storm * 2.2f - 1.0f + az * .9f - (dist - 2500) / 6500);
        float thr = mix(mix(.70f, .60f, sat(f.t / 9)), .28f, front);
        thr = mix(thr, .10f, core);
        float edge = 5200 + 900 * az + 1500 * (big - .5f);
        float d = n - thr - .26f * sqr(1 - sat(h * 5)) - .5f * smooth(edge - 900, edge + 500, dist) * front - .25f * smooth(.6f, 1.1f, h);
        return sat(d * 5.5f);
    }
};
}  // namespace

void renderSky(const Frame& f, Image& sky) {
    const Deck deck(f);
    const int W = f.W, H = f.H;
    sky.resize(W, H);
    const vec3 toSun{std::sin(SUN_AZ), 0, std::cos(SUN_AZ)};
    const float sunEl = .0085f - .00040f * f.t;
    parallelRows(H, 8, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                vec3 d = f.cam.ray(float(x), float(y));
                if (d.y < -.03f) { sky.at(x, y) = vec3(); continue; }
                float el = std::max(d.y, 0.f), az = std::atan2(d.x, d.z);
                vec3 hz = horizonColor(f, az);
                vec3 beige = vec3(.60f, .40f, .20f) * f.strip, blue = mix(vec3(.17f, .235f, .33f), vec3(.10f, .15f, .24f), smooth(.2f, .5f, el)) * f.day;
                vec3 bg = mix(hz, beige, .85f * smooth(.02f, .13f, el));
                bg = mix(bg, blue, smooth(.10f, .30f, el));
                float sd2 = sqr((az - SUN_AZ) / .17f) + sqr(el / .10f);
                bg += vec3(1.5f, .74f, .05f) * (std::exp(-sd2) * .55f * f.strip);
                // disco do sol tocando a mata
                float ds = std::hypot(az - SUN_AZ, d.y - sunEl);
                bg += vec3(9.f, 5.6f, 1.6f) * (smooth(.0095f, .0080f, ds) * f.strip * (1 - smooth(12, 24, f.t)));
                // cortinas de chuva distantes
                float curt = gFbm(az * .8f + f.t * .003f + el * .2f, .5f, .13f) + .10f * (gFbm(az * 5 + el, el * .4f, .7f) - .5f);
                float shaft = smooth(.52f, .70f, curt + .16f * az) * smooth(.20f, .06f, el) * f.storm * .72f;
                bg = mix(bg, vec3(.085f, .078f, .092f) * f.day + hz * .16f, shaft);
                vec3 col = bg;
                if (d.y > .03f) {
                    float s0 = std::max((CLOUD - 130) / d.y, 260.f), s1 = std::min((CLOUD + 560) / d.y, 7600.f);
                    if (s1 > s0) {
                        constexpr int N = 44;
                        float step = (s1 - s0) / N, j = hash1(uint32_t(x), uint32_t(y), uint32_t(f.n)), T = 1;
                        vec3 acc;
                        for (int i = 0; i < N && T > .02f; i++) {
                            float s = s0 + (i + j) * step;
                            vec3 p = f.cam.pos + d * s;
                            float dn = deck.density(p, true);
                            if (dn <= .003f) continue;
                            float side = deck.density(p + toSun * 170 + vec3(0, -45, 0), true) + .8f * deck.density(p + toSun * 420 + vec3(0, -60, 0), false);
                            float up = deck.density(p + vec3(40, 170, -30), false);
                            float hrel = sat((p.y - CLOUD + 60) / 460);
                            float prox = std::exp(-sqr((az - SUN_AZ) / .75f));
                            // luz rasante do sol: a barriga das nuvens pega fogo; o resto é roxo-acinzentado
                            float fire = std::exp(-2.4f * side) * std::exp(-2.0f * hrel) * (1 - .95f * f.storm * smooth(6800, 2300, s));
                            vec3 lit = mix(vec3(.048f, .044f, .062f), vec3(.036f, .043f, .046f), f.storm) * f.day * (.75f + .6f * hrel);
                            lit += vec3(.10f, .125f, .16f) * (f.day * std::exp(-3.2f * up) * (1 - .30f * f.storm));
                            lit += vec3(1.35f, .34f, .10f) * (fire * f.strip * f.strip * (.30f + .75f * prox));
                            // a wall cloud, carregada, é a parte mais escura do céu e recebe o funil
                            lit *= 1 - .68f * smooth(6, 11, f.t) * smooth(420, 120, std::hypot(p.x - deck.wc.x, p.z - deck.wc.y));
                            for (const Light& L : f.lights)
                                if (L.cloud) { vec3 v = L.pos - p; float r2 = dot(v, v); lit += L.col * (1.1f * std::exp(-std::sqrt(r2) / 360) / (1 + r2 / sqr(260.f))); }
                            lit += vec3(.020f, .023f, .032f) * f.flash;
                            lit = mix(lit, hz * .55f, .6f * (1 - std::exp(-std::max(s - 1800, 0.f) / 7000)));
                            float a = 1 - std::exp(-dn * step * .017f);
                            acc += lit * (a * T);
                            T *= 1 - a;
                        }
                        col = acc + bg * T;
                    }
                }
                sky.at(x, y) = col;
            }
    });
    static Image tmp;
    tmp.resize(W, H);
    const int hy = std::min(H - 1, int(f.cam.cy - 16 * f.S));
    for (int pass = 0; pass < 2; pass++) {
        parallelRows(H, 16, [&](int y0, int y1) {
            for (int y = y0; y < y1; y++)
                for (int x = 0; x < W; x++) {
                    if (y < 1 || y >= hy || x < 1 || x >= W - 1) { tmp.at(x, y) = sky.at(x, y); continue; }
                    vec3 a;
                    for (int j = -1; j <= 1; j++) a += (sky.at(x - 1, y + j) + sky.at(x + 1, y + j) + sky.at(x, y + j) * 2) * (j ? .0625f : .125f);
                    tmp.at(x, y) = a;
                }
        });
        std::swap(tmp.d, sky.d);
    }
}

namespace {
struct Seg { vec3 a, b; float w; };
void fractal(std::vector<Seg>& out, Rng& r, vec3 a, vec3 b, float w, int depth, int branch) {
    std::vector<vec3> pts{a, b};
    float amp = length(b - a) * .13f;
    for (int l = 0; l < depth; l++, amp *= .54f) {
        std::vector<vec3> q;
        for (size_t i = 0; i + 1 < pts.size(); i++) {
            q.push_back(pts[i]);
            q.push_back((pts[i] + pts[i + 1]) * .5f + vec3(r.gauss(), r.gauss() * .4f, r.gauss() * .3f) * amp);
        }
        q.push_back(pts.back());
        pts.swap(q);
    }
    for (size_t i = 0; i + 1 < pts.size(); i++) {
        float k = float(i) / pts.size(), ww = branch == 0 ? w : w * (1 - k * .85f);
        out.push_back({pts[i], pts[i + 1], ww});
        if (branch < 3 && r.u() < (branch == 0 ? 9.f : 4.f) / pts.size()) {
            vec3 e = pts[i] + normalize(normalize(b - a) + vec3(r.gauss() * .75f, -.05f, r.gauss() * .2f)) * (length(b - a) * r.range(.12f, .36f) * (1 - k * .6f));
            e.y = std::max(e.y, 12.f);
            fractal(out, r, pts[i], e, ww * r.range(.28f, .5f), std::max(depth - 2, 2), branch + 1);
        }
    }
}
}  // namespace

void addLightning(const Frame& f, PrimList& out) {
    for (const Bolt& b : bolts()) {
        float e = boltEnv(b, f.t);
        if (!b.ground || e < .01f) continue;
        Rng r(b.seed * 977);
        std::vector<Seg> segs;
        fractal(segs, r, {b.x + r.range(-110, 110), CLOUD + 50, b.z + 40}, {b.x, 0, b.z}, 1, 7, 0);
        for (const Seg& s : segs) {
            vec2 p, q;
            float zp, zq;
            if (!f.cam.project(s.a, p, zp) || !f.cam.project(s.b, q, zq)) continue;
            float px = std::max(f.cam.f * .45f / zp, .75f * f.S) * (.35f + .65f * s.w), I = e * (.25f + .75f * s.w);
            out.push_back(capsule(p, px * 5, q, px * 5, vec3(.45f, .50f, .90f) * (.05f * I), 1, zp, true));
            out.push_back(capsule(p, px, q, px, vec3(.82f, .86f, 1.f) * (9 * I), 1, zp, true));
        }
    }
}
