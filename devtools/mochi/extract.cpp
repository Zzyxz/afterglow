// The network's two model files, made from the player's own nvngx_dlssnr.dll by Mochi's extractor (MIT, compiled in as it is).
// It only reads the weight tables in that DLL, never loads or runs it, and checks every part against a known checksum before
// a file gets its name. A unit of its own: the extractor must not see windows.h (`small` is a macro there).
#define wmain ag_extractor_main
#include "dlssnr_extract_model.cpp"
#undef wmain
// 1: both files are there; 2: the small one alone; 0: neither, and `why` says it. Takes a few seconds: call it off the frame thread.
extern "C" __declspec(dllexport) int __cdecl AfterglowMochiPrepareModel(const wchar_t* dll, const wchar_t* folder, char* why, unsigned size) noexcept
{
    if (!dll || !folder || !why || !size) return 0;
    *why = 0;
    try {
        const std::vector<u8> bytes = read_file(fs::path(dll));
        extract(bytes, fs::path(dll), true, fs::path(folder) / "dlssnr-small.bin");
        try { extract(bytes, fs::path(dll), false, fs::path(folder) / "dlssnr.bin"); }
        catch (const std::exception& e) { std::snprintf(why, size, "%s", e.what()); return 2; }
        return 1;
    } catch (const std::exception& e) { std::snprintf(why, size, "%s", e.what()); }
    catch (...) { std::snprintf(why, size, "unexpected error"); }
    return 0;
}
