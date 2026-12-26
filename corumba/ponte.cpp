// Ponte de captação de água: rampa, arco sobre dois pilares e casa de bombas; e o seu colapso.
#include "cena.hpp"

vec3 shade(const Frame& f, vec3 P, vec3 N, vec3 alb) {
    const vec3 toSun{std::sin(SUN_AZ), .05f, std::cos(SUN_AZ)};
    float up = .5f + .5f * N.y, sun = std::max(0.f, dot(N, toSun)), side = .5f - .5f * N.x;
    vec3 l = vec3(.055f, .068f, .095f) * (f.day * (.10f + 1.7f * up * up)) + vec3(.070f, .034f, .020f) * (f.strip * (.25f + .5f * side)) +
             vec3(1.6f, .62f, .10f) * (f.strip * sun);
    l += vec3(.30f, .34f, .45f) * (f.flash * (.5f + .5f * up));
    for (const Light& L : f.lights) {
        if (L.cloud) continue;
        vec3 v = L.pos - P;
        float r2 = dot(v, v);
        l += L.col * ((.35f + .65f * std::max(0.f, dot(N, v) / std::sqrt(r2 + .01f))) / (1 + r2 / L.range2));
    }
    return alb * l;
}
vec3 haze(const Frame& f, vec3 c, vec3 P) {
    vec3 v = P - f.cam.pos;
    float d = length(v), k = 1 - std::exp(-d / mix(9000.f, 1700.f, sat(f.rain)));
    return mix(c, horizonColor(f, std::atan2(v.x, v.z)) * .42f, k);
}

void addBox(const Frame& f, PrimList& out, vec3 c, vec3 a, vec3 b, vec3 d, vec3 alb, bool mirror, float zBias) {
    const vec3 ax[3] = {a, b, d};
    const vec3 eye = mirror ? vec3(f.cam.pos.x, -f.cam.pos.y, f.cam.pos.z) : f.cam.pos;
    for (int k = 0; k < 3; k++)
        for (float sg : {-1.f, 1.f}) {
            vec3 n = normalize(ax[k]) * sg, fc = c + ax[k] * sg;
            if (dot(n, eye - fc) <= 0) continue;
            vec3 u = ax[(k + 1) % 3], w = ax[(k + 2) % 3], q[4] = {fc + u + w, fc + u - w, fc - u - w, fc - u + w}, r[6];
            int m = 0;
            for (int i = 0; i < 4; i++) {  // recorte em y >= 0
                vec3 p = q[i], e = q[(i + 1) % 4];
                if (p.y >= 0) r[m++] = p;
                if ((p.y >= 0) != (e.y >= 0)) r[m++] = mix(p, e, p.y / (p.y - e.y));
            }
            if (m < 3) continue;
            Prim pr;
            pr.type = PT::Poly; pr.n = uint8_t(m);
            float z = 0;
            bool ok = true;
            for (int i = 0; i < m && ok; i++) {
                vec2 s;
                float zz;
                vec3 p = r[i];
                if (mirror) p.y = -p.y;
                ok = f.cam.project(p, s, zz);
                pr.p[i * 2] = s.x; pr.p[i * 2 + 1] = s.y; z += zz / m;
            }
            if (!ok) continue;
            pr.z = z + zBias;
            pr.c = haze(f, shade(f, fc, n, alb), fc);
            out.push_back(pr);
        }
}
void addBar(const Frame& f, PrimList& out, vec3 a, vec3 b, float r, vec3 alb, bool mirror, float zBias) {
    if (a.y < 0 && b.y < 0) return;
    if (a.y < 0) a = mix(a, b, a.y / (a.y - b.y));
    if (b.y < 0) b = mix(b, a, b.y / (b.y - a.y));
    vec3 m = (a + b) * .5f, c = haze(f, shade(f, m, {0, .4f, -.9f}, alb), m);
    if (mirror) { a.y = -a.y; b.y = -b.y; }
    vec2 p, q;
    float zp, zq;
    if (!f.cam.project(a, p, zp) || !f.cam.project(b, q, zq)) return;
    out.push_back(capsule(p, r * f.cam.f / zp, q, r * f.cam.f / zq, c, 1, std::min(zp, zq) + zBias));
}

