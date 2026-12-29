// Put in front of every game function plugin/game_code.py compiles.
#pragma once
extern "C" {   // plugin/main.cpp: Windows' functions, except that "f4rhi.dll" is this plugin whatever its file is called
void* __stdcall F4P_GetModuleHandleA(const char* name);
void* __stdcall F4P_GetProcAddress(void* module, const char* name);
void* __stdcall F4P_LoadLibraryA(const char* name);
}
template <class T> __declspec(noinline) T* Virtual(T* p) { T* volatile q = p; return q; }   // an object whose real class the compiler must not assume
