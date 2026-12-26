// Céu: laje de nuvens volumétrica, faixa clara no horizonte, cortinas de chuva e raios.
#include "render.hpp"

namespace {

// Rotação lenta das nuvens em torno do eixo do tornado (mesociclone).
vec3 mesoSwirl(const FrameState& fs, vec3 p) {
    vec2 c = fs.tor.axis(CLOUD_BASE);
    float dx = p.x - c.x, dz = p.z - c.y, r2 = dx * dx + dz * dz;
    float k = std::exp(-r2 / sqr(620.f));
    if (k < .004f) return p;
    float a = -k * (.35f + .085f * fs.t);
    float s = std::sin(a), co = std::cos(a);
    return {c.x + dx * co - dz * s, p.y, c.y + dx * s + dz * co};
}

struct Deck {
    const FrameState& fs;
    vec3 drift;
    vec2 wc;  // centro da wall cloud
    explicit Deck(const FrameState& f) : fs(f), drift(f.t * 5.5f, -f.t * 1.6f, -f.t * 9.f), wc(f.tor.axis(CLOUD_BASE - 120)) {}

    // densidade [0,1]; h = altura relativa dentro da laje
    float density(vec3 p, bool detail) const {
        vec3 q = mesoSwirl(fs, p) + drift;
        float big = gFbm(q.x / 5200, .21f, q.z / 5200);
        float base = CLOUD_BASE + (big - .5f) * 620;
        // wall cloud: a base desce em degrau em torno do eixo, mais baixa e girando
        const Tornado& T = fs.tor;
        float core = 0;
        if (T.wall > .01f && p.y < CLOUD_BASE + 330) {
            float r = std::hypot(p.x - wc.x, p.z - wc.y);
            if (r < 680) {
                r *= 1 + .8f * (gFbm(q.x / 1700, .4f, q.z / 1700) - .5f);
                core = T.wall * smooth(430, 190, r) * smooth(CLOUD_BASE + 330, CLOUD_BASE + 60, p.y);
            }
            if (core > .01f) {
                float ragged = 120 * (gBill(q.x / 760, q.y / 900, q.z / 760) - .5f) + 70 * (gFbm(q * (1 / 800.f)) - .5f);
                base = mix(base, CLOUD_BASE - 205 + ragged - 40 * smooth(160, 40, r), core);
            }
        }
        float h = (p.y - base) / 620;
        if (h < -.12f || h > 1.1f) return 0;
        vec3 w = vec3(gFbm(q * (1 / 2300.f)), 0, gFbm(q * (1 / 2300.f) + vec3(.37f, .11f, .73f)));
        q += (w - vec3(.5f, 0, .5f)) * 620;
        float n = gFbm(q.x / 2100, q.y / 1500, q.z / 2100) * .62f + gBill(q.x / 1500, q.y / 1100, q.z / 1500) * .38f;
        if (detail) n += (gBill(q * (1 / 980.f)) - .5f) * .17f + (gFbm(q * (1 / 850.f)) - .5f) * .10f;
        // borda distante da tempestade: revela a faixa clara
        float dist = std::sqrt(sqr(p.x - fs.cam.pos.x) + sqr(p.z - fs.cam.pos.z));
        float az = (p.x - fs.cam.pos.x) / std::max(dist, 1.f);
        float edge = 6300 + 1500 * az + 2300 * (big - .5f);
        float fade = smooth(edge - 1300, edge + 500, dist);
        float d = n - mix(.335f, .10f, core) - mix(.30f, .22f, core) * sqr(1 - sat(h * mix(4.5f, 9.f, core))) - .55f * fade - .25f * smooth(.7f, 1.1f, h);
        return sat(d * 5.5f);
    }
};

}  // namespace

vec3 hazeColor(const FrameState& fs, vec3 dir) {
    float az = std::atan2(dir.x, dir.z);
    float warm = std::exp(-sqr((az + .36f) / .42f));
    vec3 c = mix(vec3(.215f, .250f, .212f), vec3(.98f, 1.0f, .76f), warm * .92f + .05f);
    float g = fs.gloom;
    // a chuva fecha o horizonte ao longo do vídeo
    c = mix(c, vec3(.205f, .238f, .212f), sat(fs.rain * .40f));
    return c * (g * g * .35f + g * .65f) + vec3(.55f, .62f, .78f) * (fs.flash * .32f);
}

