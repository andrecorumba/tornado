// Chão, estrada molhada, postes e fios, vegetação, veículos, capô e tudo que voa perto da câmera.
#include "render.hpp"

namespace {

Image gSky, gRefl;
VolLayer gVol;

vec3 fogged(const FrameState& fs, vec3 c, vec3 P, float extra = 1) {
    vec3 v = P - fs.cam.pos;
    float d = length(v), f = 1 - std::exp(-d / fs.vis * extra);
    vec3 dir = v * (1 / std::max(d, .1f));
    dir.y = std::max(dir.y, 0.f);
    return mix(c, hazeColor(fs, dir) * .78f, f);
}
vec3 lightAt(const FrameState& fs, vec3 P) {  // luz pontual (power flashes, raios próximos)
    vec3 s;
    for (const Light& L : fs.lights)
        if (!L.cloud) { vec3 v = L.pos - P; s += L.col * (1 / (1 + dot(v, v) / L.range2)); }
    return s;
}

// Constrói a lista projetada; com mirror=true projeta a cena espelhada no plano do asfalto.
struct Builder {
    const FrameState& fs;
    PrimList& out;
    bool mirror;
    bool proj(vec3 P, vec2& s, float& z) const {
        if (mirror) P.y = -P.y;
        return fs.cam.project(P, s, z);
    }
    void line(vec3 A, vec3 B, float ra, float rb, vec3 c, float alpha = 1, float bias = 0) {
        vec2 a, b; float za, zb;
        // recorta contra o plano próximo
        float da = dot(A - fs.cam.pos, fs.cam.F), db = dot(B - fs.cam.pos, fs.cam.F);
        if (da < .4f && db < .4f) return;
        if (da < .4f) A = mix(A, B, (.4f - da) / (db - da));
        else if (db < .4f) B = mix(B, A, (.4f - db) / (da - db));
        if (!proj(A, a, za) || !proj(B, b, zb)) return;
        out.push_back(capsule(a, ra * fs.cam.f / za, b, rb * fs.cam.f / zb, fogged(fs, c, (A + B) * .5f), alpha, (za + zb) * .5f + bias));
    }
    void poly(const vec3* P, int n, vec3 c, float alpha = 1, float bias = 0) {
        Prim p;
        p.type = PT::Poly; p.n = uint8_t(n); p.a = alpha;
        float zs = 0;
        vec3 m;
        for (int i = 0; i < n; i++) {
            vec2 s; float z;
            if (!proj(P[i], s, z) || z < .5f) return;
            p.p[i * 2] = s.x; p.p[i * 2 + 1] = s.y;
            zs += z; m += P[i];
        }
        p.z = zs / n + bias;
        p.c = fogged(fs, c, m * (1.f / n));
        out.push_back(p);
    }
    void light(vec3 P, float r, vec3 c, float minPx) {
        vec2 s; float z;
        if (!proj(P, s, z)) return;
        float R = std::max(r * fs.cam.f / z, minPx * fs.S), fog = std::exp(-z / (fs.vis * 1.6f)) * smooth(1.5f, 11.f, z);
        out.push_back(glow(s, R, c * fog, z - .4f));
    }
};

// ---------------------------------------------------------------- vegetação
struct Tree { float x, z, h; int tex; bool flip; int kind; float tone; };
const std::vector<Tree>& trees() {
    static const std::vector<Tree> v = [] {
        std::vector<Tree> o;
        Rng r(2026);
        auto add = [&](float x, float z, float h, int kind) {
            o.push_back({x, z, h, spriteIndex(kind, int(r.u() * 100)), r.u() < .5f, kind, r.range(.7f, 1.3f)});
        };
        // composição da abertura
        add(-56, 226, 21, 0); add(93, 236, 17.5f, 0);
        add(-74, 205, 7.5f, 2); add(-62, 222, 5.5f, 2); add(-54, 230, 5, 2); add(-47, 236, 4.6f, 2);
        add(-90, 400, 5, 2); add(-100, 210, 4, 2);
        for (int i = 0; i < 26; i++) add(29 + r.u() * 30, 160 + r.u() * 75, r.range(15, 22), 1);
        for (int i = 0; i < 9; i++) add(31 + r.u() * 32, 158 + r.u() * 40, r.range(3, 5.5f), 2);
        // resto do percurso
        for (int i = 0; i < 130; i++) {
            float z = 270 + i * 21 + r.range(-8, 8);
            for (int side = -1; side <= 1; side += 2) {
                float u = r.u();
                if (z > 640 && z < 1010 && u < .55f) u += .4f;
                float x = side * (24 + 210 * sqr(r.u()));
                if (u < .16f) add(x, z, r.range(14, 21), 0);
                else if (u < .52f) add(x, z, r.range(2.5f, 6), 2);
                else if (u < .60f && (z < 640 || z > 1100)) {
                    int n = 9 + int(r.u() * 14);
                    for (int k = 0; k < n; k++) add(x + side * r.u() * 34, z + r.u() * 34, r.range(13, 21), 1);
                    for (int k = 0; k < 4; k++) add(x + side * r.u() * 34, z - 2 + r.u() * 20, r.range(2.5f, 5), 2);
                }
            }
        }
        // linha distante
        for (int i = 0; i < 150; i++) {
            float s = r.u() < .5f ? -1.f : 1.f;
            add(s * (150 + 1300 * r.u()), 900 + 2100 * r.u(), r.range(6, 19), r.u() < .3f ? 0 : 2);
        }
        std::sort(o.begin(), o.end(), [](const Tree& a, const Tree& b) { return a.z > b.z; });
        return o;
    }();
    return v;
}
void addTrees(Builder& B) {
    const FrameState& fs = B.fs;
    const Tornado& T = fs.tor;
    static const float aspect[4] = {512.f / 560, 256.f / 640, 512.f / 210, 200.f / 128};
    int id = 0;
    for (const Tree& t : trees()) {
        id++;
        float dz = t.z - fs.cam.pos.z;
        if (dz < 2.5f || dz > 2600 || std::fabs(t.x - fs.cam.pos.x) > dz * .95f + 25) continue;
        vec2 s; float z;
        if (!B.proj({t.x, 0, t.z}, s, z)) continue;
        float h = t.h * fs.cam.f / z;
        if (h < .8f) continue;
        // perto do tornado as árvores dobram na direção do vento circulante
        float tx = t.x - T.x, tzz = t.z - T.z, dt = std::sqrt(tx * tx + tzz * tzz);
        float near = T.dust * std::exp(-dt / 110);
        float gust = fs.wind * .0045f * (1 + .5f * noise1(fs.t * 2.1f + id * .37f, 3)) + .010f * std::sin(fs.t * 3.1f + id);
        gust += near * (tzz > 0 ? -1 : 1) * .75f;
        gust = clampf(gust, -.6f, .6f) * (t.kind == 2 ? .35f : .75f);
        Prim p;
        p.type = PT::Sprite; p.tex = int16_t(t.tex); p.z = z;
        p.p[0] = s.x; p.p[1] = s.y + .01f * h; p.p[2] = h * aspect[t.kind]; p.p[3] = B.mirror ? -h : h;
        p.p[4] = gust; p.p[5] = t.flip ? -1.f : 1.f;
        vec3 P{t.x, t.h * .5f, t.z}, L = lightAt(fs, P);
        float g = fs.gloom;
        p.c = fogged(fs, vec3(.0050f, .0068f, .0050f) * (g * t.tone) + L * .02f + vec3(.02f) * fs.flash, P, .8f);
        p.c2 = fogged(fs, vec3(.027f, .034f, .021f) * (g * t.tone) + L * .13f + vec3(.12f, .13f, .16f) * fs.flash, P, .8f);
        B.out.push_back(p);
    }
    if (B.mirror) return;
    // capim na beira da pista e no campo próximo
    int k0 = int(std::floor(fs.cam.pos.z / .30f));
    for (int k = k0 + 6; k < k0 + 330; k++)
        for (int side = 0; side < 4; side++) {
            uint32_t hs = hashu(uint32_t(k), uint32_t(side), 71);
            if (u01(hs) > .75f) continue;
            float x = 5.9f + 9.f * sqr(u01(hashu(hs))) + (side >= 2 ? 1.5f : 0);
            if (side & 1) x = -x;
            float zz = (k + u01(hs + 5)) * .30f, hh = mix(.16f, .50f, sqr(u01(hashu(hs + 9))));
            vec2 s; float z;
            if (!fs.cam.project({x, 0, zz}, s, z) || z < 1.5f || s.x < -90 || s.x > fs.W + 90) continue;
            float h = hh * fs.cam.f / z;
            Prim p;
            p.type = PT::Sprite; p.tex = int16_t(spriteIndex(3, int(hs % 97))); p.z = z;
            p.p[0] = s.x; p.p[1] = s.y + 1; p.p[2] = h * 1.7f; p.p[3] = h;
            p.p[4] = clampf(fs.wind * .018f * (1 + .5f * noise1(fs.t * 4 + zz * .15f, 8)), -.6f, .6f); p.p[5] = 1;
            vec3 P{x, .2f, zz}, L = lightAt(fs, P);
            float fade = smooth(105, 60, z);
            p.a = fade;
            p.c = vec3(.011f, .014f, .009f) * fs.gloom + L * .02f;
            p.c2 = vec3(.040f, .045f, .024f) * fs.gloom + L * .13f + vec3(.12f, .13f, .13f) * fs.flash;
            B.out.push_back(p);
        }
}

// ---------------------------------------------------------------- rede elétrica
vec3 polePoint(const FrameState& fs, int i, float h, float side) {
    float a = poleTilt(i, fs.t);
    float dir = i % 2 ? .55f : -.35f;  // queda em direção à pista, com desvio longitudinal
    vec3 up = normalize(vec3(-std::sin(a) * .85f, std::cos(a), std::sin(a) * dir));
    vec3 ri = normalize(cross(up, vec3(0, 0, 1)));
    return vec3(POLE_X, 0, poleZ(i)) + up * h + ri * side;
}
void addPoles(Builder& B) {
    const FrameState& fs = B.fs;
    int i0 = std::max(0, int((fs.cam.pos.z - 26) / POLE_STEP) - 1);
    const vec3 wood = vec3(.013f, .013f, .012f) * fs.gloom + vec3(.09f) * fs.flash;
    static const float off[4] = {-1.15f, .28f, 1.15f, .12f}, hgt[4] = {9.75f, 10.35f, 9.75f, 7.1f};
    for (int i = i0; i < i0 + 27; i++) {
        vec3 base{POLE_X, 0, poleZ(i)};
        vec3 L = lightAt(fs, base + vec3(0, 6, 0)) * .12f;
        vec3 c = wood + L;
        B.line(base, polePoint(fs, i, 10.3f, 0), .17f, .11f, c);
        B.line(polePoint(fs, i, 9.6f, -1.3f), polePoint(fs, i, 9.6f, 1.3f), .07f, .07f, c * .9f, 1, -.05f);
        B.line(polePoint(fs, i, 8.9f, 0), polePoint(fs, i, 9.55f, -.8f), .03f, .03f, c * .9f);
        B.line(polePoint(fs, i, 8.9f, 0), polePoint(fs, i, 9.55f, .8f), .03f, .03f, c * .9f);
        if (!B.mirror)
            for (int k = 0; k < 3; k++) B.line(polePoint(fs, i, hgt[k] - .16f, off[k]), polePoint(fs, i, hgt[k] + .04f, off[k]), .06f, .045f, vec3(.09f, .10f, .095f) * fs.gloom + L, 1, -.06f);
        if (i % 3 == 0) B.line(polePoint(fs, i, 7.4f, .36f), polePoint(fs, i, 8.3f, .36f), .24f, .24f, vec3(.060f, .066f, .064f) * fs.gloom + L * 1.5f, 1, -.08f);
        // vãos de fio
        float disturb = 0;
        for (int j = i - 1; j <= i + 2; j++) { float d = fs.t - poleFallTime(j); if (d > -.3f && d < 5) disturb += std::exp(-std::max(d, 0.f) * .8f); }
        for (int k = 0; k < 4; k++) {
            vec3 a = polePoint(fs, i, hgt[k], off[k]), b = polePoint(fs, i + 1, hgt[k], off[k]), prev = a;
            int n = B.mirror ? 6 : (disturb > .01f ? 40 : 14);
            float sag = k == 3 ? 1.25f : .85f;
            for (int s = 1; s <= n; s++) {
                float q = float(s) / n, u = 4 * q * (1 - q);
                vec3 p = mix(a, b, q);
                p.y -= sag * u;
                p.x += u * (fs.wind * .016f * (1 + .6f * std::sin(fs.t * 2.4f + i + k)));
                if (disturb > .01f) {  // chicote
                    p.x += disturb * 1.9f * std::sin(q * PI * 3 + fs.t * 17 + k) * u;
                    p.y += disturb * 1.5f * std::sin(q * PI * 2 - fs.t * 21 + k * 2) * u;
                }
                p.y = std::max(p.y, .05f);
                B.line(prev, p, k == 3 ? .022f : .015f, k == 3 ? .022f : .015f, vec3(.016f, .018f, .017f) * fs.gloom + L * .4f);
                prev = p;
            }
        }
    }
    // cerca
    if (!B.mirror) {
        int f0 = int(fs.cam.pos.z / 4.5f);
        for (int side = -1; side <= 1; side += 2)
            for (int k = f0; k < f0 + 34; k++) {
                float z = k * 4.5f, x = side * 14.5f, h = 1.15f + .12f * hash1(k, side + 3);
                float lean = .10f * (hash1(k, side + 9) - .5f), ln = .10f * (hash1(k + 1, side + 9) - .5f);
                B.line({x, 0, z}, {x + lean, h, z}, .05f, .045f, vec3(.045f, .043f, .036f) * fs.gloom + vec3(.08f) * fs.flash);
                for (int w = 0; w < 3; w++) {
                    float y = .4f + .33f * w;
                    B.line({x + lean * y, y, z}, {x + ln * y, y, z + 4.5f}, .008f, .008f, vec3(.05f) * fs.gloom);
                }
            }
    }
    // arcos elétricos nos postes atingidos
    for (const PowerFlash& f : powerFlashes()) {
        float e = flashEnvelope(f, fs.t);
        if (e < .02f) continue;
        vec3 P = polePoint(fs, f.pole, 9.2f, 0);
        B.light(P, 1.6f, vec3(3.5f, 11.f, 9.5f) * e, 3);
        B.light(P, 7.f, vec3(.10f, .52f, .46f) * e, 10);
        B.light(P, 24.f, vec3(.018f, .085f, .085f) * e, 30);
        if (B.mirror) continue;
        Rng r(uint32_t(fs.frame) * 91 + uint32_t(f.pole));
        for (int k = 0; k < 7; k++) {  // arcos ramificados, novos a cada quadro
            vec3 p = P;
            vec3 dir = normalize(vec3(r.gauss(), r.gauss(), r.gauss() * .3f));
            for (int s = 0; s < 6; s++) {
                vec3 q = p + (dir + vec3(r.gauss(), r.gauss(), 0) * .8f) * .55f;
                vec2 a, b; float za, zb;
                if (B.proj(p, a, za) && B.proj(q, b, zb)) B.out.push_back(capsule(a, .06f * fs.cam.f / za, b, .05f * fs.cam.f / zb, vec3(5, 12, 11) * e, 1, za - 1, true));
                p = q;
            }
        }
        for (int k = 0; k < 46; k++) {  // faíscas em queda
            float age = fs.t - f.t - hash1(k, f.pole, 1) * f.dur;
            if (age < 0 || age > 1.3f) continue;
            vec3 v{(hash1(k, f.pole, 2) - .5f) * 15 + fs.wind * .25f, hash1(k, f.pole, 3) * 9, (hash1(k, f.pole, 4) - .5f) * 10};
            auto at = [&](float a) { return P + v * a + vec3(0, -4.9f * a * a, 0); };
            vec3 p = at(age), q = at(age + .025f);
            if (p.y < 0) continue;
            vec2 a, b; float za, zb;
            if (B.proj(p, a, za) && B.proj(q, b, zb)) B.out.push_back(capsule(a, .05f * fs.cam.f / za, b, .03f * fs.cam.f / zb, vec3(7, 4.2f, 1.6f) * (1 - age / 1.3f), 1, za, true));
        }
    }
}

// ---------------------------------------------------------------- veículos
struct Vehicle {
    int kind = 0;  // 0 sedã, 1 picape, 2 caminhão-baú
    vec3 pos;
    float yaw = 0, pitch = 0, roll = 0;
    vec3 col;
    float head = 0, tail = 0, hazard = 0, spray = 0;
};
void addVehicle(Builder& B, const Vehicle& v) {
    const FrameState& fs = B.fs;
    float cy = std::cos(v.yaw), sy = std::sin(v.yaw), cp = std::cos(v.pitch), sp = std::sin(v.pitch), cr = std::cos(v.roll), sr = std::sin(v.roll);
    auto rot = [&](vec3 p) {  // rolagem, arfagem, guinada
        p = {p.x * cr - p.y * sr, p.x * sr + p.y * cr, p.z};
        p = {p.x, p.y * cp - p.z * sp, p.y * sp + p.z * cp};
        return vec3(p.x * cy + p.z * sy, p.y, -p.x * sy + p.z * cy);
    };
    auto X = [&](vec3 p) { return v.pos + rot(p); };
    vec3 cam = fs.cam.pos;
    if (B.mirror) cam.y = -cam.y;
    vec3 L = lightAt(fs, v.pos);
    float baseZ = 0;
    { vec2 s; if (!B.proj(X({0, .6f, 0}), s, baseZ)) return; if (baseZ < 2.2f) return; }
    float order = 0;
    // mat: 0 lataria, 1 vidro, 2 borracha/plástico
    auto face = [&](std::initializer_list<vec3> pts, vec3 col, int mat, bool cull = true) {
        vec3 P[6]; int n = 0;
        for (vec3 p : pts) P[n++] = X(p);
        vec3 N = normalize(cross(P[1] - P[0], P[2] - P[0]));
        if (dot(N, cam - P[0]) < 0) { if (cull) return; N = -N; }
        float sky = .5f + .5f * N.y;
        vec3 c = col * (vec3(.10f, .115f, .105f) + vec3(.52f, .58f, .52f) * (sky * sky)) * fs.gloom;
        vec3 V = normalize(cam - P[0]);
        float fr = .04f + .96f * std::pow(1 - sat(dot(N, V)), 5.f);
        if (mat == 1) c = vec3(.010f, .012f, .012f) + vec3(.30f, .34f, .30f) * (fs.gloom * (fr + .10f + .22f * sat(N.y)));
        else if (mat == 0) c += vec3(.35f, .4f, .35f) * (fs.gloom * fr * .5f * sat(sky + .1f));
        c += L * (col * .5f + vec3(.03f)) + vec3(.6f, .65f, .8f) * (fs.flash * .3f) * (col + vec3(.05f));
        order -= .0004f;
        size_t k = B.out.size();
        B.poly(P, n, c);
        if (B.out.size() > k) B.out.back().z = baseZ + order;
    };
    auto box = [&](float hw, float y0, float y1, float z0, float z1, vec3 c, int m) {
        face({{-hw, y0, z1}, {hw, y0, z1}, {hw, y1, z1}, {-hw, y1, z1}}, c, m);
        face({{hw, y0, z0}, {-hw, y0, z0}, {-hw, y1, z0}, {hw, y1, z0}}, c, m);
        face({{hw, y0, z1}, {hw, y0, z0}, {hw, y1, z0}, {hw, y1, z1}}, c, m);
        face({{-hw, y0, z0}, {-hw, y0, z1}, {-hw, y1, z1}, {-hw, y1, z0}}, c, m);
        face({{-hw, y1, z1}, {hw, y1, z1}, {hw, y1, z0}, {-hw, y1, z0}}, c, m);
        face({{-hw, y0, z0}, {hw, y0, z0}, {hw, y0, z1}, {-hw, y0, z1}}, c * .4f, m);
    };
    auto wheel = [&](float x, float z, float r, float w, bool tread = true) {
        float s = x > 0 ? 1.f : -1.f;
        for (int ring = 0; ring < 2; ring++) {
            float R = ring ? r * .55f : r, xo = x + s * (w * .5f + ring * .01f);
            vec3 q[6];
            for (int h = 0; h < 2; h++) {  // dodecágono em duas metades convexas
                for (int k = 0; k < 6; k++) { float a = (h * 6 + k * 1.2f) * TAU / 12 * s; q[k] = {xo, r + std::sin(a) * R, z - std::cos(a) * R}; }
                face({q[0], q[1], q[2], q[3], q[4], q[5]}, ring ? vec3(.22f) : vec3(.03f), 2, false);
            }
        }
        if (!tread) return;
        face({{x - w * .5f, 0, z + r}, {x + w * .5f, 0, z + r}, {x + w * .5f, r * 1.6f, z + r * .8f}, {x - w * .5f, r * 1.6f, z + r * .8f}}, vec3(.02f), 2, false);
        face({{x - w * .5f, 0, z - r}, {x + w * .5f, 0, z - r}, {x + w * .5f, r * 1.6f, z - r * .8f}, {x - w * .5f, r * 1.6f, z - r * .8f}}, vec3(.02f), 2, false);
    };
    float hw, zf, zr, yl;
    if (v.pos.y < .3f && !B.mirror) {  // sombra de contato
        vec2 s; float z;
        if (B.proj({v.pos.x, .02f, v.pos.z}, s, z)) {
            float w = (v.kind == 2 ? 1.5f : 1.15f) * fs.cam.f / z;
            Prim p = puff(s, w, std::max(1.2f, w * .16f), vec3(.004f), .8f, .3f, baseZ + .01f);
            B.out.push_back(p);
        }
    }
    if (v.kind == 2) {
        hw = 1.2f; zf = 3.9f; zr = -4.1f; yl = .95f;
        wheel(-1.0f, 2.9f, .5f, .3f); wheel(1.0f, 2.9f, .5f, .3f); wheel(-1.0f, -2.6f, .5f, .5f); wheel(1.0f, -2.6f, .5f, .5f);
        box(1.0f, .45f, .95f, -4, 3.8f, vec3(.04f), 2);
        bool front = dot(rot({0, 0, 1}), cam - v.pos) > 0;
        auto cargo = [&] {
            box(1.25f, .95f, 3.5f, -4.1f, 1.9f, vec3(.50f, .51f, .49f), 0);
            for (int k = 0; k < 5; k++) for (float s : {-1.255f, 1.255f}) {
                float z = -3.6f + k * 1.2f;
                if (s > 0) face({{s, 1.0f, z + .05f}, {s, 1.0f, z}, {s, 3.45f, z}, {s, 3.45f, z + .05f}}, vec3(.2f), 2);
                else face({{s, 1.0f, z}, {s, 1.0f, z + .05f}, {s, 3.45f, z + .05f}, {s, 3.45f, z}}, vec3(.2f), 2);
            }
        };
        auto cab = [&] {
            box(1.15f, .6f, 1.75f, 2.0f, 3.9f, v.col, 0);
            box(1.10f, 1.75f, 2.75f, 2.1f, 3.75f, v.col, 0);
            face({{-.98f, 1.75f, 3.78f}, {.98f, 1.75f, 3.78f}, {.93f, 2.58f, 3.77f}, {-.93f, 2.58f, 3.77f}}, vec3(.02f), 1);
            face({{1.12f, 1.8f, 3.5f}, {1.12f, 1.8f, 2.6f}, {1.11f, 2.5f, 2.6f}, {1.11f, 2.5f, 3.4f}}, vec3(.02f), 1);
            face({{-1.12f, 1.8f, 2.6f}, {-1.12f, 1.8f, 3.5f}, {-1.11f, 2.5f, 3.4f}, {-1.11f, 2.5f, 2.6f}}, vec3(.02f), 1);
            face({{-.75f, .95f, 3.92f}, {.75f, .95f, 3.92f}, {.75f, 1.5f, 3.92f}, {-.75f, 1.5f, 3.92f}}, vec3(.05f), 2);
            face({{-1.15f, .5f, 3.94f}, {1.15f, .5f, 3.94f}, {1.15f, .85f, 3.94f}, {-1.15f, .85f, 3.94f}}, vec3(.25f), 2);
        };
        if (front) { cargo(); cab(); } else { cab(); cargo(); }
    } else {
        hw = .88f; zf = 2.15f; zr = -2.1f; yl = .68f;
        bool pk = v.kind == 1;
        if (pk) { yl = .88f; zf = 2.4f; zr = -2.5f; }
        float y0 = pk ? .45f : .28f, yb = pk ? 1.12f : .90f, yh = pk ? 1.05f : .80f, yr = pk ? 1.62f + .1f : 1.42f;
        float wr = pk ? .39f : .32f;
        wheel(-.78f, 1.35f, wr, .22f); wheel(.78f, 1.35f, wr, .22f); wheel(-.78f, -1.35f, wr, .22f); wheel(.78f, -1.35f, wr, .22f);
        float za = pk ? .95f : 1.0f;  // base do para-brisa
        float zc = pk ? -.95f : -1.45f, zt0 = pk ? .25f : .15f, zt1 = pk ? -.75f : -.85f, hr = .64f;
        float yf = yh - .16f;
        // carroceria
        face({{-hw, y0, zf}, {hw, y0, zf}, {hw * .97f, yf, zf - .03f}, {-hw * .97f, yf, zf - .03f}}, v.col, 0);
        face({{-hw * .97f, yf, zf - .03f}, {hw * .97f, yf, zf - .03f}, {hw * .9f, yh, zf - .35f}, {-hw * .9f, yh, zf - .35f}}, v.col, 0);
        face({{-hw * .9f, yh, zf - .35f}, {hw * .9f, yh, zf - .35f}, {hw * .92f, yb, za}, {-hw * .92f, yb, za}}, v.col, 0);
        face({{hw, y0, zr}, {-hw, y0, zr}, {-hw * .96f, yb, zr + .05f}, {hw * .96f, yb, zr + .05f}}, v.col, 0);
        for (float s : {-1.f, 1.f}) {
            vec3 q[6] = {{s * hw, y0, zf}, {s * hw, y0, zr}, {s * hw * .96f, yb, zr + .05f}, {s * hw * .92f, yb, za}, {s * hw * .9f, yh, zf - .35f}, {s * hw * .97f, yf, zf - .03f}};
            if (s > 0) face({q[0], q[1], q[2], q[3], q[4], q[5]}, v.col, 0);
            else face({q[5], q[4], q[3], q[2], q[1], q[0]}, v.col, 0);
            for (float wz : {1.35f, -1.35f}) {  // caixas de roda
                float R = wr * 1.18f, xo = s * hw * 1.004f;
                face({{xo, y0, wz - R}, {xo, wr, wz - R}, {xo, wr + R * .8f, wz - R * .6f}, {xo, wr + R * .8f, wz + R * .6f}, {xo, wr, wz + R}, {xo, y0, wz + R}}, vec3(.02f), 2, false);
            }
        }
        for (float wx : {-.80f, .80f}) for (float wz : {1.35f, -1.35f}) wheel(wx, wz, wr, .22f, false);
        if (pk) face({{-hw * .92f, yb, za}, {hw * .92f, yb, za}, {hw * .92f, yb, zr + .05f}, {-hw * .92f, yb, zr + .05f}}, vec3(.05f), 2);
        else face({{-hw * .92f, yb, zc}, {hw * .92f, yb, zc}, {hw * .92f, yb, zr + .05f}, {-hw * .92f, yb, zr + .05f}}, v.col, 0);
        // cabine
        float hb = hw * .92f;
        face({{-hb, yb, za}, {hb, yb, za}, {hr, yr, zt0}, {-hr, yr, zt0}}, vec3(.02f), 1);
        face({{hb, yb, zc}, {-hb, yb, zc}, {-hr, yr, zt1}, {hr, yr, zt1}}, vec3(.02f), 1);
        face({{hb, yb, za}, {hb, yb, zc}, {hr, yr, zt1}, {hr, yr, zt0}}, vec3(.02f), 1);
        face({{-hb, yb, zc}, {-hb, yb, za}, {-hr, yr, zt0}, {-hr, yr, zt1}}, vec3(.02f), 1);
        face({{-hr, yr, zt0}, {hr, yr, zt0}, {hr, yr, zt1}, {-hr, yr, zt1}}, v.col, 0);
        // grade, para-choque, placa
        face({{-.5f, y0 + .12f, zf + .01f}, {.5f, y0 + .12f, zf + .01f}, {.5f, yf - .06f, zf}, {-.5f, yf - .06f, zf}}, vec3(.025f), 2);
        face({{-.22f, y0 + .06f, zf + .03f}, {.22f, y0 + .06f, zf + .03f}, {.22f, y0 + .19f, zf + .03f}, {-.22f, y0 + .19f, zf + .03f}}, vec3(.6f), 2);
        face({{.22f, y0 + .16f, zr - .02f}, {-.22f, y0 + .16f, zr - .02f}, {-.22f, y0 + .30f, zr - .02f}, {.22f, y0 + .30f, zr - .02f}}, vec3(.6f), 2);
    }
    // luzes
    vec3 fw = rot({0, 0, 1});
    float facing = dot(fw, normalize(cam - v.pos));
    if (v.head > 0 && facing > 0) {
        float f = std::pow(facing, 3.f) * v.head;
        for (float s : {-1.f, 1.f}) {
            vec3 P = X({s * hw * .74f, yl, zf + .05f});
            B.light(P, .13f, vec3(15, 14.2f, 12) * f, 1.35f);
            B.light(P, .42f, vec3(.85f, .82f, .70f) * f, 4.5f);
            B.light(P, 1.5f, vec3(.055f, .054f, .048f) * f, 17);
        }
    }
    if (v.tail > 0 && facing < .1f)
        for (float s : {-1.f, 1.f}) {
            vec3 P = X({s * hw * .80f, yl + .12f, zr - .04f});
            B.light(P, .10f, vec3(4.2f, .22f, .10f) * v.tail, 1.2f);
            B.light(P, .40f, vec3(.26f, .014f, .008f) * v.tail, 4.f);
        }
    if (v.hazard > 0 && fract(fs.t * 1.45f) < .5f)
        for (float s : {-1.f, 1.f})
            for (float z : {zf, zr}) {
                vec3 P = X({s * hw * .95f, yl, z});
                B.light(P, .12f, vec3(6.5f, 2.7f, .25f) * v.hazard, 1.5f);
                B.light(P, .6f, vec3(.32f, .13f, .012f) * v.hazard, 6.5f);
            }
    // spray
    if (v.spray > 0 && !B.mirror) {
        float back = v.head > 0 ? 1.f : -1.f;
        for (int k = 0; k < 22; k++) {
            float ph = fract(hash1(k, v.kind + 7) + fs.t * 1.9f), d = 1.0f + ph * 15 * v.spray;
            vec3 P = v.pos + vec3((hash1(k, 3) - .5f) * 2.2f * (1 + ph), .35f + ph * 1.25f, back * (1.2f + d));
            vec2 s; float z;
            if (!B.proj(P, s, z) || z < 1.6f) continue;
            float R = (.5f + 1.7f * ph) * fs.cam.f / z;
            vec3 c = hazeColor(fs, vec3(0, .02f, 1)) * .55f + vec3(.8f, .77f, .66f) * (v.head * .05f * (1 - ph));
            B.out.push_back(puff(s, R, R * .7f, c, .30f * (1 - ph) * sat(v.spray), hash1(k, 5, uint32_t(fs.t * 1.9f + hash1(k, v.kind + 7))), z + .5f));
        }
    }
}
void addVehicles(Builder& B) {
    const FrameState& fs = B.fs;
    float t = fs.t;
    struct On { float tm, v; int kind; vec3 col; float flick; };
    static const On on[] = {
        {3.1f, 25, 0, {.33f, .34f, .35f}, 0}, {6.4f, 22, 2, {.35f, .05f, .04f}, 0}, {9.3f, 26, 1, {.10f, .13f, .20f}, 0},
        {13.6f, 25, 0, {.45f, .45f, .43f}, 0}, {20.1f, 30, 0, {.05f, .05f, .06f}, 1}, {22.0f, 31, 1, {.45f, .43f, .40f}, 1},
        {23.1f, 29, 2, {.12f, .20f, .30f}, 1}, {25.3f, 34, 0, {.40f, .06f, .05f}, 1}, {27.0f, 36, 1, {.10f, .11f, .10f}, 1}, {28.6f, 37, 0, {.5f, .5f, .5f}, 1}};
    for (const On& o : on) {
        Vehicle v;
        v.kind = o.kind;
        v.pos = {-1.85f + (o.flick > 0 ? .25f * std::sin(t * 1.7f + o.tm) : 0), 0, carZ(o.tm) + 1.3f - o.v * (t - o.tm)};
        float dz = v.pos.z - fs.cam.pos.z;
        if (dz < -6 || dz > 900) continue;
        v.yaw = PI + (o.flick > 0 ? .02f * std::sin(t * 1.7f + o.tm + 1.5f) : 0);
        v.col = o.col;
        v.head = 1;
        if (o.flick > 0) v.head = fract(t * 2.6f + o.tm) < .36f && fract(t * .55f + o.tm * .3f) < .62f ? 2.6f : .95f;  // farol alto em pânico
        v.spray = .35f + fs.rain;
        addVehicle(B, v);
    }
    if (t < 26) {  // carro à frente: some na chuva
        Vehicle v;
        v.pos = {1.85f, 0, carZ(t) + curve(t, {{0, 74}, {9, 98}, {17, 190}, {26, 560}})};
        v.col = {.16f, .035f, .03f};
        v.tail = 1 + 1.2f * smooth(15.3f, 15.5f, t) * smooth(17.2f, 17.0f, t);
        v.spray = .5f + fs.rain * .8f;
        addVehicle(B, v);
    }
    if (t > 22) {  // caminhão abandonado com pisca-alerta; o tornado o leva
        Vehicle v;
        v.kind = 2;
        v.col = {.42f, .20f, .05f};
        v.hazard = 1;
        vec3 park{4.9f, 0, 799};
        float u = t - 34.15f;
        v.pos = park;
        v.yaw = .06f;
        if (u > 0) {
            const Tornado& T = fs.tor;
            float a = -1.35f - u * 1.55f, R = 46 - 3 * std::min(u, 5.f), y = 34 * smooth(.35f, 3.4f, u) + 7 * std::sin(u * 1.9f) * smooth(1, 3, u);
            vec2 ax = T.axis(y);
            vec3 orb{ax.x + std::cos(a) * R, y, ax.y + std::sin(a) * R};
            v.pos = mix(park, orb, smooth(0, 2.3f, u));
            v.pos.y = std::max(0.f, v.pos.y);
            float w = smooth(.2f, 1.6f, u);
            v.yaw += u * 1.9f * w; v.roll = u * 2.3f * w * smooth(.5f, 1.5f, u); v.pitch = .9f * std::sin(u * 1.6f) * w;
            if (u > 8) return;
        }
        addVehicle(B, v);
    }
}

// ---------------------------------------------------------------- placas e galpões
void addSign(Builder& B, float x, float z, float w, float h, float y0, vec3 bg, const std::vector<std::string>& lines) {
    const FrameState& fs = B.fs;
    float d = z - fs.cam.pos.z;
    if (d < 1.2f || d > 260 || B.mirror) return;
    // retrorrefletivo: devolve o próprio farol
    float retro = 1.25f * std::exp(-sqr((x - fs.cam.pos.x) / std::max(d, 1.f) / .45f)) * smooth(130, 30, d);
    vec3 am = vec3(.40f, .44f, .40f) * fs.gloom + vec3(1.f, .95f, .8f) * retro + vec3(.6f) * fs.flash;
    for (float s : {-.38f, .38f}) B.line({x + s * w, 0, z}, {x + s * w, y0 + h, z}, .045f, .045f, vec3(.10f) * fs.gloom, 1, .02f);
    auto rect = [&](float x0, float yy0, float x1, float y1, vec3 c, float bias) {
        vec3 q[4] = {{x + x0, yy0, z}, {x + x1, yy0, z}, {x + x1, y1, z}, {x + x0, y1, z}};
        B.poly(q, 4, c * am, 1, bias);
    };
    rect(-w * .5f, y0, w * .5f, y0 + h, vec3(.75f), 0);
    rect(-w * .5f + .05f, y0 + .05f, w * .5f - .05f, y0 + h - .05f, bg, -.01f);
    float lh = (h - .2f) / lines.size();
    for (size_t l = 0; l < lines.size(); l++) {
        const std::string& s = lines[l];
        float px = std::min(lh * .72f / 7, (w - .3f) / (s.size() * 6.f)), X0 = -px * (s.size() * 6 - 1) * .5f;
        float top = y0 + h - .1f - lh * l - (lh - 7 * px) * .5f;
        for (size_t c = 0; c < s.size(); c++)
            for (int r = 0; r < 7; r++) {
                int bits = glyphRow(s[c], r);
                for (int k = 0; k < 5; k++)
                    if (bits >> (4 - k) & 1) {
                        int e = k;
                        while (e < 4 && (bits >> (3 - e) & 1)) e++;
                        rect(X0 + (c * 6 + k) * px, top - (r + 1) * px, X0 + (c * 6 + e + 1) * px, top - r * px, vec3(.9f), -.02f);
                        k = e;
                    }
            }
    }
}
void addProps(Builder& B) {
    const FrameState& fs = B.fs;
    addSign(B, 7.0f, 119, 3.7f, 1.75f, 1.9f, {.02f, .20f, .09f}, {"VENTANIA  17", "CALMARIA 404"});
    addSign(B, 6.6f, 388, 2.3f, 1.25f, 1.7f, {.62f, .42f, .02f}, {"VENTOS", "FORTES"});
    // galpão: explode quando o tornado chega
    float tb = 32.25f, g = fs.gloom;
    vec3 O{-50, 0, 962};
    float d = O.z - fs.cam.pos.z;
    if (d > 0 && d < 700) {
        float u = fs.t - tb;
        vec3 am = vec3(.42f, .46f, .42f) * g + lightAt(fs, O) * .4f + vec3(.5f) * fs.flash, wall(.16f, .10f, .075f), roof(.26f, .27f, .27f);
        auto quad = [&](vec3 a, vec3 b, vec3 c, vec3 e, vec3 col) { vec3 q[4] = {O + a, O + b, O + c, O + e}; B.poly(q, 4, col * am); };
        if (u < 0) {
            quad({-8, 0, -6}, {8, 0, -6}, {8, 5, -6}, {-8, 5, -6}, wall);
            quad({8, 0, -6}, {8, 0, 6}, {8, 5, 6}, {8, 5, -6}, wall * 1.3f);
            quad({-8.5f, 4.9f, -6.6f}, {8.5f, 4.9f, -6.6f}, {8.5f, 7.6f, 0}, {-8.5f, 7.6f, 0}, roof * (u > -.7f && fract(fs.t * 9) < .5f ? 1.25f : 1.f));
            if (!B.mirror) {
                quad({-2, 0, -6.05f}, {2, 0, -6.05f}, {2, 3.6f, -6.05f}, {-2, 3.6f, -6.05f}, wall * .3f);
                if (u < -1.6f) B.light(O + vec3(4.6f, 3.2f, -6.2f), .5f, vec3(2.4f, 1.35f, .45f), 1.1f);
            }
        } else if (u < 7) {
            for (int k = 0; k < 64; k++) {  // painéis arrancados
                vec3 s0 = O + vec3((hash1(k, 61) - .5f) * 17, hash1(k, 62) * 7, (hash1(k, 63) - .5f) * 12);
                float r = 24 + 50 * hash1(k, 64), a = PI - u * (55 / (r + 8)) + hash1(k, 65) * 1.2f, y = 3 + (8 + 60 * hash1(k, 66)) * smooth(0, 3, u);
                vec2 ax = fs.tor.axis(y);
                vec3 P = mix(s0, vec3(ax.x + std::cos(a) * r, y, ax.y + std::sin(a) * r), smooth(0, 1.5f + hash1(k, 67), u));
                float an = u * (3 + 6 * hash1(k, 68)), sz = .7f + 1.9f * hash1(k, 69);
                vec3 U = vec3(std::cos(an), std::sin(an), 0) * sz, W = vec3(-std::sin(an) * .4f, std::cos(an) * .4f, .8f) * (sz * .6f);
                vec3 q[4] = {P - U - W, P + U - W, P + U + W, P - U + W};
                if (!B.mirror || k % 4 == 0) B.poly(q, 4, (k % 3 ? roof * .55f : wall) * am * (.7f + .8f * std::fabs(std::sin(an))));
            }
        }
    }
    // casa com janela acesa; a luz cai junto com a rede
    vec3 C{-41, 0, 560};
    if (C.z - fs.cam.pos.z > 4 && C.z - fs.cam.pos.z < 480) {
        vec3 am = vec3(.38f, .42f, .38f) * g + vec3(.5f) * fs.flash;
        auto quad = [&](vec3 a, vec3 b, vec3 c, vec3 e, vec3 col) { vec3 q[4] = {C + a, C + b, C + c, C + e}; B.poly(q, 4, col * am); };
        quad({5, 0, -4}, {5, 0, 4}, {5, 3, 4}, {5, 3, -4}, {.24f, .24f, .21f});
        quad({-5, 0, -4}, {5, 0, -4}, {5, 3, -4}, {-5, 3, -4}, {.32f, .31f, .27f});
        quad({-5.5f, 2.9f, -4.6f}, {5.5f, 2.9f, -4.6f}, {5.5f, 4.9f, 0}, {-5.5f, 4.9f, 0}, {.12f, .06f, .045f});
        if (!B.mirror)
            for (float wx : {-2.8f, 2.2f}) {
                vec3 q[4] = {C + vec3(wx - .55f, 1.1f, -4.05f), C + vec3(wx + .55f, 1.1f, -4.05f), C + vec3(wx + .55f, 2.2f, -4.05f), C + vec3(wx - .55f, 2.2f, -4.05f)};
                bool lit = fs.t < 22 || fract(fs.t * 6.3f) < .4f;
                B.poly(q, 4, lit ? vec3(1.9f, 1.15f, .42f) : vec3(.02f), 1, -.05f);
            }
    }
}

// ---------------------------------------------------------------- o que voa perto da câmera
void addFlying(Builder& B) {
    const FrameState& fs = B.fs;
    float t = fs.t;
    const vec3 C = fs.cam.pos;
    const float g = fs.gloom;
    // folhas e ciscos carregados pelo vento
    float leaf = smooth(20, 32, t) * (1 - .55f * smooth(39, 45, t));
    int N = int(230 * leaf);
    for (int i = 0; i < N; i++) {
        float w = fs.wind * (1.1f + .8f * hash1(i, 30)), L = 46, z = 4 + 34 * hash1(i, 31);
        auto at = [&](float tt) {
            float x = fract(hash1(i, 32) + (tt * w) / L) * L - L * .5f;
            float y = 1.3f + 7.f * hash1(i, 33) + .8f * std::sin(tt * (3 + 3 * hash1(i, 34)) + i);
            return C + vec3(x, y - 1.6f, z + 1.5f * std::sin(tt * 2 + i));
        };
        vec3 P = at(t), Q = at(t + .0065f);
        if (length(P - Q) > 3) continue;
        vec2 a, b; float za, zb;
        if (!fs.cam.project(P, a, za) || !fs.cam.project(Q, b, zb)) continue;
        float r = (.010f + .022f * sqr(hash1(i, 35))) * fs.cam.f / za * (.45f + .55f * std::fabs(std::sin(t * 11 + i)));
        B.out.push_back(capsule(a, r, b, r * .8f, vec3(.035f, .036f, .020f) * g + lightAt(fs, P) * .06f + vec3(.05f) * fs.flash, .85f, za));
    }
    // telhas de zinco e galhos em trajetórias de susto
    struct Fly { float t0, dur; vec3 a, b; int kind; float size; };
    static const Fly fl[] = {
        {31.4f, 1.5f, {-26, 7, 34}, {20, 5, 17}, 0, 1.0f},  {32.8f, 1.2f, {-22, 3, 26}, {15, 6, 12}, 1, 1.5f},
        {33.7f, 1.1f, {-19, 9, 22}, {13, 3, 10}, 0, 1.25f}, {34.5f, 1.5f, {-25, 2, 38}, {24, 11, 24}, 1, 2.6f},
        {35.0f, .85f, {-13, 5, 17}, {9, 2.6f, 6.5f}, 0, .9f}, {35.38f, CRACK_TIME - 35.38f, {-9, 7, 27}, {.23f, .16f, 1.0f}, 2, .16f},
        {36.7f, 1.2f, {-20, 4, 24}, {15, 8, 15}, 0, 1.4f},  {38.2f, 1.3f, {22, 6, 27}, {-17, 3, 15}, 1, 1.8f}};
    for (const Fly& f : fl) {
        float k = (t - f.t0) / f.dur;
        if (k < 0 || k > 1) continue;
        vec3 P = C + mix(f.a, f.b, k) + vec3(0, 1.6f * std::sin(k * PI), 0);
        float an = t * 9 + f.t0, tw = t * 6.5f + f.t0 * 3;
        vec3 U = vec3(std::cos(an), std::sin(an), .3f), V = normalize(cross(U, vec3(std::sin(tw), .2f, std::cos(tw))));
        U = normalize(U);
        if (f.kind == 0) {
            float hl = 1.5f * f.size, hw = .55f * f.size;
            for (int r = 0; r < 10; r++) {  // ondulado
                float w0 = (r / 10.f * 2 - 1) * hw, w1 = ((r + 1) / 10.f * 2 - 1) * hw;
                vec3 q[4] = {P - U * hl + V * w0, P + U * hl + V * w0, P + U * hl + V * w1, P - U * hl + V * w1};
                vec3 Nn = cross(U, V);
                float l = .25f + .75f * std::fabs(Nn.y) + (r & 1 ? .18f : 0);
                B.poly(q, 4, vec3(.24f, .26f, .25f) * (g * l) + vec3(.3f) * fs.flash * l + lightAt(fs, P) * .3f, .97f);
            }
        } else if (f.kind == 1) {
            vec3 bark = vec3(.035f, .029f, .020f) * g + vec3(.08f) * fs.flash;
            B.line(P - U * f.size, P + U * f.size, .06f * f.size, .025f * f.size, bark);
            for (int r = 0; r < 26; r++) {
                float s = hash1(r, 41) * 1.8f - .8f;
                vec3 q = P + U * (s * f.size), e = q + (U * .45f + V * (hash1(r, 42) - .5f) * 1.9f + vec3(0, 0, hash1(r, 43) - .5f)) * (.55f * f.size * (1.1f - s * .4f));
                B.line(q, e, .016f * f.size, .008f * f.size, bark);
                vec2 a; float z;
                for (int l = 0; l < 4; l++) {
                    vec3 lf = mix(q, e, .4f + .2f * l) + vec3(hash1(r, l, 5) - .5f, hash1(r, l, 6) - .5f, 0) * (.16f * f.size);
                    if (fs.cam.project(lf, a, z)) B.out.push_back(capsule(a, .05f * f.size * fs.cam.f / z, a + vec2{2, 1}, .03f * f.size * fs.cam.f / z, vec3(.030f, .044f, .018f) * g, .9f, z));
                }
            }
        } else {
            vec3 q[4] = {P - U * f.size - V * f.size * .6f, P + U * f.size * 1.2f - V * f.size * .4f, P + U * f.size * .7f + V * f.size * .7f, P - U * f.size * .8f + V * f.size * .5f};
            B.poly(q, 4, vec3(.05f, .045f, .04f) * g);
        }
    }
}

// Chuva, granizo e respingos.
void addRain(const FrameState& fs, PrimList& out) {
    const Camera& cam = fs.cam;
    vec3 vel(fs.wind * 1.0f, -8.8f, -fs.speed);
    vec3 col = hazeColor(fs, vec3(-.1f, .05f, 1)) * .62f + vec3(.05f, .055f, .055f) * fs.gloom + vec3(.35f, .4f, .5f) * fs.flash;
    int N = int(5200 * std::pow(fs.rain, 1.15f));
    static const float zr[3][2] = {{1.3f, 5}, {5, 16}, {16, 46}};
    for (int i = 0; i < N; i++) {
        int layer = i % 10 < 1 ? 0 : (i % 10 < 4 ? 1 : 2);
        uint32_t h = hashu(uint32_t(i), uint32_t(fs.frame), 501);
        float z = mix(zr[layer][0], zr[layer][1], u01(h)), hw = z * .74f;
        vec3 P = cam.pos + cam.F * z + cam.R * ((u01(hashu(h + 1)) * 2 - 1) * hw) + cam.U * (mix(-.40f, .60f, u01(hashu(h + 2))) * z);
        if (P.y < 0) continue;
        vec3 Q = P + vel * .0135f;
        vec2 a, b; float za, zb;
        if (!cam.project(P, a, za) || !cam.project(Q, b, zb)) continue;
        float r = .0016f * cam.f / za * (layer == 0 ? 1.9f : 1.f);
        float al = (layer == 0 ? .075f : layer == 1 ? .22f : .34f) * (.5f + .5f * u01(hashu(h + 3)));
        out.push_back(capsule(a, r, b, r, (col + lightAt(fs, P) * .25f), al, za));
    }
    // respingos em coroa e anel no asfalto
    int M = int(1100 * sat(fs.rain * 1.1f));
    for (int i = 0; i < M; i++) {
        float per = .20f + .08f * hash1(i, 91), c = fs.t / per + hash1(i, 90), k = fract(c);
        uint32_t h = hashu(uint32_t(i), uint32_t(int(c)), 77);
        float born = fs.t - k * per;
        float z = carZ(born) + 3 + 34 * std::pow(u01(h), 1.6f), x = mix(-6.f, 7.f, u01(hashu(h + 4)));
        vec2 s; float zz;
        if (!cam.project({x, 0, z}, s, zz) || zz < 1.8f || s.x < 0 || s.x > fs.W) continue;
        float u = cam.f / zz, r = (.02f + .085f * k) * u, al = (1 - k) * .5f * sat(14 / zz);
        float sq = cam.pos.y / zz;
        vec3 cc = col * .85f + lightAt(fs, {x, 0, z}) * .3f;
        if (r > 1.0f) {
            vec2 pv{s.x + r, s.y};
            for (int j = 1; j <= 8; j++) { float a = j * TAU / 8; vec2 q{s.x + std::cos(a) * r, s.y + std::sin(a) * r * sq}; out.push_back(capsule(pv, .35f * fs.S, q, .35f * fs.S, cc, al * .5f, zz)); pv = q; }
        }
        for (int j = 0; j < 3; j++) {
            float a = hash1(h, j) * TAU, hh = (.11f * k - .13f * k * k) * (.6f + hash1(h, j, 3)) * 2.6f;
            vec2 q{s.x + std::cos(a) * r * .8f, s.y - std::max(0.f, hh) * u};
            out.push_back(capsule(q, .0045f * u, q + vec2{0, -.010f * u}, .0035f * u, cc * 1.25f, al * 1.3f, zz));
        }
    }
    // granizo no ar
    int G = int(900 * fs.hail);
    vec3 hv(fs.wind * .5f, -17, -fs.speed);
    for (int i = 0; i < G; i++) {
        uint32_t h = hashu(uint32_t(i), uint32_t(fs.frame), 871);
        float z = 3.2f + 26 * std::pow(u01(h), 1.4f);
        vec3 P = cam.pos + cam.F * z + cam.R * ((u01(hashu(h + 1)) * 2 - 1) * z * .74f) + cam.U * (mix(-.4f, .6f, u01(hashu(h + 2))) * z);
        if (P.y < 0) continue;
        vec2 a, b; float za, zb;
        if (!cam.project(P, a, za) || !cam.project(P + hv * .0036f, b, zb)) continue;
        float r = (.005f + .007f * u01(hashu(h + 3))) * cam.f / za;
        out.push_back(capsule(a, r, b, r, vec3(.46f, .50f, .48f) * fs.gloom + vec3(.8f) * fs.flash, .62f, za));
    }
    // granizo quicando no asfalto
    int K = int(520 * fs.hail);
    for (int i = 0; i < K; i++) {
        float per = .42f + .2f * hash1(i, 95), c = fs.t / per + hash1(i, 96), k = fract(c) * per;
        uint32_t h = hashu(uint32_t(i), uint32_t(int(c)), 79);
        float z = fs.carZ + 3 + 30 * std::pow(u01(h), 1.5f), x = mix(-7.f, 8.f, u01(hashu(h + 4)));
        float y = std::max(0.f, (1.6f + 2.2f * u01(hashu(h + 5))) * k - 4.9f * k * k);
        x += (u01(hashu(h + 6)) - .5f) * 1.6f * k;
        vec2 s; float zz;
        if (!cam.project({x, y + .012f, z}, s, zz)) continue;
        float r = (.008f + .010f * u01(hashu(h + 7))) * cam.f / zz;
        out.push_back(capsule(s, r, s + vec2{0, -r * .5f}, r, vec3(.50f, .54f, .52f) * fs.gloom + vec3(.9f) * fs.flash, .9f, zz));
    }
}

// ---------------------------------------------------------------- chão
float boxCov(float a, float b, float x, float fw) { return sat((std::min(b, x + fw * .5f) - std::max(a, x - fw * .5f)) / fw); }
float dashCov(float z, float fz, float on, float per) {
    auto I = [&](float v) { float k = std::floor(v / per); return k * on + std::min(v - k * per, on); };
    return sat((I(z + fz * .5f) - I(z - fz * .5f)) / fz);
}

// pedras de granizo acumuladas: uma por célula, com probabilidade crescente
float hailStones(float x, float z, float fz, float cover) {
    float acc = 0;
    for (int o = 0; o < 2; o++) {
        float cell = o ? .055f : .095f, u = x / cell + o * .37f, v = z / cell, fu = std::floor(u), fv = std::floor(v);
        uint32_t h = hashu(uint32_t(int(fu)), uint32_t(int(fv)), 600 + o);
        float clump = sat(.35f + 2.6f * (gFbm(x * .16f, z * .16f, .5f) - .38f));
        float on = u01(h) < cover * clump ? 1.f : 0.f, r = .20f + .22f * u01(hashu(h + 1));
        float du = u - fu - .5f - .25f * (u01(hashu(h + 2)) - .5f), dv = v - fv - .5f - .25f * (u01(hashu(h + 3)) - .5f);
        float aa = std::max(.12f, fz / cell * .6f), near = on * sat((r - std::sqrt(du * du + dv * dv)) / aa + .5f) * (.75f + .5f * sat(.5f - dv));
        acc = std::max(acc, mix(cover * clump * .20f, near, sat(1.7f - fz / cell * 1.4f)));
    }
    return acc;
}

vec3 shadeGround(const FrameState& fs, int px, int py, vec3 d) {
    const Camera& cam = fs.cam;
    float s = cam.pos.y / std::max(-d.y, 1e-5f);
    vec3 P = cam.pos + d * s;
    vec3 hz = hazeColor(fs, vec3(d.x, 0, d.z));
    float fog = 1 - std::exp(-s / fs.vis);
    if (s > 6000) return hz * .62f;
    float fw = std::max(s / cam.f, .002f), fz = fw * s / cam.pos.y;
    float mb = fs.speed / FPS * .5f, fzm = fz + mb;
    float x = P.x, z = P.z, ax = std::fabs(x);
    float g = fs.gloom;
    // ruídos com desvanecimento pelo footprint e borrão de movimento longitudinal
    auto nz = [&](float sx, float sz, float o) {
        float r = 0;
        int n = mb * sz > .02f ? 4 : 1;
        for (int i = 0; i < n; i++) r += gFbm(x * sx, (z + mb * ((i + .5f) / n - .5f)) * sz, o);
        return mix(.5f, r / n, sat(1.6f - fzm * sz * 9));
    };
    float edgeN = nz(.21f, .23f, .3f) - .5f;
    float road = smooth(5.25f + edgeN * 1.0f + fw, 5.05f + edgeN * 1.0f - fw, ax);
    vec3 amb = vec3(.27f, .305f, .265f) * g + vec3(.55f, .62f, .8f) * (fs.flash * .75f);
    amb += lightAt(fs, P) * .8f;

    // campo
    float n1 = nz(.017f, .013f, .11f), n2 = nz(.11f, .07f, .47f), n3 = nz(.9f, .8f, .71f);
    vec3 grass = mix(vec3(.030f, .040f, .019f), vec3(.105f, .098f, .040f), sat((n1 - .42f) * 3.2f + (n2 - .5f) * .9f));
    grass = grass * (.55f + .95f * n3);
    float verge = smooth(9.5f, 5.6f, ax + (n2 - .5f) * 3);
    grass = mix(grass, vec3(.078f, .068f, .046f) * (.6f + .8f * n3), verge * .65f);
    vec3 col = grass * amb * .72f;
    float wet = .50f + .40f * smooth(.1f, .7f, fs.rain);

    if (road > 0) {
        float agg = nz(3.1f, 2.7f, .19f), big = nz(.07f, .035f, .83f), mid = nz(.35f, .10f, .27f);
        float lane = std::fabs(std::fabs(x) - 1.82f), track = std::exp(-sqr((lane - .78f) / .30f));
        vec3 asp = vec3(.052f, .054f, .053f) * (.62f + .55f * agg + .35f * (big - .5f) * 2) * (1 - .22f * track);
        // remendos, trincas seladas e emendas
        float patch = smooth(.60f, .62f, gFbm(std::floor(x * .55f) * .37f + .1f, std::floor(z * .11f) * .23f, .4f));
        asp = asp * (1 - .28f * patch * sat(1.4f - fzm * .15f));
        float seam = boxCov(-.035f, .035f, x - .19f + .10f * (gFbm(z * .03f, .2f, .6f) - .5f), fw + .01f);
        float cr = std::fabs(gFbm(x * .16f, z * .05f, .55f) - .5f);
        asp = asp * (1 - .5f * seam) * (1 - .55f * smooth(.006f, .002f, cr) * sat(1.3f - fzm * .5f));
        // faixas
        float wear = .62f + .5f * nz(1.7f, 1.3f, .9f);
        float wh = boxCov(3.50f, 3.63f, x, fw) + boxCov(-3.63f, -3.50f, x, fw);
        float yel = boxCov(-.07f, .07f, x, fw) * dashCov(z, fzm, 4, 12);
        vec3 paint = asp;
        paint = mix(paint, vec3(.56f, .57f, .53f) * wear, sat(wh));
        paint = mix(paint, vec3(.60f, .40f, .045f) * wear, sat(yel));
        // farol do próprio carro
        float zz = z - cam.pos.z;
        float beam = std::exp(-sqr((x - 1.85f) / (1.5f + zz * .13f))) * smooth(3, 10, zz) * std::exp(-zz / 24);
        vec3 own = vec3(1.f, .93f, .76f) * (beam * (.30f + .35f * (1 - g)));
        vec3 diff = paint * (amb * (.95f - .30f * wet) + own);

        // --- reflexo molhado
        float pud = smooth(.53f, .66f, gFbm(x * .055f + .3f, z * .021f, .66f) + .10f * track + .05f * (mid - .5f) + .09f * (fs.rain - .5f));
        float rip = (nz(1.9f, 1.4f, .05f + fs.t * .35f) - .5f) * (.5f + fs.rain);
        float hor = cam.cy, below = std::max(py - hor, 0.f);
        float len = below * mix(.52f, .16f, pud) + 1.5f * fs.S;
        float jx = (agg - .5f) * 9 * fs.S * mix(1.f, .2f, pud) + rip * 26 * fs.S * sat(below / (90 * fs.S));
        vec3 R;
        float ws = 0;
        float j0 = hash1(uint32_t(px), uint32_t(py), uint32_t(fs.frame) + 40000);
        for (int i = 0; i < 9; i++) {
            float k = (i + j0) / 9 * 2 - 1, w = 1 - .8f * k * k;
            R += gRefl.bil(px + jx * (1 + .5f * k), std::max(py + (k + rip * .8f) * len, hor + 1)) * w;
            ws += w;
        }
        R *= 1 / ws;
        float cosv = -d.y, F = .025f + .975f * std::pow(1 - cosv, 5.f);
        F *= mix(.40f + .22f * track + .25f * (mid - .5f), .97f, pud) * wet;
        vec3 rc = mix(diff, R, sat(F));
        // granizo acumulado
        if (fs.hail > 0) {
            rc = mix(rc, vec3(.52f, .56f, .54f) * amb, sat(hailStones(x, z, fz, smooth(40.3f, 46.8f, fs.t) * .75f)) * .9f);
        }
        // folhas e barro trazidos pelo vento
        if (fs.t > 27) {
            constexpr float CELL = .42f;
            float iu = std::floor(x / CELL), iv = std::floor(z / CELL);
            uint32_t h = hashu(uint32_t(int(iu)), uint32_t(int(iv)), 650);
            float clump = sat(.25f + 3 * (gFbm(x * .11f, z * .09f, .7f) - .42f));
            if (u01(h) < .55f * clump * smooth(27, 37, fs.t)) {
                float an = u01(hashu(h + 1)) * PI, len = .05f + .07f * u01(hashu(h + 2));
                float du = x - (iu + .3f + .4f * u01(hashu(h + 3))) * CELL, dv = z - (iv + .3f + .4f * u01(hashu(h + 4))) * CELL;
                float p = du * std::cos(an) + dv * std::sin(an), q = dv * std::cos(an) - du * std::sin(an);
                float e = std::sqrt(sqr(p / len) + sqr(q / (len * .42f)));
                rc = mix(rc, vec3(.040f, .040f, .018f) * amb, sat((1 - e) * len / std::max(fzm, .012f) + .5f) * sat(1.6f - fzm / len) * .8f);
            }
        }
        col = mix(col, rc, road);
    }
    if (fs.hail > 0 && road < 1) {
        col = mix(col, vec3(.44f, .48f, .46f) * amb, sat(hailStones(x, z, fz, smooth(40.3f, 46.8f, fs.t) * .6f)) * .7f * (1 - road));
    }
    // névoa rasteira de chuva
    float mist = fs.rain * .35f * (1 - std::exp(-s / 130)) * (.6f + .8f * gFbm(x * .006f + fs.t * .05f, z * .004f, fs.t * .03f));
    return mix(col, hz * .70f, sat(fog + mist * .6f));
}

// ---------------------------------------------------------------- capô
void drawHood(const FrameState& fs, Image& img) {
    const float W = float(fs.W), H = float(fs.H);
    float bounce = .0035f * fs.shake * noise1(fs.t * 13, 61) + .0010f * noise1(fs.t * 17, 62) * sat(fs.speed / 15);
    const float slide = fs.t < 36 ? fs.carZ * .010f : fs.carZ * .010f + (fs.t - 36) * .015f;
    parallelRows(fs.H, 8, [&](int y0, int y1) {
        for (int y = std::max(y0, int(H * .80f)); y < y1; y++)
            for (int x = 0; x < fs.W; x++) {
                float u = (x - W * .5f) / (W * .5f), au = std::fabs(u);
                float top = (.836f + bounce + .165f * u * u + .50f * std::pow(std::max(0.f, au - .40f), 1.35f)) * H;
                float d = y - top, cov = sat(d / (1.2f * fs.S) + .5f);
                if (cov <= 0) continue;
                float v = sat(d / (H * .17f));
                float px = x / fs.S, py = y / fs.S;
                // normal: cai para a frente na borda, para os lados nos ombros, com vinco central suave
                float edge = std::exp(-v * 13.f), sh = smooth(.36f, .62f, au) * (u > 0 ? 1.f : -1.f);
                float crease = .16f * std::exp(-sqr((au - .235f - .05f * v) / .016f)) * (u > 0 ? 1.f : -1.f);
                vec3 n(u * .32f + sh * .55f + crease, 1, edge * .55f - .12f);
                // gotas perladas empurradas pelo ar em direção ao vidro
                float b = gBill(px * .021f, py * .030f / (.45f + v) - slide, .37f), b2 = gBill(px * .055f, py * .065f / (.45f + v) - slide * 1.6f, .81f);
                float be = smooth(.54f, .66f, b) * .75f + smooth(.55f, .68f, b2) * .55f;
                float bx = gBill(px * .021f + .012f, py * .030f / (.45f + v) - slide, .37f) - b;
                float bz = gBill(px * .055f, py * .065f / (.45f + v) - slide * 1.6f + .014f, .81f) - b2;
                n.x -= bx * 2.6f * be; n.z += bz * 2.6f * be;
                n = normalize(n);
                vec3 V = fs.cam.ray(float(x), float(y));
                V.y = std::min(V.y, -.16f);
                vec3 r = V - n * (2 * dot(V, n));
                r.y = std::max(r.y, .035f);
                vec3 refl;
                vec2 s; float z;
                if (r.z > .12f && fs.cam.project(fs.cam.pos + r * 900, s, z) && s.y > -fs.H * .6f) refl = gSky.bil(s.x, std::max(s.y, 0.f));
                else refl = vec3(.13f, .15f, .14f) * fs.gloom + vec3(.35f, .4f, .5f) * fs.flash;
                float F = .035f + .965f * std::pow(1 - sat(-dot(V, n)), 5.f);
                vec3 c = vec3(.0055f, .0062f, .0062f) * fs.gloom + refl * (F * .55f + .010f);
                c += (refl * .040f + vec3(.030f, .034f, .030f) * fs.gloom) * (be * sat(.25f + bz * 6));
                c += hazeColor(fs, vec3(-.1f, 0, 1)) * (.13f * std::exp(-std::max(d, 0.f) / (2.6f * fs.S)));  // fio de luz na borda
                c += lightAt(fs, fs.cam.pos + vec3(0, -.5f, 1.5f)) * .06f * (F + .15f);
                img.at(x, y) = mix(img.at(x, y), c, cov);
            }
    });
    // respingos e granizo no capô
    PrimList pl;
    auto surf = [&](uint32_t h, float& X, float& Y) {
        float u = (u01(h) * 2 - 1) * .60f, v = u01(hashu(h + 1));
        X = W * .5f + u * W * .5f;
        float top = (.836f + .165f * u * u + .50f * std::pow(std::max(0.f, std::fabs(u) - .40f), 1.35f)) * H;
        Y = mix(top + 3 * fs.S, H, v);
    };
    vec3 col = vec3(.26f, .29f, .27f) * fs.gloom + vec3(.6f) * fs.flash;
    for (int i = 0; i < int(150 * fs.rain); i++) {
        float per = .15f, c = fs.t / per + hash1(i, 21), k = fract(c);
        uint32_t h = hashu(uint32_t(i), uint32_t(int(c)), 23);
        float X, Y; surf(h, X, Y);
        for (int j = 0; j < 4; j++) {
            float a = hash1(h, j) * TAU, r = (3 + 11 * k) * fs.S;
            vec2 q{X + std::cos(a) * r, Y + std::sin(a) * r * .35f - (22 * k - 24 * k * k) * fs.S * hash1(h, j, 2)};
            pl.push_back(capsule(q, .8f * fs.S, q + vec2{0, -1.5f * fs.S}, .6f * fs.S, col, .5f * (1 - k), 1));
        }
    }
    for (int i = 0; i < int(54 * fs.hail); i++) {
        float per = .50f + .25f * hash1(i, 24), c = fs.t / per + hash1(i, 25), k = fract(c) * per;
        uint32_t h = hashu(uint32_t(i), uint32_t(int(c)), 27);
        float X, Y; surf(h, X, Y);
        float v0 = mix(420, 800, u01(hashu(h + 3))), vx = (u01(hashu(h + 4)) - .5f) * 420, vy = 0, y = 0;
        auto at = [&](float a) { float yy = v0 * a - 1500 * a * a; float b = v0 / 1500; if (yy < 0) { float a2 = a - b; yy = std::max(0.f, v0 * .4f * a2 - 1500 * a2 * a2); } return yy; };
        y = at(k); vy = at(k + .012f) - y;
        float r = mix(2.1f, 5.2f, sqr(u01(hashu(h + 5)))) * fs.S;
        vec2 a{X + vx * k * fs.S, Y - y * fs.S}, b{a.x + vx * .012f * fs.S, a.y - vy * fs.S};
        pl.push_back(capsule({a.x, Y + r}, r, {a.x, Y + r}, r, vec3(.004f), .35f * sat(1 - y / 90), 1));
        pl.push_back(capsule(a, r, b, r, vec3(.40f, .44f, .43f) * fs.gloom + vec3(.7f) * fs.flash, .95f, 1));
        pl.push_back(capsule(a + vec2{-r * .3f, -r * .35f}, r * .42f, b + vec2{-r * .3f, -r * .35f}, r * .42f, vec3(.85f, .90f, .87f) * fs.gloom + vec3(.9f) * fs.flash, .8f, 1));
    }
    rasterize(img, pl, int(H * .55f), fs.H);
}

vec3 overVol(const FrameState& fs, vec3 bg, float x, float y) {
    if (fs.tor.wall <= .02f) return bg;
    float u = (x + .5f) / gVol.div - .5f, v = (y + .5f) / gVol.div - .5f;
    return gVol.rgb.bil(u, v) + bg * gVol.trans.bil(u, v);
}

}  // namespace

