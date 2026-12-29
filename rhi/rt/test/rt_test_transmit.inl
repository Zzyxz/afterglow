// Light through thin things (rt_test -transmit [-nrd]; docs\port\rt_transmission.md, check R13). Included by rt_test.cpp before main.
//
// rtp::FLAG_TRANSMIT makes a shadow ray that meets the solid part of an instance marked rtp::INST_THIN go on, dimmed by
// the instance's share and pulled toward its hue, instead of stopping (rt_common.hlsli, ThinPass). These cases check:
//   1. scenes without a thin instance come out bit for bit the same with the flag set (raw traces and denoised results,
//      the open box and the interior with its lamps);
//   2. under a thin sheet the floor gets the sheet's share; two sheets the product; more layers than the cap, or anything
//      opaque in the way, nothing; a cut-out's holes stay holes and its solid part passes the share; a coloured sheet
//      colours the light; glass and a thin sheet multiply; with the flag clear every one of them is a solid occluder;
//      of a mesh that is a card and a closed box under one material only the card passes light (rt_thin.h);
//   3. the back of a thin sheet is not dimmed by the sheet itself, and is by another thin sheet between it and the sun;
//   4. a local light's shadow ray passes the same share (it is the same function);
//   5. the denoised result under a jittered projection keeps the share and the colour (the own denoiser; with -nrd in a
//      build with NRD, SIGMA with translucency);
//   6. GPU time with the flag clear and set, in a canopy of 6000 leaf cards and in the open box.
// Scene 5 (8000 units along x): a floor, seven stacks of horizontal sheets 120 units square around z = 80, a "tree"
// (a card and a closed box in one mesh with one material), and two upright sheets. Scene 6 (12000 units along x): a floor under 6000 leaf cards with holes.

