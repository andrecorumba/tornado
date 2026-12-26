// Rio Paraguai: água com reflexos, margens, embarcações, camalotes, respingos, chuva; e a composição do quadro.
#include "cena.hpp"

namespace {
const vec3 WOOD(.05f, .045f, .04f);

float farBank(float x) { return 1020 + 260 * gFbm(x / 1900, .3f, .6f) + 60 * noise1(x / 140, 3); }
bool leftBank(float x, float z) {  // barranco sob a rampa, como na foto
    if (z < 120 || z > 420) return false;
    float e = -104 - .52f * (z - 200) + 14 * noise1(z / 26, 5) + 5 * noise1(z / 7, 6);
    return x < e;
}

// inclinação da superfície: correnteza + vento + anéis dos impactos
vec2 waves(const Frame& f, float x, float z, float foot) {
    const float c = chop(f.t), t = f.t;
    vec2 s;
    auto oct = [&](float L, float amp, float vx, float vz, float seed) {
        float k = sat(1.6f - 2.2f * foot / L);
        if (k <= 0) return;
        vec3 q((x + vx * t) / (L * 9), seed + t * .035f * 6 / L, (z + vz * t) / (L * 4.5f));
        const float e = .012f;
        float n = gFbm(q);
        s.x += (gFbm(q + vec3(e, 0, 0)) - n) / e * amp * k * .45f;
        s.y += (gFbm(q + vec3(0, 0, e)) - n) / e * amp * k;
    };
    oct(14, .020f * c, 2.2f, 1.0f, .1f);
    oct(4.5f, .026f * c, 2.8f, 2.0f, .37f);
    oct(1.3f, .022f * c + .003f, 1.6f, -1.2f, .71f);
    for (const Splash& p : splashes()) {
        float d = t - p.t;
        if (d < 0 || d > 14) continue;
        float dx = x - p.x, dz = z - p.z, r = std::sqrt(dx * dx + dz * dz) + .1f, fr = 11 * d + 2, w = (r - fr) / (5 + 1.2f * d);
        if (std::fabs(w) > 3) continue;
        float a = .34f * p.m * std::exp(-w * w) * std::sin(w * 5) / (1 + .22f * d) * std::min(1.f, 28 / (r * .3f + 10));
        s.x += a * dx / r; s.y += a * dz / r;
    }
    return s;
}

vec3 waterAt(const Frame& f, const Image& mir, int px, int py, vec3 d) {
    const vec3 C = f.cam.pos;
    const float dist = C.y / std::max(-d.y, 1e-4f), hx = d.x, hzv = d.z;
    const float x = C.x + hx * dist, z = C.z + hzv * dist;
    const float az = std::atan2(d.x, d.z);
    const vec3 hz = horizonColor(f, az);
    const float fogK = 1 - std::exp(-dist / mix(5200.f, 1000.f, sat(f.rain)));
    if (z > farBank(x)) {
        vec3 land = vec3(.020f, .021f, .016f) * f.day * (.7f + .6f * gFbm(x / 300, z / 900, .4f)) + vec3(.03f) * f.flash;
        return mix(land, hz * .42f, fogK);
    }
    const float foot = dist * dist / (f.cam.f * C.y);  // pegada do pixel ao longo do olhar
    const Tornado& T = f.tor;
    if (leftBank(x, z)) {
        float n = gFbm(x / 9, .2f, z / 9), n2 = gFbm(x / 60, .7f, z / 60);
        vec3 g = mix(vec3(.05f, .062f, .022f), vec3(.12f, .10f, .05f), sat(n * 1.4f - .3f) * n2);
        return mix(g * (vec3(.10f, .115f, .13f) * f.day * 2.2f + hz * .18f + vec3(.3f) * f.flash), hz * .42f, fogK);
    }
    vec2 s = waves(f, x, z, std::min(foot, 30.f));
    // vento do vórtice encrespa e espuma a água ao redor
    float rT = std::hypot(x - T.x, z - T.z), near = sat(T.spray) * std::exp(-sqr(rT / (T.rg * 7 + 20)));
    if (near > .02f) {
        float an = std::atan2(z - T.z, x - T.x);
        float n = gFbm(rT / 34 - f.t * .05f, an * 1.1f + f.t * .35f + rT * .012f, .3f) - .5f;
        s.x += n * .5f * near; s.y += n * .5f * near;
    }
    const float cosv = -d.y, F = sat(.03f + .97f * std::pow(1 - sat(cosv + std::fabs(s.y) * .8f), 5.f));
    vec3 refl;
    const float rough = (.008f + .012f * chop(f.t)) * sat(.25f + foot / 3);
    for (int i = 0; i < 4; i++) {  // brilho alongado na vertical
        float j = (i + hash1(uint32_t(px) + uint32_t(py) * 4096u, uint32_t(f.n), uint32_t(i))) / 4 * 2 - 1;
        float my = py + (s.y * 1.6f + std::fabs(s.y) * .5f + j * rough) * f.cam.f, mx = px + (s.x * .7f + j * rough * .1f) * f.cam.f;
        refl += mir.bil(mx, std::max(my, f.cam.cy + 1.5f * f.S)) * .25f;
    }
    vec3 body = vec3(.040f, .046f, .050f) * (f.day * 1.1f) + vec3(.05f, .06f, .08f) * f.flash;
    for (const Light& L : f.lights)
        if (!L.cloud) body += L.col * (.10f / (1 + (sqr(L.pos.x - x) + sqr(L.pos.z - z)) / (L.range2 * 4)));
    vec3 c = mix(body, refl * .92f, F);
    // espuma: cristas, saia do tornado e impactos
    float white = smooth(1.0f, 1.8f, chop(f.t)) * smooth(.61f, .74f, gFbm(x / 26 + f.t * .10f, f.t * .03f, z / 11)) * .5f * sat(2 - foot / 14);
    if (near > .02f) {
        float an = std::atan2(z - T.z, x - T.x);
        white += near * 1.5f * smooth(.45f, .72f, gFbm(rT / 60, an * .8f + f.t * .4f + rT * .010f, f.t * .04f) + .30f * near);
    }
    for (const Splash& p : splashes()) {
        float dt = f.t - p.t;
        if (dt < 0 || dt > 16) continue;
        float r = std::hypot(x - p.x, z - p.z), R = 7 + 22 * p.m * (1 - std::exp(-dt * .7f));
        if (r > R * 1.5f) continue;
        white += .95f * p.m * std::exp(-dt * .17f) * smooth(R * 1.5f, R * .5f, r) * smooth(.38f + .015f * dt, .66f, gFbm(x / 34, dt * .02f, z / 34));
    }
    // rastro dos destroços descendo a correnteza
    white = sat(white);
    vec3 foam = vec3(.62f, .62f, .63f) * (vec3(.11f, .125f, .155f) * f.day * 1.6f + hz * .30f + vec3(.22f, .25f, .33f) * f.flash);
    for (const Light& L : f.lights)
        if (!L.cloud) foam += L.col * (.30f / (1 + (sqr(L.pos.x - x) + sqr(L.pos.z - z)) / L.range2));
    c = mix(c, foam, white);
    // picotado da chuva
    if (f.rain > .05f && dist < 130) {
        float h = hash1(uint32_t(int(std::floor(x * 11)) + 70000), uint32_t(int(std::floor(z * 3))), uint32_t(f.n / 2));
        if (h < f.rain * .05f) c += foam * (.35f * sat(1.4f - dist / 100));
    }
    return mix(c, hz * .42f, fogK * .8f);
}

// ---------------- embarcações e bichos ----------------
void addTug(const Frame& f, PrimList& out, bool m) {  // rebocador da foto: passa sob o arco e vai embora
    const float t = f.t, x = spline(t, {{-1, -8}, {6, -34}, {12, -92}, {18, -196}, {23, -330}}), z = 330 + .08f * -x;
    if (t > 23) return;
    vec3 o{x, .12f * std::sin(t * 1.3f), z}, X{-1, 0, .1f}, Y{.02f * std::sin(t * 1.1f), 1, 0}, Z{.1f, 0, 1};
    auto bx = [&](float a, float y, float w, float h, float d, vec3 c) { addBox(f, out, o + X * a + Y * (y + h), X * w, Y * h, Z * d, c, m); };
    bx(0, -.4f, 9, .95f, 3.2f, vec3(.10f, .10f, .11f));
    bx(7.8f, .9f, 1.0f, .55f, 2.6f, vec3(.10f, .10f, .11f));
    bx(-1, 1.5f, 5.2f, 1.25f, 2.4f, vec3(.55f, .55f, .53f));
    bx(0, 4.0f, 2.9f, 1.15f, 2.1f, vec3(.55f, .55f, .53f));
    bx(.2f, 6.3f, 1.8f, .9f, 1.6f, vec3(.50f, .50f, .48f));
    bx(-3.6f, 4.0f, .5f, 1.3f, .5f, vec3(.30f, .08f, .05f));
    addBar(f, out, o + Y * 8, o + Y * 12.5f, .10f, WOOD, m);
    addBar(f, out, o + Y * 10.6f - X * 1.3f, o + Y * 10.6f + X * 1.3f, .06f, WOOD, m);
    for (int i = 0; i < 4; i++) {
        vec3 P = o + (i == 0 ? Y * 12.6f : X * (-3.4f + 2 * i) + Y * 2.9f - Z * 2.5f);
        if (m) P.y = -P.y;
        vec2 p;
        float zz;
        if (f.cam.project(P, p, zz)) out.push_back(glow(p, (i ? .55f : .4f) * f.cam.f / zz, vec3(1.8f, 1.2f, .55f) * (i ? .35f : 1.0f), zz - 6));
    }
}

void addKayak(const Frame& f, PrimList& out, bool m, int id) {
    // ao verem o tempo fechar, remam de volta para o porto e saem do quadro em segurança
    const float t = f.t;
    float x = id ? spline(t, {{-1, -27}, {8, -24}, {13, -19}, {19, -13}, {22, -12}}) : spline(t, {{-1, -9}, {7, -5}, {11, -1}, {16, 2}, {18, 2}});
    float z = id ? spline(t, {{-1, 92}, {8, 86}, {13, 62}, {19, 30}, {22, 16}}) : spline(t, {{-1, 58}, {7, 53}, {11, 41}, {16, 24}, {18, 15}});
    if (z < 20) return;
    float ph = t * mix(2.6f, 5.2f, smooth(6, 11, t)) + id * 2, turn = smooth(6, 9, t);
    vec3 D = normalize(vec3(mix(-1.f, .25f, turn), 0, mix(.15f, -1.f, turn))), S{D.z, 0, -D.x};
    vec3 o{x, .05f * std::sin(t * 2.1f + id), z}, hull = id ? vec3(.62f, .30f, .08f) : vec3(.70f, .62f, .22f), body(.10f, .055f, .05f);
    for (int i = -4; i < 4; i++) {
        auto P = [&](int k) { float q = k / 4.f; return o + D * (2.05f * q) + vec3(0, .16f + .20f * q * q, 0); };
        addBar(f, out, P(i), P(i + 1), .30f * std::sqrt(1.05f - sqr((i + .5f) / 4.f)), hull, m);
    }
    float lean = .10f * std::sin(ph);
    vec3 hip = o + vec3(0, .35f, 0), sh = hip + vec3(0, .55f, 0) + D * .10f + S * lean, hd = sh + vec3(0, .33f, 0);
    addBar(f, out, hip, sh, .21f, body, m, -.4f);
    addBar(f, out, hd, hd + vec3(0, .06f, 0), .125f, body * .8f, m, -.5f);
    float r = .62f * std::sin(ph);
    vec3 pc = sh + D * .45f + vec3(0, -.18f, 0), pd = normalize(S + vec3(0, r, 0)), a = pc - pd * 1.12f, b = pc + pd * 1.12f;
    addBar(f, out, a, b, .025f, body, m, -.6f);
    addBar(f, out, a - pd * .05f, a - pd * .40f, .10f, body, m, -.6f);
    addBar(f, out, b + pd * .05f, b + pd * .40f, .10f, body, m, -.6f);
    addBar(f, out, sh + S * .18f, pc + pd * .42f, .055f, body, m, -.5f);
    addBar(f, out, sh - S * .18f, pc - pd * .42f, .055f, body, m, -.5f);
}

void addFloaters(const Frame& f, PrimList& out, bool m) {  // camalotes (aguapés) e, depois, entulho flutuante
    for (int i = 0; i < 46; i++) {
        float z = 34 + 330 * std::pow(hash1(i, 101), 1.5f), span = z * 1.7f + 30;
        float x = (fract(hash1(i, 102) - f.t * (.9f + .5f * hash1(i, 103)) / span) - .56f) * span;
        float sz = .5f + 1.6f * hash1(i, 104) * hash1(i, 105) + z * .004f;
        if (std::hypot(x - f.tor.x, z - f.tor.z) < f.tor.rg * 3.5f * sat(f.tor.spray * 2) || leftBank(x, z)) continue;
        for (int k = 0; k < 34; k++) {
            uint32_t h = hashu(uint32_t(i), uint32_t(k), 7);
            vec3 b{x + (u01(h) - .5f) * 2.6f * sz, -.02f, z + (u01(hashu(h)) - .5f) * 1.6f * sz};
            float hh = (.06f + .26f * sqr(u01(hashu(h + 1)))) * sz;
            addBar(f, out, b, b + vec3((u01(hashu(h + 2)) - .5f) * .30f * sz, hh, 0), .055f * sz, vec3(.10f, .19f, .05f) * (.5f + u01(hashu(h + 3))), m);
        }
    }
    const float ap = smooth(35.5f, 40, f.t);
    for (int i = 0; i < 70 && ap > 0; i++) {
        if (hash1(i, 111) > ap) continue;
        float s = 40 + 150 * hash1(i, 112), dr = std::max(0.f, f.t - 34);
        vec3 p = bridgeAt(s, 0, -8 + (30 + 1.3f * dr) * hash1(i, 113)) + vec3(-1.1f * dr * hash1(i, 114), .10f * std::sin(f.t * 1.7f + i), 0);
        float a = hash1(i, 115) * PI, l = .5f + 2.2f * sqr(hash1(i, 116));
        addBox(f, out, p, vec3(std::cos(a), .1f, std::sin(a)) * l, {0, .16f, 0}, vec3(-std::sin(a), 0, std::cos(a)) * (.3f + .3f * l), i % 3 ? vec3(.17f, .12f, .08f) : vec3(.33f, .14f, .09f), m);
    }
}

void addBirds(const Frame& f, PrimList& out) {
    if (f.t > 17) return;
    for (int i = 0; i < 26; i++) {
        float sp = 9 + 4 * hash1(i, 121) + 5 * smooth(8, 14, f.t), row = float(i % 13), wing = i < 13 ? 1.f : -1.f;
        float x = 60 - 11 * f.t * (sp / 10) + 5.2f * row + 2 * noise1(f.t * .7f, uint32_t(i)), y = 34 + 9 * std::sin(f.t * .22f) + wing * 1.7f * row + noise1(f.t * .9f, uint32_t(i + 40)), z = 190 + 3 * row;
        float fl = std::sin(f.t * (8 + 2 * hash1(i, 122)) + i * 1.7f), w = 1.0f;
        vec3 o{x, y, z}, L = o + vec3(-w, .55f * fl + .12f, 0), R = o + vec3(w, .55f * fl + .12f, 0);
        vec3 ml = o + vec3(-w * .45f, .42f * fl + .22f, 0), mr = o + vec3(w * .45f, .42f * fl + .22f, 0);
        for (auto& s : {std::pair{o, ml}, std::pair{ml, L}, std::pair{o, mr}, std::pair{mr, R}}) addBar(f, out, s.first, s.second, .10f, vec3(.06f), false);
    }
}

void addSplashes(const Frame& f, PrimList& out, bool m) {
    int id = 0;
    const vec3 lit = vec3(.12f, .125f, .145f) * f.day * 1.8f + horizonColor(f, 0) * .28f + vec3(.25f, .28f, .36f) * f.flash;
    for (const Splash& p : splashes()) {
        id++;
        float d = f.t - p.t;
        if (d < 0 || d > 5) continue;
        for (int k = 0; k < 13; k++) {  // coluna de água
            float h1 = hash1(id, k, 1), h2 = hash1(id, k, 2), v = (9 + 13 * h1) * std::sqrt(p.m), y = v * d - 4.9f * d * d * .8f;
            if (y < -4) continue;
            vec3 P{p.x + (h2 - .5f) * (5 + 9 * d) * p.m, std::max(y, .5f), p.z - 3 * hash1(id, k, 3)};
            if (m) P.y = -P.y;
            vec2 q;
            float z;
            if (!f.cam.project(P, q, z)) continue;
            float R = (2.6f + 4.2f * d) * p.m * f.cam.f / z;
            out.push_back(puff(q, R, R * 1.35f, lit, .85f * std::exp(-d * .75f), h1 * 7 + id, z - 5));
        }
        if (m) continue;
        for (int k = 0; k < 110; k++) {
            float a = hash1(id, k, 4) * TAU, u = (2 + 9 * hash1(id, k, 5)) * p.m, v = (7 + 17 * hash1(id, k, 6)) * std::sqrt(p.m);
            auto P = [&](float t) { return vec3(p.x + std::cos(a) * u * t, v * t - .5f * 9.81f * t * t, p.z + std::sin(a) * u * t); };
            vec3 A = P(d), B = P(d + .03f);
            if (A.y < 0 || B.y < 0) continue;
            vec2 q, r;
            float z, z2;
            if (f.cam.project(A, q, z) && f.cam.project(B, r, z2)) out.push_back(capsule(q, .16f * f.cam.f / z, r, .10f * f.cam.f / z, lit * 1.2f, .7f, z - 6));
        }
    }
}

// carandá no barranco do porto, em primeiro plano: denuncia a força do vento
void addPalm(const Frame& f, PrimList& out, float x, float z, float base, float h, uint32_t seed) {
    const float t = f.t, w = windAt(t), bend = w * .0052f * h + .10f * std::fabs(w) / 10 * noise1(t * 2.6f, seed);
    auto trunk = [&](float k) { return vec3(x + bend * k * k * 1.0f, base + h * k - .04f * bend * bend * k, z); };
    for (int i = 0; i < 12; i++) addBar(f, out, trunk(i / 12.f), trunk((i + 1) / 12.f), .19f - .004f * i, vec3(.09f, .08f, .07f), false);
    vec3 top = trunk(1);
    for (int i = 0; i < 34; i++) {
        float a = i * 2.39996f, el = mix(-.85f, 1.35f, hash1(seed, i, 2)), fl = noise1(t * (3 + std::fabs(w) * .18f) + i * 3.1f, seed);
        vec3 dir = normalize(vec3(std::cos(a) * std::cos(el) + w * .050f + .14f * fl * (std::fabs(w) / 10), std::sin(el) - .012f * std::fabs(w), std::sin(a) * std::cos(el) * .6f));
        float len = .75f + .55f * hash1(seed, i, 3);
        vec3 tip = top + dir * len, sd = normalize(cross(dir, vec3(0, .25f, 1)));
        addBar(f, out, top, tip, .022f, vec3(.05f, .055f, .03f), false);
        for (int k = 0; k < 21; k++) {  // folha em leque
            float b = mix(-1.9f, 1.9f, k / 20.f), fr = .045f * std::fabs(w) * noise1(t * 9 + k * .8f + i, seed + 5);
            vec3 e = tip + (dir * std::cos(b) + sd * std::sin(b) + vec3(w * .028f, -.10f + .3f * fr, 0)) * (.72f + .10f * hash1(seed, i, uint32_t(k)));
            addBar(f, out, tip, e, .020f, vec3(.055f, .068f, .030f) * (.6f + .8f * hash1(seed, i, uint32_t(k + 50))), false);
        }
    }
}

void addRain(const Frame& f, PrimList& out) {
    const int N = int(2600 * f.rain);
    const vec3 lit = f.ir ? vec3(.32f) : vec3(.22f, .23f, .26f) * f.day + horizonColor(f, 0) * .10f + vec3(.25f) * f.flash;
    for (int i = 0; i < N; i++) {
        float z = 2.5f + 62 * std::pow(hash1(i, 131), 1.6f), v = 8.5f + 2 * hash1(i, 132), hb = z * .85f + 3, cyc = f.t * v / hb + hash1(i, 133);
        uint32_t loop = uint32_t(int(std::floor(cyc)));
        float y = CAM_H + z * .50f + 1.5f - fract(cyc) * hb;
        float x = (hash1(i, 134, loop) - .53f) * z * 1.9f + f.wind * (fract(cyc) - .5f) * hb / v;
        if (y < 0) continue;
        vec3 A{x, y, z}, B{x + f.wind * .013f, y - v * .013f, z};
        vec2 a, b;
        float za, zb;
        if (!f.cam.project(A, a, za) || !f.cam.project(B, b, zb)) continue;
        out.push_back(capsule(a, .0022f * f.cam.f / z + .12f * f.S, b, .0022f * f.cam.f / z + .12f * f.S, lit, (f.ir && z < 14 ? .75f : .38f), z));
    }
    // véus de chuva levados pelo vento
    for (int i = 0; i < 16; i++) {
        float z = 70 + 240 * hash1(i, 141), sp = z * 2.0f, x = (fract(hash1(i, 142) + f.t * f.wind * .0f + f.t * (f.t < 37.6f ? -.13f : .11f) * (.7f + .6f * hash1(i, 143))) - .53f) * sp;
        vec2 p;
        float zz;
        if (!f.cam.project({x, 16 + 20 * hash1(i, 144), z}, p, zz)) continue;
        out.push_back(puff(p, z * .42f * f.cam.f / z, z * .20f * f.cam.f / z, horizonColor(f, 0) * .22f + vec3(.05f, .055f, .062f) * f.day, .20f * f.rain * f.rain, i * 1.37f + f.t * .02f, z));
    }
}
}  // namespace

