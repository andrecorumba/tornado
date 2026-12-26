// Câmera de segurança em Corumbá-MS — linha de comando, estado por quadro e saída para o ffmpeg.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include "cena.hpp"

static float exposureAt(int n) {  // exposição automática, com atraso
    static const std::vector<float> tab = [] {
        std::vector<float> v(size_t(DURATION * FPS) + 60);
        float s1 = 0, s2 = 0;
        for (size_t i = 0; i < v.size(); i++) {
            float t = float(i) / FPS, e = 0;
            for (const Bolt& b : bolts()) e += boltEnv(b, t) * (b.ground ? .9f : .5f);
            for (const Arc& a : arcs()) e += arcEnv(a, t) * .5f;
            v[i] = curve(t, {{0, 1.0f}, {12, 1.18f}, {22, 1.55f}, {31, 1.95f}, {38, 2.3f}, {45, 2.1f}, {47, 1.75f}, {52, 1.65f}}) * (irMode(t) ? 1.55f : 1.f) / (1 + .8f * s2);
            s1 += (e - s1) * .30f;
            s2 += (s1 - s2) * (s1 > s2 ? .30f : .055f);
        }
        return v;
    }();
    return tab[size_t(std::clamp(n, 0, int(tab.size()) - 1))];
}

Frame makeFrame(int n, int W, int H) {
    Frame f;
    f.n = n; f.W = W; f.H = H; f.S = H / 720.f;
    const float t = f.t = float(n) / FPS;
    f.day = dayl(t); f.strip = strip(t); f.storm = storm(t); f.rain = rainAt(t); f.wind = windAt(t);
    f.exposure = exposureAt(n);
    f.ir = irMode(t);
    f.tor = tornadoAt(t);
    // câmera fixa num poste: só vibra com o vento e com os impactos
    float w = sqr(sat(std::fabs(f.wind) / 27)), hit = 0;
    for (const Splash& s : splashes()) { float d = t - s.t - .5f; if (d > 0) hit += s.m * std::exp(-d * 4) * .35f; }
    hit = std::min(hit, 1.f);
    float pitch = w * (.0016f * noise1(t * 11, 3) + .0014f * noise1(t * 3.1f, 4)) + hit * .0045f * std::sin(t * 58);
    float yaw = w * (.0016f * noise1(t * 9, 6) + .0018f * noise1(t * 2.3f, 7)) + hit * .003f * std::sin(t * 47);
    float roll = w * (.0032f * noise1(t * 6.7f, 10) + .0022f * noise1(t * 2.1f, 11));
    Camera& c = f.cam;
    c.pos = {0, CAM_H, 0};
    c.F = normalize(vec3(std::sin(yaw), std::sin(pitch), std::cos(yaw)));
    vec3 R = normalize(cross(vec3(0, 1, 0), c.F)), U = cross(c.F, R);
    c.R = R * std::cos(roll) + U * std::sin(roll);
    c.U = U * std::cos(roll) - R * std::sin(roll);
    c.f = 980 * f.S; c.cx = .55f * W; c.cy = .635f * H;
    f.flash = 0;
    for (const Bolt& b : bolts()) {
        float e = boltEnv(b, t), d = std::hypot(b.x, b.z);
        if (e < .004f) continue;
        f.flash += e * (b.ground ? .60f : .30f) * clampf(1500 / (d + 500), .35f, 1.3f);
        vec3 col = mix(vec3(.72f, .80f, 1.f), vec3(.88f, .78f, 1.f), hash1(b.seed, 9));
        f.lights.push_back({{b.x, CLOUD + (b.ground ? 70.f : 130.f), b.z}, col * (e * (b.ground ? 2.4f : 3.4f)), 0, true});
    }
    for (const Arc& a : arcs()) {
        float e = arcEnv(a, t);
        if (e < .01f) continue;
        f.lights.push_back({bridgeAt(a.s, 13, 7), vec3(.35f, 1.15f, 1.3f) * (e * 2.2f), sqr(9.f), false});
        f.flash += e * .05f;
    }
    if (float l = lampsAt(t); l > .05f) f.lights.push_back({bridgeAt(HOUSE, 16, 9), vec3(.55f, .34f, .14f) * l, sqr(9.f), false});
    return f;
}

