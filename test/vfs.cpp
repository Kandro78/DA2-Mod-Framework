// Test only: the file hooks (src/vfs.h) in a process of its own, over a made-up game folder. Usage: vfs.exe <empty folder>
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <share.h>
#include "../src/detour.h"
#include "../src/merge.h"
static void Log(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); puts(""); }
static std::wstring g_game;
#include "../src/vfs.h"
static int g_merges, g_fails;
static BOOL CALLBACK MergeNow(PINIT_ONCE, PVOID, PVOID*) {
    Own own; g_merges++;
    Serve(L"both.tlk", Bytes(10, 'M'), true);   // lies in an override folder too, with another size
    Serve(L"new.ncs", Bytes(7, 'M'), false);    // only ours
    return TRUE;
}
static void Check(const char* what, bool ok) { printf("%s %s\n", ok ? "PASS" : "FAIL", what); g_fails += !ok; }
static void Make(const std::wstring& p, size_t n) { Own own; FILE* f = _wfsopen(p.c_str(), L"wb", _SH_DENYNO); for (size_t i = 0; i < n; i++) fputc('O', f); fclose(f); }
static std::map<std::wstring, std::pair<int, DWORD>> List(const std::wstring& dir) {  // name -> how often, size
    std::map<std::wstring, std::pair<int, DWORD>> r; WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW((dir + L"/*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return r;
    do { auto& e = r[d.cFileName]; e.first++; e.second = d.nFileSizeLow; } while (FindNextFileW(h, &d));
    FindClose(h); return r;
}
static std::string Read(const std::wstring& p) {
    char b[100]; DWORD n = 0; HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "none"; ReadFile(h, b, 100, &n, nullptr); CloseHandle(h); return std::string(b, n);
}
int wmain(int, wchar_t** v) {
    std::wstring root = v[1]; g_game = root + L"\\game"; g_cache = g_game + L"\\_cache";
    InitializeCriticalSection(&g_vfsLock);
    std::wstring over = g_game + L"\\packages\\core\\override", docs = root + L"\\docs\\packages\\core\\override";
    for (auto* s : {L"\\game", L"\\game\\packages", L"\\game\\packages\\core"}) CreateDirectoryW((root + s).c_str(), nullptr);
    { // before the hooks, as in the game
    std::wstring open = root + L"\\mods", shut = root + L"\\shut", acl = L"icacls \"" + shut + L"\" /deny *S-1-1-0:(OI)(CI)(WD,AD) >nul";
    CreateDirectoryW(open.c_str(), nullptr); CreateDirectoryW(shut.c_str(), nullptr);
    Check("the Mods folder is used, and nothing is left in it", Writable(open) == open && RemoveDirectoryW(open.c_str()));
    _wsystem(acl.c_str());
    std::wstring w = Writable(shut);
    Check("a write-protected one: the temp folder", w != shut && EndsWith(w, L"DA2ModFramework") && GetFileAttributesW(w.c_str()) != INVALID_FILE_ATTRIBUTES);
    RemoveDirectoryW(shut.c_str()); RemoveDirectoryW(w.c_str());
    }
    Check("hooks in place", HookFiles());
    Check("other folders cause no merge", List(g_game).count(L"packages") && !g_merges);
    auto o = List(over);  // first of all: nobody has opened our files yet, so Windows may still have old sizes for them
    Check("no override folder: it is created, and ours is listed with its size", o[L"new.ncs"] == std::make_pair(1, (DWORD)7) && [&] { Own own; return GetFileAttributesW(over.c_str()) != INVALID_FILE_ATTRIBUTES; }());
    { Own own;
    for (auto* s : {L"\\game", L"\\game\\packages", L"\\game\\packages\\core", L"\\game\\packages\\core\\override", L"\\game\\packages\\core\\override\\sub", L"\\docs", L"\\docs\\packages", L"\\docs\\packages\\core", L"\\docs\\packages\\core\\override"}) CreateDirectoryW((root + s).c_str(), nullptr);
    Make(over + L"\\a.txt", 3); Make(over + L"\\sub\\both.tlk", 50); Make(docs + L"\\both.tlk", 60);
    }
    o = List(over); auto s = List(over + L"\\sub"), d = List(docs);
    Check("ours is listed once, with its size", o[L"new.ncs"] == std::make_pair(1, (DWORD)7));
    Check("other files stay as they are", o[L"a.txt"] == std::make_pair(1, (DWORD)3) && Read(over + L"\\a.txt") == "OOO");
    Check("a replaced file is listed with the size of ours, in every folder", s[L"both.tlk"] == std::make_pair(1, (DWORD)10) && d[L"both.tlk"] == std::make_pair(1, (DWORD)10));
    Check("the second folder and subfolders get no extra files", !d.count(L"new.ncs") && !s.count(L"new.ncs"));
    Check("replaced files are read from ours", Read(docs + L"\\both.tlk") == std::string(10, 'M') && Read(over + L"/SUB/Both.tlk") == std::string(10, 'M'));
    Check("a new file is read from ours", Read(over + L"\\new.ncs") == std::string(7, 'M'));
    Check("size and existence by name", GetFileAttributesW((over + L"\\new.ncs").c_str()) != INVALID_FILE_ATTRIBUTES);
    { Own own; Check("the player's file is untouched", Read(docs + L"\\both.tlk") == std::string(60, 'O')); }
    Check("merged once", g_merges == 1);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_fails);  // like a crash: the caller looks whether the cache is empty
}
