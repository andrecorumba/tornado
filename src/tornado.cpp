// Funil volumétrico, sub-vórtices, nuvem de detritos e partículas em órbita helicoidal.
#include "render.hpp"

namespace {

struct Vol {
    const FrameState& fs;
    const Tornado& T;
    float hd, rd;           // altura e raio da nuvem de detritos
    float ph[2], wph[2];    // duas fases com crossfade: cisalhamento sem esticar o ruído
    float seedOff[2];

    explicit Vol(const FrameState& f) : fs(f), T(f.tor) {
        hd = (30 + 24 * T.dust) * sat(T.dust * 2.5f);
        rd = T.rg * 1.85f * (.6f + .5f * T.dust);
        const float P = 2.4f;
        for (int i = 0; i < 2; i++) {
            float x = f.t / P + i * .5f, fr = fract(x);
            ph[i] = (fr - .5f) * P;
            wph[i] = 1 - std::fabs(fr * 2 - 1);
            seedOff[i] = std::floor(x) * .317f + i * .5f;
        }
    }
    struct S { float d, dust; };

    // ruído advectado pela rotação
    float swirl(float dx, float y, float dz, float w, float sc, bool bill, float up) const {
        float out = 0;
        for (int i = 0; i < 2; i++) {
            if (wph[i] < .02f) continue;
            float a = w * ph[i] + y * .012f;
            float s = std::sin(a), c = std::cos(a);
            vec3 q((dx * c - dz * s) * sc + seedOff[i], (y - up * ph[i]) * sc * .55f + seedOff[i] * 1.7f, (dx * s + dz * c) * sc);
            out += wph[i] * (bill ? gBill(q) : gFbm(q));
        }
        return out;
    }

    S density(vec3 p, bool hi) const {
        S o{0, 0};
        if (p.y < 0) return o;
        vec2 ax = T.axis(p.y);
        float dx = p.x - ax.x, dz = p.z - ax.y, r = std::sqrt(dx * dx + dz * dz);
        // --- funil
        float R = T.radius(p.y);
        if (T.cond > .16f && p.y > T.tip - 20 && R > .5f && r < R * 2.1f + 14) {
            float q = r / R;
            float w = 2.6f / (.45f + q * q) * (22 / (T.rg + 6));  // rotação diferencial
            float n = swirl(dx, p.y, dz, w, 1 / (R * 2.6f + 34), false, 22);
            float f = 0;
            if (hi) f = swirl(dx, p.y, dz, w * 1.15f, 1 / (R * .75f + 14), true, 30) - .5f;
            float body = 1.02f + (n - .5f) * 1.35f + f * .62f - q;
            float thr = mix(.50f, .0f, T.cond) * (1 - .6f * sat(p.y / T.H));
            o.d = sat((body - thr) * (2.6f + 1.6f * T.cond)) * (.35f + .65f * T.cond);
            // bainha de condensação rasgada
            float sheath = sat((n - .56f + .5f * f) * 4) * sat(1.9f - q) * .20f * T.cond;
            o.d = std::max(o.d, sheath);
            if (p.y < T.tip + 60 && T.tip > 5) o.d *= smooth(T.tip - 20, T.tip + 60, p.y);
        }
        // --- sub-vórtices junto ao solo
        if (T.dust > .3f && p.y < 95 && r < T.rg * 2.6f) {
            for (int i = 0; i < 3; i++) {
                float a = -fs.t * (2.7f + .4f * i) + i * 2.2f + p.y * .012f;
                float ex = dx - std::cos(a) * T.rg * 1.28f, ez = dz - std::sin(a) * T.rg * 1.28f;
                float q = std::sqrt(ex * ex + ez * ez) / (T.rg * (.20f + .0022f * p.y));
                float k = sat(1.25f - q) * smooth(95, 40, p.y) * .75f * sat(T.dust);
                if (k > o.d) { o.d = k; o.dust = .55f; }
            }
        }
        // --- nuvem de terra e detritos
        if (hd > 2 && p.y < hd * 1.7f) {
            float k = p.y / hd;
            float Rd = rd * (.72f + .42f * std::sqrt(k) + .25f * k) * (1 + .12f * std::sin(std::atan2(dz, dx) * 3 + fs.t * 1.7f));
            if (r < Rd * 1.7f) {
                float q = r / Rd, w = 1.15f / (.5f + q);
                float n = swirl(dx, p.y, dz, w, 1 / (T.rg * 3.0f + 20), true, 13);
                float f = hi ? swirl(dx, p.y, dz, w * 1.1f, 1 / (T.rg * 1.2f + 10), false, 17) - .5f : 0;
                float b = 1.0f + (n - .5f) * 1.8f + f * .95f - q - .85f * k * k;
                float d = sat(b * 2.6f) * (1.f - .35f * sat(k)) * sat(T.dust * 1.2f);
                d *= smooth(1.7f, .7f, k);
                if (d > .001f) {
                    o.dust = (o.dust * o.d + d) / (o.d + d);
                    o.d = o.d + d * (1 - o.d);
                }
            }
        }
        if (p.y > T.H - 190) o.d *= smooth(T.H - 40, T.H - 190, p.y);  // funde-se à wall cloud
        return o;
    }
    // limite inferior aproximado da distância até algo denso
    float gap(vec3 p) const {
        vec2 ax = T.axis(p.y);
        float r = std::hypot(p.x - ax.x, p.z - ax.y);
        float g = r - (T.radius(p.y) * 2.0f + 12);
        if (hd > 2) g = std::min(g, std::max(r - rd * 2.3f, (p.y - hd * 1.7f)));
        return g;
    }
};

}  // namespace

