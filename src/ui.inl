// The mod list on the screen: read-only, no mouse, takes nothing from the game. Shown and hidden with the key "Show Mod List";
// Page Up and Page Down scroll. The hook in Present goes in when the list is opened for the first time, so whoever never opens
// it has no drawing hook at all.
static volatile bool g_show;
static volatile LONG g_scroll;
static ID3D11Device* g_dev;
static ID3D11DeviceContext* g_ctx;
static void** g_swapTable;
static char g_keyName[64] = "F6";
static HRESULT(__stdcall* oPresent)(IDXGISwapChain*, UINT, UINT);

// The table that all swap chains share, from a throwaway one. Early, before other mods hook it: Steam's overlay takes whatever
// stands in it for the original each time a swap chain is made (from DA2 Wave Overhaul, FindSwapTable).
static void FindSwapTable() {
    DXGI_SWAP_CHAIN_DESC d = {}; d.BufferCount = 1; d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.BufferDesc.Width = d.BufferDesc.Height = 8;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.SampleDesc.Count = 1; d.Windowed = TRUE;
    d.OutputWindow = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 8, 8, nullptr, nullptr, nullptr, nullptr);
    IDXGISwapChain* sc = nullptr; ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr; HRESULT hr = E_FAIL;
    HMODULE dll = LoadLibraryW(L"d3d11.dll");
    auto make = dll ? (PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN)GetProcAddress(dll, "D3D11CreateDeviceAndSwapChain") : nullptr;
    for (auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
        if (make && FAILED(hr)) hr = make(nullptr, type, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, &sc, &dev, nullptr, &ctx);
    if (FAILED(hr)) Log("no D3D11 test device (%08lx): the mod list cannot be shown", hr);
    else { g_swapTable = *(void***)sc; sc->Release(); ctx->Release(); dev->Release(); }
    DestroyWindow(d.OutputWindow);
}

