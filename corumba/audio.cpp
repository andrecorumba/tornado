// Som do microfone da câmera: fim de tarde no porto, vento, rugido do tornado, trovões e o concreto ruindo.
#include "../src/dsp.hpp"
#include "cena.hpp"

namespace {
constexpr float C_SOUND = 343.f;
float panOf(float x, float z) { return clampf(x / std::max(std::hypot(x, z), 1.f), -1, 1) * 1.1f; }
float delayOf(float x, float z) { return std::hypot(x, z) / C_SOUND; }

void beds(std::vector<float>& out, int ch) {
    White n(100 + ch), n2(200 + ch);
    Svf r1, r2, w1, w2, w3, t1, t2, t3, lap, sp;
    float brown = 0, phT = 0, phE = 0, eps = ch ? .37f : 0;
    struct { float rain, wind, tor, near, calm, tug, spray; } c{};
    for (size_t i = 0; i < out.size(); i++) {
        float t = float(double(i) / SR);
        if (i % 64 == 0) {
            c.rain = rainAt(t);
            c.wind = sat(std::fabs(windAt(t)) / 27);
            float ts = std::max(0.f, t - .8f);  // o rugido também chega atrasado
            Tornado T = tornadoAt(ts);
            float d = std::hypot(T.x, T.z);
            c.near = sat(260 / d);
            c.tor = sat(T.spray) * std::pow(c.near, 1.3f) * (1 + .16f * noise1(t * 1.1f, 700)) * (1 + .4f * panOf(T.x, T.z) * (ch ? 1 : -1));
            c.spray = c.tor * T.spray;
            c.calm = 1 - smooth(9, 17, t);
            c.tug = 1 - smooth(8, 20, t);
        }
        float w = n(), v = n2();
        brown = brown * .9985f + w * .035f;
        r1.run(w, 4600, .6f); r2.run(v, 1300, .7f);
        float s = c.rain * (r1.bp * .15f + r2.bp * .17f);
        float gust = .6f + .4f * noise1(t * .8f + eps, 720) + .25f * noise1(t * 3.3f + eps, 721);
        w1.run(w, 200 + 460 * c.wind * gust, .8f); w2.run(v, 540 + 560 * gust * c.wind, 9); w3.run(w, 1080 + 520 * gust * c.wind, 14);
        s += (.05f + c.wind) * gust * w1.bp * .34f + c.wind * c.wind * c.wind * gust * (w2.bp * .07f + w3.bp * .035f);
        // vento estourando no microfone
        s += sqr(c.wind) * brown * .9f * std::max(0.f, noise1(t * 6.f + eps * 5, 750));
        phT = fract(phT + (22 + 5 * noise1(t * .7f, 730)) / SR);
        float chug = .72f + .28f * std::sin(TAU * phT) * (.6f + .4f * noise1(t * 5, 731)), puls = .75f + .25f * std::sin(TAU * t * 4.7f + 1.4f * noise1(t * 2, 732) + eps);
        t1.run(brown * 3.2f, 85 + 30 * c.near, 1.1f); t2.run(w, 180 + 110 * c.near, 1); t3.run(v, 560 + 360 * c.near, .7f); sp.run(w, 2600, .6f);
        s += .8f * c.tor * (t1.lp * .85f * chug + t2.bp * .85f * puls + t3.bp * .40f * puls) + c.spray * sp.bp * .13f;
        // marola na barranca e motor do rebocador
        lap.run(v, 620 + 240 * noise1(t * 1.9f + eps, 740), 1.4f);
        s += (.25f + .75f * c.calm) * lap.bp * .06f * sqr(std::max(0.f, .5f + .5f * noise1(t * 1.15f + eps, 741)));
        phE = fract(phE + (31 + .6f * noise1(t * .9f, 742)) / SR);
        s += c.tug * .034f * (std::sin(TAU * phE) + .7f * std::sin(TAU * 2 * phE + 1) + .5f * std::sin(TAU * 4 * phE + 2)) * (.75f + .25f * std::sin(TAU * t * 5.2f));
        out[i] += s;
    }
}

void thunder(Track& T, const Bolt& b) {
    const float dist = std::hypot(b.x, b.z), arr = b.t + dist / C_SOUND, nk = sat(420 / dist);
    if (arr > LOST) return;
    const float amp = (b.ground ? .85f : .42f) * b.power * std::pow(900 / (dist + 500), .8f), dur = 3 + 3.5f * (1 - nk), pan = panOf(b.x, b.z);
    struct Clap { float t, a, f, d; };
    std::vector<Clap> cl;
    Rng r(b.seed * 7 + 3);
    for (int i = 0; i < 24; i++) {
        float q = i ? std::pow(r.u(), 1.6f) * dur * .75f : 0;
        cl.push_back({q, i ? r.range(.25f, .85f) * std::exp(-q / (dur * .42f)) : 1.f, mix(95, 900, nk) * r.range(.6f, 1.6f) * std::exp(-q * .25f), r.range(.10f, .55f)});
    }
    for (int ch = 0; ch < 2; ch++) {
        White n(b.seed * 31 + ch);
        Svf lo, mid;
        float br = 0, g = std::cos(((ch ? -pan : pan) + 1) * PI * .25f) * 1.414f;
        std::vector<float>& o = ch ? T.r : T.l;
        const size_t i0 = size_t(arr * SR);
        for (size_t k = 0; k < size_t((dur + 1) * SR) && i0 + k < o.size(); k++) {
            float t = float(k) / SR, w = n(), e = 0, fc = 60;
            br = br * .997f + w * .06f;
            for (const Clap& c : cl) {
                float d = t - c.t;
                if (d < 0 || d > c.d * 6) continue;
                float a = c.a * std::min(1.f, d * (150 + 900 * nk)) * std::exp(-d / c.d);
                e += a; fc += a * c.f;
            }
            lo.run(br * 2.2f, 70 + fc / (1 + e), .9f); mid.run(w, 130 + 1.6f * fc / (1 + e), .8f);
            o[i0 + k] += e * (lo.lp * .85f + mid.bp * (.22f + .5f * nk)) * amp * g;
        }
    }
}

void crash(Track& T, float at, float amp, float pan, uint32_t seed) {  // bloco de concreto: baque, brita e ferragem
    hit(T, at, amp, pan, {{41, .30f, 1.1f}, {67, .20f, .9f}, {113, .11f, .6f}}, 2.2f, .13f, 420, seed);
    for (int k = 0; k < 22; k++) hit(T, at + .9f * sqr(hash1(seed, k, 1)), amp * .22f * (1 - k / 30.f), pan, {{mix(170, 900, hash1(seed, k, 2)), .025f, .7f}}, 1.6f, .018f, mix(500, 2200, hash1(seed, k, 3)), seed * 40 + k);
}
void splashSnd(Track& T, float at, float amp, float pan, uint32_t seed) {
    White n(seed * 13 + 1);
    Svf a, b;
    for (int k = 0; k < int(2.6f * SR); k++) {
        float t = float(k) / SR, w = n(), e = smooth(0, .05f, t) * std::exp(-t / .55f);
        a.run(w, 900 + 1500 * std::exp(-t * 2), .6f); b.run(w, 210, .9f);
        T.add(size_t((at + t) * SR), amp * e * (a.bp * .7f + b.bp * .9f * std::exp(-t * 2)), pan);
    }
}

void events(Track& T) {
    for (const Bolt& b : bolts()) thunder(T, b);
    // pássaros enquanto ainda há tarde: assobios curtos com glissando
    for (int i = 0; i < 46; i++) {
        float t0 = 13.5f * hash1(i, 201), f0 = mix(2100, 4300, hash1(i, 202)), pan = hash1(i, 203) * 1.6f - .8f, g = .016f * (1 - smooth(9, 14, t0)), ph = 0;
        int notes = 2 + int(4 * hash1(i, 204));
        for (int k = 0; k < notes; k++) {
            float d = .05f + .06f * hash1(i, k, 205), up = hash1(i, k, 206) - .4f;
            for (int j = 0; j < int(d * SR); j++) {
                float q = float(j) / (d * SR);
                ph = fract(ph + f0 * (1 + .25f * up * q) / SR);
                T.add(size_t((t0 + k * .13f) * SR) + size_t(j), g * std::sin(TAU * ph) * std::sin(PI * q), pan);
            }
        }
    }
    // apito do rebocador ao ver o tempo fechar
    float h1 = 0, h2 = 0;
    for (int k = 0; k < int(2.4f * SR); k++) {
        float t = float(k) / SR, e = smooth(0, .12f, t) * smooth(2.4f, 2.1f, t) * (t > 1.0f && t < 1.25f ? .05f : 1.f);
        h1 = fract(h1 + 185.f / SR); h2 = fract(h2 + 233.f / SR);
        T.add(size_t((10.2f + t) * SR), .055f * e * std::tanh(2.f * (std::sin(TAU * h1) + std::sin(TAU * h2))), -.3f);
    }
    // pingos no domo
    for (int s = int(17 * 160); s < int(LOST * 160); s++) {
        uint32_t h = hashu(uint32_t(s), 901);
        if (u01(h) < rainAt(s / 160.f) * .45f) {
            float f = mix(700, 2600, u01(hashu(h + 1)));
            hit(T, s / 160.f + u01(hashu(h + 3)) * .006f, .025f + .08f * std::pow(u01(hashu(h + 2)), 4.f), u01(hashu(h + 4)) * 1.4f - .7f, {{f, .005f, .6f}, {f * .31f, .012f, .7f}}, .8f, .003f, 2800, h);
        }
    }
    const vec3 H = bridgeAt(HOUSE, 0), M = bridgeAt(66, 0), P2 = bridgeAt(SPAN, 0);
    const float dH = delayOf(H.x, H.z), pH = panOf(H.x, H.z);
    // estrutura gemendo antes de ceder
    for (int g = 0; g < 5; g++) {
        float t0 = 28.6f + g * .95f, ph = 0, f0 = 88 + 34 * hash1(g, 211);
        Svf res;
        for (int k = 0; k < int(1.2f * SR); k++) {
            float t = float(k) / SR;
            ph = fract(ph + f0 * (1 + .30f * noise1(t * 4 + g * 7, 760) - .18f * t) / SR);
            res.run(ph * 2 - 1, 520 + 260 * noise1(t * 3 + g, 761), 7);
            T.add(size_t((t0 + t + .8f) * SR), .055f * (1 + g * .22f) * std::sin(PI * t / 1.2f) * res.bp, .1f);
        }
    }
    for (const Arc& a : arcs()) {
        vec3 p = bridgeAt(a.s, 0);
        float dl = delayOf(p.x, p.z), pan = panOf(p.x, p.z);
        White n(uint32_t(a.s * 77));
        Svf z;
        for (int k = 0; k < int((a.dur + .3f) * SR); k++) {
            float t = a.t + float(k) / SR, e = arcEnv(a, t), hum = std::tanh(5 * std::sin(TAU * 120 * t) + 2 * std::sin(TAU * 60 * t));
            z.run(n(), 3400, .8f);
            T.add(size_t((t + dl) * SR), .30f * e * (hum * .28f + z.bp * (.3f + .3f * std::fabs(hum))), pan);
        }
        hit(T, a.t + dl, .6f, pan, {{62, .16f, 1}, {118, .07f, .7f}}, 1.8f, .045f, 1300, uint32_t(a.s));
    }
    for (int i = 0; i < 6; i++)  // chapas da cobertura
        hit(T, T_ROOF + .17f * (5 - i) + dH, .34f, pH, {{143, .12f, .7f}, {331, .16f, .6f}, {587, .11f, .5f}, {1190, .07f, .3f}}, 1.5f, .05f, 900, uint32_t(i + 1));
    for (int i = 0; i < 7; i++) crash(T, T_WALLS + .15f + .17f * i + dH, .28f + .10f * hash1(i, 221), pH, uint32_t(300 + i));
    const float dM = delayOf(M.x, M.z);
    crash(T, T_ARCH + dM, 2.4f, 0, 401);
    crash(T, T_ARCH + .35f + dM, 1.7f, -.1f, 404);
    crash(T, T_SLIP + delayOf(P2.x, P2.z), 1.6f, .15f, 402);
    crash(T, T_PIER + .2f + delayOf(P2.x, P2.z), .7f, .15f, 403);
    uint32_t id = 500;
    for (const Splash& s : splashes()) {
        float dl = delayOf(s.x, s.z), pan = panOf(s.x, s.z);
        splashSnd(T, s.t + dl, .42f * s.m, pan, ++id);
        hit(T, s.t + dl, .45f * s.m, pan, {{38, .25f, 1}, {59, .16f, .7f}}, .8f, .09f, 260, id);
    }
}
}  // namespace

