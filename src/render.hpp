// Tipos compartilhados do renderizador.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include "timeline.hpp"

// ---- etapas do quadro ----
struct VolLayer { Image rgb; Plane trans; int div = 2; };

vec3 hazeColor(const FrameState& fs, vec3 dir);
void renderSky(const FrameState& fs, Image& sky);
void addLightning(const FrameState& fs, PrimList& out);
void renderTornado(const FrameState& fs, VolLayer& vol);
void addTornadoDebris(const FrameState& fs, PrimList& out, bool mirror);
void renderScene(const FrameState& fs, Image& out);  // céu + tornado + chão + objetos + capô

class Windshield {
public:
    Windshield();
    ~Windshield();
    void step(const FrameState& fs);                               // simulação, 1/30 s, sequencial
    void apply(const FrameState& fs, const Image& in, Image& out);  // refração, limpadores, trinca
private:
    struct Impl;
    std::unique_ptr<Impl> p;
};

void postProcess(const FrameState& fs, const Image& in, std::vector<uint8_t>& rgb);


bool writeAudio(const std::string& path, double from, double to);