static const float kTx = 8000, kCx = 12000, kThinHalf = 60, kThinShare = 0.4f;
static const float kThinColour[3] = { 0.2f, 0.8f, 0.4f };
static size_t iThinFirst = 0, iThinSheet0 = 0, iThinV2 = 0;
static const Pane kV1 = { { kTx - 50, 350, 0 }, { 1, 0, 0 }, 100, 90 };
static float StackX(int i) { return kTx - 640 + 160.0f * i; }
static size_t iTree = 0;
static void BuildThin()
{
    auto sheet = [](float cx, float z, float r, float g, float b, UINT mask, UINT flags, float thin) -> Object& {
        Object& o = Add(r, g, b, mask); o.scene = 5; o.inst.flags = flags; o.inst.thin = thin;
        Quad(o, { cx - kThinHalf, -kThinHalf, z }, { cx + kThinHalf, -kThinHalf, z }, { cx + kThinHalf, kThinHalf, z }, { cx - kThinHalf, kThinHalf, z }); return o; };
    const UINT T = rtp::INST_THIN, C = rtp::MASK_CUTOUT;   // (any mask but OPAQUE makes the instance non-opaque in BuildTlas)
    iThinFirst = objects.size();
    { Object& o = Add(0.6f, 0.6f, 0.6f); o.scene = 5; Quad(o, { kTx - 950, -300, 0 }, { kTx + 950, -300, 0 }, { kTx + 950, 500, 0 }, { kTx - 950, 500, 0 }); }   // the floor
    iThinSheet0 = objects.size();
    sheet(StackX(0), 80, 0.5f, 0.5f, 0.5f, C, T, kThinShare);                                                    // 0: one sheet
    sheet(StackX(1), 70, 0.5f, 0.5f, 0.5f, C, T, kThinShare); sheet(StackX(1), 90, 0.5f, 0.5f, 0.5f, C, T, 0.5f); // 1: two
    for (int k = 0; k < 4; ++k) sheet(StackX(2), 65.0f + 10 * k, 0.5f, 0.5f, 0.5f, C, T, kThinShare);             // 2: four
    sheet(StackX(3), 90, 0.5f, 0.5f, 0.5f, C, T, kThinShare); sheet(StackX(3), 70, 0.5f, 0.5f, 0.5f, rtp::MASK_OPAQUE, 0, 0);   // 3: a sheet over something solid
    { Object& o = sheet(StackX(4), 80, 1, 1, 1, C, T | rtp::INST_CUTOUT | rtp::INST_UV, kThinShare); o.inst.tex = 0; o.inst.alphaRef = 0.5f; }   // 4: the card's texture, holes and all
    sheet(StackX(5), 80, kThinColour[0], kThinColour[1], kThinColour[2], C, T, kThinShare);                      // 5: a coloured sheet
    { Object& o = sheet(StackX(6), 90, kGlassTint[0], kGlassTint[1], kGlassTint[2], rtp::MASK_GLASS, rtp::INST_GLASS, 0); o.inst.alphaRef = 1; }
    sheet(StackX(6), 70, 0.5f, 0.5f, 0.5f, C, T, kThinShare);                                                    // 6: glass over a sheet
    // 7 and 8: one mesh, one material, as a tree from an atlas: a card (7) and a closed box, the trunk (8). rt_thin.h tells them apart
    iTree = objects.size();
    { Object& o = sheet(StackX(7), 80, 0.5f, 0.5f, 0.5f, C, T | rtp::INST_THIN_TRI | rtp::INST_UV, kThinShare); Box(o, { StackX(8), 0, 80 }, { kThinHalf, 0, 0 }, { 0, kThinHalf, 0 }, { 0, 0, 10 }); }
    // two upright sheets: V1 seen from behind, V2 15 units nearer the sun and in its way for the part of V1 with u < 45
    { Object& o = Add(0.5f, 0.5f, 0.5f, C); o.scene = 5; o.inst.flags = T; o.inst.thin = kThinShare;
      Quad(o, kV1.o, kV1.o + kV1.u * kV1.lu, kV1.o + kV1.u * kV1.lu + V3{ 0, 0, kV1.lz }, kV1.o + V3{ 0, 0, kV1.lz }); }
    iThinV2 = objects.size();
    { Object& o = Add(0.5f, 0.5f, 0.5f, C); o.scene = 5; o.inst.flags = T; o.inst.thin = kThinShare; const float y = kV1.o.y - 15, x0 = kV1.o.x - 60, x1 = kV1.o.x + 45 + 15 * kToSun.x / -kToSun.y;
      Quad(o, { x0, y, 0 }, { x1, y, 0 }, { x1, y, 200 }, { x0, y, 200 }); }
    // scene 6: the canopy, one mesh of 6000 cards between 150 and 350 units up, turned every way
    { Object& o = Add(0.6f, 0.6f, 0.6f); o.scene = 6; Quad(o, { kCx - 400, -400, 0 }, { kCx + 400, -400, 0 }, { kCx + 400, 400, 0 }, { kCx - 400, 400, 0 }); }
    { Object& o = Add(1, 1, 1, C); o.scene = 6; o.inst.flags = T | rtp::INST_CUTOUT | rtp::INST_UV; o.inst.tex = 0; o.inst.alphaRef = 0.5f; o.inst.thin = 0.35f;
      unsigned seed = 4242; auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) / 16777216.0f; };
      for (int k = 0; k < 6000; ++k) { V3 c = { kCx - 300 + 600 * rnd(), -300 + 600 * rnd(), 150 + 200 * rnd() };
          V3 n = Norm({ rnd() * 2 - 1, rnd() * 2 - 1, rnd() * 2 - 1 + 1e-3f }), a = Norm(Cross(n, std::fabs(n.z) < 0.9f ? V3{ 0, 0, 1 } : V3{ 1, 0, 0 })), b = Cross(n, a);
          Quad(o, c - a * 12 - b * 12, c + a * 12 - b * 12, c + a * 12 + b * 12, c - a * 12 + b * 12); } }
}

// mean rgb of a picture over the drawn pixels whose surface point satisfies `inside`
template <class F> static long RegionMean(const Img& im, const Img& depth, const Camera& cam, F inside, double out[3])
{
    double s[3] = {}; long n = 0;
    for (int y = 0; y < (int)RH; ++y) for (int x = 0; x < (int)RW; ++x) { float d = depth.at(x, y)[0]; if (d >= 0.99999f) continue;
        V3 p = cam.Unproject(x + 0.5f, y + 0.5f, d); if (!inside(p)) continue; const float* c = im.at(x, y); for (int k = 0; k < 3; ++k) s[k] += c[k]; ++n; }
    for (int k = 0; k < 3; ++k) out[k] = n ? s[k] / n : 0; return n;
}
// the floor under stack i: 30 x 30 units (one period of the card's holes) around where the sun's ray through the stack's middle lands
static auto UnderStack(int i) { const float x = StackX(i) - 80 * kToSun.x / kToSun.z, y = -80 * kToSun.y / kToSun.z;
    return [=](V3 p) { return std::fabs(p.z) < 0.5f && std::fabs(p.x - x) < 15 && std::fabs(p.y - y) < 15; }; }