void renderSky(const FrameState& fs, Image& sky) {
    Deck deck(fs);
    const int W = fs.W, H = fs.H;
    sky.resize(W, H);
    const float amb = fs.gloom;
    parallelRows(H, 8, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                vec3 d = fs.cam.ray(float(x), float(y));
                if (d.y < -.012f) { sky.at(x, y) = vec3(); continue; }
                float el = std::max(d.y, .0f), az = std::atan2(d.x, d.z);
                vec3 hz = hazeColor(fs, d);
                // camada alta e difusa + faixa clara
                vec3 high = vec3(.30f, .345f, .295f) * amb;
                float strip = std::exp(-sqr(el / .15f));
                vec3 bg = mix(high, hz, strip);
                bg *= .90f + .22f * gFbm(az * .8f, el * 5.f + .3f, fs.t * .002f);
                bg = bg * (1 - .22f * std::exp(-el / .012f));

                // cortinas de chuva ao longe, sob a nuvem
                float curt = gFbm(az * .55f + fs.t * .0022f + el * .16f, .5f, .13f);
                float fine = gFbm(az * 4.6f + el * .9f + fs.t * .004f, el * .35f, .7f);
                float shaft = smooth(.50f, .72f, curt + .10f * (fine - .5f)) * smooth(.17f, .05f, el);
                shaft *= (.40f + .35f * sat(fs.rain * 1.5f)) * mix(1.f, .35f, std::exp(-sqr((az + .30f) / .30f)));
                bg = mix(bg, vec3(.135f, .165f, .155f) * amb + vec3(.3f, .33f, .42f) * (fs.flash * .25f), shaft);

                vec3 col = bg;
                if (d.y > .028f) {
                    float s0 = (CLOUD_BASE - 330) / d.y, s1 = std::min((CLOUD_BASE + 830) / d.y, 8600.f);
                    s0 = std::max(s0, 320.f);
                    if (s1 > s0) {
                        constexpr int N = 46;
                        float ds = (s1 - s0) / N;
                        float j = hash1(uint32_t(x), uint32_t(y), uint32_t(fs.frame));
                        float T = 1;
                        vec3 acc;
                        for (int i = 0; i < N && T > .02f; i++) {
                            float s = s0 + (i + j) * ds;
                            vec3 p = fs.cam.pos + d * s;
                            float dn = deck.density(p, true);
                            if (dn <= .003f) continue;
                            float T2 = 1 - fs.tor.wall * .45f * smooth(520, 200, std::hypot(p.x - deck.wc.x, p.z - deck.wc.y)) * smooth(CLOUD_BASE + 60, CLOUD_BASE - 60, p.y);
                            float up = deck.density(p + vec3(-60, 130, 50), s < 2600) * .55f + deck.density(p + vec3(-110, 330, 120), false);
                            float side = deck.density(p + vec3(-170, -20, 170), false);
                            float top = std::exp(-up * 3.3f), sd = std::exp(-side * 2.1f);
                            float hrel = sat((p.y - CLOUD_BASE + 250) / 700);
                            vec3 lit = vec3(.024f, .032f, .033f) * (amb * (.7f + .8f * hrel)) + vec3(.36f, .40f, .325f) * (amb * top * .72f) +
                                       vec3(.080f, .088f, .068f) * (amb * sd * (1 - .55f * hrel));
                            lit *= T2;
                            for (const Light& L : fs.lights) {
                                if (!L.cloud) continue;
                                vec3 v = L.pos - p;
                                float r2 = dot(v, v);
                                lit += L.col * (1.1f * std::exp(-std::sqrt(r2) / 430) / (1 + r2 / sqr(330.f)));
                            }
                            lit += vec3(.020f, .023f, .030f) * fs.flash;
                            float fog = .75f * (1 - std::exp(-std::max(s - 2200, 0.f) / 11000));
                            lit = mix(lit, hz * .8f, fog);
                            float a = 1 - std::exp(-dn * ds * .014f);
                            acc += lit * (a * T);
                            T *= 1 - a;
                        }
                        col = acc + bg * T;
                    }
                }
                // morros baixos e linha de árvores no horizonte
                float hill = .0065f + .0060f * gFbm(az * .9f, .77f, .31f) * 2 - .006f;
                if (el < hill + .002f) col = mix(col, hz * vec3(.62f, .68f, .70f), .55f * smooth(hill + .0012f, hill - .0006f, d.y));
                float tl = gFbm(az * 7.f, .13f, .9f) * .0075f + gFbm(az * 31.f, .4f, .2f) * .0050f - .0038f;
                col = mix(col, vec3(.030f, .038f, .030f) * amb + hz * .10f, smooth(tl + .0008f, tl - .0008f, d.y) * .9f);
                sky.at(x, y) = col;
            }
    });
    // leve filtragem: dissolve o grão do jitter do raymarch sem perder detalhe
    static Image tmp;
    tmp.resize(W, H);
    int hy = std::min(H, int(fs.cam.cy - 14 * fs.S));
    for (int pass = 0; pass < 2; pass++) {
    parallelRows(H, 16, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                if (y < 1 || y >= hy || x < 1 || x >= W - 1) { tmp.at(x, y) = sky.at(x, y); continue; }
                vec3 a;
                for (int j = -1; j <= 1; j++)
                    a += (sky.at(x - 1, y + j) + sky.at(x + 1, y + j) + sky.at(x, y + j) * 2) * (j ? .0625f : .125f);
                tmp.at(x, y) = a;
            }
    });
    std::swap(tmp.d, sky.d);
    }
}

