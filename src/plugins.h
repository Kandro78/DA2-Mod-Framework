// Native mods: Mods\<Mod>\*.dll, see da2mf.h. A fault in one of their callbacks switches that callback off and goes in the log.
#pragma once
struct Call { DA2MF_Tick tick; DA2MF_Message message; void* user; int mod; std::string tag; bool dead; };
static std::vector<Call> g_ticks, g_messages;
static std::map<HMODULE, int> g_plugins;  // module -> mod
static CRITICAL_SECTION g_apiLock;        // guards the lists above and g_keys' calls: plugins register from their own threads
static DWORD g_gameThread;
struct ApiLock { ApiLock() { EnterCriticalSection(&g_apiLock); } ~ApiLock() { LeaveCriticalSection(&g_apiLock); } };

static thread_local int t_mod = -1;  // whose code is running
struct Running { int before = t_mod; Running(int mod) { t_mod = mod; } ~Running() { t_mod = before; } };
// The mod a call comes from, -1 if unknown. A call that ends a function is compiled as a jump, so the address can be ours: then t_mod.
static int Caller(void* ret) {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)ret, &m);
    ApiLock l;
    auto p = g_plugins.find(m);
    return p == g_plugins.end() ? t_mod : p->second;
}
static std::string ModName(int mod) { return mod < 0 ? "?" : Utf8(g_merger.mods[mod].id); }

