// Keys of mods in the game's own Key Bindings screen. Each is an action registered with the engine, so remapping, conflicts,
// Restore Defaults and KeyBindings.ini are the game's own code (found for the DA2
// Cheat Menu). The Cheat Menu and DA2Lib check and change the start of these functions, so we leave the functions alone and
// change the calls to them: whatever stands there is called as before.
#pragma once
// shortcut: addresses of the one known exe (1.04, no ASLR), each checked before use; another build gets no key rows
typedef void(__thiscall* KbDtor)(void* self);
typedef bool(__thiscall* KbAccepts)(void* entry, const DWORD* code);
static BYTE* (__cdecl* const kbGetMgr)() = (BYTE * (__cdecl*)())0x7AC9C0;
static void(__thiscall* const kbAddMapping)(void* mgr, void* label, void* desc, int, int) = (void(__thiscall*)(void*, void*, void*, int, int))0x79AB80;
static void*(__thiscall* const kbWstrCtor)(void* self, const wchar_t* s) = (void* (__thiscall*)(void*, const wchar_t*))0x8E16B0;
static void*(__thiscall* const kbLocCtor)(void* self, DWORD strref) = (void* (__thiscall*)(void*, DWORD))0x90EB70;
static void(__thiscall* const kbSetKey)(void* entry, const DWORD* code, int slot) = (void(__thiscall*)(void*, const DWORD*, int))0x7AA480;
static const KbDtor kbWstrDtor = (KbDtor)0x8D9740, kbLocDtor = (KbDtor)0x790C30;
static void(__cdecl* const kbDefaults)() = (void(__cdecl*)())0x6496D0;  // clears every key, sets the defaults: at startup and for Restore Defaults
static void(__cdecl* const kbLoad)() = (void(__cdecl*)())0x60D040;      // reads KeyBindings.ini: at startup and for Cancel
static const KbAccepts kbAccepts = (KbAccepts)0x7AA250;                 // whether an action takes a key

struct KeyState { BYTE* entry; bool down; std::vector<std::pair<DA2MF_Tick, void*>> calls; };
static std::vector<KeyState> g_keys;  // beside g_merger.keys
static bool g_keysOn;                 // the call sites are changed

// The engine's std::wstring: text at +4 (inline below capacity 8), capacity +0x18
static const wchar_t* KbText(const BYTE* s) { return *(DWORD*)(s + 0x18) < 8 ? (const wchar_t*)(s + 4) : *(const wchar_t**)(s + 4); }
static DWORD& KbKey(const KeyState& k, int slot) { return *(DWORD*)(k.entry + 0x148 + 4 * slot); }
static std::wstring KeyLabel(const Key& k) {
    const Json& l = k.label;
    if (k.mod < 0) return Wide(T(tKey));
    std::string s = l.kind == Json::String ? l.str : l[Utf8(g_locale).c_str()] ? l[Utf8(g_locale).c_str()].str : l["en-us"].str;
    return Wide(s.empty() ? k.id : s).substr(0, 100);
}
// The default, but never a key that a game action or another mod has
static void KbSetDefault(size_t i) {
    BYTE* mgr = kbGetMgr();
    DWORD code = g_merger.keys[i].code, none = 0;
    for (auto e = *(BYTE***)(mgr + 0x12C); code && e < *(BYTE***)(mgr + 0x130); e++)
        if (*e != g_keys[i].entry && (*(DWORD*)(*e + 0x148) == code || *(DWORD*)(*e + 0x14C) == code)) { Log("KEY %s: its default key is taken, it starts without one", g_merger.keys[i].action.c_str()); code = 0; }
    kbSetKey(g_keys[i].entry, &code, 0);
    kbSetKey(g_keys[i].entry, &none, 1);
}
static void KbRegister(size_t i) {
    BYTE* mgr = kbGetMgr();
    BYTE label[0x20], text[0x20], loc[0x40];  // wstring is 0x1C bytes; LocString: the vanilla call reserves less than 0x40
    std::wstring action = Wide(g_merger.keys[i].action);
    kbWstrCtor(label, action.c_str());
    kbAddMapping(mgr, label, kbLocCtor(loc, 0x5B249), 0, 0);  // does nothing when it exists
    kbLocDtor(loc);
    kbWstrDtor(label);
    BYTE **first = *(BYTE***)(mgr + 0x12C), **end = *(BYTE***)(mgr + 0x130);
    for (auto e = first; e < end; e++) {
        if (action != KbText(*e + 0x154)) continue;
        BYTE* entry = g_keys[i].entry = *e;
        // first in the list: KeyBindings.ini is applied in list order and a later action takes a shared key, so an old line of
        // ours can never take a key from a game action
        memmove(first + 1, first, (BYTE*)e - (BYTE*)first);
        *first = entry;
        kbWstrCtor(text, KeyLabel(g_merger.keys[i]).c_str());
        BYTE* smart = entry + 0xA0;
        (*(void(__thiscall***)(void*, void*))smart)[0x58 / 4](smart, text);
        kbWstrDtor(text);
        return;
    }
    Log("KEY %s: the engine did not take the action", g_merger.keys[i].action.c_str());
}
static void __cdecl OurDefaults() {
    for (size_t i = 0; i < g_keys.size(); i++) KbRegister(i);
    kbDefaults();
    for (size_t i = 0; i < g_keys.size(); i++) if (g_keys[i].entry) KbSetDefault(i);
}
static void __cdecl OurLoad() {
    for (auto& k : g_keys) if (k.entry) *(DWORD*)(k.entry + 0x170) = 3;  // the loader leaves bit 0/1 for a line that is not in the file
    kbLoad();
    for (size_t i = 0; i < g_keys.size(); i++) if (g_keys[i].entry) {
        if (*(DWORD*)(g_keys[i].entry + 0x170) & 1) KbSetDefault(i);
        Log("KEY %s: %08lx / %08lx", g_merger.keys[i].action.c_str(), KbKey(g_keys[i], 0), KbKey(g_keys[i], 1));
    }
}
// No input command is linked to our actions, so the engine would let them take anything, the slightest mouse movement too
static bool __fastcall OurAccepts(void* entry, void*, const DWORD* code) {
    for (auto& k : g_keys) if (k.entry == entry) { DWORD v = *code & 0xFFFF; return !*code || *code >> 28 == 1 || *code >> 28 == 2 && v >= 13 && v <= 16; }
    return kbAccepts(entry, code);
}