// ---------------- geometria dos raios ----------------
namespace {
struct Seg { vec3 a, b; float w; };
void fractal(std::vector<Seg>& out, Rng& r, vec3 a, vec3 b, float w, int depth, int branch) {
    std::vector<vec3> pts{a, b};
    float amp = length(b - a) * .13f;
    for (int l = 0; l < depth; l++) {
        std::vector<vec3> q;
        for (size_t i = 0; i + 1 < pts.size(); i++) {
            q.push_back(pts[i]);
            vec3 m = (pts[i] + pts[i + 1]) * .5f;
            q.push_back(m + vec3(r.gauss(), r.gauss() * .4f, r.gauss() * .3f) * amp);
        }
        q.push_back(pts.back());
        pts.swap(q);
        amp *= .54f;
    }
    float len = length(b - a);
    for (size_t i = 0; i + 1 < pts.size(); i++) {
        float k = float(i) / pts.size();
        float ww = branch == 0 ? w : w * (1 - k * .85f);
        out.push_back({pts[i], pts[i + 1], ww});
        if (branch < 3 && r.u() < (branch == 0 ? 9.f : 4.f) / pts.size()) {
            vec3 dir = normalize(b - a) + vec3(r.gauss() * .75f, -.05f, r.gauss() * .2f);
            float l2 = len * r.range(.12f, .36f) * (1 - k * .6f);
            vec3 e = pts[i] + normalize(dir) * l2;
            e.y = std::max(e.y, 15.f);
            fractal(out, r, pts[i], e, ww * r.range(.28f, .5f), depth - 2 > 2 ? depth - 2 : 2, branch + 1);
        }
    }
}
}  // namespace

void addLightning(const FrameState& fs, PrimList& out) {
    for (const Bolt& b : bolts()) {
        float e = boltEnvelope(b, fs.t);
        if (!b.ground || e < .01f) continue;
        Rng r(b.seed * 977);
        std::vector<Seg> segs;
        float topY = CLOUD_BASE + 60;
        fractal(segs, r, {b.x + r.range(-160, 160), topY, b.z + 60}, {b.x, 0, b.z}, 1, 7, 0);
        for (const Seg& s : segs) {
            vec2 p, q;
            float zp, zq;
            if (!fs.cam.project(s.a, p, zp) || !fs.cam.project(s.b, q, zq)) continue;
            float px = std::max(fs.cam.f * .55f / zp, .75f * fs.S) * (.35f + .65f * s.w);
            float I = e * (.25f + .75f * s.w);
            vec3 c = vec3(.80f, .86f, 1.f) * (9 * I);
            out.push_back(capsule(p, px * 5.f, q, px * 5.f, vec3(.45f, .52f, .85f) * (.05f * I), 1, zp, true));
            out.push_back(capsule(p, px, q, px, c, 1, zp, true));
        }
    }
}