void renderScene(const Frame& f, Image& out) {
    static Image sky, mir;
    static Vol vol;
    const int W = f.W, H = f.H;
    const float T0 = f.tor.z;
    renderSky(f, sky);
    PrimList bolt;
    addLightning(f, bolt);
    rasterize(sky, bolt, 0, H);
    renderTornado(f, vol);
    // mata da outra margem recortada contra o poente
    parallelRows(H, 8, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                vec3 d = f.cam.ray(float(x), float(y));
                if (d.y < -.012f || d.y > .03f) continue;
                float az = std::atan2(d.x, d.z);
                float tl = .0022f + .0050f * gFbm(az * 2.2f, .13f, .9f) + .0075f * (gFbm(az * 11.f, .4f, .2f) - .42f) + .0036f * (gBill(az * 42.f, .1f, .6f) - .45f);
                vec3 c = vec3(.018f, .018f, .016f) * f.day + horizonColor(f, az) * .075f;
                sky.at(x, y) = mix(sky.at(x, y), c, smooth(tl + .0010f, tl - .0006f, d.y));
            }
    });
    auto over = [&](Image& im, int y0, int y1) {
        parallelRows(y1 - y0, 8, [&](int a, int b) {
            for (int y = a + y0; y < b + y0; y++)
                for (int x = 0; x < W; x++) {
                    float u = x * .5f - .25f, v = y * .5f - .25f;
                    im.at(x, y) = im.at(x, y) * vol.tr.bil(u, v) + vol.rgb.bil(u, v);
                }
        });
    };
    // ---- mundo espelhado, amostrado pela água
    mir.resize(W, H);
    const int hy = std::clamp(int(f.cam.cy - 22 * f.S), 0, H - 1);
    const float shift = 2 * CAM_H * f.cam.f / std::max(T0, 60.f);  // paralaxe do reflexo do funil
    parallelRows(H - hy, 8, [&](int a, int b) {
        for (int y = a + hy; y < b + hy; y++)
            for (int x = 0; x < W; x++) {
                vec3 d = f.cam.ray(float(x), float(y));
                d.y = std::fabs(d.y);
                float z = dot(d, f.cam.F), sx = f.cam.cx + f.cam.f * dot(d, f.cam.R) / z, sy = f.cam.cy - f.cam.f * dot(d, f.cam.U) / z;
                float vy = std::min((sy + shift) * .5f - .25f, (f.cam.cy + 6 * f.S) * .5f);
                mir.at(x, y) = sky.bil(sx, sy) * vol.tr.bil(sx * .5f - .25f, vy) + vol.rgb.bil(sx * .5f - .25f, vy);
            }
    });
    auto byDepth = [](PrimList& l) { std::stable_sort(l.begin(), l.end(), [](const Prim& a, const Prim& b) { return a.z > b.z; }); };
    PrimList mp;
    addTug(f, mp, true); addBridge(f, mp, true); addOrbit(f, mp, true); addSplashes(f, mp, true); addFloaters(f, mp, true);
    for (int k = 0; k < 2; k++) addKayak(f, mp, true, k);
    byDepth(mp);
    rasterize(mir, mp, hy, H);
    // ---- cena direta
    out.resize(W, H);
    parallelRows(H, 6, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                vec3 d = f.cam.ray(float(x), float(y));
                vec3 a = sky.at(x, y);
                float k = sat(.5f - d.y * f.cam.f);  // transição suave no horizonte
                out.at(x, y) = k <= 0 ? a : mix(a, waterAt(f, mir, x, y, {d.x, std::min(d.y, -.0004f), d.z}), k);
            }
    });
    PrimList pl;
    addTug(f, pl, false); addBridge(f, pl, false); addFloaters(f, pl, false); addSplashes(f, pl, false); addBirds(f, pl);
    for (int k = 0; k < 2; k++) addKayak(f, pl, false, k);
    // vegetação do barranco esquerdo
    for (int i = 0; i < 26; i++) {
        float z = 150 + 230 * hash1(i, 151), x = -112 - .52f * (z - 200) - 60 * sqr(hash1(i, 152)), h = 2.2f + 4.5f * hash1(i, 153);
        vec2 p;
        float zz;
        if (!f.cam.project({x, -.2f, z}, p, zz)) continue;
        Prim s;
        s.type = PT::Sprite; s.tex = int16_t(spriteIndex(2, i)); s.z = zz;
        float hp = h * f.cam.f / zz;
        s.p[0] = p.x; s.p[1] = p.y; s.p[2] = hp * 2.4f; s.p[3] = hp; s.p[4] = f.wind * .006f + .02f * noise1(f.t * 3 + i, 9); s.p[5] = i & 1 ? 1.f : -1.f;
        s.c = haze(f, shade(f, {x, 1, z}, {0, .2f, -1}, vec3(.03f, .04f, .02f)), {x, 1, z});
        s.c2 = haze(f, shade(f, {x, 1, z}, {0, 1, 0}, vec3(.10f, .13f, .05f)), {x, 1, z});
        pl.push_back(s);
    }
    byDepth(pl);
    PrimList back, front;
    for (const Prim& p : pl) (p.z > T0 ? back : front).push_back(p);
    rasterize(out, back, 0, H);
    over(out, 0, H);
    addOrbit(f, front, false);
    addPalm(f, front, 14.4f, 29, .5f, 13.0f, 5);
    addPalm(f, front, 16.9f, 30, .5f, 9.6f, 8);
    addRain(f, front);
    byDepth(front);
    rasterize(out, front, 0, H);
}