void renderTornado(const FrameState& fs, VolLayer& vol) {
    const int dv = vol.div, W = (fs.W + dv - 1) / dv, H = (fs.H + dv - 1) / dv;
    vol.rgb.resize(W, H);
    vol.trans.resize(W, H);
    const Tornado& T = fs.tor;
    const Vol V(fs);
    const vec3 C = fs.cam.pos;
    const vec3 Ls = normalize(vec3(-.82f, .22f, .30f));  // claridade vinda da faixa à esquerda
    parallelRows(H, 4, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                vol.rgb.at(x, y) = vec3();
                vol.trans.at(x, y) = 1;
                if (T.wall <= .02f) continue;
                vec3 d = fs.cam.ray((x + .5f) * dv - .5f, (y + .5f) * dv - .5f);
                if (d.y < -.0125f) continue;
                float hz = std::hypot(d.x, d.z), sc = ((T.x + 25 - C.x) * d.x + (T.z - C.z) * d.z) / (hz * hz);
                float cx = C.x + d.x * sc - T.x - 25, cz = C.z + d.z * sc - T.z;
                const float R = std::max(300.f, V.rd * 2.5f), miss2 = cx * cx + cz * cz;
                if (miss2 > R * R) continue;
                float half = std::sqrt(R * R - miss2) / hz;
                float s = std::max(sc - half, 6.f), sEnd = sc + half;
                if (d.y > 0) sEnd = std::min(sEnd, (CLOUD_BASE - 30 - C.y) / d.y);
                if (d.y < 0) sEnd = std::min(sEnd, C.y / -d.y);
                float jit = hash1(uint32_t(x), uint32_t(y), uint32_t(fs.frame) + 9000);
                float Tr = 1;
                vec3 acc;
                bool first = true;
                for (int i = 0; i < 110 && s < sEnd && Tr > .015f; i++) {
                    vec3 p = C + d * s;
                    float g = V.gap(p);
                    if (g > 6) { s += std::max(g * .8f, 5.f); first = true; continue; }
                    float st = clampf(T.radius(p.y) * .16f, 3.f, 11.f);
                    if (std::hypot(p.x - T.x, p.z - T.z) > T.rg * 2.4f && p.y < T.H * .55f) st = std::max(st, 6.5f);
                    if (first) { s += st * jit; p = C + d * s; first = false; }
                    Vol::S q = V.density(p, true);
                    if (q.d > .004f) {
                        float Rl = std::min(T.radius(p.y) * .62f + 7, 60.f);
                        float o1 = V.density(p + Ls * Rl, false).d, o2 = V.density(p + Ls * (Rl * 2.3f), false).d;
                        float sh = std::exp(-(o1 * 1.7f + o2 * 1.5f));
                        float hrel = sat(p.y / T.H);
                        // céu difuso + luz lateral; mais escuro perto da nuvem
                        vec3 amb = vec3(.052f, .062f, .059f) * (fs.gloom * mix(.9f, .42f, smooth(.12f, .78f, hrel)));
                        vec3 key = mix(vec3(.36f, .385f, .31f), vec3(.13f, .142f, .12f), smooth(.25f, .75f, hrel)) * (fs.gloom * sh);
                        amb *= .55f + .45f * (1 - q.d);
                        // fiapo claro no começo; coluna escura, carregada de terra, no auge
                        float dirty = smooth(19.5f, 29, fs.t) * (1 - .45f * smooth(39, 45, fs.t)) * mix(1.f, .55f, smooth(.25f, .75f, hrel));
                        vec3 alb = mix(vec3(.80f, .82f, .80f), vec3(.24f, .225f, .195f), dirty);
                        alb = mix(alb, mix(vec3(.50f, .39f, .27f), vec3(.27f, .205f, .14f), dirty), sat(q.dust * 1.15f));
                        vec3 lit = amb + key + vec3(.16f, .18f, .24f) * fs.flash;
                        for (const Light& L : fs.lights) {
                            vec3 v = L.pos - p;
                            float r2 = dot(v, v);
                            lit += L.col * (L.cloud ? .55f * std::exp(-std::sqrt(r2) / 520) / (1 + r2 / sqr(330.f)) : 1 / (1 + r2 / L.range2));
                        }
                        vec3 c = alb * lit;
                        float fog = 1 - std::exp(-std::max(0.f, s - 60) / (fs.vis * 1.9f));
                        c = mix(c, mix(hazeColor(fs, d) * .55f, vec3(.09f, .118f, .112f) * fs.gloom, smooth(.03f, .22f, d.y)), fog * .7f);
                        float sig = q.dust > .5f ? .085f : .12f;
                        sig *= mix(1.f, .6f, smooth(.4f, .8f, hrel));
                        float a = 1 - std::exp(-q.d * st * sig);
                        acc += c * (a * Tr);
                        Tr *= 1 - a;
                    }
                    s += st;
                }
                vol.rgb.at(x, y) = acc;
                vol.trans.at(x, y) = Tr;
            }
    });
    // suaviza o grão do jitter
    static Image c2;
    static Plane t2;
    c2.resize(W, H); t2.resize(W, H);
    parallelRows(H, 8, [&](int y0, int y1) {
        static const float k[3] = {.25f, .5f, .25f};
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                vec3 c; float t = 0;
                for (int j = -1; j <= 1; j++)
                    for (int i = -1; i <= 1; i++) {
                        int X = std::clamp(x + i, 0, W - 1), Y = std::clamp(y + j, 0, H - 1);
                        float w = k[i + 1] * k[j + 1];
                        c += vol.rgb.at(X, Y) * w; t += vol.trans.at(X, Y) * w;
                    }
                c2.at(x, y) = c; t2.at(x, y) = t;
            }
    });
    std::swap(c2.d, vol.rgb.d);
    std::swap(t2.d, vol.trans.d);
}

