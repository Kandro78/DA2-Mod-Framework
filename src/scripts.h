// PrintToLog("@tag text") in a script: the released game drops the text, we hand it on (ScriptLine). The engine's function for it
// at 0x50E640 takes the text off the script's stack, copies it into a string of its own and frees that. That last call comes to us.
#pragma once
static void __fastcall OurPrint(void* text, void*) {
    const wchar_t* t = KbText((const BYTE*)text);
    if (t && *t == L'@') ScriptLine(Utf8(std::wstring(t, wcsnlen(t, 2000))));
    kbWstrDtor(text);
}
static void InstallScriptLines() {
    static const struct { DWORD at, to; } calls[] = {{0x50E650, 0x909EE0}, {0x50E66C, 0x50CA20}, {0x50E675, 0x8D9740}};
    for (auto& c : calls) if (*(BYTE*)c.at != 0xE8 || c.at + 5 + *(int*)(c.at + 1) != c.to) { Log("other code at %08lx: scripts cannot talk to native mods or the log", c.at); return; }
    DWORD old, at = calls[2].at;
    if (!VirtualProtect((void*)at, 5, PAGE_EXECUTE_READWRITE, &old)) return;
    *(int*)(at + 1) = (int)((DWORD)OurPrint - (at + 5));
    VirtualProtect((void*)at, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), (void*)at, 5);
    g_scriptLines = true;
}
