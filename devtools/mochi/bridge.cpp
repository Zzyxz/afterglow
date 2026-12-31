// Compile as a separate translation unit alongside the selected x64 Mochi ASI objects.
// The host loads it as an ordinary DLL and never calls InitializeASI. No model is embedded.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>
#include <exception>
#include "nr_pe_session.hpp"
#include "nr_pe_config.hpp"
#include "nr_pe_log.hpp"
#include "nr_log.hpp"
#include "../../rhi/mochi/abi.h"

namespace {
using namespace agmochi;
#if defined(AG_MOCHI_WINDOWS)
constexpr Route route = Windows;
#elif defined(AG_MOCHI_PROTON3)
constexpr Route route = Proton3;
#elif defined(AG_MOCHI_PROTON4)
constexpr Route route = Proton4;
#else
#error Select the matching AG_MOCHI target
#endif

using Session = nr::pe::Session;
static Session* create()
{
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&create), &self)) return nullptr;
    nr::pe::set_module(self);
    const std::string root = nr::pe::module_folder();
    if (root.empty()) return nullptr;
#ifdef AG_MOCHI_WINDOWS
    // The network's machine code comes from AMD's own driver. Mochi's ready-made ACO code (nr::pe::configure_network) is faster,
    // but was tried on one driver version only and can reset others.
#endif
    // Like the ASI, keep GPU state through process exit. Never wait on GPU threads in DllMain.
    auto* session = new Session(root);
    session->set_motion_point(true);
#ifndef AG_MOCHI_WINDOWS
    session->set_keep_caller_state(true); // later upstream versions handle this inside begin_recording
    session->set_call_network(nr::kSmallFp8);
#endif
    return session;
}

static int record(const Frame& f, char* why, unsigned size)
{
    // Afterglow owns one device and serializes the FSR pass on its render thread.
    static Session* session = create();
    if (!session) { std::snprintf(why, size, "companion directory unavailable"); return Failed; }
#ifdef AG_MOCHI_WINDOWS
    // This branch's Session has no wilsjo2 layer; its own composition has the same controls. Fast passes become real ones.
    session->set_model_scale(f.scale); session->set_history_strength(f.history);
    nr::Controls controls{};
    controls.intensity = f.strength; controls.style = int(f.style); controls.passes = int(f.passes);
    controls.local_tone = f.tone; controls.local_structure = f.structure; controls.skin_structure = f.skinStructure; controls.automatic_mask = f.mask != 0;
    controls.detail_strength = f.detail; controls.colour_strength = f.colour; controls.max_ratio = f.limit;
    controls.transfer = f.enlarge == 1 ? 0 : f.enlarge ? 1 : 2;   // matched, edge-aware, classic
    Session::EngineResources guides{};
#else
    session->set_call_network(f.network ? nr::kSilverAardwold : nr::kSmallFp8);
    nr::wilsjo2::Settings style{};
    style.working_scale = f.scale;
    style.intensity = f.strength;
    style.skin_protection = f.skin != 0;
    style.skin_detail = f.skinDetail; style.skin_colour = f.skinColour;
    style.environment_detail = f.worldDetail; style.environment_colour = f.worldColour;
    style.style = static_cast<decltype(style.style)>(f.style);
    style.passes = static_cast<decltype(style.passes)>(f.passes);
    if (f.fast) { style.passes_mode = 1; style.fast_method = f.fast - 1; for (float& p : style.fast_passes) p = float(f.passes); style.passes = 1; }
    style.transfer = static_cast<decltype(style.transfer)>(f.enlarge);
    style.debug_view = static_cast<decltype(style.debug_view)>(f.view);
    style.auto_mask = f.mask != 0;
    style.local_structure = f.structure; style.local_tone = f.tone; style.skin_structure = f.skinStructure;
    style.transfer_strength = f.detail; style.colour_strength = f.colour;
    style.max_ratio = f.limit; style.history_strength = f.history;
    Session::Wilsjo2Frame layer{};
    layer.settings = &style;
    Session::EngineResources guides{};
    guides.wilsjo2 = &layer;
    nr::Controls controls{};
    controls.intensity = f.strength;
#endif
    guides.motion = f.motion;
    guides.depth = f.depth;
    guides.motion_state = guides.depth_state = static_cast<D3D12_RESOURCE_STATES>(f.readState);
    guides.motion_subrect = guides.depth_subrect = Session::Subrect{f.x, f.y, f.width, f.height};
    guides.motion_scale_x = f.mvX;
    guides.motion_scale_y = f.mvY;
    guides.depth_inverted = f.inverted != 0;
    guides.colour_encoded = true;
    guides.reset = f.reset != 0;
    const bool ran = session->run_after(f.device, f.list, f.target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                        guides, controls);
    std::snprintf(why, size, "%s", session->status().c_str());
    if (session->failed()) return Failed;
    return ran ? Recorded : session->building() ? Warming : Skipped;
}
}

// How far the network's build is: pipelines made, of how many (0 until they are counted).
extern "C" __declspec(dllexport) void __cdecl AfterglowMochiProgress(unsigned* done, unsigned* total) noexcept
{
    if (done) *done = nr::g_build_pipes_done.load();
    if (total) *total = nr::g_build_pipes_total.load();
}

extern "C" __declspec(dllexport) int __cdecl AfterglowMochiRecordV2(const agmochi::Frame* f,
                                                                  char* why, unsigned size) noexcept
{
    if (!why || !size) return agmochi::Failed;
    *why = 0;
    if (!f || f->bytes != sizeof(*f) || f->route != route || !f->device || !f->list || !f->target ||
        !f->motion || !f->depth || !f->width || !f->height ||
        !(f->scale >= .25f && f->scale <= 1 && f->strength > 0 && f->strength <= 1) ||
        f->style > 2 || f->passes < 1 || f->passes > 3 || f->enlarge > 3 || f->view > 3 || f->fast > 3 || f->network > 1 || !(f->limit >= 1 && f->limit <= 8)) {
        std::snprintf(why, size, "incompatible companion or frame");
        return agmochi::Failed;
    }
    try { return record(*f, why, size); }
    catch (const std::exception& e) { std::snprintf(why, size, "%s", e.what()); }
    catch (...) { std::snprintf(why, size, "unexpected Mochi exception"); }
    return agmochi::Failed;
}
