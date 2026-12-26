// Trilha sonora sintetizada: chuva, vento, "trem de carga", motor, limpadores, trovões, granizo e estática.
// Usa as mesmas curvas e eventos da timeline, então imagem e som ficam sincronizados por construção.
#include <cstdio>
#include "render.hpp"

namespace {
constexpr int SR = 48000;
constexpr float C_SOUND = 343.f;

struct Svf {  // filtro de estado variável (TPT)
    float a = 0, b = 0, lp = 0, bp = 0, hp = 0;
    void run(float x, float fc, float q) {
        float g = std::tan(PI * std::min(fc, 20000.f) / SR), k = 1 / q, h = 1 / (1 + g * (g + k));
        hp = (x - (g + k) * a - b) * h;
        bp = g * hp + a; a = g * hp + bp;
        lp = g * bp + b; b = g * bp + lp;
    }
};
struct White {
    uint32_t s;
    explicit White(uint32_t k) : s(hashu(k) | 1) {}
    float operator()() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(int32_t(s)) * (1.f / 2147483648.f); }
};
struct Track {
    std::vector<float> l, r;
    explicit Track(size_t n) : l(n), r(n) {}
    void add(size_t i, float v, float pan) {  // pan -1..1, potência constante
        if (i >= l.size()) return;
        float a = (pan + 1) * PI * .25f;
        l[i] += v * std::cos(a) * 1.414f; r[i] += v * std::sin(a) * 1.414f;
    }
};
float panOf(float x, float z, float t) {
    float dx = x - 1.85f, dz = z - carZ(t);
    return clampf(dx / std::max(std::hypot(dx, dz), 1.f), -1, 1) * .75f;
}

// leitos contínuos: um canal por vez, com sementes diferentes
void beds(std::vector<float>& out, int ch) {
    White n(100 + ch), n2(200 + ch);
    Svf rain1, rain2, roof, w1, w2, w3, road, t1, t2, t3, eng, cab;
    float brown = 0, ph = 0, phT = 0;
    float eps = ch ? .37f : 0;
    struct C { float sp, rain, wind, tor, near, hail, whistle, wip; } c{};
    for (size_t i = 0; i < out.size(); i++) {
        float t = float(double(i) / SR);
        if (i % 64 == 0) {
            c.sp = std::max(0.f, speedKmh(t) / 91);
            c.rain = rainAmount(t);
            c.wind = sat(std::fabs(windX(t)) / 24);
            Tornado T = tornadoAt(t);
            float d = std::hypot(T.x - 1.85f, T.z - carZ(t));
            c.near = sat(230 / std::max(d, 90.f));
            c.tor = T.dust * std::pow(c.near, 1.25f) * (1 + .16f * noise1(t * 1.1f, 700));
            float side = panOf(T.x, T.z, t) * (ch ? 1 : -1);
            c.tor *= 1 + .45f * side;
            c.hail = hailAmount(t);
            c.wip = std::fabs(wiperAngle(t + .01f) - wiperAngle(t - .01f)) / .02f;
        }
        float w = n(), v = n2();
        brown = brown * .9985f + w * .035f;
        // chuva: chiado no vidro + batida abafada no teto
        rain1.run(w, 5200, .6f); rain2.run(v, 1500, .7f); roof.run(v, 420, .8f);
        float s = c.rain * (rain1.bp * .17f + rain2.bp * .13f + roof.bp * .16f * (.6f + .4f * noise1(t * 21 + eps * 9, 710)));
        // pneus na pista molhada e motor
        road.run(w, 900 + 500 * c.sp, .7f);
        s += c.sp * c.sp * road.bp * .17f;
        float rpm = t < 29 ? 1500 + 900 * c.sp : 780 + 1600 * c.sp, f0 = rpm / 60 * 2;
        ph += f0 / SR; ph -= std::floor(ph);
        float e = std::sin(TAU * ph) * .5f + std::sin(TAU * 2 * ph + .7f) * .30f + std::sin(TAU * 3 * ph + 1.9f) * .16f + std::sin(TAU * .5f * ph) * .24f;
        eng.run(e + v * .16f, 330, .7f);
        s += eng.lp * (.018f + .020f * c.sp) * (1 + .25f * noise1(t * 3.1f, 740));
        // vento em rajadas, com assobio nas frestas
        float gust = .6f + .4f * noise1(t * .9f + eps, 720) + .25f * noise1(t * 3.7f + eps, 721);
        w1.run(w, 240 + 420 * c.wind * gust, .8f);
        w2.run(v, 620 + 520 * gust * c.wind + 60 * noise1(t * 2.3f, 722), 9);
        w3.run(w, 1150 + 480 * gust * c.wind, 14);
        s += c.wind * gust * w1.bp * .34f + c.wind * c.wind * c.wind * gust * (w2.bp * .055f + w3.bp * .030f);
        // tornado: ronco subgrave modulado (~"trem de carga") e rugido médio
        phT += (24 + 5 * noise1(t * .7f, 730)) / SR; phT -= std::floor(phT);
        float chug = .72f + .28f * std::sin(TAU * phT * 1.f) * (.6f + .4f * noise1(t * 5, 731));
        float puls = .75f + .25f * std::sin(TAU * t * 5.3f + 1.4f * noise1(t * 2, 732) + eps);
        t1.run(brown * 3.2f, 82 + 30 * c.near, 1.1f); t2.run(w, 190 + 90 * c.near, 1.0f); t3.run(v, 620 + 300 * c.near, .7f);
        s += c.tor * (t1.lp * .75f * chug + t2.bp * .75f * puls + t3.bp * .34f * c.near * puls + std::sin(TAU * 38 * t + 3 * noise1(t * 3, 733)) * .09f * chug);
        // borracha do limpador
        cab.run(v, 700 + 90 * c.wip, 2.2f);
        s += std::min(c.wip, 4.f) * cab.bp * .017f;
        // granizo: rugido de fundo no teto
        s += c.hail * rain2.bp * .16f;
        out[i] += s;
    }
}

