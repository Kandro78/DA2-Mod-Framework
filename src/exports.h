// The exports of Windows' own winmm.dll, passed on to it. The next DLL is looked up at the first call: a winmm.chain.dll
// beside this one (another mod that wants the same slot), else the one in the player's Windows folder.
#pragma once
static DWORD WINAPI NoExport() { return 0; }
static void __cdecl FindReal();
#define PASS_ON(i) extern "C" __declspec(naked) void Export##i() { \
    __asm { cmp dword ptr [g_real + i * 4], 0 } __asm { jne go } __asm { pushad } __asm { call FindReal } __asm { popad } \
    __asm { go: jmp dword ptr [g_real + i * 4] } }
#include "winmm_exports.inc"
static void __cdecl FindReal() {
    wchar_t sys[MAX_PATH], chain[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH); wcscat_s(sys, L"\\winmm.dll");  // a 32-bit process gets SysWOW64
    swprintf_s(chain, L"%ls\\winmm.chain.dll", g_bin);
    HMODULE real = LoadLibraryW(sys), next = LoadLibraryW(chain);
    if (next) Log("winmm.chain.dll is loaded behind this one");
    for (int i = 0; i < (int)_countof(g_real); i++) {
        void* f = next ? (void*)GetProcAddress(next, kRealNames[i]) : nullptr;
        if (!f && real) f = (void*)GetProcAddress(real, kRealNames[i]);
        g_real[i] = f ? f : (void*)NoExport;
    }
}
