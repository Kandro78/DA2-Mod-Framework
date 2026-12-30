// Test only: a native mod that uses every function of da2mf.h and reports in the log.
#include <windows.h>
#include <cstdio>
#include "../../src/da2mf.h"
static const DA2MF_Api* a;
static DWORD g_thread; static int g_ticks;
static void Say(const char* f, long x, long y = 0, const char* s = "") { char b[300]; sprintf_s(b, f, x, y, s); a->Log(b); }
static void __cdecl Tick(void*) {
    static bool loaded;
    if (!g_ticks++) { g_thread = GetCurrentThreadId(); Say("first tick, game loaded %ld", a->GameLoaded()); }
    if (!loaded && a->GameLoaded()) {
        loaded = true;
        wchar_t w[200] = L""; char s[600] = "";
        int n = a->GetText(379934, w, 200); WideCharToMultiByte(CP_UTF8, 0, w, -1, s, sizeof s, nullptr, nullptr); Say("text 379934 (%ld): %.0ld%s", n, 0, s);
        n = a->GetText(6204316, w, 200); WideCharToMultiByte(CP_UTF8, 0, w, -1, s, sizeof s, nullptr, nullptr); Say("text 6204316 (%ld): %.0ld%s", n, 0, s);
        Say("unknown text %ld, script name with a space %ld", a->GetText(4000000000u, w, 200), a->RunScript("a b", ""));
        Say("script run %ld", a->RunScript("mft_check", ""));
    }
}
static void __cdecl Crash(void*) { static int n; if (++n == 50) *(volatile int*)4 = 1; }
static void __cdecl Heard(const char* text, void* user) { char b[600]; sprintf_s(b, "heard (same thread %d, user %d): %.500s", GetCurrentThreadId() == g_thread, *(int*)user, text); a->Log(b);
    if (!strncmp(text, "name", 4)) Say("script from a message %ld", a->RunScript("mft_nested", "")); }
static void __cdecl Wave(void*) { a->Log("key pressed"); }
DA2MF_EXPORT int DA2MF_Load(const DA2MF_Api* api, const wchar_t*) {
    static int seven = 7;
    a = api;
    if (api->version < DA2MF_VERSION) return 0;
    Say("script lines %ld, key %ld", api->OnScript("mftest", Heard, &seven), api->OnKey("wave", Wave, nullptr));
    Say("key nobody has %ld, off the main thread RunScript %ld", api->OnKey("nope", Wave, nullptr), api->RunScript("mft_check", ""));
    api->OnKey("wave", [](void*) { RaiseException(0xE0000001, 0, 0, nullptr); }, nullptr);
    api->OnTick(Crash, nullptr);
    return api->OnTick(Tick, nullptr);
}