void thunder(Track& T, const Bolt& b) {
    float dx = b.x - 1.85f, dz = b.z - carZ(b.t), dist = std::hypot(dx, dz);
    float arr = b.t + dist / C_SOUND;  // atraso físico do som
    if (arr > SIGNAL_LOST) return;
    float nearK = sat(420 / dist), amp = (b.ground ? .80f : .42f) * b.power * std::pow(900 / (dist + 500), .8f);
    if (dist < 200) amp = 1.5f;
    size_t i0 = size_t(arr * SR);
    float dur = 3.0f + 3.5f * (1 - nearK), pan = panOf(b.x, b.z, b.t);
    // soma de "claps": cada trecho do canal do raio chega num instante próprio
    Rng r(b.seed * 7 + 3);
    struct Clap { float t, a, f, d; };
    std::vector<Clap> cl;
    int nc = 26;
    for (int i = 0; i < nc; i++) {
        float q = std::pow(r.u(), 1.6f) * dur * .75f;
        cl.push_back({i == 0 ? 0 : q, (i == 0 ? 1.f : r.range(.25f, .85f) * std::exp(-q / (dur * .42f))), mix(95, 900, nearK) * r.range(.6f, 1.6f) * std::exp(-q * .25f), r.range(.10f, .55f)});
    }
    for (int ch = 0; ch < 2; ch++) {
        White n(b.seed * 31 + ch);
        Svf lo, mid, cr;
        float br = 0, g = std::cos((((ch ? -pan : pan) + 1) * PI * .25f)) * 1.414f;
        size_t N = size_t((dur + 1) * SR);
        std::vector<float>& o = ch ? T.r : T.l;
        for (size_t k = 0; k < N && i0 + k < o.size(); k++) {
            float t = float(k) / SR, w = n(), e = 0, fc = 60, ew = 0;
            br = br * .997f + w * .06f;
            for (const Clap& c : cl) {
                float d = t - c.t;
                if (d < 0 || d > c.d * 6) continue;
                float a = c.a * std::min(1.f, d * (150 + 900 * nearK)) * std::exp(-d / c.d);
                e += a; fc += a * c.f; ew += a;
            }
            lo.run(br * 2.2f, 70 + fc / (1 + ew) , .9f); mid.run(w, 130 + 1.6f * fc / (1 + ew), .8f);
            float s = e * (lo.lp * .85f + mid.bp * (.22f + .5f * nearK));
            if (nearK > .35f && t < .5f) { cr.run(w, 2600, .6f); s += cr.hp * nearK * 1.1f * std::exp(-t / .055f) * (.6f + .4f * noise1(t * 260, 800)); }
            o[i0 + k] += s * amp * g;
        }
    }
}