static bool StartImGui(IDXGISwapChain* sc) {
    static bool tried;
    if (tried) return g_ctx != nullptr;
    tried = true;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&g_dev))) { Log("no D3D11 device: the mod list cannot be shown"); return false; }
    g_dev->GetImmediateContext(&g_ctx);
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr; io.LogFilename = nullptr;
    char p[MAX_PATH]; GetWindowsDirectoryA(p, MAX_PATH); strcat_s(p, "\\Fonts\\segoeui.ttf");
    if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES || !io.Fonts->AddFontFromFileTTF(p, 20.0f)) io.Fonts->AddFontDefault();
    ImGuiStyle& s = ImGui::GetStyle(); auto rgb = [](int r, int g, int b, float a) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a); };
    s.WindowPadding = ImVec2(20, 16); s.ItemSpacing = ImVec2(10, 6); s.WindowBorderSize = 1; s.CellPadding = ImVec2(8, 3); s.ScrollbarRounding = 0;
    s.Colors[ImGuiCol_WindowBg] = rgb(12, 12, 13, 0.93f); s.Colors[ImGuiCol_Border] = rgb(120, 32, 26, 0.9f); s.Colors[ImGuiCol_Separator] = rgb(120, 32, 26, 0.7f);
    s.Colors[ImGuiCol_Text] = rgb(226, 220, 208, 1); s.Colors[ImGuiCol_TextDisabled] = rgb(168, 162, 152, 1); s.Colors[ImGuiCol_ScrollbarGrab] = rgb(110, 32, 25, 1);
    return ImGui_ImplDX11_Init(g_dev, g_ctx);
}
static void ModList() {
    const ImVec4 red(1.0f, 0.50f, 0.42f, 1), gold(0.93f, 0.76f, 0.44f, 1);
    ImGuiIO& io = ImGui::GetIO();
    float k = ImGui::GetStyle().FontScaleMain, w = (std::min)(720 * k, io.DisplaySize.x - 32);
    ImGui::SetNextWindowPos(ImVec2(16, 16)); ImGui::SetNextWindowSize(ImVec2(w, 0));
    ImGui::Begin("##mf", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings);
    int on = 0; for (auto& m : g_merger.mods) on += m.enabled;
    ImGui::TextColored(gold, "%s %s", T(tTitle), MF_VERSION);
    ImGui::SameLine(); ImGui::Text(T(tMods), on);
    ImGui::Separator();
    if (g_merger.mods.empty()) ImGui::TextDisabled("%s", T(tNone));
    float row = ImGui::GetTextLineHeight() + 6, room = io.DisplaySize.y - 32 - 250 * k;
    int n = (int)g_merger.mods.size(), fit = (std::max)(3, (int)(room / row));
    if (n && ImGui::BeginTable("mods", 3, ImGuiTableFlags_ScrollY, ImVec2(0, row * (std::min)(n, fit) + 4))) {
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 3); ImGui::TableSetupColumn("version", ImGuiTableColumnFlags_WidthStretch, 1); ImGui::TableSetupColumn("author", ImGuiTableColumnFlags_WidthStretch, 1.6f);
        if (LONG by = InterlockedExchange(&g_scroll, 0)) ImGui::SetScrollY(ImGui::GetScrollY() + by * row * (fit - 1));
        for (auto& m : g_merger.mods) {
            ImGui::TableNextRow(); ImGui::TableNextColumn();
            if (m.problems) ImGui::TextColored(red, "! %s", m.name.c_str()); else if (m.enabled) ImGui::TextUnformatted(m.name.c_str()); else ImGui::TextDisabled("%s", m.name.c_str());
            ImGui::TableNextColumn(); ImGui::TextDisabled("%s", m.enabled ? m.version.c_str() : T(tOff));
            ImGui::TableNextColumn(); ImGui::TextDisabled("%s", m.author.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::Separator();
    ImGui::PushTextWrapPos();
    ImGui::Text(T(tMerged), g_merger.strings, g_merger.cells, g_merger.hooks, g_merger.edits);
    if (g_merger.conflicts) ImGui::TextColored(gold, T(tConflicts), g_merger.conflicts);
    if (g_merger.errors) ImGui::TextColored(red, T(tProblems), g_merger.errors);
    ImGui::TextDisabled(T(tLog), g_logShown);
    ImGui::TextDisabled(T(tClose), g_keyName);
    ImGui::PopTextWrapPos();
    ImGui::End();
}
static void DrawList(IDXGISwapChain* sc) {
    if (!StartImGui(sc)) return;
    ID3D11Texture2D* back = nullptr; ID3D11RenderTargetView *ours = nullptr, *rtv = nullptr; ID3D11DepthStencilView* dsv = nullptr;
    if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back))) return;
    D3D11_TEXTURE2D_DESC d; back->GetDesc(&d);
    g_dev->CreateRenderTargetView(back, nullptr, &ours); back->Release();  // made for this frame, so nothing holds the buffers when the game resizes them
    if (!ours) return;
    ImGuiIO& io = ImGui::GetIO(); io.DisplaySize = ImVec2((float)d.Width, (float)d.Height); io.DeltaTime = 1 / 60.0f;
    ImGui::GetStyle().FontScaleMain = (std::max)(0.8f, d.Height / 1080.0f);
    ImGui_ImplDX11_NewFrame(); ImGui::NewFrame(); ModList(); ImGui::Render();
    g_ctx->OMGetRenderTargets(1, &rtv, &dsv); g_ctx->OMSetRenderTargets(1, &ours, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_ctx->OMSetRenderTargets(1, &rtv, dsv); ours->Release();
    if (rtv) rtv->Release();
    if (dsv) dsv->Release();
}
static HRESULT __stdcall hPresent(IDXGISwapChain* sc, UINT sync, UINT flags) {
    // The game made a new swap chain and Steam's overlay took this hook for the original: overlay -> we -> overlay -> ...
    // The second time in, leave through Present1.
    static int depth;
    if (depth) {
        IDXGISwapChain1* s1 = nullptr; DXGI_PRESENT_PARAMETERS pp = {};
        if (FAILED(sc->QueryInterface(__uuidof(IDXGISwapChain1), (void**)&s1))) return S_OK;
        HRESULT hr = s1->Present1(sync, flags, &pp); s1->Release(); return hr;
    }
    if (g_show && !(flags & DXGI_PRESENT_TEST)) DrawList(sc);
#ifdef MF_SELFTEST
    TestFrame(sc);
#endif
    ++depth; HRESULT hr = oPresent(sc, sync, flags); --depth;
    return hr;
}
static void ToggleList() {  // game thread
    DWORD old;
    if (!g_swapTable) return;
    if (!oPresent && VirtualProtect(g_swapTable + 8, sizeof(void*), PAGE_READWRITE, &old)) {
        oPresent = (decltype(oPresent))g_swapTable[8];
        InterlockedExchangePointer(g_swapTable + 8, (void*)hPresent);
        VirtualProtect(g_swapTable + 8, sizeof(void*), old, &old);
    }
    g_show = !g_show;
    Log("mod list %s", g_show ? "shown" : "hidden");
}
