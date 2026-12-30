// DA2 Mod Framework: winmm.dll for bin_ship. Merges what the mods in Mods\ change into files the game reads instead of its own
// (merge.h, vfs.h), gives mods keys in the game's settings (keys.h) and loads native mods (plugins.h).
#define DIRECTINPUT_VERSION 0x0800
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <intrin.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dinput.h>
#include <shlobj.h>
#include <cstdarg>
#include <cstdio>
#include <share.h>
#define MF_VERSION "1.0.1"

static FILE* g_log;
static CRITICAL_SECTION g_logLock;
static wchar_t g_bin[MAX_PATH];
static const char* g_logShown = "Mods\\DA2ModFramework.log";  // where the player finds it
static void Log(const char* fmt, ...) {
    if (!g_log) return;
    SYSTEMTIME t; GetLocalTime(&t);
    va_list a; va_start(a, fmt);
    EnterCriticalSection(&g_logLock);
    fprintf(g_log, "%02d:%02d:%02d ", t.wHour, t.wMinute, t.wSecond); vfprintf(g_log, fmt, a); fputc('\n', g_log); fflush(g_log);
    LeaveCriticalSection(&g_logLock);
    va_end(a);
}
#include "exports.h"
#include "detour.h"
#include "engine.h"
#include "merge.h"
#include "da2mf.h"
#include "lang.h"
static std::wstring g_game;
static Merger g_merger;
static volatile LONG g_callbackErrors;
static int ErrorCount() { return g_merger.errors + InterlockedCompareExchange(&g_callbackErrors, 0, 0); }
static HANDLE g_merged;       // set once the files are in place
static bool g_hooked;         // the file hooks are in place
static bool g_scriptLines;    // PrintToLog("@...") comes to us
#include "vfs.h"
#include "keys.h"
#include "plugins.h"
#include "scripts.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#ifdef MF_SELFTEST
static void TestFrame(IDXGISwapChain* sc);
static void TestTick();
static bool TestKey(size_t i);
#endif
#include "ui.inl"
#ifdef MF_SELFTEST
#include "selftest.inl"
#endif

// The first time the game looks into an override folder, on its own thread
static BOOL CALLBACK MergeNow(PINIT_ONCE, PVOID, PVOID*) {
    if (!g_hooked) return TRUE;
    Own own;
    DWORD t = GetTickCount();
    try {
        wchar_t docs[MAX_PATH] = L"";
        SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, docs);
        g_merger.game = g_game; g_merger.modsDir = g_game + L"\\Mods";
        g_merger.overrides = {g_game + L"\\packages\\core\\override", std::wstring(docs) + L"\\BioWare\\Dragon Age 2\\packages\\core\\override"};
        g_merger.keys.push_back({-1, "list", "MF_ShowModList", Json(), 0x10000040});  // F6
        g_merger.keyRows = true;
        g_merger.Run({});
        static const uint8_t ready[] = "NCS V1.0B\0\0\0\x17\x1E\0\0\0\0\x08\x20\0\x20";  // void main() {}
        g_merger.files[L"mf_ready.ncs"] = Bytes(ready, ready + sizeof ready);  // ApiGameLoaded
        for (auto& l : g_merger.log) Log("%s", l.c_str());
        for (auto& f : g_merger.files) if (!Serve(f.first, f.second, g_merger.OnDisk(f.first))) { g_merger.errors++; Log("ERROR %s could not be written to the cache", Utf8(f.first).c_str()); }
        Log("merged %d files in %lu ms: %d texts, %d table cells, %d script hooks, %d other edits, %d conflicts, %d errors", (int)g_served.size(), GetTickCount() - t,
            g_merger.strings, g_merger.cells, g_merger.hooks, g_merger.edits, g_merger.conflicts, g_merger.errors);
        g_merger.files.clear();
        InstallKeys();
        InstallScriptLines();
    } catch (const std::exception& e) {
        g_served.clear(); g_listed.clear();
        Log("ERROR merging stopped (%s): the game runs without the mods' files", e.what());
    }
    SetEvent(g_merged);
    return TRUE;
}

static bool GameInFront() { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }
static void Tick() {  // game thread, several times a frame
    static DWORD last, quiet;
    if (!g_gameThread) g_gameThread = GetCurrentThreadId();
    DWORD now = GetTickCount();
    if (g_gameThread != GetCurrentThreadId() || now == last) return;
    last = now;
    if (g_keysOn && *(int*)(kbGetMgr() + 0x118)) quiet = now;  // the settings wait for a key: that press is not for us
    bool listen = GameInFront() && now - quiet >= 300;
    for (size_t i = 0; i < g_keys.size(); i++) if (g_keys[i].entry) {
        bool down = KbDown(KbKey(g_keys[i], 0)) || KbDown(KbKey(g_keys[i], 1)), hit = down && !g_keys[i].down && listen;
        g_keys[i].down = down;
#ifdef MF_SELFTEST
        hit = hit || TestKey(i);
#endif
        if (!hit) continue;
        if (g_merger.keys[i].mod < 0) {
            BYTE* e = g_keys[i].entry;
            WideCharToMultiByte(CP_UTF8, 0, KbText(e + (KbKey(g_keys[i], 0) ? 0xD4 : 0xFC)), -1, g_keyName, sizeof g_keyName - 1, nullptr, nullptr);  // as the game names it
            ToggleList();
            continue;
        }
        std::vector<std::pair<DA2MF_Tick, void*>> calls;
        { ApiLock l; calls = g_keys[i].calls; }
        Running r(g_merger.keys[i].mod);
        for (size_t j = 0; j < calls.size(); ++j) if (calls[j].first && !Guarded(calls[j].first, calls[j].second)) {
            ApiLock lock;
            g_keys[i].calls[j].first = nullptr;
            InterlockedIncrement(&g_callbackErrors);
            Log("ERROR PLUGIN %s: its key callback crashed and is switched off", ModName(g_merger.keys[i].mod).c_str());
        }
    }
    if (g_show) {
        static bool up, down;
        bool u = listen && (GetAsyncKeyState(VK_PRIOR) & 0x8000), d = listen && (GetAsyncKeyState(VK_NEXT) & 0x8000);
        if (u && !up) InterlockedDecrement(&g_scroll);
        if (d && !down) InterlockedIncrement(&g_scroll);
        up = u; down = d;
    }
    RunTicks();
#ifdef MF_SELFTEST
    TestTick();
#endif
}

