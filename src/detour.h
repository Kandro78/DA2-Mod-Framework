// Hooks at the start of a function, for the shapes kernel32's own functions have: a jump through a pointer (Windows 8 and
// later) or the 5-byte hot-patch start. A function somebody else has hooked already starts with E9 and is chained.
#pragma once
static bool CanDetour(void* target) {
    auto p = (BYTE*)target;
    return p && (p[0] == 0xFF && p[1] == 0x25 || p[0] == 0xE9 || !memcmp(p, "\x8B\xFF\x55\x8B\xEC", 5));
}
// orig is set before the hook is in place: another thread may come through at once
static bool Detour(void* target, void* hook, void** orig) {
    auto p = (BYTE*)target; DWORD old;
    if (p[0] == 0xFF) *orig = **(void***)(p + 2);
    else if (p[0] == 0xE9) *orig = p + 5 + *(int*)(p + 1);
    else {
        auto t = (BYTE*)VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!t) return false;
        memcpy(t, p, 5); t[5] = 0xE9; *(int*)(t + 6) = (int)(p + 5 - (t + 10));
        *orig = t;
    }
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
    p[0] = 0xE9; *(int*)(p + 1) = (int)((BYTE*)hook - (p + 5));
    VirtualProtect(p, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 5);
    return true;
}