// ---------------- gotas no domo da câmera ----------------
void lensDrops(const Frame& f, const Image& in, Image& out) {
    out = in;
    if (f.t < 19) return;
    for (int i = 0; i < 190; i++) {
        float tb = 19 + 33 * std::pow(hash1(i, 161), .8f), life = 4 + 7 * hash1(i, 162), a = f.t - tb;
        if (a < 0 || a > life || hash1(i, 163) > .25f + rainAt(tb)) continue;
        float R = (3.2f + 10.5f * std::pow(hash1(i, 164), 3.f)) * f.S * smooth(0, .12f, a) * (1 - .5f * smooth(life * .5f, life, a));
        float run = std::max(0.f, a - life * .45f), x = hash1(i, 165) * f.W + 5 * f.S * noise1(run * 2, uint32_t(i)), y = hash1(i, 166) * f.H + (R > 6 * f.S ? 26 * run * run : 3 * run) * f.S;
        for (int py = std::max(0, int(y - R * 1.3f)); py < std::min(f.H, int(y + R * 1.3f) + 1); py++)
            for (int px = std::max(0, int(x - R)); px < std::min(f.W, int(x + R) + 1); px++) {
                float u = (px - x) / R, v = (py - y) / R;
                v /= v < 0 ? 1.25f : 1.f;
                float r2 = u * u + v * v;
                if (r2 >= 1) continue;
                float k = sat((1 - std::sqrt(r2)) * R * .7f), b = 5 + 9 * r2;
                vec3 c = in.bil(x - u * R * b, y - v * R * b) * ((1.12f - .85f * r2 * r2) * mix(.55f, 1.25f, .5f + .5f * v));
                c += (in.bil(x, y - 60 * f.S) + vec3(.10f)) * (.7f * smooth(.30f, .05f, std::hypot(u + .32f, v + .42f)) * std::min(1.f, f.exposure * .5f));
                out.at(px, py) = mix(out.at(px, py), c, k * .88f);
            }
    }
}
