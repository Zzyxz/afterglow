#pragma once
// ---- the noise, made on threads of its own when the first cloud is wanted: 0.5 s, 11 MB ----
static unsigned CloudHash(int x, int y, int z) { unsigned h = (unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ (unsigned)z * 83492791u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; h *= 0x27d4eb2du; return h ^ h >> 16; }
static float CloudWorley(float x, float y, float z, int n, int seed)   // 1 at a cell's point, falling to 0; repeats after n cells
{
    x *= n; y *= n; z *= n; const int X = (int)floorf(x), Y = (int)floorf(y), Z = (int)floorf(z); float best = 9;
    for (int k = -1; k <= 1; ++k) for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
        const unsigned h = CloudHash((X + i + n) % n + seed, (Y + j + n) % n, (Z + k + n) % n); const float a = X + i + (h & 1023) / 1024.0f - x, b = Y + j + (h >> 10 & 1023) / 1024.0f - y, c = Z + k + (h >> 20 & 1023) / 1024.0f - z, d = a * a + b * b + c * c; if (d < best) best = d; }
    const float v = 1 - sqrtf(best); return v > 0 ? v : 0;
}
static float CloudGradient(float x, float y, float z, int n, int seed)
{
    x *= n; y *= n; z *= n; const int X = (int)floorf(x), Y = (int)floorf(y), Z = (int)floorf(z); const float f[3] = { x - X, y - Y, z - Z }; float u[3]; for (int i = 0; i < 3; ++i) u[i] = f[i] * f[i] * f[i] * (f[i] * (f[i] * 6 - 15) + 10); float v[8];
    for (int c = 0; c < 8; ++c) { const int i = c & 1, j = c >> 1 & 1, k = c >> 2; const unsigned h = CloudHash((X + i) % n + seed, (Y + j) % n + 57, (Z + k) % n) % 12; const float a = f[0] - i, b = f[1] - j, d = f[2] - k, p = h < 8 ? a : b, q = h < 4 ? b : d; v[c] = (h & 1 ? -p : p) + (h & 2 ? -q : q); }
    auto mix = [](float a, float b, float t) { return a + (b - a) * t; }; return mix(mix(mix(v[0], v[1], u[0]), mix(v[2], v[3], u[0]), u[1]), mix(mix(v[4], v[5], u[0]), mix(v[6], v[7], u[0]), u[1]), u[2]);
}
static void CloudEven(std::vector<float>& v)   // every value as likely as any other, so that "covers 0.4" means four tenths of the sky
{
    float a = 1e9f, b = -1e9f; for (float f : v) { a = (std::min)(a, f); b = (std::max)(b, f); } std::vector<unsigned> n(4097); const float k = 4095 / (b - a + 1e-9f); for (float f : v) ++n[(int)((f - a) * k) + 1];
    for (int i = 1; i < 4097; ++i) n[i] += n[i - 1]; const float s = 1.0f / v.size(); for (float& f : v) { const float at = (f - a) * k; const int i = (int)at; const float t = at - i; f = (n[i] + (n[i + 1 > 4096 ? 4096 : i + 1] - (float)n[i]) * t) * s; }
}
static void CloudNoise(int n, bool fine, std::vector<unsigned char>* out)
{
    std::vector<float> c[3]; for (auto& v : c) v.resize((size_t)n * n * n); std::atomic<int> next{ 0 };
    auto work = [&] { for (int z; (z = next++) < n;) for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) { const float u = (x + 0.5f) / n, v = (y + 0.5f) / n, w = (z + 0.5f) / n; const size_t i = ((size_t)z * n + y) * n + x;
        if (fine) { for (int k = 0; k < 3; ++k) c[k][i] = CloudWorley(u, v, w, 4 << k, 11 + 40 * k); continue; }
        const float a = CloudWorley(u, v, w, 4, 1), b = CloudWorley(u, v, w, 9, 101), d = CloudWorley(u, v, w, 19, 211), g = CloudGradient(u, v, w, 4, 301) + 0.5f * CloudGradient(u, v, w, 8, 401) + 0.25f * CloudGradient(u, v, w, 16, 501) + 0.12f * CloudGradient(u, v, w, 32, 601);
        c[0][i] = g * 0.8f + a * 0.7f + b * 0.5f + d * 0.3f; c[1][i] = 0.45f * CloudWorley(u, v, w, 7, 701) + 0.35f * CloudWorley(u, v, w, 14, 801) + 0.4f * CloudGradient(u, v, w, 6, 901); c[2][i] = CloudGradient(u, v, w, 3, 1001) + 0.5f * CloudGradient(u, v, w, 7, 1101) + 0.2f * CloudGradient(u, v, w, 15, 1201); } };
    std::thread t[3]; for (auto& h : t) h = std::thread([&] { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); work(); }); work(); for (auto& h : t) h.join();
    for (auto& v : c) CloudEven(v);
    out->clear(); size_t at = 0; int m = n; out->resize((size_t)n * n * n * 4); for (size_t i = 0; i < c[0].size(); ++i) { for (int k = 0; k < 3; ++k) (*out)[i * 4 + k] = (unsigned char)((std::min)((std::max)(c[k][i], 0.0f), 1.0f) * 255 + 0.5f); (*out)[i * 4 + 3] = 255; }
    while (m > 4) { const int h = m / 2; const size_t to = out->size(); out->resize(to + (size_t)h * h * h * 4); const unsigned char* s = out->data() + at; unsigned char* d = out->data() + to;   // the smaller ones, one after the other
        for (int z = 0; z < h; ++z) for (int y = 0; y < h; ++y) for (int x = 0; x < h; ++x) for (int k = 0; k < 4; ++k) { int sum = 4; for (int c8 = 0; c8 < 8; ++c8) sum += s[(((size_t)(z * 2 + (c8 >> 2)) * m + y * 2 + (c8 >> 1 & 1)) * m + x * 2 + (c8 & 1)) * 4 + k]; d[(((size_t)z * h + y) * h + x) * 4 + k] = (unsigned char)(sum >> 3); }
        at = to; m = h; }
}