// impacto modal: soma de senoides amortecidas + ruído de ataque
void hit(Track& T, float at, float amp, float pan, std::initializer_list<vec3> modes, float noiseAmt, float noiseDec, float noiseFc, uint32_t seed) {
    size_t i0 = size_t(at * SR);
    float mx = noiseDec * 6;
    for (vec3 m : modes) mx = std::max(mx, m.y * 6);
    White n(seed);
    Svf f;
    for (size_t k = 0; k < size_t(mx * SR); k++) {
        float t = float(k) / SR, s = 0;
        for (vec3 m : modes) s += m.z * std::sin(TAU * m.x * t) * std::exp(-t / m.y);
        f.run(n(), noiseFc, .7f);
        s += f.bp * noiseAmt * std::exp(-t / noiseDec);
        T.add(i0 + k, s * amp * std::min(1.f, t * 4000), pan);
    }
}

void events(Track& T) {
    for (const Bolt& b : bolts()) thunder(T, b);
    // gotas individuais e granizo
    for (int s = 0; s < int(SIGNAL_LOST * 200); s++) {
        float t = s / 200.f, rn = rainAmount(t), hl = hailAmount(t);
        uint32_t h = hashu(uint32_t(s), 901);
        if (u01(h) < rn * .42f) {
            float f = mix(900, 3300, u01(hashu(h + 1))), a = .022f + .070f * std::pow(u01(hashu(h + 2)), 4.f);
            hit(T, t + u01(hashu(h + 3)) * .005f, a, u01(hashu(h + 4)) * 1.6f - .8f, {{f, .0045f, .6f}, {f * .31f, .010f, .7f}}, .8f, .003f, 3200, h);
        }
        if (u01(hashu(h + 5)) < hl * .30f) {
            float big = std::pow(u01(hashu(h + 6)), 3.f), f = mix(2300, 900, big) * mix(.8f, 1.3f, u01(hashu(h + 7)));
            hit(T, t + u01(hashu(h + 8)) * .005f, .045f + .16f * big, u01(hashu(h + 9)) * 1.7f - .85f, {{f, .016f, .5f}, {f * 1.73f, .009f, .35f}, {f * .23f, .035f, .8f}}, 1.1f, .005f, 4200, h + 3);
        }
    }
    // limpadores: batida nas inversões
    float prev = wiperPhase(0);
    for (float t = 0; t < SIGNAL_LOST; t += .002f) {
        float p = wiperPhase(t);
        if (std::floor(p * 2) != std::floor(prev * 2)) hit(T, t, .055f, fract(p) < .5f ? -.2f : .25f, {{145, .030f, 1}, {390, .012f, .5f}}, .5f, .012f, 900, uint32_t(t * 1000));
        prev = p;
    }
    // power flashes: zumbido de 60 Hz saturado, arco e estouro
    for (const PowerFlash& f : powerFlashes()) {
        float d = std::hypot(POLE_X - 1.85f, poleZ(f.pole) - carZ(f.t)), delay = d / C_SOUND, g = .60f * std::pow(sat(75 / d), .75f), pan = panOf(POLE_X, poleZ(f.pole), f.t);
        White n(uint32_t(f.pole) * 77);
        Svf a;
        for (size_t k = 0; k < size_t((f.dur + .3f) * SR); k++) {
            float t = f.t + float(k) / SR, e = flashEnvelope(f, t), w = n();
            float hum = std::tanh(5 * std::sin(TAU * 120 * t) + 2 * std::sin(TAU * 60 * t));
            a.run(w, 3400, .8f);
            T.add(size_t((t + delay) * SR), g * e * (hum * .28f + a.bp * (.6f + .6f * std::fabs(hum)) * .5f), pan);
        }
        hit(T, f.t + delay, g * 1.25f, pan, {{62, .16f, 1}, {118, .07f, .7f}}, 1.8f, .045f, 1300, uint32_t(f.pole));
    }
    // postes caindo: estalo de madeira e baque
    for (int i = 17; i <= 25; i++) {
        float t = poleFallTime(i);
        if (t > SIGNAL_LOST) continue;
        float d = std::hypot(POLE_X - 1.85f, poleZ(i) - carZ(t)), g = .55f * std::pow(sat(60 / d), .8f), dl = d / C_SOUND;
        for (int k = 0; k < 6; k++) hit(T, t + dl + k * .045f + .04f * hash1(i, k), g * (.5f + .5f * hash1(i, k, 2)), .25f, {{310, .02f, .5f}, {720, .01f, .4f}}, 1.4f, .010f, 1700, uint32_t(i * 50 + k));
        hit(T, t + 1.15f + dl, g * 1.3f, .2f, {{48, .20f, 1.1f}, {83, .12f, .8f}}, .9f, .07f, 300, uint32_t(i));
    }
    // passagem dos carros em sentido contrário (doppler simples de ruído de pneu)
    const float pass[][2] = {{3.1f, .5f}, {6.4f, .95f}, {9.3f, .6f}, {13.6f, .55f}, {20.1f, .75f}, {22.f, .8f}, {23.1f, 1.1f}, {25.3f, .85f}, {27.f, .85f}, {28.6f, .85f}};
    for (auto& p : pass) {
        White n(uint32_t(p[0] * 100));
        Svf a, b;
        for (int k = -int(1.3f * SR); k < int(1.6f * SR); k++) {
            float d = float(k) / SR, e = 1 / (1 + sqr(d / (d < 0 ? .20f : .30f))), fc = 1100 - 420 * std::tanh(d * 5), w = n();
            a.run(w, fc, .8f); b.run(w, 190 - 50 * std::tanh(d * 5), 1.4f);
            T.add(size_t(p[0] * SR + k), p[1] * e * (a.bp * .20f + b.bp * .32f), -.30f - .45f * std::tanh(d * 3.f));
        }
    }
    // buzina em pânico do penúltimo carro
    float h1 = 0, h2 = 0;  // fase integrada, para o doppler não virar varredura
    for (int k = 0; k < int(1.9f * SR); k++) {
        float t = 25.9f + float(k) / SR, d = 27.0f - t, dop = 1 + .10f * std::tanh(d * 4), e = smooth(0, .03f, k / float(SR)) * smooth(1.9f, 1.8f, k / float(SR)) / (1 + 1.4f * std::fabs(d));
        h1 = fract(h1 + 415 * dop / SR); h2 = fract(h2 + 522 * dop / SR);
        float q = std::sin(TAU * h1) + std::sin(TAU * h2);
        T.add(size_t(t * SR), .10f * e * std::tanh(q * 1.6f), -.35f);
    }
    // detrito trinca o vidro
    hit(T, CRACK_TIME, 1.15f, .3f, {{92, .07f, 1}, {1870, .05f, .30f}, {2930, .035f, .25f}, {4410, .025f, .2f}}, 2.4f, .020f, 3600, 4242);
    for (int k = 0; k < 24; k++) hit(T, CRACK_TIME + .03f + .8f * sqr(hash1(k, 55)), .12f * (1 - k / 30.f), .3f, {{mix(3000, 7500, hash1(k, 56)), .012f, .7f}}, .8f, .003f, 6000, uint32_t(k));
    for (int i = 0; i < 6; i++) hit(T, CRACK_TIME + 1.2f + i * 1.7f, .13f, .3f, {{3700, .010f, .6f}, {5200, .007f, .5f}}, 1.f, .003f, 6000, uint32_t(i + 300));
    // galpão desfeito
    for (int k = 0; k < 40; k++) hit(T, 32.8f + 1.7f * sqr(hash1(k, 65)), .09f, -.35f, {{mix(180, 900, hash1(k, 66)), .04f, .6f}, {mix(900, 2100, hash1(k, 67)), .03f, .4f}}, .8f, .03f, 1500, uint32_t(k + 900));
}