namespace {
constexpr float G = 9.81f;
const vec3 CONC(.36f, .345f, .32f), BRICK(.40f, .17f, .115f), RAIL(.16f, .16f, .16f), ROOF(.24f, .23f, .23f);

struct Pose { vec3 c, u, v, w; };  // centro e base (ao longo, para cima, para a câmera)
void rotUV(Pose& p, float a) { vec3 u = p.u, v = p.v; float c = std::cos(a), s = std::sin(a); p.u = u * c + v * s; p.v = v * c - u * s; }
void rotVW(Pose& p, float a) { vec3 v = p.v, w = p.w; float c = std::cos(a), s = std::sin(a); p.v = v * c + w * s; p.w = w * c - v * s; }

// gira em torno de um ponto do plano vertical da ponte
void hinge(Pose& p, float sp, float yp, float a) {
    vec3 o = bridgeAt(sp, yp), d = p.c - o;
    float x = dot(d, BR_U), c = std::cos(a), s = std::sin(a);
    p.c = o + BR_U * (x * c - d.y * s) + vec3(0, x * s + d.y * c, 0) + BR_P * dot(d, BR_P);
    rotUV(p, a);
}
float swing(float d, float acc, float lim) {  // cai acelerando, bate na água e assenta com um solavanco
    if (d <= 0) return 0;
    float a = .5f * acc * d * d;
    if (a < lim) return a;
    float e = d - std::sqrt(2 * lim / acc);
    return lim * (1 + .05f * std::exp(-e * 2.2f) * std::sin(e * 7));
}
// queda livre até o leito, com freio dentro d'água
float fallY(float y0, float d, float rest) {
    float y = y0 - .5f * G * d * d;
    if (y > 0) return y;
    float tw = std::sqrt(2 * std::max(y0, .1f) / G);
    return rest * (1 - std::exp(-(d - tw) * 1.6f));
}

struct Part { int chunk; float t0; };  // t0 = instante em que o bloco se solta
Part partOf(float s) {
    if (s >= SPAN + 1) { int c = int((s - SPAN) / 9); return {20 + c, T_RAMP + .55f * hash1(uint32_t(c), 31) - .05f * c + .1f}; }
    if (s >= 66) { int c = int((s - 66) / 11); return {10 + c, T_SLIP + .10f * (5 - c) + .25f * hash1(uint32_t(c), 32)}; }
    if (s >= 52) return {5, T_ARCH + 1.75f};  // ponta que se quebra ao bater na água
    return {0, 1e9f};
}
float sway(float s, float t) {  // vibração antes de ceder
    float e = smooth(28, 32.5f, t) * (1 - .8f * smooth(37, 40, t));
    return e * (.22f * std::sin(t * 7.3f + s * .035f) + .12f * std::sin(t * 12.1f - s * .06f)) * (.25f + sat((s + 40) / 90));
}
void archHinge(Pose& p, float s, float t) {
    if (s >= 66 && s < SPAN + 1) hinge(p, SPAN, deckY(SPAN) - 2, -(-swing(t - T_ARCH, .62f, .345f)));
    else if (s >= 0 && s < 66) hinge(p, 0, deckY(0) - 2, -swing(t - T_ARCH - .22f, .58f, .34f));
}
Pose deckPose(float s, float t) {
    float y = deckY(s), sl = (deckY(s + 1) - deckY(s - 1)) * .5f, n = 1 / std::sqrt(1 + sl * sl);
    Pose p{bridgeAt(s, y + (t < T_RAMP + 6 ? sway(s, t) : 0)), (BR_U + vec3(0, sl, 0)) * n, (vec3(0, 1, 0) - BR_U * sl) * n, BR_P};
    Part q = partOf(s);
    float d = t - q.t0;
    archHinge(p, s, std::min(t, q.t0));
    if (d > 0) {
        // o bloco gira como corpo rígido em torno do próprio centro
        float sc = q.chunk >= 20 ? SPAN + (q.chunk - 20 + .5f) * 9 : q.chunk >= 10 ? 66 + (q.chunk - 10 + .5f) * 11 : 59;
        Pose c{bridgeAt(sc, deckY(sc)), BR_U, vec3(0, 1, 0), BR_P};
        archHinge(c, sc, q.t0);
        float h1 = hash1(uint32_t(q.chunk), 41) - .5f, h2 = hash1(uint32_t(q.chunk), 42) - .5f, h3 = hash1(uint32_t(q.chunk), 43);
        float dr = std::min(d, 2.4f), a = h1 * 1.5f * dr * std::exp(-.12f * dr), b = h2 * 1.9f * dr * std::exp(-.12f * dr);
        vec3 r = p.c - c.c;
        float x = dot(r, BR_U), yy = r.y, z = dot(r, BR_P), ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
        float x1 = x * ca - yy * sa, y1 = x * sa + yy * ca, y2 = y1 * cb - z * sb, z2 = y1 * sb + z * cb;
        vec3 o = c.c + BR_U * (-5.f * dr * h3) + BR_P * (4.f * h2 * dr);
        o.y = fallY(c.c.y, d, -2.6f - 3.2f * h3);
        p.c = o + BR_U * x1 + vec3(0, y2, 0) + BR_P * z2;
        rotUV(p, a); rotVW(p, b);
    }
    return p;
}
float girder(float s) { return curve(s, {{-60, 2.6f}, {0, 3.1f}, {30, 2.0f}, {66, 1.7f}, {102, 2.0f}, {132, 3.1f}, {160, 2.5f}}); }

void column(const Frame& f, PrimList& out, vec3 base, float h, float r, bool m, vec3 alb = CONC) {
    addBox(f, out, base + vec3(0, h * .5f - 1, 0), BR_U * r, vec3(0, h * .5f + 1, 0), BR_P * r, alb, m, 1.5f);
}

void house(const Frame& f, PrimList& out, bool m) {
    const float t = f.t, y0 = 8.2f, hw = 13.f, hd = 5.5f, hh = 7.4f;
    // estacas
    const float cs[6] = {-10.5f, -5.5f, 0, 4, 8, 11.5f};
    for (int i = 0; i < 6; i++)
        for (float l : {-3.8f, 3.8f}) {
            float cut = i > 3 ? mix(1.f, .45f + .3f * hash1(i, uint32_t(l + 9)), smooth(T_WALLS + .8f, T_WALLS + 1.0f, t)) : 1;
            column(f, out, bridgeAt(HOUSE + cs[i], 0, l), y0 * cut, .95f, m);
        }
    // laje do piso; a ponta direita se parte
    float tilt = swing(t - T_WALLS - .9f, 1.1f, .42f);
    addBox(f, out, bridgeAt(HOUSE - 4, y0), BR_U * 9.f, {0, .45f, 0}, BR_P * hd, CONC, m, .5f);
    Pose fl{bridgeAt(HOUSE + 9, y0), BR_U, {0, 1, 0}, BR_P};
    hinge(fl, HOUSE + 5, y0, -tilt);
    addBox(f, out, fl.c, fl.u * 4.f, fl.v * .45f, fl.w * hd, CONC, m, .5f);
    // paredes em blocos: 8 x 3 na frente, fundo e laterais
    auto block = [&](int id, float s, float lat, float y, float a, float b, vec3 alb) {
        uint32_t h = uint32_t(id);
        float h1 = hash1(h, 51), h2 = hash1(h, 52), h3 = hash1(h, 53);
        float col = hash1(uint32_t(int(s * 4)), uint32_t(int(lat + 20)), 54);  // cada coluna de blocos cai de cima para baixo
        bool stays = y < y0 + 2.6f ? col < .72f : (y < y0 + 5 && col < .30f);
        Pose p{bridgeAt(s, y, lat), BR_U, {0, 1, 0}, BR_P};
        float d = t - (T_WALLS + .15f + .9f * h2 - .02f * (y - y0));
        if (!stays && d > 0) {
            if (h3 < .45f && y > y0 + 4 && d > 0) {  // sugado para dentro do vórtice
                float k = sat(d / 1.0f), an = h1 * TAU - d * 2.6f, r = f.tor.rg * (1.2f + h2);
                float yy = y + 16 * d - 3.0f * d * d;
                if (d > 5) return;
                vec2 ax = f.tor.axis(std::max(yy, 0.f));
                p.c = mix(p.c, vec3(ax.x + std::cos(an) * r, yy, ax.y + std::sin(an) * r), k * k);
            } else {
                p.c += BR_U * (-6 * h2 * std::min(d, 1.6f)) + BR_P * ((h1 - .3f) * 7 * std::min(d, 1.6f));
                p.c.y = fallY(y, d, -5);
            }
            rotUV(p, d * (h1 - .5f) * 5); rotVW(p, d * (h2 - .5f) * 5);
        }
        addBox(f, out, p.c, p.u * a, p.v * (hh / 6), p.w * b, alb, m);
    };
    int id = 0;
    for (int j = 0; j < 3; j++) {
        float y = y0 + .45f + hh / 6 + j * hh / 3;
        for (int i = 0; i < 8; i++) {
            float s = HOUSE - hw + 1.625f + i * 3.25f;
            vec3 col = (i == 3 || i == 4) && j == 1 ? vec3(.62f, .62f, .60f) : i == 0 ? CONC * .8f : BRICK * (.85f + .3f * hash1(uint32_t(id), 6));
            block(id++, s, hd - .2f, y, 1.64f, .2f, col);
            block(id++, s, -hd + .2f, y, 1.64f, .2f, BRICK * .8f);
        }
        for (float e : {-1.f, 1.f}) block(id++, HOUSE + e * (hw - .2f), 0, y, .2f, hd - .4f, BRICK * .7f);
    }
    // janela acesa
    float lit = lampsAt(t);
    if (lit > 0 && t < T_WALLS)
        for (int i = 0; i < 2; i++) {
            vec2 p;
            float z;
            vec3 P = bridgeAt(HOUSE - 1.6f + i * 3.3f, y0 + 4.2f, hd + .1f);
            if (m) P.y = -P.y;
            if (f.cam.project(P, p, z)) out.push_back(glow(p, 1.5f * f.cam.f / z, vec3(1.0f, .62f, .25f) * (.55f * lit), z - 2));
        }
    // cobertura em balanço: seis placas arrancadas em sequência
    for (int i = 0; i < 6; i++) {
        Pose p{bridgeAt(HOUSE - 12.5f + i * 5.f, y0 + hh + .85f + .06f * i), BR_U, {0, 1, 0}, BR_P};
        float d = t - (T_ROOF + .17f * (5 - i)), h1 = hash1(uint32_t(i), 61), h2 = hash1(uint32_t(i), 62);
        if (d > -1.2f && d < 0) { float k = (d + 1.2f) / 1.2f; p.c.y += k * .35f * std::fabs(std::sin(t * 21 + i)); }
        if (d > 0) {
            if (d > 7) continue;
            float an = 1.2f + h1 * 1.5f - 2.3f * d, r = f.tor.rg * (1.3f + .8f * h2), yy = p.c.y + 19 * d - 2.6f * d * d + 4 * h1;
            if (yy < 0) continue;
            vec2 ax = f.tor.axis(yy);
            float k = sat(d / 1.1f);
            p.c = mix(p.c + vec3(0, 7 * d, 0), vec3(ax.x + std::cos(an) * r, yy, ax.y + std::sin(an) * r), k * k * (3 - 2 * k));
            rotUV(p, d * (2.4f + 2 * h1)); rotVW(p, d * (1.8f + 2 * h2));
        }
        addBox(f, out, p.c, p.u * 2.5f, p.v * .4f, p.w * (hd + 1.8f), ROOF, m, d > 0 ? 0 : -1);
    }
}
}  // namespace

