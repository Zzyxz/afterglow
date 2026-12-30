// A picture file, scaled to a width and as RGBA bytes: the banner over the bar of F4RHI_PSOPLAN's first run (SwapChain::PlanHold). Windows' own decoder.
#pragma once
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <vector>
#pragma comment(lib, "ole32.lib")
namespace n11 {
inline bool ReadPicture(const wchar_t* file, UINT width, UINT mostHigh, std::vector<unsigned char>& rgba, UINT& w, UINT& h)
{
    using Microsoft::WRL::ComPtr; if (GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES) return false;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED); bool ok = false;   // (a thread that has COM already keeps its kind)
    {
        ComPtr<IWICImagingFactory> f; ComPtr<IWICBitmapDecoder> d; ComPtr<IWICBitmapFrameDecode> p; ComPtr<IWICFormatConverter> c; ComPtr<IWICBitmapScaler> s; UINT pw = 0, ph = 0;
        static const GUID kRgba = { 0xf5c7ad2d, 0x6a8d, 0x43dd, { 0xa7, 0xa8, 0xa2, 0x99, 0x35, 0x26, 0x1a, 0xe9 } };   // GUID_WICPixelFormat32bppRGBA
        static const CLSID kFactory = { 0xcacaf262, 0x9370, 0x4615, { 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a } };        // CLSID_WICImagingFactory
        if (SUCCEEDED(CoCreateInstance(kFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateDecoderFromFilename(file, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d))
            && SUCCEEDED(d->GetFrame(0, &p)) && SUCCEEDED(p->GetSize(&pw, &ph)) && pw && ph && SUCCEEDED(f->CreateFormatConverter(&c)) && SUCCEEDED(c->Initialize(p.Get(), kRgba, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
            w = width; h = (UINT)((unsigned long long)ph * w / pw); if (h > mostHigh) { h = mostHigh; w = (UINT)((unsigned long long)pw * h / ph); }
            if (w && h && SUCCEEDED(f->CreateBitmapScaler(&s)) && SUCCEEDED(s->Initialize(c.Get(), w, h, WICBitmapInterpolationModeFant))) { rgba.resize((size_t)w * h * 4); ok = SUCCEEDED(s->CopyPixels(nullptr, w * 4, (UINT)rgba.size(), rgba.data())); }
        }
    }
    if (SUCCEEDED(com)) CoUninitialize(); return ok;
}
}