void reverb(Track& T, float wet) {  // Schroeder curto: interior do carro + campo aberto
    const int cb[4] = {2473, 3181, 3769, 4513}, ap[2] = {557, 179};
    for (int ch = 0; ch < 2; ch++) {
        std::vector<float>& x = ch ? T.r : T.l;
        std::vector<float> sum(x.size(), 0.f);
        for (int c : cb) {
            int L = c + ch * 37;
            std::vector<float> b(size_t(L), 0.f);
            float lp = 0;
            for (size_t i = 0; i < x.size(); i++) { float& q = b[i % size_t(L)]; float y = q; lp += (y - lp) * .32f; q = x[i] + lp * .80f; sum[i] += y * .25f; }
        }
        for (int L : ap) {
            std::vector<float> b(size_t(L), 0.f);
            size_t i = 0;
            for (float& v : sum) { float& q = b[i++ % size_t(L)]; float y = q - v * .5f; q = v + y * .5f; v = y; }
        }
        for (size_t i = 0; i < x.size(); i++) x[i] += sum[i] * wet;
    }
}
}  // namespace

bool writeAudio(const std::string& path, double from, double to) {
    const size_t N = size_t(DURATION * SR);
    Track bed(N), ev(N);
    parallelRows(3, 1, [&](int a, int b) {
        for (int i = a; i < b; i++) {
            if (i == 0) beds(bed.l, 0);
            else if (i == 1) beds(bed.r, 1);
            else events(ev);
        }
    });
    reverb(ev, .34f);
    // mistura, falhas de sinal e corte final em estática
    White n(5150);
    Svf st, hpL, hpR, shL, shR;
    for (size_t i = 0; i < N; i++) {
        float t = float(double(i) / SR), l = bed.l[i] * 1.15f + ev.l[i], r = bed.r[i] * 1.15f + ev.r[i], w = n();
        // equalização: tira o subgrave que só ocuparia o limitador e abre os médios/agudos
        hpL.run(l, 38, .7f); hpR.run(r, 38, .7f);
        shL.run(hpL.hp, 210, .6f); shR.run(hpR.hp, 210, .6f);
        l = hpL.hp * 1.7f - shL.lp * 1.15f; r = hpR.hp * 1.7f - shR.lp * 1.15f;
        if (t > GLITCH_START && t < SIGNAL_LOST) {
            float g = smooth(GLITCH_START, SIGNAL_LOST, t);
            uint32_t slot = uint32_t(t * 22);
            if (hash1(slot, 1001) < g * .75f) {  // buffer repetido / mudo / ruído digital
                float m = hash1(slot, 1002);
                if (m < .45f) { size_t j = size_t(slot / 22.0 * SR) + (i % 640); if (j < i) { l = bed.l[j]; r = bed.r[j]; } }  // trecho já mixado
                else if (m < .7f) l = r = 0;
                else l = r = .12f * (std::floor(w * 3) / 3);
            }
        }
        if (t >= SIGNAL_LOST) {
            float d = t - SIGNAL_LOST;
            st.run(w, 3000, .6f);
            float e = .32f * std::exp(-d / .16f) + .020f * (d < 1.1f);
            l = r = st.bp * e + .012f * std::sin(TAU * 1000 * t) * (d > .16f && d < 1.12f) + .006f * std::sin(TAU * 60 * t);
        }
        float fi = sat(t / .25f) * sat((float(DURATION) - t) / .05f);
        bed.l[i] = l * fi; bed.r[i] = r * fi;
    }
    // compressor/limitador estéreo com antecipação de 4 ms, como o ganho automático de uma câmera barata
    const size_t LA = SR / 250;
    std::vector<float> pk(N);
    for (size_t i = 0; i < N; i++) pk[i] = std::max(std::fabs(bed.l[i]), std::fabs(bed.r[i])) * 1.35f;
    float g = 1;
    std::vector<int16_t> pcm;
    size_t i0 = std::min(N, size_t(from * SR)), i1 = std::min(N, size_t(to * SR));
    pcm.reserve((i1 - i0) * 2);
    for (size_t i = 0; i < i1; i++) {
        float p = pk[std::min(N - 1, i + LA)], want = p > .55f ? (.55f + (p - .55f) * .22f) / p : 1.f;
        g += (want - g) * (want < g ? .02f : .00006f);
        if (i < i0) continue;
        auto q = [&](float v) { v *= 1.35f * g; return int16_t(32767 * .94f * std::tanh(v * 1.05f)); };
        pcm.push_back(q(bed.l[i])); pcm.push_back(q(bed.r[i]));
    }
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::perror(path.c_str()); return false; }
    uint32_t bytes = uint32_t(pcm.size() * 2);
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(SR); u32(SR * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    bool ok = std::fwrite(pcm.data(), 2, pcm.size(), f) == pcm.size();
    return std::fclose(f) == 0 && ok;
}