const std::vector<Splash>& splashes() {
    static const std::vector<Splash> v = [] {
        std::vector<Splash> o;
        // cada bloco solto: instante em que o centro cruza a superfície
        auto scan = [&](float s, float m) {
            for (float t = T_ROOF; t < 40; t += 1 / 60.f) {
                Pose p = deckPose(s, t);
                if (p.c.y < 1.2f) { o.push_back({t, p.c.x, p.c.z, m}); return; }
            }
        };
        for (float s = SPAN + 5; s < 172; s += 9) scan(s, .8f);
        for (float s = 71; s < SPAN; s += 11) scan(s, 1.f);
        scan(64, 1.25f); scan(56, .8f);
        for (int i = 0; i < 5; i++) { vec3 p = bridgeAt(HOUSE - 8 + 5 * i, 0, 6); o.push_back({T_WALLS + 1.1f + .28f * i, p.x, p.z, .6f}); }
        return o;
    }();
    return v;
}

void addBridge(const Frame& f, PrimList& out, bool m) {
    const float t = f.t, lit = lampsAt(t);
    // pilares
    column(f, out, bridgeAt(0, 0), deckY(0) - 3.2f, 2.1f, m);
    addBox(f, out, bridgeAt(0, deckY(0) - 4.0f), BR_U * 2.7f, {0, .9f, 0}, BR_P * 3.2f, CONC, m);
    column(f, out, bridgeAt(-64, 0), 5.4f, 1.9f, m);
    column(f, out, bridgeAt(-118, 0), 5.2f, 1.9f, m);
    {   // o pilar 2 se parte e tomba, deixando um toco com as ferragens expostas
        const float h = deckY(SPAN) - 3.2f, cut = 6.2f, a = swing(t - T_PIER, 1.5f, 1.85f);
        column(f, out, bridgeAt(SPAN, 0), cut, 2.1f, m);
        Pose p{bridgeAt(SPAN, cut + (h - cut) * .5f), BR_U, {0, 1, 0}, BR_P}, q{bridgeAt(SPAN, h - .8f), BR_U, {0, 1, 0}, BR_P};
        hinge(p, SPAN - 1.6f, cut, a); hinge(q, SPAN - 1.6f, cut, a);
        float sink = 5.5f * smooth(T_PIER + 1.7f, T_PIER + 4.5f, t);
        p.c.y -= sink; q.c.y -= sink;
        addBox(f, out, p.c, p.u * 2.1f, p.v * ((h - cut) * .5f), p.w * 2.1f, CONC, m);
        addBox(f, out, q.c, q.u * 2.7f, q.v * .9f, q.w * 3.2f, CONC, m);
        if (t > T_PIER)
            for (int i = 0; i < 9; i++) {
                vec3 b = bridgeAt(SPAN + 3.6f * (hash1(i, 71) - .5f), cut, 3.6f * (hash1(i, 72) - .5f));
                addBar(f, out, b, b + vec3(-1.2f * hash1(i, 73), 1.0f + 1.6f * hash1(i, 74), .5f * (hash1(i, 75) - .5f)), .06f, RAIL, m, -2);
            }
    }
    // tabuleiro em segmentos de 2,5 m
    const float L = 2.5f;
    int i = 0;
    for (float s = -140; s < HOUSE - 12; s += L, i++) {
        const float sc = s + L * .5f;
        Pose p = deckPose(sc, t);
        if (p.c.y < -6) continue;
        float g = girder(sc) * .5f;
        vec3 alb = CONC * (.90f + .2f * hash1(uint32_t(i), 81));
        if (sc < -8 && hash1(uint32_t(i / 5), 82) < .4f) alb = alb * 1.35f;  // painéis pintados das laterais
        addBox(f, out, p.c - p.v * g, p.u * (L * .52f), p.v * g, p.w * 2.6f, alb, m);
        addBox(f, out, p.c, p.u * (L * .52f), p.v * .22f, p.w * 3.5f, CONC * 1.1f, m, -.3f);
        if (m && (i & 1)) continue;
        for (float sd : {-3.3f, 3.3f}) {
            vec3 o = p.c + p.w * sd;
            addBar(f, out, o - p.u * (L * .5f) + p.v * 1.25f, o + p.u * (L * .5f) + p.v * 1.25f, .055f, RAIL, m, sd > 0 ? -3.f : 0);
            addBar(f, out, o - p.u * (L * .5f) + p.v * .7f, o + p.u * (L * .5f) + p.v * .7f, .035f, RAIL, m, sd > 0 ? -3.f : 0);
            addBar(f, out, o, o + p.v * 1.25f, .05f, RAIL, m, sd > 0 ? -3.f : 0);
        }
        if (i % 9 == 4) {  // postes de luz
            vec3 o = p.c + p.w * 3.2f, top = o + p.v * 5.6f, arm = top - p.w * 1.1f;
            addBar(f, out, o, top, .08f, RAIL, m, -3);
            addBar(f, out, top, arm, .07f, RAIL, m, -3);
            vec3 q = arm;
            if (m) q.y = -q.y;
            vec2 a;
            float z;
            if (lit > .05f && arm.y > 0 && f.cam.project(q, a, z)) {
                out.push_back(glow(a, .42f * f.cam.f / z, vec3(3.4f, 2.2f, .95f) * lit, z - 4));
                out.push_back(glow(a, 2.6f * f.cam.f / z, vec3(.20f, .115f, .04f) * lit, z - 4));
            }
        }
    }
    house(f, out, m);
    // tubulação sob o tabuleiro jorrando depois da ruptura
    float jet = smooth(T_ARCH, T_ARCH + .3f, t) * (1 - smooth(41, 50, t));
    if (jet > 0) {
        Pose p = deckPose(50, t);
        for (int k = 0; k < (m ? 40 : 150); k++) {
            float life = 1.1f, a = fract(t / life + hash1(k, 91)) * life, v = 7 + 3 * hash1(k, 92);
            vec3 b = p.c - p.v * 2.2f + p.u * (v * a) + vec3((hash1(k, 93) - .5f) * 2 * a, -.5f * G * a * a, (hash1(k, 94) - .5f) * 2 * a);
            vec3 e = b + (p.u * v + vec3(0, -G * a, 0)) * .03f;
            if (b.y > 0 && e.y > 0) addBar(f, out, b, e, .10f + .15f * a, vec3(1.1f) * jet, m, -4);
        }
    }
}