bool writeAudio(const std::string& path, double from, double to) {
    const size_t N = size_t(DURATION * SR);
    Track bed(N), ev(N);
    splashes();
    parallelRows(3, 1, [&](int a, int b) {
        for (int i = a; i < b; i++) i == 0 ? beds(bed.l, 0) : i == 1 ? beds(bed.r, 1) : events(ev);
    });
    reverb(ev, .26f);
    White n(5150);
    Svf st, hl, hr, sl, sr;
    for (size_t i = 0; i < N; i++) {
        float t = float(double(i) / SR), w = n();
        hl.run(bed.l[i] * 1.1f + ev.l[i], 38, .7f); hr.run(bed.r[i] * 1.1f + ev.r[i], 38, .7f);
        sl.run(hl.hp, 210, .6f); sr.run(hr.hp, 210, .6f);
        float l = hl.hp * 1.6f - sl.lp * 1.0f, r = hr.hp * 1.6f - sr.lp * 1.0f;
        if (t > LOST - .9f && t < LOST && hash1(uint32_t(t * 22), 1001) < .4f * smooth(LOST - .9f, LOST, t)) l = r = 0;
        if (t >= LOST) {
            st.run(w, 3000, .6f);
            l = r = st.bp * (.25f * std::exp(-(t - LOST) / .12f) + .012f) + .006f * std::sin(TAU * 60 * t);
        }
        float fi = sat(t / .3f) * sat((float(DURATION) - t) / .05f) * .90f;
        bed.l[i] = l * fi; bed.r[i] = r * fi;
    }
    return writeWav(path, bed, from, to);
}
