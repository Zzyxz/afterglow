// Brightness, contrast and saturation of the finished picture, before the interface is drawn over it (F4RHI_DlssHdr stage 2): F4RHI_PICTURE_BRIGHT (-50 to 50, 0),
// F4RHI_PICTURE_CONTRAST (-50 to 100, 0), F4RHI_PICTURE_COLOUR (0 to 200, 100). At those defaults nothing is drawn. Black stays black and white stays white. Under HDR this comes before
// the picture is lifted to it.
struct Picture { float bright = 0, contrast = 0, colour = 1; UINT64 read = 0; bool tried = false; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11Buffer> args; ComPtr<ID3D11Texture2D> copy; ComPtr<ID3D11ShaderResourceView> srv; };
static Picture g_picture;
static const char kPictureShader[] = R"f4rhi(
Texture2D<float4> t : register(t0); cbuffer P : register(b1) { float power, contrast, colour, frame; }
float4 main(float4 p : SV_Position) : SV_Target
{
    float4 c = t.Load(int3(p.xy, 0)); float3 x = pow(saturate(c.rgb), power);
    float3 s = x * x * (3 - 2 * x); x = contrast >= 0 ? lerp(x, s, contrast) : lerp(x, 0.5 * x + 0.25, -contrast);   // more: the S curve; less: towards the middle
    float l = dot(x, float3(0.2126, 0.7152, 0.0722)); x = lerp(l.xxx, x, colour);
    float n = frac(52.9829189 * frac(dot(p.xy + 5.588238 * frame, float2(0.06711056, 0.00583715)))) - 0.5;   // the steps of 8 bits, spread
    return float4(saturate(x + n / 255), c.a);
}
)f4rhi";
static void PictureDraw(void* rendererData, char* mgr)
{
    Picture& p = g_picture;
    if (!p.read || g_presentIndex - p.read >= 30) { p.read = g_presentIndex ? g_presentIndex : 1; char e[32];
        const auto get = [&](const char* n, float d, float lo, float hi) { const float v = f4opt::Env(n, e, sizeof e) ? (float)atof(e) : d; return v >= lo && v <= hi ? v : v < lo ? lo : hi; };
        const float b = get("F4RHI_PICTURE_BRIGHT", 0, -50, 50) / 50, k = get("F4RHI_PICTURE_CONTRAST", 0, -50, 100) / 100, c = get("F4RHI_PICTURE_COLOUR", 100, 0, 200) / 100;
        if (b != p.bright || k != p.contrast || c != p.colour) { p.bright = b; p.contrast = k; p.colour = c; Log("picture: brightness %.0f, contrast %.0f, saturation %.0f %% (F4RHI_PICTURE_BRIGHT, _CONTRAST, _COLOUR)", b * 50, k * 100, c * 100); } }
    if ((p.bright == 0 && p.contrast == 0 && p.colour == 1) || !rendererData || !g.device11 || !g.context11) return;
    const char* exe = reinterpret_cast<const char*>(GetModuleHandleA(nullptr)); const IMAGE_NT_HEADERS* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(exe)->e_lfanew);
    if (!GameKnown()) return;
    const int dest = *reinterpret_cast<const int*>(exe + RVA(0x6723268)); const game::RendererData* rd = static_cast<const game::RendererData*>(rendererData); ID3D11RenderTargetView* rtv = nullptr;
    if (dest == 0) rtv = rd->renderWindow[0].swapChainRenderTarget.rtView;
    else if (dest > 0 && dest < 100) { const UINT id = reinterpret_cast<const UINT*>(mgr + game::kRenderTargetIds)[dest]; if (id < 101) rtv = rd->renderTargets[id].rtView; }
    if (!rtv || !DlssHdrReady(g.device11.Get())) return;
    ComPtr<ID3D11Resource> res; rtv->GetResource(&res); ComPtr<ID3D11Texture2D> tex; if (!res || FAILED(res.As(&tex))) return;
    D3D11_TEXTURE2D_DESC want, have = {}; tex->GetDesc(&want); if (want.SampleDesc.Count != 1) return; if (p.copy) p.copy->GetDesc(&have);
    if (!p.copy || have.Width != want.Width || have.Height != want.Height || have.Format != want.Format) {
        D3D11_TEXTURE2D_DESC m = want; m.MipLevels = 1; m.ArraySize = 1; m.Usage = D3D11_USAGE_DEFAULT; m.BindFlags = D3D11_BIND_SHADER_RESOURCE; m.CPUAccessFlags = 0; m.MiscFlags = 0;
        p.srv.Reset(); p.copy.Reset(); if (FAILED(g.device11->CreateTexture2D(&m, nullptr, &p.copy)) || FAILED(g.device11->CreateShaderResourceView(p.copy.Get(), nullptr, &p.srv))) { p.copy.Reset(); return; } }
    if (!p.tried) { p.tried = true; ComPtr<ID3DBlob> b, err; HRESULT hr = D3DCompile(kPictureShader, sizeof kPictureShader - 1, "picture", nullptr, nullptr, "main", "ps_5_0", 0, 0, &b, &err);
        D3D11_BUFFER_DESC bd = {}; bd.ByteWidth = 16; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (SUCCEEDED(hr)) hr = g.device11->CreateBuffer(&bd, nullptr, &p.args); if (SUCCEEDED(hr)) hr = g.device11->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &p.ps);
        Log("picture: shader -> 0x%08lx %s", hr, err ? (const char*)err->GetBufferPointer() : ""); }
    if (!p.ps) return;
    ContextState11 saved(g.context11.Get()); D3D11_MAPPED_SUBRESOURCE map; if (FAILED(g.context11->Map(p.args.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
    float* a = static_cast<float*>(map.pData); a[0] = exp2f(-p.bright); a[1] = p.contrast; a[2] = p.colour; a[3] = (float)(g_presentIndex % 64); g.context11->Unmap(p.args.Get(), 0);
    g.context11->CopySubresourceRegion(p.copy.Get(), 0, 0, 0, 0, tex.Get(), 0, nullptr); ID3D11Buffer* cb = p.args.Get(); g.context11->PSSetConstantBuffers(1, 1, &cb);
    DlssHdrPass(g.context11.Get(), p.ps.Get(), p.srv.Get(), rtv, nullptr, want.Width, want.Height, 1, 1, want.Width, want.Height, want.Width, want.Height);
}