static bool SameBits(const Img& a, const Img& b, long* differing)
{
    long n = 0; for (int y = 0; y < (int)RH && y < a.h; ++y) for (int x = 0; x < (int)RW && x < a.w; ++x) if (memcmp(a.at(x, y), b.at(x, y), 16)) ++n;
    if (differing) *differing += n; return n == 0;
}

static int TransmitTests(const std::string& out, bool withNrd)
{
    const UINT kOn = rtp::FLAG_TRANSMIT; bool nrdOn = false;
#ifdef F4RHI_NRD
    if (withNrd) {
        const rtnrd::Signal sig[2] = { { rtnrd::SIGMA_SHADOW_TRANSLUCENCY, 1 }, { rtnrd::RELAX_DIFFUSE, 2 } };
        if (!nrdDen.Init(dev.Get(), RW, RH, sig, 2)) { printf("FAILED: rtnrd::Denoiser::Init: %s\n", nrdDen.Error()); return 2; }
        passes.nrd = &nrdDen; passes.nrdShadowSignal = 0; passes.nrdGiSignal = 1; nrdOn = true;
        printf("NRD %s%s: the sun's shadows through SIGMA with translucency, the indirect light through ReLAX\n", rtnrd::Denoiser::Version(), kMock ? " (THE STAND-IN, not NVIDIA's library)" : "");
    }
#else
    if (withNrd) { printf("FAILED: this rt_test.exe was built without NRD (rhi\\rt\\test\\build.ps1 -Nrd)\n"); return 2; }
#endif
    printf("light through thin things: %ux%u drawn inside %ux%u targets; denoiser: %s\n\n", RW, RH, W, H, nrdOn ? "NRD" : "the passes' own");
    Camera cam; cam.eye = { 0, -700, 380 }; cam.target = { 0, 0, 110 }; cam.Update();
    gExtraFlags |= rtp::FLAG_GEO_NORMAL;   // as the game runs the passes

    // ---- 1. nothing thin in the scene: the flag changes no bit ---------------------------------------------------------
    printf("scenes without a thin instance, the flag clear against set:\n");
    {
        struct Snap { Img sh, gi, shDen, giDen; };
        auto snap = [&](int scene, UINT extra) { Opt o; o.scene = scene; o.nrd = nrdOn; o.flags = rtp::FLAG_SUN | rtp::FLAG_FEEDBACK | rtp::FLAG_BACKSUN | extra; Camera c = cam;
            if (scene == 1) { c = InteriorCamera(); o.lights = 2; o.flags |= rtp::FLAG_LIT; SetLights({ PointLight(kLamp, 500, 5.0f, 4.2f, 3.0f), PointLight(kClosetLamp, 400, 30, 30, 30) }, { kIx, 0, 150 }); }
            else { o.lights = 1; SetLights({ PointLight({ -150, 200, 300 }, 450, 4.0f, 3.2f, 2.0f) }, { 0, 0, 0 }); }
            Snap s; passes.ResetHistory(); frameIndex = 777;
            { Opt r = o; r.denoise = false; Frame(c, c, r); s.sh = ReadBack(passes.ShadowResult()); s.gi = ReadBack(passes.GiHalf()); }
            passes.ResetHistory(); for (int i = 0; i < 6; ++i) Frame(c, c, o); s.shDen = ReadBack(passes.ShadowResult()); s.giDen = ReadBack(passes.GiResult());
            return s; };
        for (int scene = 0; scene < 2; ++scene) {
            Snap a = snap(scene, 0), b = snap(scene, kOn), a2 = snap(scene, 0); long d = 0, again = 0;
            bool same = SameBits(a.sh, b.sh, &d) & SameBits(a.gi, b.gi, &d) & SameBits(a.shDen, b.shDen, &d) & SameBits(a.giDen, b.giDen, &d);
            bool repeat = SameBits(a.sh, a2.sh, &again) & SameBits(a.gi, a2.gi, &again) & SameBits(a.shDen, a2.shDen, &again) & SameBits(a.giDen, a2.giDen, &again);
            if (nrdOn && !repeat) {   // (NRD's own passes are not bit-repeatable from run to run on this driver: then the raw traces must be equal and the denoised results as near as two runs of the same thing are)
                long raw = 0; bool rawSame = SameBits(a.sh, b.sh, &raw) & SameBits(a.gi, b.gi, &raw); double m1 = 0, m2 = 0; MaxDiff(a.shDen, b.shDen, (int)RW, (int)RH, &m1); MaxDiff(a.shDen, a2.shDen, (int)RW, (int)RH, &m2);
                Expect(rawSame && m1 <= 2 * m2 + 1e-6, "%s: raw traces bit-identical with the flag set; denoised by NRD, which does not repeat bit for bit here: mean difference %.2g against %.2g between two runs without the flag", scene ? "the interior, two lamps" : "the open box", m1, m2);
            } else Expect(same && repeat, "%s: the shadow trace, the indirect trace and both denoised results are bit-identical with the flag set (%ld pixels differ; %ld between two runs without it)", scene ? "the interior, two lamps" : "the open box (cut-out card, glass)", d, again);
        }
    }

    // ---- 2. what gets through, 64 rays a pixel, no denoiser ---------------------------------------------------------
    printf("\nthe floor under each stack of sheets (64 rays a pixel; share of the sun arriving, rgb):\n");
    Camera tc; tc.fov = 48; tc.eye = { kTx, 900, 760 }; tc.target = { kTx - 30, 30, 0 }; tc.Update();   // from the side the shadows fall to: the sheets do not hide the floor under them
    Opt base; base.scene = 5; base.gi = false; base.denoise = false; base.shadowSpp = 64; base.flags = rtp::FLAG_SUN | rtp::FLAG_BACKSUN;
    auto shot = [&](Opt o, const Camera& c) { frameIndex = 100; Frame(c, c, o); return ReadBack(passes.ShadowResult()); };
    Img off = shot(base, tc), depth = ReadBack(gDepth.Get());
    Opt onOpt = base; onOpt.flags |= kOn; Img on = shot(onOpt, tc);
    SavePng(out + "transmit_off.png", off, 2); SavePng(out + "transmit_on.png", on, 2);
    double m[9][3], f[9][3]; long n[9]; for (int i = 0; i < 9; ++i) { n[i] = RegionMean(on, depth, tc, UnderStack(i), m[i]); RegionMean(off, depth, tc, UnderStack(i), f[i]); }
    static const char* const names[9] = { "one sheet", "two sheets", "four sheets", "sheet over a solid", "cut-out sheet", "coloured sheet", "glass over a sheet", "a tree's card", "the same tree's trunk" };
    for (int i = 0; i < 9; ++i) printf("        %-20s flag clear %.3f %.3f %.3f   set %.3f %.3f %.3f   (%ld pixels)\n", names[i], f[i][0], f[i][1], f[i][2], m[i][0], m[i][1], m[i][2], n[i]);
    auto grey = [](const double* v, double want, double tol) { return std::fabs(v[0] - want) < tol && std::fabs(v[1] - want) < tol && std::fabs(v[2] - want) < tol; };
    long least = n[0]; for (int i = 1; i < 9; ++i) least = std::min(least, n[i]);
    Expect(least > 300, "every stack's patch of floor is in view (%ld pixels the smallest)", least);
    // the card's texture: 190 170 120 where solid (its hue is that over 190), holes the share cardHoles
    const double hue[3] = { 1.0, 170.0 / 190, 120.0 / 190 }; double cardWant[3]; for (int k = 0; k < 3; ++k) cardWant[k] = cardHoles + (1 - cardHoles) * kThinShare * hue[k];
    Expect(grey(f[0], 0, 1e-6) && grey(f[1], 0, 1e-6) && grey(f[2], 0, 1e-6) && grey(f[3], 0, 1e-6) && grey(f[5], 0, 1e-6) && grey(f[6], 0, 1e-6) && grey(f[4], cardHoles, 0.02),
           "with the flag clear every thin sheet is a solid occluder: 0 under each, and %.3f under the cut-out (its holes are %.3f)", f[4][1], cardHoles);
    Expect(grey(m[0], kThinShare, 0.004), "one sheet passes its share: %.4f (%.2f)", m[0][1], kThinShare);
    Expect(grey(m[1], kThinShare * 0.5, 0.004), "two sheets pass the product of their shares: %.4f (%.2f x 0.50 = %.2f)", m[1][1], kThinShare, kThinShare * 0.5);
    Expect(grey(m[2], 0, 1e-6), "four sheets are more than the cap of three layers: %.4f (0)", m[2][1]);
    Expect(grey(m[3], 0, 1e-6), "a thin sheet with something solid behind it passes nothing: %.4f", m[3][1]);
    Expect(std::fabs(m[4][0] - cardWant[0]) < 0.02 && std::fabs(m[4][1] - cardWant[1]) < 0.02 && std::fabs(m[4][2] - cardWant[2]) < 0.02,
           "a cut-out sheet: its holes pass everything, its solid part the share in the texture's hue: %.3f %.3f %.3f (%.3f %.3f %.3f)", m[4][0], m[4][1], m[4][2], cardWant[0], cardWant[1], cardWant[2]);
    { const double mx = kThinColour[1]; bool ok = true; for (int k = 0; k < 3; ++k) if (std::fabs(m[5][k] - kThinShare * kThinColour[k] / mx) > 0.004) ok = false;
      Expect(ok, "a coloured sheet colours the light: %.3f %.3f %.3f (%.3f %.3f %.3f: the share times the colour over its largest channel)", m[5][0], m[5][1], m[5][2], kThinShare * kThinColour[0] / mx, kThinShare * kThinColour[1] / mx, kThinShare * kThinColour[2] / mx); }
    { bool ok = true; for (int k = 0; k < 3; ++k) if (std::fabs(m[6][k] - kThinShare * kGlassTint[k]) > 0.004) ok = false;
      Expect(ok, "glass and a thin sheet multiply: %.3f %.3f %.3f (%.3f %.3f %.3f)", m[6][0], m[6][1], m[6][2], kThinShare * kGlassTint[0], kThinShare * kGlassTint[1], kThinShare * kGlassTint[2]); }
    { Opt o = onOpt; o.thinLayers = 8; Img deep = shot(o, tc); double v[3]; RegionMean(deep, depth, tc, UnderStack(2), v); const double want = std::pow(kThinShare, 4.0);
      Expect(grey(v, want, 0.002), "with the cap at eight layers the four sheets pass share^4: %.4f (%.4f): each layer dims", v[1], want);
      o.thinLayers = 1; Img one = shot(o, tc); double a[3], b[3]; RegionMean(one, depth, tc, UnderStack(0), a); RegionMean(one, depth, tc, UnderStack(1), b);
      Expect(grey(a, kThinShare, 0.004) && grey(b, 0, 1e-6), "with the cap at one layer one sheet still passes (%.3f) and two do not (%.3f)", a[1], b[1]); }
    { // the trunk: 12 of the tree mesh's 14 triangles are a closed box, 2 a card; with the per-triangle mark taken off the instance the box would pass light twice
      rtp::Instance was = instAt[iTree], all = was; all.flags &= ~rtp::INST_THIN_TRI; memcpy(&instAt[iTree], &all, sizeof all); Img un = shot(onOpt, tc); memcpy(&instAt[iTree], &was, sizeof was);
      double v[3]; RegionMean(un, depth, tc, UnderStack(8), v);
      Expect(objects[iTree].thinTris == 2 && grey(m[7], kThinShare, 0.004) && grey(m[8], 0, 1e-6) && grey(f[7], 0, 1e-6) && grey(v, kThinShare * kThinShare, 0.004),
             "one mesh, one material: the card passes its share (%.3f), the closed box of the same mesh stops the light (%.3f; unmarked it would pass %.3f): %ld of 14 triangles marked as sheet", m[7][1], m[8][1], v[1], objects[iTree].thinTris); }
    { Opt o = onOpt; o.thinTint = 0; Img plain = shot(o, tc); double v[3]; RegionMean(plain, depth, tc, UnderStack(5), v);
      Expect(grey(v, kThinShare, 0.004), "with the tint at 0 the coloured sheet passes plain light: %.3f %.3f %.3f", v[0], v[1], v[2]);
      o = onOpt; o.flags |= rtp::FLAG_TRANSMIT_DEBUG; Img dbg = shot(o, tc); double a[3], b[3]; RegionMean(dbg, depth, tc, UnderStack(0), a); RegionMean(dbg, depth, tc, UnderStack(3), b);
      Expect(std::fabs(a[0] - 1) < 1e-3 && a[1] < 1e-3 && std::fabs(a[2] - 1) < 1e-3 && grey(b, 0, 1e-6), "the debug flag shows light that came through a thin layer as magenta: %.2f %.2f %.2f", a[0], a[1], a[2]); }

    // ---- 3. the back of a thin sheet --------------------------------------------------------------------------------
    printf("\nthe back of an upright thin sheet, seen from the side away from the sun; another thin sheet shades part of it:\n");
    { Camera bc; bc.eye = { kTx, 650, 150 }; bc.target = { kTx, 350, 45 }; bc.Update();
      auto part = [](float u0, float u1) { return [=](V3 p) { float u = p.x - kV1.o.x; return std::fabs(p.y - kV1.o.y) < 0.5f && u > u0 && u < u1 && p.z > 8 && p.z < kV1.lz - 8; }; };
      Opt o = base; o.shadowSpp = 16; Img a = shot(o, bc), d2 = ReadBack(gDepth.Get()); o.flags |= kOn; Img b = shot(o, bc); SavePng(out + "transmit_back.png", b, 2);
      double offA[3], offB[3], onA[3], onB[3]; long nA = RegionMean(a, d2, bc, part(8, 38), offA), nB = RegionMean(a, d2, bc, part(55, 92), offB); RegionMean(b, d2, bc, part(8, 38), onA); RegionMean(b, d2, bc, part(55, 92), onB);
      printf("        behind the other sheet (%ld pixels): %.3f with the flag clear, %.3f set; in the open (%ld pixels): %.3f, %.3f\n", nA, offA[1], onA[1], nB, offB[1], onB[1]);
      Expect(nA > 1000 && nB > 1000 && grey(onB, 1, 1e-3), "the sheet does not dim its own back: %.3f of the sun where nothing else is in the way (1)", onB[1]);
      o = base; o.shadowSpp = 16; o.flags |= rtp::FLAG_BACK_SHEETS; Img c = shot(o, bc); double oldB[3]; RegionMean(c, d2, bc, part(55, 92), oldB);
      Expect(grey(offB, 0, 1e-3) && grey(oldB, 1, 1e-3), "with the flag clear it is a wall like any other and its back dark: %.3f (0; with FLAG_BACK_SHEETS, the older way, %.3f)", offB[1], oldB[1]);
      Expect(grey(offA, 0, 1e-6) && grey(onA, kThinShare, 0.004), "behind a second thin sheet the back gets that sheet's share, once: %.3f (%.2f; 0 with the flag clear)", onA[1], kThinShare); }

    // ---- 4. a local light's shadow ray ------------------------------------------------------------------------------
    printf("\na lamp straight above the first sheet (the test's composite draws every local light with LightShadow):\n");
    { const float px = StackX(0) + 25, py = -25;   // under the sheet for the lamp, outside its shadow for the sun
      auto spot = [=](V3 p) { return std::fabs(p.z) < 0.5f && std::fabs(p.x - px) < 6 && std::fabs(p.y - py) < 6; };
      SetLights({ PointLight({ StackX(0), 0, 300 }, 700, 6, 6, 6) }, { kTx, 0, 100 });
      Opt o; o.scene = 5; o.denoise = false; o.shadowSpp = 4; o.mode = 1; o.lights = 1; o.flags = rtp::FLAG_SUN | rtp::FLAG_BACKSUN;
      auto lit = [&](UINT extra, bool sheetThere) { objects[iThinSheet0].on = sheetThere; Opt r = o; r.flags |= extra; frameIndex = 300; Frame(tc, tc, r); objects[iThinSheet0].on = true; return ReadBack(gFinal.Get()); };
      Img a = lit(0, true), b = lit(kOn, true), c = lit(kOn, false); double va[3], vb[3], vc[3]; long k = RegionMean(a, depth, tc, spot, va); RegionMean(b, depth, tc, spot, vb); RegionMean(c, depth, tc, spot, vc);
      const double share = (vb[1] - va[1]) / std::max(1e-6, vc[1] - va[1]);
      printf("        direct light on the floor under it (%ld pixels): %.4f with the flag clear, %.4f set, %.4f with the sheet taken away\n", k, va[1], vb[1], vc[1]);
      Expect(k > 50 && vc[1] > va[1] * 1.2 && std::fabs(share - kThinShare) < 0.01, "the lamp's light passes the sheet's share too: %.3f of what the lamp gives without the sheet (%.2f)", share, kThinShare); }

    // ---- 5. denoised, the projection jittered as the game's ---------------------------------------------------------
    printf("\ndenoised (%s), one ray a pixel, the projection jittered each frame, 32 frames:\n", nrdOn ? "NRD: SIGMA with translucency" : "the passes' own denoiser");
    { Opt o; o.scene = 5; o.gi = false; o.nrd = nrdOn; o.flags = rtp::FLAG_SUN | rtp::FLAG_BACKSUN | kOn; passes.ResetHistory(); gAutoJitter = true; frameIndex = 0; Img prev, last;
      for (int i = 0; i < 32; ++i) { Frame(tc, tc, o); if (i == 30) prev = ReadBack(passes.ShadowResult()); } last = ReadBack(passes.ShadowResult()); Img d2 = ReadBack(gDepth.Get()); const bool ran = !nrdOn || (passes.NrdRan() & 1);
      gAutoJitter = false; SavePng(out + (nrdOn ? "transmit_denoised_nrd.png" : "transmit_denoised.png"), last, 2);
      double v0[3], v1[3], v4[3], v5[3], v6[3], open[3]; RegionMean(last, d2, tc, UnderStack(0), v0); RegionMean(last, d2, tc, UnderStack(1), v1); RegionMean(last, d2, tc, UnderStack(4), v4); RegionMean(last, d2, tc, UnderStack(5), v5); RegionMean(last, d2, tc, UnderStack(6), v6);
      RegionMean(last, d2, tc, [](V3 p) { return std::fabs(p.z) < 0.5f && std::fabs(p.x - kTx) < 600 && p.y < -150 && p.y > -250; }, open);
      double change = 0; MaxDiff(last, prev, (int)RW, (int)RH, &change); const double mx = kThinColour[1];
      printf("        one sheet %.3f, two %.3f, cut-out %.3f %.3f %.3f, coloured %.3f %.3f %.3f, glass over a sheet %.3f %.3f %.3f, open floor %.3f; mean change between the last two frames %.5f\n", v0[1], v1[1], v4[0], v4[1], v4[2], v5[0], v5[1], v5[2], v6[0], v6[1], v6[2], open[1], change);
      // SIGMA's translucency texture has eight bits a channel
      const double tol = 0.015;
      bool colour = true; for (int k = 0; k < 3; ++k) if (std::fabs(v5[k] - kThinShare * kThinColour[k] / mx) > tol || std::fabs(v6[k] - kThinShare * kGlassTint[k]) > tol || std::fabs(v4[k] - cardWant[k]) > 0.03) colour = false;
      Expect(ran, "the shadows went through %s", nrdOn ? "NRD" : "the own denoiser");
      Expect(grey(v0, kThinShare, tol) && grey(v1, kThinShare * 0.5, tol) && grey(open, 1, 0.005), "the share survives denoising under jitter: %.3f under one sheet (%.2f), %.3f under two (%.2f), %.3f on the open floor (1)", v0[1], kThinShare, v1[1], kThinShare * 0.5, open[1]);
      Expect(colour, "and so does the colour: coloured sheet %.3f %.3f %.3f (%.3f %.3f %.3f), glass over a sheet %.3f %.3f %.3f, cut-out %.3f %.3f %.3f", v5[0], v5[1], v5[2], kThinShare * kThinColour[0] / mx, kThinShare * kThinColour[1] / mx, kThinShare * kThinColour[2] / mx, v6[0], v6[1], v6[2], v4[0], v4[1], v4[2]);
      Expect(change < 0.004, "and the picture is steady from one jittered frame to the next: mean change %.5f (< 0.004)", change); }

    // ---- 6. GPU time ------------------------------------------------------------------------------------------------
    printf("\nGPU time, the flag clear and set, %ux%u drawn (median of 240 frames; in brackets the least disturbed tenth; the card is shared with other programs):\n", RW, RH);
    { SetLights({ PointLight({ -150, 200, 300 }, 450, 4.0f, 3.2f, 2.0f) }, { 0, 0, 0 });
      struct Row { const char* what; int scene; Camera c; } rows[2] = { { "a canopy of 6000 leaf cards, thin and cut out, over a floor", 6, cam }, { "the open box (nothing thin)", 0, cam } };
      rows[0].c.eye = { kCx, -700, 380 }; rows[0].c.target = { kCx, 0, 110 }; rows[0].c.Update();
      for (Row& r : rows) { double ms[2][4], lo[2][4];
          for (int k = 0; k < 2; ++k) { Opt o; o.scene = r.scene; o.nrd = nrdOn; o.flags = rtp::FLAG_SUN | rtp::FLAG_FEEDBACK | rtp::FLAG_BACKSUN | (k ? kOn : 0); passes.ResetHistory(); Time(r.c, o, 60);
              double all = 0, allLo = 0; for (const std::string& nm : passOrder) { all += passMs[nm]; allLo += passLow[nm]; }
              ms[k][0] = passMs["shadow trace"]; lo[k][0] = passLow["shadow trace"]; ms[k][1] = passMs["gi trace"]; lo[k][1] = passLow["gi trace"]; ms[k][2] = all; lo[k][2] = allLo; }
          printf("    %s\n        shadow trace %.3f -> %.3f ms (%.3f -> %.3f); indirect trace %.3f -> %.3f ms (%.3f -> %.3f); all passes %.3f -> %.3f ms (%.3f -> %.3f)\n", r.what,
                 ms[0][0], ms[1][0], lo[0][0], lo[1][0], ms[0][1], ms[1][1], lo[0][1], lo[1][1], ms[0][2], ms[1][2], lo[0][2], lo[1][2]);
          if (r.scene == 6) { Opt o; o.scene = 6; o.nrd = nrdOn; o.thinLayers = 1; o.flags = rtp::FLAG_SUN | rtp::FLAG_FEEDBACK | rtp::FLAG_BACKSUN | kOn; passes.ResetHistory(); Time(r.c, o, 60);
              printf("        with the cap at one layer: shadow trace %.3f ms (%.3f), indirect trace %.3f ms (%.3f)\n", passMs["shadow trace"], passLow["shadow trace"], passMs["gi trace"], passLow["gi trace"]); } }
      // what the canopy lets through, for scale
      Opt o; o.scene = 6; o.gi = false; o.denoise = false; o.shadowSpp = 16; o.flags = rtp::FLAG_SUN | rtp::FLAG_BACKSUN; Img a = shot(o, rows[0].c), d3 = ReadBack(gDepth.Get()); o.flags |= kOn; Img b = shot(o, rows[0].c);
      auto mid = [](V3 p) { return std::fabs(p.z) < 0.5f && std::fabs(p.x - kCx) < 150 && std::fabs(p.y) < 150; }; double va[3], vb[3]; RegionMean(a, d3, rows[0].c, mid, va); RegionMean(b, d3, rows[0].c, mid, vb);
      SavePng(out + "transmit_canopy_off.png", a, 2); SavePng(out + "transmit_canopy_on.png", b, 2);
      printf("        sun on the floor under the canopy: %.3f with the flag clear, %.3f %.3f %.3f set\n", va[1], vb[0], vb[1], vb[2]);
      Expect(vb[1] > va[1] + 0.02 && vb[1] < 1 && vb[0] >= vb[1] && vb[1] > vb[2], "under the canopy the ground gets more light with the flag set, in the leaves' hue: %.3f -> %.3f %.3f %.3f", va[1], vb[0], vb[1], vb[2]); }

    printf("\n%s (%d failed). Pictures (transmit_*.png) in %s\n", failures ? "FAILED" : "ALL PASSED", failures, out.c_str());
    return failures ? 1 : 0;
}
