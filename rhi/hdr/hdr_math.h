// HDR output: the arithmetic, on the CPU. docs\port\hdr_output.md.
// Used by rhi\hdr\hdr_out.inl (screenshots, log lines) and by rhi\hdr\test\hdr_test.cpp, which compares it with the
// shaders of hdr_shaders.h and with the game's own tone-map shader.
#pragma once
#include <math.h>

namespace hdrm {

// ---- SMPTE ST 2084 (PQ): nits <-> signal 0..1 ---------------------------------------------------------------------------
const double kM1 = 2610.0 / 16384.0, kM2 = 2523.0 / 4096.0 * 128.0, kC1 = 3424.0 / 4096.0, kC2 = 2413.0 / 4096.0 * 32.0, kC3 = 2392.0 / 4096.0 * 32.0;
inline double PqEncode(double nits) { double y = nits <= 0 ? 0 : nits / 10000.0; if (y > 1) y = 1; const double p = pow(y, kM1); return pow((kC1 + kC2 * p) / (1.0 + kC3 * p), kM2); }
inline double PqDecode(double v) { if (v <= 0) return 0; const double p = pow(v, 1.0 / kM2); const double n = p - kC1 > 0 ? p - kC1 : 0; return 10000.0 * pow(n / (kC2 - kC3 * p), 1.0 / kM1); }
// scRGB: linear BT.709 primaries, 1.0 = 80 nits
inline double ScRgbEncode(double nits) { return nits / 80.0; }
inline double ScRgbDecode(double v) { return v * 80.0; }

// ---- BT.709 <-> BT.2020 (both D65), linear light; rows give the destination's red, green, blue -----------------------
const double k709to2020[3][3] = { { 0.6274038959, 0.3292830384, 0.0433130657 }, { 0.0690972894, 0.9195403951, 0.0113623156 }, { 0.0163914389, 0.0880133079, 0.8955952532 } };
const double k2020to709[3][3] = { { 1.6604910021, -0.5876411388, -0.0728498633 }, { -0.1245504745, 1.1328998971, -0.0083494226 }, { -0.0181507634, -0.1005788980, 1.1187296614 } };
inline void Mul3(const double m[3][3], const double* in, double* out) { for (int r = 0; r < 3; ++r) out[r] = m[r][0] * in[0] + m[r][1] * in[1] + m[r][2] * in[2]; }
// The same matrices from the primaries' chromaticities (the test compares them with the constants above).
inline void RgbToXyz(const double xy[4][2], double m[3][3])   // red, green, blue, white
{
    double X[3], Y[3], Z[3]; for (int i = 0; i < 3; ++i) { X[i] = xy[i][0] / xy[i][1]; Y[i] = 1; Z[i] = (1 - xy[i][0] - xy[i][1]) / xy[i][1]; }
    const double W[3] = { xy[3][0] / xy[3][1], 1, (1 - xy[3][0] - xy[3][1]) / xy[3][1] };
    const double det = X[0] * (Y[1] * Z[2] - Y[2] * Z[1]) - X[1] * (Y[0] * Z[2] - Y[2] * Z[0]) + X[2] * (Y[0] * Z[1] - Y[1] * Z[0]);
    const double inv[3][3] = { { (Y[1] * Z[2] - Y[2] * Z[1]) / det, (X[2] * Z[1] - X[1] * Z[2]) / det, (X[1] * Y[2] - X[2] * Y[1]) / det },
                               { (Y[2] * Z[0] - Y[0] * Z[2]) / det, (X[0] * Z[2] - X[2] * Z[0]) / det, (X[2] * Y[0] - X[0] * Y[2]) / det },
                               { (Y[0] * Z[1] - Y[1] * Z[0]) / det, (X[1] * Z[0] - X[0] * Z[1]) / det, (X[0] * Y[1] - X[1] * Y[0]) / det } };
    double S[3]; for (int i = 0; i < 3; ++i) S[i] = inv[i][0] * W[0] + inv[i][1] * W[1] + inv[i][2] * W[2];
    for (int i = 0; i < 3; ++i) { m[0][i] = S[i] * X[i]; m[1][i] = S[i] * Y[i]; m[2][i] = S[i] * Z[i]; }
}
inline bool Invert3(const double a[3][3], double o[3][3])
{
    const double det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
    if (fabs(det) < 1e-12) return false;
    o[0][0] = (a[1][1] * a[2][2] - a[1][2] * a[2][1]) / det; o[0][1] = (a[0][2] * a[2][1] - a[0][1] * a[2][2]) / det; o[0][2] = (a[0][1] * a[1][2] - a[0][2] * a[1][1]) / det;
    o[1][0] = (a[1][2] * a[2][0] - a[1][0] * a[2][2]) / det; o[1][1] = (a[0][0] * a[2][2] - a[0][2] * a[2][0]) / det; o[1][2] = (a[0][2] * a[1][0] - a[0][0] * a[1][2]) / det;
    o[2][0] = (a[1][0] * a[2][1] - a[1][1] * a[2][0]) / det; o[2][1] = (a[0][1] * a[2][0] - a[0][0] * a[2][1]) / det; o[2][2] = (a[0][0] * a[1][1] - a[0][1] * a[1][0]) / det;
    return true;
}

// ---- the game's tone curve (HDRTonemapBlendCinematic) and its extension -----------------------------------------------
// c: scene colour plus bloom, times the exposure. E: the game's curve parameter (constant row 1, w).
//   F(x) = (x (0.15 x + 0.05) + 0.2 E) / (x (0.15 x + 0.5) + 0.06) - E / 0.3,   curve(c) = F(2c) / F(11.2)
inline double GameWhite(double E) { return 1.0 / ((E * 0.2 + 19.376) * 0.04085635 - E * 3.3333333); }
inline double GameCurve(double c, double E) { const double x = c + c; return ((x * (c * 0.3 + 0.05) + E * 0.2) / (x * (c * 0.3 + 0.5) + 0.060000002) - E * 3.3333333) * GameWhite(E); }
// Where the game's curve reaches the output level s (in c). Negative when it does not (the caller then does not extend).
inline double ShoulderInput(double s, double E)
{
    const double q = s / GameWhite(E) + E * 3.3333333, a = 0.15 * (1 - q), b = 0.5 * (0.1 - q), c0 = 0.2 * (E - q * 0.3);
    if (!(a > 1e-4)) return -1; const double disc = b * b - 4 * a * c0; return 0.5 * (-b + sqrt(disc > 0 ? disc : 0)) / (2 * a);
}
// The extended curve: the game's own up to the output level s; above it the same curve, enlarged about the point
// (cs, s) by k = (P - s) / (1 - s) in both directions, so that it has the game's slope at s and reaches P (the display's
// peak over paper white) where the game's curve, enlarged, reaches 1. P <= 1: the game's curve itself.
inline double ExtendedCurve(double c, double E, double P, double s)
{
    const double cs = ShoulderInput(s, E);
    if (!(P > 1) || cs < 0 || !(c > cs)) return GameCurve(c, E);
    const double k = (P - s) / (1 - s); return s + k * (GameCurve(cs + (c - cs) / k, E) - s);
}

// The colour of a highlight (kHdrTonemap): `wide` is the pixel with the extended curve, `game` with the game's own, both
// graded. keep = 1: the hue and saturation of the game's clipped picture at the luminance of `wide`; 0: `wide` as it is.
inline void MatchColour(const double wide[3], const double game[3], double keep, double out[3])
{
    const double w[3] = { 0.2126, 0.7152, 0.0722 }; double lw = 0, lg = 0, g[3];
    for (int i = 0; i < 3; ++i) { g[i] = game[i] < 0 ? 0 : game[i] > 1 ? 1 : game[i]; lg += w[i] * g[i]; lw += w[i] * (wide[i] > 0 ? wide[i] : 0); }
    for (int i = 0; i < 3; ++i) out[i] = wide[i] + keep * (g[i] * (lw / (lg > 1e-4 ? lg : 1e-4)) - wide[i]);
}
// Oklab (B. Ottosson) of a linear BT.709 colour: lightness, chroma, hue in degrees. For the tests and the document's figures.
inline void OkLch(const double c[3], double* L, double* C, double* H)
{
    const double l = cbrt(0.4122214708 * c[0] + 0.5363325363 * c[1] + 0.0514459929 * c[2]), m = cbrt(0.2119034982 * c[0] + 0.6806995451 * c[1] + 0.1073969566 * c[2]), s = cbrt(0.0883024619 * c[0] + 0.2817188376 * c[1] + 0.6299787005 * c[2]);
    const double a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s, b = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    *L = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s; *C = sqrt(a * a + b * b); *H = atan2(b, a) * 57.29577951308232; if (*H < 0) *H += 360;
}

// ---- the picture the game draws its interface into (the float back buffer) ---------------------------------------------
// V = (display-linear value relative to interface white)^(1/2.2): what the 8-bit back buffer held, without the clip at 1.
inline double DecodeGamma(double v, bool srgb) { if (v <= 0) return 0; return srgb ? (v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4)) : pow(v, 2.2); }
inline double EncodeGamma(double l) { return l <= 0 ? 0 : pow(l, 1.0 / 2.2); }

// IEEE half -> float
inline float HalfToFloat(unsigned short h)
{
    const unsigned s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023; double v;
    if (e == 0) v = ldexp((double)m, -24); else if (e == 31) v = m ? 0.0 : 65504.0; else v = ldexp((double)(m | 1024), (int)e - 25);
    return (float)(s ? -v : v);
}

}   // namespace hdrm
