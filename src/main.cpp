// CPP-CAM 17 — linha de comando, montagem do estado por quadro, laço de render e saída para o ffmpeg.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include "render.hpp"

namespace fs_ = std::filesystem;

float carZ(float t) {
    constexpr int HZ = 240;
    static const std::vector<float> tab = [] {
        std::vector<float> v(size_t(DURATION + 12) * HZ + 2);
        double z = 0;
        for (size_t i = 0; i < v.size(); i++) { v[i] = float(z); z += speedKmh((i + .5f) / HZ) / 3.6 / HZ; }
        return v;
    }();
    float x = clampf(t * HZ, 0, float(tab.size()) - 1.01f);
    int i = int(x);
    return mix(tab[size_t(i)], tab[size_t(i) + 1], x - i);
}

namespace {
float flashLevel(float t) {  // luz percebida pela câmera (auto-exposição)
    float e = 0;
    for (const Bolt& b : bolts()) e += boltEnvelope(b, t) * (b.ground ? .95f : .55f) * (b.t > 45 ? 1.7f : 1.f);
    for (const PowerFlash& f : powerFlashes()) e += flashEnvelope(f, t) * .7f;
    return e;
}
float exposureAt(int frame) {  // reage com atraso: estoura, fecha demais e volta
    static const std::vector<float> tab = [] {
        std::vector<float> v(size_t(DURATION * FPS) + 60);
        float s1 = 0, s2 = 0;
        for (size_t i = 0; i < v.size(); i++) {
            float t = float(i) / FPS;
            v[i] = curve(t, {{0, 1.18f}, {18, 1.28f}, {30, 1.48f}, {36, 1.62f}, {47, 1.62f}}) / (1 + .85f * s2);
            s1 += (flashLevel(t) - s1) * .30f;
            s2 += (s1 - s2) * (s1 > s2 ? .30f : .055f);
        }
        return v;
    }();
    return tab[size_t(std::clamp(frame, 0, int(tab.size()) - 1))];
}
}  // namespace

