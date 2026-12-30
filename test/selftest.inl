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
struct Step { DWORD wait; void (*act)(); const char* shot; };
static const Step kSteps[] = {
    {8000, [] { ApiRunScript("mft_check", ""); ApiRunScript("mft_pack", ""); }, nullptr},
    {1000, [] { Press("MF_ShowModList"); }, "list_en"},
    {700, [] { g_lang = 1; }, "list_de"}, {700, [] { g_lang = 2; }, "list_fr"}, {700, [] { g_lang = 3; }, "list_es"},
    {700, [] { g_lang = 4; }, "list_it"}, {700, [] { g_lang = 5; }, "list_pl"}, {700, [] { g_lang = 6; }, "list_ru"},
    {700, [] { g_lang = 0; Press("MF_ShowModList"); }, "list_closed"},
    {700, [] { Press("MF_ZPlugin_wave"); }, nullptr},
    {500, [] { KbMsg("GameModeController.ToggleFullScreenGUIMessage Options"); }, nullptr},
    {3000, [] { KbMsg("GameModeController.InvokeCallbackMessage OptionsMenu SceneManager.PlayScene KeyMapping"); }, nullptr},
    {3000, [] { KbMsg("GameModeController.InvokeCallbackMessage OptionsMenu _root.KeyMapping_grp_mc.KeyBindings_mc.SetScrollPercentage 1"); }, "keys"},
    {2500, [] {
        Log("MFTEST log at %s", g_logShown);
        Log("MFTEST key name '%s'", g_keyName);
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