// One keyboard table for the whole process; the Cheat Menu and Wave Overhaul hook it the same way and call on
static HRESULT(__stdcall* oState)(void*, DWORD, void*);
static HRESULT(__stdcall* oData)(void*, DWORD, void*, DWORD*, DWORD);
static HRESULT __stdcall hState(void* self, DWORD n, void* d) { Tick(); return oState(self, n, d); }
static HRESULT __stdcall hData(void* self, DWORD n, void* d, DWORD* c, DWORD f) { Tick(); return oData(self, n, d, c, f); }
static void HookKeyboard() {
    wchar_t p[MAX_PATH]; GetSystemDirectoryW(p, MAX_PATH); wcscat_s(p, L"\\dinput8.dll");
    HMODULE m = LoadLibraryW(p); auto create = m ? (decltype(&DirectInput8Create))GetProcAddress(m, "DirectInput8Create") : nullptr;
    IDirectInput8W* di = nullptr; IDirectInputDevice8W* kb = nullptr; DWORD old;
    if (create) create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W, (void**)&di, nullptr);
    if (!di || FAILED(di->CreateDevice(GUID_SysKeyboard, &kb, nullptr))) { Log("no keyboard device: no keys and no plugin ticks"); return; }
    void** v = *(void***)kb;
    if (!VirtualProtect(v + 9, 2 * sizeof(void*), PAGE_READWRITE, &old)) return;
    oState = (decltype(oState))v[9]; oData = (decltype(oData))v[10];
    InterlockedExchangePointer(v + 9, (void*)hState); InterlockedExchangePointer(v + 10, (void*)hData);
    VirtualProtect(v + 9, 2 * sizeof(void*), old, &old);
}
static DWORD WINAPI Start(void*) {
    FindSwapTable();
    WaitForSingleObject(g_merged, INFINITE);  // the game's code runs by then, so it is decrypted
    for (int i = 0; i < 60 && !g_runScript; i++) { FindEngine(); if (!g_runScript) Sleep(500); }
    LoadPlugins();
    HookKeyboard();
    return 0;
}

static bool KnownExe() {
    auto base = (BYTE*)GetModuleHandleW(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    bool known = base == (BYTE*)0x400000 && nt->FileHeader.TimeDateStamp == 1327407029 && nt->OptionalHeader.SizeOfImage == 0xBD2000;
    Log("DragonAge2.exe: stamp %lu, size %lx, %s%s", nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage, known ? "version 1.04" : "UNKNOWN VERSION: the framework stays off, no mod in Mods is loaded",
        nt->FileHeader.Characteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE ? ", with the 4 GB patch" : "");
    return known;
}
BOOL WINAPI DllMain(HMODULE h, DWORD why, void*) {
    if (why == DLL_PROCESS_DETACH && g_hooked) {
        for (HANDLE f : g_held) CloseHandle(f);
        RemoveDirectoryW(g_cache.c_str());
    }
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(h);
    GetModuleFileNameW(h, g_bin, MAX_PATH); *wcsrchr(g_bin, L'\\') = 0;
    InitializeCriticalSection(&g_logLock);
    wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH);
    const wchar_t* exe = wcsrchr(p, L'\\');
    if (!exe || _wcsicmp(exe + 1, L"DragonAge2.exe")) return TRUE;  // the config tool sits in the same folder: only pass the calls on
    InitializeCriticalSection(&g_vfsLock); InitializeCriticalSection(&g_apiLock);
    g_game = g_bin; g_game.resize(g_game.find_last_of(L'\\'));
    std::wstring mods = g_game + L"\\Mods";
    CreateDirectoryW(mods.c_str(), nullptr);
    std::wstring place = Writable(mods);
    g_cache = place + L"\\_cache";
    if (place != mods) g_logShown = "%TEMP%\\DA2ModFramework\\DA2ModFramework.log";
    g_log = _wfsopen((place + L"\\DA2ModFramework.log").c_str(), L"w", _SH_DENYWR);
    Log("DA2 Mod Framework " MF_VERSION);
    if (place != mods) Log("the Mods folder is write-protected: this log and the merged files are in %s", Utf8(place).c_str());
    if (!KnownExe()) return TRUE;
    FindLanguage(); ClearCache();
    g_merged = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_hooked = HookFiles();
    if (!g_hooked) return TRUE;
    if (HANDLE t = CreateThread(nullptr, 0, Start, nullptr, 0, nullptr)) CloseHandle(t);
    return TRUE;
}
