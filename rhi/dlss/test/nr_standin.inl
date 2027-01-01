// Tests only (F4RHI_NR_STANDIN): answers in NGX's place, so that everything around NVIDIA's network runs on any card. It looks at
// every parameter as the network would (names, types, sizes, regions inside their textures) and logs what is wrong; its "answer" is
// the picture it was given, copied region by region in three bands: as it is, and two bands from a few pixels aside, which shows in the
// picture. 1: works. 2: says the card is not supported. 3: cannot be created. 4: every evaluate fails.
namespace standin {
struct Block : NVSDK_NGX_Parameter {   // as NGX's: a value is kept under its name, with the type it was given
    struct V { char kind; double number; void* pointer; }; std::map<std::string, V> all;
    void put(const char* n, char k, double v, void* p) { all[n] = { k, v, p }; }
    void Set(const char* n, unsigned long long v) override { put(n, 'l', (double)v, nullptr); } void Set(const char* n, float v) override { put(n, 'f', v, nullptr); } void Set(const char* n, double v) override { put(n, 'd', v, nullptr); }
    void Set(const char* n, unsigned v) override { put(n, 'u', v, nullptr); } void Set(const char* n, int v) override { put(n, 'i', v, nullptr); } void Set(const char* n, ID3D11Resource* v) override { put(n, '1', 0, v); }
    void Set(const char* n, ID3D12Resource* v) override { put(n, '2', 0, v); } void Set(const char* n, void* v) override { put(n, 'p', 0, v); }
    template<class T> NVSDK_NGX_Result num(const char* n, T* o) const { const auto i = all.find(n); if (i == all.end()) return NVSDK_NGX_Result_FAIL_UnsupportedParameter; *o = (T)i->second.number; return NVSDK_NGX_Result_Success; }
    template<class T> NVSDK_NGX_Result ptr(const char* n, T** o) const { const auto i = all.find(n); if (i == all.end()) return NVSDK_NGX_Result_FAIL_UnsupportedParameter; *o = (T*)i->second.pointer; return NVSDK_NGX_Result_Success; }
    NVSDK_NGX_Result Get(const char* n, unsigned long long* o) const override { return num(n, o); } NVSDK_NGX_Result Get(const char* n, float* o) const override { return num(n, o); } NVSDK_NGX_Result Get(const char* n, double* o) const override { return num(n, o); }
    NVSDK_NGX_Result Get(const char* n, unsigned* o) const override { return num(n, o); } NVSDK_NGX_Result Get(const char* n, int* o) const override { return num(n, o); } NVSDK_NGX_Result Get(const char* n, ID3D11Resource** o) const override { return ptr(n, o); }
    NVSDK_NGX_Result Get(const char* n, ID3D12Resource** o) const override { return ptr(n, o); } NVSDK_NGX_Result Get(const char* n, void** o) const override { return ptr(n, o); } void Reset() override { all.clear(); }
};
static UINT wide = 0, high = 0; static long ran = 0, resets = 0;
static int Which() { char e[8] = {}; GetEnvironmentVariableA("F4RHI_NR_STANDIN", e, sizeof e); return atoi(e); }   // looked at every time: "env F4RHI_NR_STANDIN=N" in the console list changes it
static bool Right(const Block& b, bool creating)
{
    int wrong = 0; const auto want = [&](const char* n, char kind) { const auto i = b.all.find(n); if (i != b.all.end() && i->second.kind == kind) return i->second; Log("stand-in: WRONG: %s is %s", n, i == b.all.end() ? "missing" : "of another type"); ++wrong; return Block::V{}; };
    for (const char* n : { "DLSSNR.Width", "DLSSNR.Height", "DLSSNR.Hint.Render.Preset", "DLSSNR.UICorrection", "DLSSNR.Enabled", "DLSSNR.Style", "DLSSNR.UseAutoMask" }) want(n, 'u');
    for (const char* n : { "DLSSNR.Intensity", "DLSSNR.LocalStructureStrength", "DLSSNR.LocalToneStrength", "DLSSNR.SkinStructureStrength" }) want(n, 'f');
    if (creating) return !wrong;
    want("DLSSNR.Reset", 'u'); want("DLSSNR.DepthInverted", 'u'); want("DLSSNR.MVecScaleX", 'f'); want("DLSSNR.MVecScaleY", 'f');
    for (const char* n : { "Color", "Output", "Depth", "MVec" }) {
        char k[64]; sprintf_s(k, "DLSSNR.%s", n); auto* r = (ID3D12Resource*)want(k, '2').pointer; double v[4]; int i = 0; for (const char* e : { "BaseX", "BaseY", "Width", "Height" }) { sprintf_s(k, "DLSSNR.%sSubrect%s", n, e); v[i++] = want(k, 'u').number; }
        if (!r) { Log("stand-in: WRONG: no %s", n); ++wrong; continue; } const auto d = r->GetDesc();
        if (!v[2] || !v[3] || v[0] + v[2] > d.Width || v[1] + v[3] > d.Height) { Log("stand-in: WRONG: %s: region %.0f %.0f %.0f %.0f of a texture of %llux%u", n, v[0], v[1], v[2], v[3], d.Width, d.Height); ++wrong; }
        if (i == 4 && (n[0] == 'C' || n[0] == 'O') && (v[2] != wide || v[3] != high)) { Log("stand-in: WRONG: %s is %.0fx%.0f, the network %ux%u", n, v[2], v[3], wide, high); ++wrong; }
    }
    return !wrong;
}
static const Api kApi = {
    [](ID3D12Device*, const wchar_t*, NVSDK_NGX_FeatureRequirement* o) { o->FeatureSupported = Which() == 2 ? NVSDK_NGX_FeatureSupportResult_AdapterUnsupported : NVSDK_NGX_FeatureSupportResult_Supported; return NVSDK_NGX_Result_Success; },
    [](NVSDK_NGX_Parameter** p) { static Block b; *p = &b; return NVSDK_NGX_Result_Success; },
    [](ID3D12GraphicsCommandList*, NVSDK_NGX_Parameter* p, NVSDK_NGX_Handle** h) { static char one; if (Which() == 3 || !Right(*(Block*)p, true)) return NVSDK_NGX_Result_FAIL_PlatformError; p->Get("DLSSNR.Width", &wide); p->Get("DLSSNR.Height", &high); Log("stand-in: made for %ux%u", wide, high); *h = (NVSDK_NGX_Handle*)&one; return NVSDK_NGX_Result_Success; },
    [](ID3D12GraphicsCommandList* l, const NVSDK_NGX_Handle*, NVSDK_NGX_Parameter* p) {
        if (Which() == 4) return NVSDK_NGX_Result_FAIL_InvalidParameter; if (!Right(*(Block*)p, false)) return NVSDK_NGX_Result_FAIL_InvalidParameter;
        ID3D12Resource *c = nullptr, *o = nullptr; unsigned r = 0; p->Get("DLSSNR.Color", &c); p->Get("DLSSNR.Output", &o); p->Get("DLSSNR.Reset", &r); resets += r; if (++ran % 600 == 1) Log("stand-in: ran %ld times, %ld of them without history", ran, resets);
        const auto look = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, src = D3D12_RESOURCE_STATE_COPY_SOURCE, dst = D3D12_RESOURCE_STATE_COPY_DEST, write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        Transition(c, look, src); Transition(o, write, dst); D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = c; b.pResource = o; const UINT third = high / 3;
        for (UINT i = 0; i < 3; ++i) { const UINT shift = i * 8; D3D12_BOX x = { shift, i * third, 0, wide, i == 2 ? high : (i + 1) * third, 1 }; l->CopyTextureRegion(&b, 0, i * third, 0, &a, &x); if (shift) { x.left = 0; x.right = shift; l->CopyTextureRegion(&b, wide - shift, i * third, 0, &a, &x); } }
        Transition(c, src, look); Transition(o, dst, write); return NVSDK_NGX_Result_Success; },
    [](NVSDK_NGX_Handle*) { Log("stand-in: released"); } };
}   // namespace standin