void renderScene(const FrameState& fs, Image& out) {
    const int W = fs.W, H = fs.H;
    out.resize(W, H);
    gRefl.resize(W, H);
    renderSky(fs, gSky);
    PrimList bolt;
    addLightning(fs, bolt);
    rasterize(gSky, bolt, 0, std::min(H, int(fs.cam.cy + 6 * fs.S)));
    renderTornado(fs, gVol);

    auto byDepth = [](const Prim& a, const Prim& b) { return a.z > b.z; };
    // --- reflexo: cena espelhada no plano do asfalto
    const int hor = std::max(0, int(fs.cam.cy) - int(30 * fs.S));
    parallelRows(H - hor, 8, [&](int a, int b) {
        for (int y = a + hor; y < b + hor; y++)
            for (int x = 0; x < W; x++) {
                vec3 d = fs.cam.ray(float(x), float(y));
                d.y = std::fabs(d.y);
                vec2 s; float z;
                fs.cam.project(fs.cam.pos + d * 1000, s, z);
                gRefl.at(x, y) = overVol(fs, gSky.bil(s.x, s.y), s.x, s.y);
            }
    });
    PrimList mir;
    {
        Builder B{fs, mir, true};
        addTrees(B); addPoles(B); addVehicles(B); addProps(B);
        addTornadoDebris(fs, mir, true);
        std::stable_sort(mir.begin(), mir.end(), byDepth);
        rasterize(gRefl, mir, hor, H);
    }
    // --- céu e chão
    parallelRows(H, 6, [&](int y0, int y1) {
        for (int y = y0; y < y1; y++)
            for (int x = 0; x < W; x++) {
                vec3 d = fs.cam.ray(float(x), float(y));
                // mistura de subpixel no horizonte
                float k = sat(-d.y * fs.cam.f + .5f);
                vec3 c;
                if (k < 1) c = gSky.at(x, y);
                if (k > 0) { d.y = std::min(d.y, -2e-4f); c = mix(c, shadeGround(fs, x, y, d), k); }
                out.at(x, y) = c;
            }
    });
    // --- objetos, com o volume do tornado intercalado por profundidade
    PrimList all, far, near;
    Builder B{fs, all, false};
    addTrees(B); addPoles(B); addVehicles(B); addProps(B); addFlying(B);
    addTornadoDebris(fs, all, false);
    addRain(fs, all);
    std::stable_sort(all.begin(), all.end(), byDepth);
    float split = fs.tor.wall > .02f ? fs.tor.z - fs.cam.pos.z + 25 : 1e9f;
    auto it = std::find_if(all.begin(), all.end(), [&](const Prim& p) { return p.z < split; });
    far.assign(all.begin(), it);
    near.assign(it, all.end());
    rasterize(out, far, 0, H);
    if (fs.tor.wall > .02f)
        parallelRows(H, 8, [&](int y0, int y1) {
            for (int y = y0; y < y1; y++)
                for (int x = 0; x < W; x++) out.at(x, y) = overVol(fs, out.at(x, y), float(x), float(y));
        });
    rasterize(out, near, 0, H);
    drawHood(fs, out);
}