static bool Guarded(DA2MF_Tick f, void* user) { __try { f(user); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool Guarded(DA2MF_Message f, const char* text, void* user) { __try { f(text, user); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static int Guarded(DA2MF_LoadFn f, const DA2MF_Api* api, const wchar_t* dir) { __try { return f(api, dir); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; } }

static void __cdecl ApiLog(const char* text) { Log("[%s] %.1500s", ModName(Caller(_ReturnAddress())).c_str(), text ? text : ""); }
static int __cdecl ApiOnTick(DA2MF_Tick f, void* user) {
    int m = Caller(_ReturnAddress());
    if (!f) return 0;
    ApiLock l;
    g_ticks.push_back({f, nullptr, user, m, "", false});
    return 1;
}
static bool RunLine(const wchar_t* line) { const wchar_t* r = g_runScript(line); return r && !wcscmp(r, L"Success"); }
// The main menu is a module too, but the game refuses every script there: ask with an empty one, twice a second at most
static int __cdecl ApiGameLoaded() {
    static DWORD asked; static bool yes;
    if (!g_runScript || !ModuleLoaded()) return yes = false;
    DWORD now = GetTickCount();
    if (GetCurrentThreadId() == g_gameThread && now - asked >= 500) { asked = now; yes = RunLine(L"mf_ready"); }
    return yes;
}
static int __cdecl ApiRunScript(const char* name, const char* args) {
    if (!name || !g_runScript || GetCurrentThreadId() != g_gameThread || !ModuleLoaded()) return 0;
    std::wstring line = Wide(name);
    if (line.empty() || line.find_first_of(L" \t") != line.npos) return 0;
    if (args && *args) line += L" " + Wide(args);
    return RunLine(line.c_str());
}
static int __cdecl ApiOnScript(const char* tag, DA2MF_Message f, void* user) {
    int m = Caller(_ReturnAddress());
    if (!tag || !*tag || !f || !g_scriptLines) return 0;
    ApiLock l;
    g_messages.push_back({nullptr, f, user, m, tag, false});
    return 1;
}
static int __cdecl ApiOnKey(const char* id, DA2MF_Tick f, void* user) {
    int m = Caller(_ReturnAddress());
    if (!id || !f || !g_keysOn) return 0;
    ApiLock l;
    for (size_t i = 0; i < g_keys.size(); i++) if (g_merger.keys[i].mod == m && g_merger.keys[i].id == id) { g_keys[i].calls.push_back({f, user}); return 1; }
    return 0;
}
// The tables as the game reads them: a full table in an override folder hides the game's own one and its _p patch
static int __cdecl ApiGetText(uint32_t strref, wchar_t* text, int size) {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    static Texts all;
    InitOnceExecuteOnce(&once, [](PINIT_ONCE, PVOID, PVOID*) -> BOOL {
        Own own;
        Bytes b;
        auto load = [&](const std::wstring& path) { return ReadShared(path, b) && TlkRead(b, all); };
        std::wstring loc = g_locale;
        WIN32_FIND_DATAW d;
        HANDLE h = FindFirstFileW((g_game + L"\\addins\\*").c_str(), &d);
        if (h != INVALID_HANDLE_VALUE) {
            do if (d.cFileName[0] != L'.') { std::wstring a = g_game + L"\\addins\\" + d.cFileName; load(a + L"\\core\\data\\talktables\\" + d.cFileName + L"_c_" + loc + L".tlk"); load(a + L"\\module\\data\\talktables\\" + d.cFileName + L"_" + loc + L".tlk"); }
            while (FindNextFileW(h, &d));
            FindClose(h);
        }
        for (int c = 0; c < 2; c++) {
            std::wstring dir = g_game + (c ? L"\\packages\\core" : L"\\modules\\campaign_base"), name = (c ? L"core_" : L"campaign_base_") + loc;
            auto ours = g_served.find(name + L".tlk");
            const Loose* loose = g_merger.Winner(name + L".tlk");
            if (ours != g_served.end() ? load(ours->second) : loose && load(loose->path)) continue;
            load(dir + L"\\data\\talktables\\" + name + L".tlk");
            load(dir + L"\\patch\\" + name + L"_p.tlk");
        }
        return TRUE;
    }, nullptr, nullptr);
    auto t = all.find(strref);
    if (t == all.end()) return 0;
    if (text && size > 0) wcsncpy_s(text, size, t->second.c_str(), _TRUNCATE);
    return (int)t->second.size();
}
static const DA2MF_Api g_api = {DA2MF_VERSION, ApiLog, ApiOnTick, ApiGameLoaded, ApiRunScript, ApiOnScript, ApiGetText, ApiOnKey};

static void LoadPlugins() {
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, nullptr);  // no Windows message box behind the game; the log has the reason
    for (size_t i = 0; i < g_merger.mods.size(); i++) if (g_merger.mods[i].enabled) for (auto& path : g_merger.mods[i].dlls) {
        std::string name = ModName((int)i) + "\\" + Utf8(path.substr(path.find_last_of(L'\\') + 1));
        HMODULE m = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!m) { Log("ERROR PLUGIN %s: Windows cannot load it (error %lu%s)", name.c_str(), GetLastError(), GetLastError() == ERROR_BAD_EXE_FORMAT ? ", it must be a 32-bit DLL" : ""); g_merger.errors++; continue; }
        auto load = (DA2MF_LoadFn)GetProcAddress(m, "DA2MF_Load");
        if (!load) { FreeLibrary(m); continue; }  // a library that another one uses
        { ApiLock l; g_plugins[m] = (int)i; }
        auto calls = [&] { ApiLock l; size_t n = g_ticks.size() + g_messages.size(); for (auto& k : g_keys) n += k.calls.size(); return n; };
        size_t before = calls();
        int ok;
        { Running r((int)i); ok = Guarded(load, &g_api, g_merger.mods[i].dir.c_str()); }
        if (!ok && calls() != before) ok = 1;  // it left callbacks: unloading it now would crash the game
        Log("%sPLUGIN %s: %s", ok < 0 ? "ERROR " : "", name.c_str(), ok > 0 ? "loaded" : ok ? "crashed in DA2MF_Load" : "asked to be unloaded");
        if (ok < 0) g_merger.errors++;  // stays in memory: it may have left callbacks
        if (!ok) { ApiLock l; g_plugins.erase(m); FreeLibrary(m); }
    }
}
static void RunTicks() {  // game thread
    std::vector<Call> now;
    { ApiLock l; now = g_ticks; }
    for (size_t i = 0; i < now.size(); i++) if (!now[i].dead) {
        Running r(now[i].mod);
        if (Guarded(now[i].tick, now[i].user)) continue;
        ApiLock l; g_ticks[i].dead = true; InterlockedIncrement(&g_callbackErrors);
        Log("ERROR PLUGIN %s: its tick crashed and is switched off", ModName(now[i].mod).c_str());
    }
}
static void ScriptLine(const std::string& s) {  // "@tag text" from PrintToLog
    if (g_gameThread && GetCurrentThreadId() != g_gameThread) return;  // scripts run on the game thread; never call a mod from another one
    std::string tag = s.substr(1, s.find(' ') - 1), rest = s.find(' ') == s.npos ? "" : s.substr(s.find(' ') + 1);
    bool heard = false;
    std::vector<Call> now;
    { ApiLock l; now = g_messages; }
    for (size_t i = 0; i < now.size(); i++) if (!_stricmp(now[i].tag.c_str(), tag.c_str())) {
        heard = true;
        Running r(now[i].mod);
        if (!now[i].dead && !Guarded(now[i].message, rest.c_str(), now[i].user)) { ApiLock l; g_messages[i].dead = true; InterlockedIncrement(&g_callbackErrors); Log("ERROR PLUGIN %s: its script callback crashed and is switched off", ModName(now[i].mod).c_str()); }
    }
    // for a mod without a DLL the log itself is the use of it; each line once, some events come by the thousand
    static std::set<std::string> seen;
    if (!heard && seen.size() < 500 && seen.insert(s).second) Log("[script %s] %s", tag.c_str(), rest.c_str());
}
