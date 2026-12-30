// The engine functions the menu calls (DA2). Ported from DAO CheatMenu\modbase\engine.h on 2026-12-15; a fix to the
// scan belongs in both copies. The includer defines Log(const char* fmt, ...) first.
// DA2's exe is encrypted on disk (EA wrapper), so there are no fixed addresses: everything is found at run time by the
// runscript registration, once the game has decrypted itself (first DirectInput8Create call).
#pragma once
#include <windows.h>
#include <cstring>

typedef const wchar_t*(__cdecl* ConsoleHandlerFn)(const wchar_t* args);  // returns the command's output text or null (the dispatcher copies it)
static DWORD g_gameModuleAddr;  // game/app object pointer; +g_moduleOffset is the loaded module (runscript checks it)
static DWORD g_moduleOffset;    // 0xd0 in DAO; read from the handler's cmp in DA2

static ConsoleHandlerFn g_runScript;  // set only together with g_gameModuleAddr, so ModuleLoaded() is safe behind it

struct EngineAddrs { unsigned char *runScript, *registerCommand, *wstringCtor; DWORD gameModuleAddr, moduleOffset; };

static unsigned char* FindBytes(unsigned char* from, unsigned char* end, const void* what, size_t n) {
    for (auto p = from; p + n <= end; p++) if (*p == *(const unsigned char*)what && memcmp(p, what, n) == 0) return p;
    return nullptr;
}

// FindBytes over readable committed pages only (a match across two regions is missed)
static unsigned char* SafeFind(unsigned char* from, unsigned char* end, const void* what, size_t n) {
    MEMORY_BASIC_INFORMATION m;
    for (auto p = from; p < end && VirtualQuery(p, &m, sizeof m); p = (unsigned char*)m.BaseAddress + m.RegionSize) {
        auto re = (unsigned char*)m.BaseAddress + m.RegionSize;
        if (re > end) re = end;
        bool readable = m.State == MEM_COMMIT && !(m.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                        (m.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
        if (!readable) continue;
        __try { if (auto r = FindBytes(p, re, what, n)) return r; } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    return nullptr;
}

static unsigned char* CallTarget(unsigned char* p) { return p + 5 + *(int*)(p + 1); }  // E8 rel32

// Finds the static initializer that registers runscript,
//   push L"runscript" / lea ecx,[esp+n] / call wstringCtor / lea eax / push eax / push handler / ... / call registerCommand
// then the app object global from the handler's first `mov ecx,[imm32]` followed by `cmp dword [ecx+disp32],0`.
// Logs how far it got, so a failed scan in a new build says which step missed.
static bool ScanEngine(unsigned char* base, DWORD size, EngineAddrs& a) {
    int strings = 0, pushes = 0, shaped = 0;
    __try {
        auto end = base + size;
        static const wchar_t name[] = L"runscript";
        for (auto s = SafeFind(base, end, name, sizeof name); s; s = SafeFind(s + 2, end, name, sizeof name)) {
            ++strings;
            unsigned char push[5] = {0x68};
            *(DWORD*)(push + 1) = (DWORD)(UINT_PTR)s;
            for (auto x = SafeFind(base, end, push, 5); x; x = SafeFind(x + 1, end, push, 5)) {
                ++pushes;
                unsigned char *ctor = nullptr, *handler = nullptr, *reg = nullptr;
                for (auto p = x + 5; p < x + 48 && !reg; p++) {
                    if (!ctor && *p == 0xe8) { ctor = CallTarget(p); p += 4; }
                    else if (ctor && !handler && *p == 0x68) { handler = *(unsigned char**)(p + 1); p += 4; }
                    else if (handler && *p == 0xe8) reg = CallTarget(p);
                }
                if (!reg || ctor < base || ctor >= end || handler < base || handler >= end || reg < base || reg >= end) continue;
                ++shaped;
                Log("runscript registration at %p: handler %p, register %p, wstring ctor %p", x, handler, reg, ctor);
                for (auto p = handler; p < handler + 64; p++) {
                    if (p[0] != 0x8b || p[1] != 0x0d) continue;  // mov ecx,[imm32]
                    for (auto q = p + 6; q < p + 40; q++)
                        if (q[0] == 0x83 && q[1] == 0xb9 && q[6] == 0x00) {  // cmp dword [ecx+disp32],0
                            a = {handler, reg, ctor, *(DWORD*)(p + 2), *(DWORD*)(q + 2)};
                            return true;
                        }
                }
                char hex[3 * 48 + 1] = "";
                for (int i = 0; i < 48; i++) sprintf_s(hex + 3 * i, 4, "%02x ", handler[i]);
                Log("handler start without the module check: %s", hex);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("engine scan faulted (%08lX)", GetExceptionCode()); }
    Log("engine scan: %d runscript strings, %d push references, %d registration-shaped", strings, pushes, shaped);
    return false;
}

// Finds runscript and the module pointer it checks. Call once the exe is decrypted. (DAO also registers a "cmlog"
// console command here; DA2's DEBUG_ConsoleCommand never reaches one, so the DA2 copy does not register it.)
static void FindEngine() {
    auto base = (unsigned char*)GetModuleHandleW(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    EngineAddrs a{};
    DWORD t = GetTickCount();
    bool ok = ScanEngine(base, nt->OptionalHeader.SizeOfImage, a);
    Log("engine scan (exe at %p, %lu bytes, stamp %08lx, %lu ms): %s", base, nt->OptionalHeader.SizeOfImage,
        nt->FileHeader.TimeDateStamp, GetTickCount() - t, ok ? "found it" : "found nothing");
    if (ok) {
        g_gameModuleAddr = a.gameModuleAddr;
        g_moduleOffset = a.moduleOffset;
        g_runScript = (ConsoleHandlerFn)a.runScript;
        Log("app object at %08lx, module at +0x%lx", g_gameModuleAddr, g_moduleOffset);
    }
    Log(g_runScript ? "runscript handler found" : "runscript handler NOT found: key disabled");
}

static bool ModuleLoaded() {
    auto app = *(unsigned char**)g_gameModuleAddr;
    return app && *(void**)(app + g_moduleOffset);
}
