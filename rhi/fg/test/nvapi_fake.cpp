// Stand-ins for the NvAPI functions f4reflex.cpp uses, for a test build on a card that is not NVIDIA's (build_linux.py, F4NVAPI=fake). Never shipped.
// They check what the driver would check (structure versions, a sleep before every frame, the order of the markers), hold the frame to the asked
// interval as the driver does, answer with frame reports, and write a line every 600 frames to nvapi_fake.txt in the current folder.
#include <windows.h>
#include <d3d12.h>
#include <dxgi.h>
#include <stdio.h>
#include <string.h>
#include "nvapi.h"
static struct { NV_SET_SLEEP_MODE_PARAMS mode; bool up, slept; NvU64 id, t[8]; unsigned seen; unsigned long long frames, bad, full, sleeps, modes; double next; DWORD thread; NV_LATENCY_RESULT_PARAMS r; } f;
static double Us() { LARGE_INTEGER q, c; QueryPerformanceFrequency(&q); QueryPerformanceCounter(&c); return c.QuadPart * 1e6 / q.QuadPart; }
static void Say(const char* what) { if (FILE* o = fopen("nvapi_fake.txt", "a")) { fprintf(o, "%s: frames %llu, with every marker in order %llu, sleeps %llu, mode changes %llu, faults %llu; low latency %d boost %d interval %u us\n", what, f.frames, f.full, f.sleeps, f.modes, f.bad, (int)f.mode.bLowLatencyMode, (int)f.mode.bLowLatencyBoost, f.mode.minimumIntervalUs); fclose(o); } }
static void Bad(const char* what) { if (++f.bad <= 12) Say(what); }
NVAPI_INTERFACE NvAPI_Initialize() { DeleteFileA("nvapi_fake.txt"); f.up = true; Say("initialised"); return NVAPI_OK; }
NVAPI_INTERFACE NvAPI_Unload() { Say("unloaded"); f.up = false; return NVAPI_OK; }
NVAPI_INTERFACE NvAPI_GetErrorMessage(NvAPI_Status, NvAPI_ShortString t) { strcpy(t, "stand-in"); return NVAPI_OK; }
NVAPI_INTERFACE NvAPI_SYS_GetDriverAndBranchVersion(NvU32* v, NvAPI_ShortString b) { *v = 0; strcpy(b, "stand-in, not a driver"); return NVAPI_OK; }
NVAPI_INTERFACE NvAPI_D3D_SetSleepMode(IUnknown* d, NV_SET_SLEEP_MODE_PARAMS* p) { if (!d || p->version != NV_SET_SLEEP_MODE_PARAMS_VER) Bad("sleep mode: wrong version"); f.mode = *p; ++f.modes; Say("sleep mode"); return NVAPI_OK; }
NVAPI_INTERFACE NvAPI_D3D_Sleep(IUnknown* d)
{
    if (!d || !f.up) Bad("sleep without a device"); if (f.thread && f.thread != GetCurrentThreadId()) Bad("sleep from another thread"); f.thread = GetCurrentThreadId();
    double now = Us(); if (f.mode.minimumIntervalUs) { while (now < f.next && f.next - now < 1e5) { if (f.next - now > 2000) Sleep(1); now = Us(); } f.next = (now - f.next > f.mode.minimumIntervalUs ? now : f.next) + f.mode.minimumIntervalUs; }
    f.slept = true; ++f.sleeps; return NVAPI_OK;
}
NVAPI_INTERFACE NvAPI_D3D_SetLatencyMarker(IUnknown* d, NV_LATENCY_MARKER_PARAMS* p)
{
    if (!d || p->version != NV_LATENCY_MARKER_PARAMS_VER) Bad("marker: wrong version"); const int m = (int)p->markerType; if (m < 0 || m > 6) { Bad("marker: unknown"); return NVAPI_OK; }
    if (m == SIMULATION_START) {
        if (!f.slept) Bad("frame without a sleep"); if (p->frameID != f.id + 1 && f.id) Bad("frame number not the next"); f.slept = false; f.id = p->frameID; f.seen = 0; ++f.frames; if (f.frames % 600 == 0) Say("running");
    } else if (p->frameID != f.id) Bad("marker of another frame");
    if (f.seen & 1u << m) { char s[40]; sprintf(s, "marker %d twice in a frame", m); Bad(s); }
    static const unsigned before[7] = { 0, 1, 3, 7, 15, 31, 1 }; if ((f.seen & before[m]) != before[m]) { char s[48]; sprintf(s, "marker %d before its time (seen %x)", m, f.seen); Bad(s); }
    f.seen |= 1u << m; f.t[m] = (NvU64)Us();
    if (m == PRESENT_END && (f.seen & 63) == 63) {
        ++f.full; memmove(f.r.frameReport, f.r.frameReport + 1, 63 * sizeof f.r.frameReport[0]); auto& o = f.r.frameReport[63]; memset(&o, 0, sizeof o); o.frameID = f.id; o.simStartTime = f.t[0]; o.simEndTime = f.t[1]; o.renderSubmitStartTime = f.t[2];
        o.renderSubmitEndTime = f.t[3]; o.presentStartTime = f.t[4]; o.presentEndTime = f.t[5]; o.inputSampleTime = f.seen & 64 ? f.t[6] : 0; o.osRenderQueueStartTime = f.t[4]; o.osRenderQueueEndTime = o.gpuRenderEndTime = f.t[5]; o.gpuRenderStartTime = f.t[4];
    }
    return NVAPI_OK;
}
NVAPI_INTERFACE NvAPI_D3D_GetLatency(IUnknown*, NV_LATENCY_RESULT_PARAMS* p) { if (p->version != NV_LATENCY_RESULT_PARAMS_VER) Bad("reports: wrong version"); memcpy(p->frameReport, f.r.frameReport, sizeof p->frameReport); return NVAPI_OK; }
NVAPI_INTERFACE NvAPI_D3D_GetSleepStatus(IUnknown*, NV_GET_SLEEP_STATUS_PARAMS* p) { if (p->version != NV_GET_SLEEP_STATUS_PARAMS_VER) Bad("status: wrong version"); p->bLowLatencyMode = f.mode.bLowLatencyMode; p->sleepIntervalUs = f.mode.minimumIntervalUs; return NVAPI_OK; }
NVAPI_INTERFACE NvAPI_D3D12_SetAsyncFrameMarker(ID3D12CommandQueue*, NV_ASYNC_FRAME_MARKER_PARAMS*) { Bad("async marker"); return NVAPI_OK; }
NVAPI_INTERFACE NvAPI_D3D12_NotifyOutOfBandCommandQueue(ID3D12CommandQueue*, NV_OUT_OF_BAND_CQ_TYPE) { Bad("out of band"); return NVAPI_OK; }