FrameState makeFrame(int frame, int W, int H) {
    FrameState s;
    s.frame = frame; s.W = W; s.H = H; s.S = H / 720.f;
    const float t = s.t = float(frame) / FPS;
    s.speed = speedKmh(t) / 3.6f;
    s.carZ = carZ(t);
    s.rain = rainAmount(t);
    s.hail = hailAmount(t);
    s.wind = windX(t);
    s.gloom = gloom(t);
    s.vis = curve(t, {{0, 2900}, {12, 2300}, {20, 1250}, {30, 720}, {38, 640}, {48, 800}});
    s.tor = tornadoAt(t);
    s.exposure = exposureAt(frame);
    // trepidação: rolagem, vento e impactos
    float windShake = smooth(26, 34, t) * (1 - .55f * smooth(38, 44, t));
    float hit = t > CRACK_TIME ? std::exp(-(t - CRACK_TIME) * 5) : 0;
    float near = t > 45.42f ? std::exp(-(t - 45.67f > 0 ? t - 45.67f : 9) * 3) : 0;
    s.shake = sat(windShake + hit + near);
    float r = s.speed / 25;
    float pitch = .0011f * r * noise1(t * 11, 1) + .0016f * r * noise1(t * 2.3f, 2) + windShake * (.0040f * noise1(t * 9, 3) + .0050f * noise1(t * 2.1f, 4)) + hit * .020f * std::sin(t * 60) + near * .013f * std::sin(t * 71);
    float dec = (speedKmh(t - .15f) - speedKmh(t + .15f)) / 3.6f / .3f;
    pitch -= .0030f * clampf(dec, -2, 6);  // mergulho de frenagem
    float yaw = .0010f * r * noise1(t * 1.4f, 5) + windShake * (.0045f * noise1(t * 6.5f, 6) + .006f * noise1(t * 1.1f, 7)) + hit * .012f * std::sin(t * 47);
    float roll = .0012f * r * noise1(t * 3.2f, 8) + windShake * (.0075f * noise1(t * 4.7f, 10) + .006f * noise1(t * 1.6f, 11)) + hit * .012f * std::sin(t * 53);
    // o motorista vira de leve para acompanhar o tornado
    yaw += curve(t, {{17, 0}, {23, -.030f}, {29, -.045f}, {34, .0f}, {38, .055f}, {43, .075f}, {48, .075f}});
    Camera& c = s.cam;
    c.pos = {1.85f + .10f * noise1(t * .35f, 12) * r, 1.36f + .012f * r * noise1(t * 7, 13), s.carZ};
    c.F = normalize(vec3(std::sin(yaw), std::sin(pitch), std::cos(yaw)));
    vec3 R = normalize(cross(vec3(0, 1, 0), c.F)), U = cross(c.F, R);
    c.R = R * std::cos(roll) + U * std::sin(roll);
    c.U = U * std::cos(roll) - R * std::sin(roll);
    c.f = 925.f * s.S;
    c.cx = .495f * W; c.cy = .560f * H;
    // luzes dinâmicas
    s.flash = 0;
    for (const Bolt& b : bolts()) {
        float e = boltEnvelope(b, t);
        if (e < .004f) continue;
        float d = std::hypot(b.x - c.pos.x, b.z - c.pos.z);
        s.flash += e * (b.ground ? .62f : .30f) * (d < 200 ? 4.2f : 1.f) * clampf(1700 / (d + 500), .35f, 1.2f);
        vec3 col = mix(vec3(.72f, .80f, 1.f), vec3(.86f, .80f, 1.f), hash1(b.seed, 9));
        s.lights.push_back({{b.x, CLOUD_BASE + (b.ground ? 90.f : 170.f), b.z}, col * (e * (b.ground ? 2.6f : 3.6f)), 0, true});
        if (b.ground) s.lights.push_back({{b.x, 90, b.z}, col * (e * 1.6f), sqr(d < 200 ? 60.f : 240.f), false});
    }
    for (const PowerFlash& f : powerFlashes()) {
        float e = flashEnvelope(f, t);
        if (e < .01f) continue;
        vec3 P{POLE_X, 9, poleZ(f.pole)};
        s.lights.push_back({P, vec3(.25f, 1.25f, 1.10f) * (e * 1.9f), sqr(19.f), false});
        s.flash += e * .05f;
    }
    return s;
}

