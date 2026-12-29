// F4RHI_BURST_SRC=1 (a diagnostic, off): while a "burst" is being taken (burst.inl), the same part of what the picture was made from, at render size, once a frame just before the
// upscaler: the picture it is given, the sun's shadow, the bounced light, the reflections. After the last: f4rhi_shots\NAME_<what>.src: text line "src W H N dxgi-format bytes-a-pixel X Y", then the rows.
struct BurstSrc { char name[64] = ""; UINT x = 0, y = 0, w = 0, h = 0; std::vector<ComPtr<ID3D11Texture2D>> tex[4]; };
static BurstSrc g_burstSrc;
static void BurstSources(ID3D11Texture2D* colour, UINT renderW, UINT renderH, UINT outW, UINT outH)
{
    static int on = -1; if (on < 0) on = EnvIs("F4RHI_BURST_SRC", "1") ? 1 : 0; if (!on) return;
    static const char* const tag[4] = { "in", "sun", "gi", "refl" }; BurstSrc& s = g_burstSrc; ID3D11DeviceContext* cx = g.context11.Get(); ID3D11Device* device = g.device11.Get();
    if (s.name[0] && !g_burst.armed) {   // the series is complete: written now
        for (int k = 0; k < 4; ++k) { if (s.tex[k].empty()) continue; D3D11_TEXTURE2D_DESC d; s.tex[k][0]->GetDesc(&d); const UINT bpp = d.Format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : 4;
            char path[MAX_PATH]; snprintf(path, sizeof path, "f4rhi_shots\\%s_%s.src", s.name, tag[k]); FILE* f = nullptr; if (fopen_s(&f, path, "wb") || !f) continue; fprintf(f, "src %u %u %d %d %u %u %u\n", s.w, s.h, (int)s.tex[k].size(), (int)d.Format, bpp, s.x, s.y);
            for (auto& t : s.tex[k]) { D3D11_MAPPED_SUBRESOURCE m; if (FAILED(cx->Map(t.Get(), 0, D3D11_MAP_READ, 0, &m))) break; for (UINT y = 0; y < s.h; ++y) fwrite(static_cast<const char*>(m.pData) + (size_t)m.RowPitch * y, bpp, s.w, f); cx->Unmap(t.Get(), 0); }
            fclose(f); s.tex[k].clear(); }
        s.name[0] = 0; return; }
    if (!g_burst.armed || g_burst.tex.empty() || g_presentIndex < g_burst.fromPresent) return;
    if (strcmp(s.name, g_burst.name)) { strcpy_s(s.name, g_burst.name); s.x = g_burst.x * renderW / outW; s.y = g_burst.y * renderH / outH; s.w = g_burst.w * renderW / outW; s.h = g_burst.h * renderH / outH; for (auto& t : s.tex) t.clear(); }
    ID3D11Texture2D* const from[4] = { colour, rn.mask11.Get(), rn.gi11.Get(), rfl.out11.Get() };
    for (int k = 0; k < 4; ++k) { if (!from[k] || s.tex[k].size() >= 96) continue; D3D11_TEXTURE2D_DESC d; from[k]->GetDesc(&d); d.Width = s.w; d.Height = s.h; d.MipLevels = d.ArraySize = 1; d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.MiscFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> t; if (FAILED(device->CreateTexture2D(&d, nullptr, &t))) continue; const D3D11_BOX box = { s.x, s.y, 0, s.x + s.w, s.y + s.h, 1 }; cx->CopySubresourceRegion(t.Get(), 0, 0, 0, 0, from[k], 0, &box); s.tex[k].push_back(t); }
}
