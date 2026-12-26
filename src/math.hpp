// Vetores, hash, ruído e utilitários determinísticos.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

constexpr float PI = 3.14159265358979f;
constexpr float TAU = 2 * PI;

struct vec2 {
    float x = 0, y = 0;
};
inline vec2 operator+(vec2 a, vec2 b) { return {a.x + b.x, a.y + b.y}; }
inline vec2 operator-(vec2 a, vec2 b) { return {a.x - b.x, a.y - b.y}; }
inline vec2 operator*(vec2 a, float s) { return {a.x * s, a.y * s}; }
inline float dot(vec2 a, vec2 b) { return a.x * b.x + a.y * b.y; }
inline float length(vec2 a) { return std::sqrt(dot(a, a)); }

struct vec3 {
    float x = 0, y = 0, z = 0;
    vec3() = default;
    constexpr vec3(float a, float b, float c) : x(a), y(b), z(c) {}
    constexpr explicit vec3(float a) : x(a), y(a), z(a) {}
    vec3& operator+=(vec3 b) { x += b.x; y += b.y; z += b.z; return *this; }
    vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    vec3& operator*=(vec3 b) { x *= b.x; y *= b.y; z *= b.z; return *this; }
};
inline vec3 operator+(vec3 a, vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline vec3 operator-(vec3 a, vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline vec3 operator-(vec3 a) { return {-a.x, -a.y, -a.z}; }
inline vec3 operator*(vec3 a, vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline vec3 operator*(vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline vec3 operator*(float s, vec3 a) { return a * s; }
inline float dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length(vec3 a) { return std::sqrt(dot(a, a)); }
inline vec3 normalize(vec3 a) { return a * (1.0f / std::max(length(a), 1e-12f)); }
inline vec3 cross(vec3 a, vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float luma(vec3 c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; }

inline float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
inline float sat(float x) { return clampf(x, 0.f, 1.f); }
inline float mix(float a, float b, float k) { return a + (b - a) * k; }
inline vec3 mix(vec3 a, vec3 b, float k) { return a + (b - a) * k; }
inline float smooth(float a, float b, float x) {
    float t = sat((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}
inline float sqr(float x) { return x * x; }
inline float fract(float x) { return x - std::floor(x); }

// ---- hash inteiro (sem estado: mesma entrada -> mesmo valor) ----
inline uint32_t hashu(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    return x ^ (x >> 16);
}
inline uint32_t hashu(uint32_t a, uint32_t b) { return hashu(a * 0x9E3779B1U ^ hashu(b + 0x51ED270BU)); }
inline uint32_t hashu(uint32_t a, uint32_t b, uint32_t c) { return hashu(hashu(a, b), c); }
inline float u01(uint32_t h) { return float(h >> 8) * (1.0f / 16777216.0f); }
inline float hash1(uint32_t a, uint32_t b = 0, uint32_t c = 0) { return u01(hashu(a, b, c)); }

struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(hashu(seed + 1013904223U)) {}
    uint32_t next() { s += 0x9E3779B9U; return hashu(s); }
    float u() { return u01(next()); }
    float range(float a, float b) { return a + (b - a) * u(); }
    float gauss() { return (u() + u() + u() + u() - 2.0f) * 1.7f; }
};

inline float noise1(float x, uint32_t seed = 0) {  // [-1,1]
    float i = std::floor(x), f = x - i;
    float a = hash1(uint32_t(int(i)), seed), b = hash1(uint32_t(int(i) + 1), seed);
    return mix(a, b, f * f * (3 - 2 * f)) * 2 - 1;
}
inline float fbm1(float x, uint32_t seed = 0) {
    return noise1(x, seed) * .55f + noise1(x * 2.13f, seed + 1) * .28f + noise1(x * 4.7f, seed + 2) * .17f;
}

// ---- textura de ruído 3D periódica (período 1.0 em cada eixo) ----
struct Tex3 {
    static constexpr int N = 128;
    std::vector<uint16_t> d;
    float operator()(vec3 p) const {
        float x = p.x * N, y = p.y * N, z = p.z * N;
        float fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
        int ix = int(fx), iy = int(fy), iz = int(fz);
        x -= fx; y -= fy; z -= fz;
        constexpr int M = N - 1;
        int x0 = ix & M, x1 = (ix + 1) & M;
        int y0 = (iy & M) * N, y1 = ((iy + 1) & M) * N;
        int z0 = (iz & M) * N * N, z1 = ((iz + 1) & M) * N * N;
        const uint16_t* q = d.data();
        float a = mix(mix(float(q[z0 + y0 + x0]), float(q[z0 + y0 + x1]), x),
                      mix(float(q[z0 + y1 + x0]), float(q[z0 + y1 + x1]), x), y);
        float b = mix(mix(float(q[z1 + y0 + x0]), float(q[z1 + y0 + x1]), x),
                      mix(float(q[z1 + y1 + x0]), float(q[z1 + y1 + x1]), x), y);
        return mix(a, b, z) * (1.0f / 65535.0f);
    }
    float operator()(float x, float y, float z) const { return (*this)(vec3(x, y, z)); }
};
extern Tex3 gFbm;   // fBm de Perlin, média ~0.5
extern Tex3 gBill;  // fBm de Worley invertido ("couve-flor"), média ~0.5
void initNoise();