int main(int argc, char** argv) {
    double scale = 1, from = 0, to = DURATION, still = -1;
    bool audio = true;
    int threads = 0;
    std::string out = "out/corumba_cftv.mp4", wavOnly;
    auto usage = [] { std::puts("uso: corumba [--out arq.mp4] [--scale 0.5] [--from s] [--to s] [--frame s] [--no-audio] [--audio-only arq.wav] [--threads n]"); };
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--no-audio") { audio = false; continue; }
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
    const int W = int(1280 * scale) / 2 * 2, H = int(720 * scale) / 2 * 2, total = int(DURATION * FPS);
    if (W < 64 || H < 36) { std::fprintf(stderr, "escala inválida\n"); return 2; }
    if (out.find('\'') != std::string::npos) { std::fprintf(stderr, "nome de saída não pode conter aspas simples\n"); return 2; }
    if (auto dir = std::filesystem::path(out).parent_path(); !dir.empty()) std::filesystem::create_directories(dir);
    int f0 = std::clamp(int(from * FPS + .5), 0, total), f1 = std::clamp(int(to * FPS + .5), 0, total);
    if (still >= 0) { f0 = std::clamp(int(still * FPS + .5), 0, total - 1); f1 = f0 + 1; }
    if (f1 <= f0) { std::fprintf(stderr, "intervalo vazio\n"); return 2; }
    initNoise();
    initSprites();
    const std::string ff = std::getenv("FFMPEG") ? std::getenv("FFMPEG") : "ffmpeg", wav = out + ".wav";
    FILE* pipe = nullptr;
    if (still < 0) {
        std::string cmd = ff + " -hide_banner -loglevel error -y -f rawvideo -pix_fmt rgb24 -s " + std::to_string(W) + "x" + std::to_string(H) + " -r " + std::to_string(FPS) + " -i -";
        if (audio) {
            if (!writeAudio(wav, f0 / double(FPS), f1 / double(FPS))) { std::fprintf(stderr, "falha ao gerar áudio\n"); return 1; }
            cmd += " -i '" + wav + "' -c:a aac -b:a 224k -shortest";
        }
        cmd += " -c:v libx264 -preset slow -crf 18 -pix_fmt yuv420p -vf scale=out_color_matrix=bt709 -colorspace bt709 -color_primaries bt709 -color_trc bt709 -movflags +faststart '" + out + "'";
        pipe = popen(cmd.c_str(), "w");
        if (!pipe) { std::perror("popen"); return 1; }
    }
    Image scene, seen;
    std::vector<uint8_t> rgb;
    using clk = std::chrono::steady_clock;
    auto T0 = clk::now();
    auto el = [&] { return std::chrono::duration<double>(clk::now() - T0).count(); };
    bool ok = true;
    for (int n = f0; n < f1 && ok; n++) {
        Frame f = makeFrame(n, W, H);
        if (f.t < LOST) { renderScene(f, scene); lensDrops(f, scene, seen); }
        postProcess(f, seen, rgb);
        if (still >= 0) {
            FILE* o = std::fopen(out.c_str(), "wb");
            if (!o) { std::perror(out.c_str()); return 1; }
            std::fprintf(o, "P6\n%d %d\n255\n", W, H);
            ok = std::fwrite(rgb.data(), 1, rgb.size(), o) == rgb.size();
            std::fclose(o);
            std::fprintf(stderr, "t=%.2f  %.3f s\n", f.t, el());
        } else {
            ok = std::fwrite(rgb.data(), 1, rgb.size(), pipe) == rgb.size();
            if ((n - f0) % 60 == 59 || n + 1 == f1) std::fprintf(stderr, "quadro %d/%d  %.3f s/quadro\n", n - f0 + 1, f1 - f0, el() / (n - f0 + 1));
        }
    }
    if (pipe) {
        ok = pclose(pipe) == 0 && ok;
        std::error_code ec;
        std::filesystem::remove(wav, ec);
        if (ok) std::fprintf(stderr, "%s pronto em %.0f s\n", out.c_str(), el());
    }
    if (!ok) std::fprintf(stderr, "erro ao gravar a saída\n");
    return ok ? 0 : 1;
}