// The calls in the game's code. Run once the code is decrypted and before the game registers its own actions (0x521410).
static void InstallKeys() {
    struct { DWORD target; void* ours; int calls; } sites[] = {{(DWORD)kbDefaults, (void*)OurDefaults, 0}, {(DWORD)kbLoad, (void*)OurLoad, 0}, {(DWORD)kbAccepts, (void*)OurAccepts, 0}};
    // the functions we call ourselves, by their first bytes
    static const struct { DWORD at; BYTE b[8]; } same[] = {{0x7AC9C0, {0x6A, 0xFF, 0x68, 0x4B, 0x70, 0xB4, 0x00, 0x64}}, {0x79AB80, {0x6A, 0xFF, 0x68, 0x8B, 0xBF, 0xB8, 0x00, 0x64}}, {0x8E16B0, {0x6A, 0xFF, 0x68, 0x78, 0xC7, 0xB5, 0x00, 0x64}}, {0x8D9740, {0x6A, 0xFF, 0x68, 0xC8, 0xF8, 0xBB, 0x00, 0x64}}, {0x90EB70, {0x6A, 0xFF, 0x68, 0x4B, 0xC4, 0xB5, 0x00, 0x64}}, {0x790C30, {0x6A, 0xFF, 0x68, 0x8B, 0x24, 0xBA, 0x00, 0x64}}, {0x7AA480, {0x6A, 0xFF, 0x68, 0xB8, 0x55, 0xBA, 0x00, 0x64}}};
    for (auto& s : same) if (memcmp((void*)s.at, s.b, 8)) { Log("other code at %08lx: no keys of mods in the game's settings", s.at); return; }
    auto nt = (IMAGE_NT_HEADERS*)(0x400000 + ((IMAGE_DOS_HEADER*)0x400000)->e_lfanew);
    auto text = IMAGE_FIRST_SECTION(nt);
    BYTE *p = (BYTE*)0x400000 + text->VirtualAddress, *end = p + text->Misc.VirtualSize - 5;
    std::vector<std::pair<BYTE*, int>> found;
    for (; p < end; p++) if (*p == 0xE8) for (int i = 0; i < 3; i++) if ((DWORD)(p + 5) + *(int*)(p + 1) == sites[i].target) { found.push_back({p, i}); sites[i].calls++; }
    for (auto& s : sites) if (s.calls < 1 || s.calls > 8) { Log("%d calls of %08lx: no keys of mods in the game's settings", s.calls, s.target); return; }
    g_keys.resize(g_merger.keys.size());
    for (auto& f : found) {
        DWORD old;
        if (!VirtualProtect(f.first, 5, PAGE_EXECUTE_READWRITE, &old)) continue;
        *(int*)(f.first + 1) = (int)((BYTE*)sites[f.second].ours - (f.first + 5));
        VirtualProtect(f.first, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), f.first, 5);
    }
    g_keysOn = true;
    Log("key bindings: %d keys, %d calls changed", (int)g_keys.size(), (int)found.size());
}

static int KbVk(DWORD code) {
    DWORD v = code & 0xFFFF;
    if (code >> 28 == 2) { static const int mouse[] = {VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2}; return v >= 13 && v <= 16 ? mouse[v - 13] : 0; }
    return code >> 28 == 1 ? MapVirtualKeyW(v & 0x80 ? 0xE000 | (v & 0x7F) : v, MAPVK_VSC_TO_VK_EX) : 0;
}
static bool KbDown(DWORD code) {
    auto held = [](int vk) { return vk && (GetAsyncKeyState(vk) & 0x8000) != 0; };
    if (code & 0x00100000 && !held(VK_SHIFT) || code & 0x00200000 && !held(VK_CONTROL) || code & 0x00400000 && !held(VK_MENU)) return false;
    return held(KbVk(code));
}
