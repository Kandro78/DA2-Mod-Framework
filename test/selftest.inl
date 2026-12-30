// Test build only (MF_SELFTEST). Once the save is loaded: the merged values as the game sees them, a key of a mod, the list in
// all seven languages, the Key Bindings screen. Pictures and lines go beside the DLL and into the log; "MFTEST" marks them.
static int g_testKey = -1;
static char g_shot[40];
static bool TestKey(size_t i) { if ((int)i != g_testKey) return false; g_testKey = -1; return true; }
static void Press(const char* action) { for (size_t i = 0; i < g_keys.size(); i++) if (g_merger.keys[i].action == action && g_keys[i].entry) { g_testKey = (int)i; return; } Log("MFTEST FAIL no key %s", action); }
static void KbMsg(const char* text) { static BYTE movie[0x100]; ((void(__cdecl*)(void*, const char*))0x775880)(movie, text); }  // what a button in the game's menus sends

static void TestFrame(IDXGISwapChain* sc) {
    if (!*g_shot) return;
    ID3D11Texture2D *back = nullptr, *st = nullptr; ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr;
    D3D11_MAPPED_SUBRESOURCE m; D3D11_TEXTURE2D_DESC d;
    if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back))) return;
    back->GetDevice(&dev); dev->GetImmediateContext(&ctx); back->GetDesc(&d);
    bool swap = d.Format == DXGI_FORMAT_R8G8B8A8_UNORM || d.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
    if (d.SampleDesc.Count == 1 && SUCCEEDED(dev->CreateTexture2D(&d, nullptr, &st))) {
        ctx->CopyResource(st, back);
        if (SUCCEEDED(ctx->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
            wchar_t p[MAX_PATH]; swprintf_s(p, L"%ls\\MFTEST_%hs.bmp", g_bin, g_shot);
            UINT w = d.Width, h = d.Height;
            BITMAPFILEHEADER fh = {0x4D42, 54 + w * h * 4, 0, 0, 54}; BITMAPINFOHEADER ih = {sizeof ih, (LONG)w, -(LONG)h, 1, 32, BI_RGB, w * h * 4};
            std::vector<DWORD> px(w * h);
            for (UINT y = 0; y < h; y++) for (UINT x = 0; x < w; x++) { DWORD c = ((DWORD*)((BYTE*)m.pData + y * m.RowPitch))[x]; px[y * w + x] = 0xFF000000 | (swap ? (c & 0xFF00) | (c & 0xFF) << 16 | (c >> 16 & 0xFF) : c); }
            if (FILE* f = _wfsopen(p, L"wb", _SH_DENYNO)) { fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f); fwrite(px.data(), 4, px.size(), f); fclose(f); Log("MFTEST shot %s", g_shot); }
            ctx->Unmap(st, 0);
        }
        st->Release();
    }
    ctx->Release(); dev->Release(); back->Release();
    *g_shot = 0;
}
// Which engine function runs PrintToLog: single-steps the game thread through a script that calls it seven times and writes every
// call made in the game's code to MFTRACE.txt. Windows and the C runtime are skipped (a breakpoint waits at the return address).
struct Hop { DWORD from, to, ecx, a1, a2, sp; };
static std::vector<Hop> g_hops; static DWORD g_prev, g_steps; static bool g_tracing, g_inside; static HMODULE g_us;
static bool InGame(DWORD a) { return a >= 0x401000 && a < 0xBD6000; }
static LONG CALLBACK OnStep(EXCEPTION_POINTERS* e) {
    DWORD code = e->ExceptionRecord->ExceptionCode; CONTEXT* c = e->ContextRecord;
    if (!g_tracing || GetCurrentThreadId() != g_gameThread || (code != EXCEPTION_SINGLE_STEP && code != 0x4000001E)) return EXCEPTION_CONTINUE_SEARCH;
    DWORD* sp = (DWORD*)c->Esp;
    c->ContextFlags |= CONTEXT_DEBUG_REGISTERS; c->Dr7 = 0; c->Dr6 = 0; c->EFlags |= 0x100;
    if (InGame(c->Eip)) {
        g_inside = true;
        if (g_prev) { BYTE* b = (BYTE*)g_prev; if ((*b == 0xE8 || *b == 0xFF && (b[1] >> 3 & 7) == 2) && g_hops.size() < g_hops.capacity()) g_hops.push_back({g_prev, c->Eip, c->Ecx, sp[1], sp[2], c->Esp}); }
        g_prev = c->Eip;
        if (++g_steps > 6000000) { c->EFlags &= ~0x100; g_tracing = false; }
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    g_prev = 0;
    if (!g_inside) return EXCEPTION_CONTINUE_EXECUTION;  // still on the way from here into the game
    HMODULE m = nullptr; MEMORY_BASIC_INFORMATION i;
    if (VirtualQuery((void*)c->Eip, &i, sizeof i)) m = (HMODULE)i.AllocationBase;
    c->EFlags &= ~0x100;
    if (m == g_us) { g_tracing = false; return EXCEPTION_CONTINUE_EXECUTION; }  // back
    c->Dr0 = sp[0]; c->Dr7 = 1;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static bool Mark(DWORD p, int depth) {  // text "@mftrace" at p, or an engine string or a pointer that leads there
    __try {
        if (!p || p < 0x10000) return false;
        if (!memcmp((void*)p, L"@mftrace", 16) || !memcmp((void*)p, "@mftrace", 8)) return true;
        return depth && (Mark(*(DWORD*)p, depth - 1) || Mark(p + 4, depth - 1));
    } __except (1) { return false; }
}
static void Trace() {
    wchar_t p[MAX_PATH]; MEMORY_BASIC_INFORMATION i; VirtualQuery((void*)&Trace, &i, sizeof i); g_us = (HMODULE)i.AllocationBase;
    ApiRunScript("mft_trace", "");  // loads it
    g_hops.reserve(400000);
    void* h = AddVectoredExceptionHandler(1, OnStep);
    DWORD t = GetTickCount(); g_tracing = true; g_prev = 0;
    __asm { pushfd }
    __asm { or dword ptr [esp], 100h }
    __asm { popfd }
    g_runScript(L"mft_trace");
    g_tracing = false; RemoveVectoredExceptionHandler(h);
    swprintf_s(p, L"%ls\\MFTRACE.txt", g_bin);
    std::map<std::pair<DWORD, DWORD>, int> n; for (auto& x : g_hops) n[{x.from, x.to}]++;
    if (FILE* f = _wfsopen(p, L"w", _SH_DENYNO)) {
        for (auto& x : g_hops) fprintf(f, "%08lx %08lx n%d %s ecx %08lx%s a1 %08lx%s a2 %08lx%s sp %08lx\n", x.from, x.to, n[{x.from, x.to}], *(BYTE*)x.from == 0xFF ? "IND" : "dir", x.ecx, Mark(x.ecx, 2) ? "*" : "", x.a1, Mark(x.a1, 2) ? "*" : "", x.a2, Mark(x.a2, 2) ? "*" : "", x.sp);
        fclose(f);
    }
    Log("MFTEST trace: %lu steps, %d calls, %lu ms", g_steps, (int)g_hops.size(), GetTickCount() - t);
}
struct Step { DWORD wait; void (*act)(); const char* shot; };
static const Step kSteps[] = {
    {8000, [] { ApiRunScript("mft_check", ""); }, nullptr},
    {2000, Trace, nullptr},
    {1000, [] { Press("MF_ShowModList"); }, "list_en"},
    {700, [] { g_lang = 1; }, "list_de"}, {700, [] { g_lang = 2; }, "list_fr"}, {700, [] { g_lang = 3; }, "list_es"},
    {700, [] { g_lang = 4; }, "list_it"}, {700, [] { g_lang = 5; }, "list_pl"}, {700, [] { g_lang = 6; }, "list_ru"},
    {700, [] { g_lang = 0; Press("MF_ShowModList"); }, "list_closed"},
    {700, [] { Press("MF_ZPlugin_wave"); }, nullptr},
    {500, [] { KbMsg("GameModeController.ToggleFullScreenGUIMessage Options"); }, nullptr},
    {3000, [] { KbMsg("GameModeController.InvokeCallbackMessage OptionsMenu SceneManager.PlayScene KeyMapping"); }, nullptr},
    {3000, [] { KbMsg("GameModeController.InvokeCallbackMessage OptionsMenu _root.KeyMapping_grp_mc.KeyBindings_mc.SetScrollPercentage 1"); }, "keys"},
    {2500, [] {
        Log("MFTEST list %s, errors %d", g_show ? "open" : "closed", g_merger.errors);
        Log("MFTEST done");
        wchar_t p[MAX_PATH]; swprintf_s(p, L"%ls\\DA2TestDone.txt", g_bin); if (FILE* f = _wfsopen(p, L"w", _SH_DENYNO)) fclose(f); }, nullptr},
};
static void TestTick() {
    static size_t at; static DWORD since, shotAt; static const char* shot;
    DWORD now = GetTickCount();
    if (shot && now >= shotAt) { strcpy_s(g_shot, shot); shot = nullptr; }  // the act shows a few frames later
    if (at >= _countof(kSteps) || !ApiGameLoaded()) { since = 0; return; }
    if (!since) since = now;
    if (now - since < kSteps[at].wait || *g_shot || shot) return;
    kSteps[at].act();
    if (kSteps[at].shot) { shot = kSteps[at].shot; shotAt = now + (kSteps[at].wait > 2000 ? 2000 : 300); }
    since = now; at++;
}