void addTornadoDebris(const FrameState& fs, PrimList& out, bool mirror) {
    const Tornado& T = fs.tor;
    if (T.dust < .1f) return;
    const int N = mirror ? 350 : 2600;
    for (int i = 0; i < N; i++) {
        float a0 = hash1(i, 1) * TAU, rr = hash1(i, 2), big = std::pow(hash1(i, 4), 11.f);
        if (hash1(i, 9) > T.dust) continue;
        float life = 5 + 6 * hash1(i, 5), k = fract(fs.t / life + hash1(i, 6));
        float top = mix(35, 250, sqr(hash1(i, 7))) * (1 - .55f * big);
        auto pos = [&](float t) {
            float kk = k + (t - fs.t) / life;
            float y = top * std::sin(kk * PI) * (1 + .1f * std::sin(t * 2 + i));
            float r = T.rg * (1.05f + 2.9f * std::pow(rr, 1.4f)) * (.75f + .5f * kk);
            float w = 55 / (r * .55f + 22);
            float a = a0 - w * t;
            vec2 c = T.axis(y);
            return vec3(c.x + std::cos(a) * r, std::max(y, .1f), c.y + std::sin(a) * r);
        };
        vec3 A = pos(fs.t), B = pos(fs.t + .017f);
        if (mirror) { A.y = -A.y; B.y = -B.y; }
        vec2 a, b;
        float za, zb;
        if (!fs.cam.project(A, a, za) || !fs.cam.project(B, b, zb) || za < 5) continue;
        float size = (.10f + .30f * hash1(i, 8) + 2.3f * big) * fs.cam.f / za;
        if (size < .10f) continue;
        vec3 col = mix(vec3(.022f, .021f, .018f), vec3(.075f, .072f, .063f), sqr(hash1(i, 10))) * fs.gloom + vec3(.10f) * fs.flash;
        for (const Light& L : fs.lights)
            if (!L.cloud) { vec3 v = L.pos - A; col += L.col * (.25f / (1 + dot(v, v) / L.range2)); }
        float fog = 1 - std::exp(-za / (fs.vis * 1.8f));
        vec3 dir = normalize(A - fs.cam.pos);
        col = mix(col, hazeColor(fs, dir) * .6f, fog * .8f);
        if (big > .25f && !mirror) {  // placas girando
            float an = fs.t * (4 + 5 * hash1(i, 11)) + i, f2 = .25f + .75f * std::fabs(std::sin(fs.t * 6 + i));
            vec2 u{std::cos(an) * size, std::sin(an) * size}, v{-std::sin(an) * size * f2 * .6f, std::cos(an) * size * f2 * .6f};
            Prim p;
            p.type = PT::Poly; p.n = 4; p.z = za; p.c = col * (.7f + .8f * f2); p.a = .92f;
            vec2 q[4] = {a + u + v, a + u - v, a - u - v, a - u + v};
            for (int j = 0; j < 4; j++) { p.p[j * 2] = q[j].x; p.p[j * 2 + 1] = q[j].y; }
            out.push_back(p);
        } else {
            out.push_back(capsule(a, size * .5f, b, size * .4f, col, .85f, za));
        }
    }
}
