// Where the module's own files are. As the script extender's plugin (plugin/main.cpp) everything of Afterglow but the DLL itself is in
// Data\F4SE\Plugins\Afterglow\: the settings, the log, the pipeline cache, the graphics makers' DLLs (F4SE tries to load every DLL in its own
// folder as a plugin). These stand in for GetModuleFileName where only the folder of the answer is used: asked for the module itself or for
// the executable they name a file in that folder. In the test programs, which are no plugin, they are GetModuleFileName.
#pragma once
#include <windows.h>
#include <string.h>
inline HMODULE F4Self() { static HMODULE m = [] { HMODULE h = nullptr; GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(&F4Self), &h); return h; }(); return m; }
inline bool F4IsPlugin() { static const bool is = GetProcAddress(F4Self(), "F4SEPlugin_Load") != nullptr; return is; }
inline DWORD F4WhereW(HMODULE of, wchar_t* path, DWORD size)
{
    if (!F4IsPlugin() || (of && of != F4Self())) return GetModuleFileNameW(of, path, size);
    DWORD n = GetModuleFileNameW(F4Self(), path, size); if (!n || n >= size) return n;
    while (n && path[n - 1] != L'\\') --n;
    static const wchar_t rest[] = L"Afterglow\\Afterglow.dll"; if (n + _countof(rest) > size) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return size; }
    memcpy(path + n, rest, 10 * sizeof(wchar_t)); path[n + 9] = 0; static bool made = false; if (!made) { made = true; CreateDirectoryW(path, nullptr); }
    memcpy(path + n, rest, sizeof rest); return n + _countof(rest) - 1;
}
inline DWORD F4WhereA(HMODULE of, char* path, DWORD size)
{
    if (!F4IsPlugin() || (of && of != F4Self())) return GetModuleFileNameA(of, path, size);
    wchar_t w[MAX_PATH]; const DWORD n = F4WhereW(of, w, MAX_PATH); if (!n || n >= MAX_PATH) return 0;
    const int c = WideCharToMultiByte(CP_ACP, 0, w, -1, path, (int)size, nullptr, nullptr); return c > 0 ? (DWORD)c - 1 : 0;
}