int main(int argc, char** argv) {
    double scale = 1, from = 0, to = DURATION, still = -1;
    bool audio = true, clean = false;
    int threads = 0;
    std::string out = "out/tornado_dashcam.mp4", wavOnly;
    auto usage = [] {
        std::puts("uso: tornado [--out arq.mp4] [--scale 0.5] [--from s] [--to s] [--frame s] [--no-audio] [--no-glass] [--audio-only arq.wav] [--threads n]");
    };
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--no-audio") { audio = false; continue; }
        if (a == "--no-glass") { clean = true; continue; }
        if (a == "--help" || a == "-h") { usage(); return 0; }
        if (i + 1 >= argc) { usage(); return 2; }
        const char* v = argv[++i];
        if (a == "--out") out = v;
        else if (a == "--scale") scale = std::atof(v);
        else if (a == "--from") from = std::atof(v);
        else if (a == "--to") to = std::atof(v);
        else if (a == "--frame") still = std::atof(v);
        else if (a == "--audio-only") wavOnly = v;
        else if (a == "--threads") threads = std::atoi(v);
        else { usage(); return 2; }
    }
    setThreads(threads);
    if (!wavOnly.empty()) return writeAudio(wavOnly, from, to) ? 0 : 1;
    int W = int(1280 * scale) / 2 * 2, H = int(720 * scale) / 2 * 2;
    if (W < 64 || H < 36) { std::fprintf(stderr, "escala inválida\n"); return 2; }
    if (auto dir = fs_::path(out).parent_path(); !dir.empty()) fs_::create_directories(dir);

    initNoise();
    initSprites();
    const int total = int(DURATION * FPS);
    int f0 = std::clamp(int(from * FPS + .5), 0, total), f1 = std::clamp(int(to * FPS + .5), 0, total);
    if (still >= 0) { f0 = std::clamp(int(still * FPS + .5), 0, total - 1); f1 = f0 + 1; }
    if (f1 <= f0) { std::fprintf(stderr, "intervalo vazio\n"); return 2; }

    std::string ffmpeg = std::getenv("FFMPEG") ? std::getenv("FFMPEG") : "ffmpeg", wav = out + ".wav";
    FILE* pipe = nullptr;
    if (still < 0) {
        if (out.find('\'') != std::string::npos) { std::fprintf(stderr, "nome de saída não pode conter aspas simples\n"); return 2; }
        std::string cmd = ffmpeg + " -hide_banner -loglevel error -y -f rawvideo -pix_fmt rgb24 -s " + std::to_string(W) + "x" + std::to_string(H) +
                          " -r " + std::to_string(FPS) + " -i -";
        if (audio) {
            if (!writeAudio(wav, f0 / double(FPS), f1 / double(FPS))) { std::fprintf(stderr, "falha ao gerar áudio\n"); return 1; }
            cmd += " -i '" + wav + "' -c:a aac -b:a 224k -shortest";
        }
        cmd += " -c:v libx264 -preset slow -crf 18 -pix_fmt yuv420p -vf scale=out_color_matrix=bt709 -colorspace bt709 -color_primaries bt709 -color_trc bt709 -movflags +faststart '" + out + "'";
        pipe = popen(cmd.c_str(), "w");
        if (!pipe) { std::perror("popen"); return 1; }
    }

    Windshield glass;
    Image scene, seen;
    std::vector<uint8_t> rgb;
    using clk = std::chrono::steady_clock;
    auto sec = [](clk::time_point a, clk::time_point b) { return std::chrono::duration<double>(b - a).count(); };
    auto T0 = clk::now();
    bool ok = true;
    for (int f = 0; f < f1 && ok; f++) {
        FrameState s = makeFrame(f, W, H);
        glass.step(s);  // o vidro tem memória: simula sempre desde t=0
        if (f < f0) continue;
        auto a = clk::now();
        if (s.t < SIGNAL_LOST) {
            renderScene(s, scene);
            if (clean) seen = scene;
            else glass.apply(s, scene, seen);
        }
        postProcess(s, seen, rgb);
        if (still >= 0) {
            FILE* o = std::fopen(out.c_str(), "wb");
            if (!o) { std::perror(out.c_str()); return 1; }
            std::fprintf(o, "P6\n%d %d\n255\n", W, H);
            ok = std::fwrite(rgb.data(), 1, rgb.size(), o) == rgb.size();
            std::fclose(o);
            std::fprintf(stderr, "t=%.2f  %.3f s\n", s.t, sec(a, clk::now()));
        } else {
            ok = std::fwrite(rgb.data(), 1, rgb.size(), pipe) == rgb.size();
            if ((f - f0) % 30 == 29 || f + 1 == f1) {
                double el = sec(T0, clk::now()), per = el / (f - f0 + 1);
                std::fprintf(stderr, "\rquadro %d/%d  %.3f s/quadro  resta %.0f s   ", f - f0 + 1, f1 - f0, per, per * (f1 - f - 1));
            }
        }
    }
    if (pipe) {
        int rc = pclose(pipe);
        std::fprintf(stderr, "\n");
        if (rc != 0) ok = false;
        std::error_code ec;
        fs_::remove(wav, ec);
        if (ok) std::fprintf(stderr, "%s pronto em %.0f s\n", out.c_str(), sec(T0, clk::now()));
    }
    if (!ok) std::fprintf(stderr, "erro ao gravar a saída\n");
    return ok ? 0 : 1;
}
