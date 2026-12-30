// The merged files, shown to the game as if they lay in its override folder. Nothing the player has is touched: the files are in
// Mods\_cache (in the temp folder if the game folder is write-protected), held open with delete-on-close, so Windows removes them when the game ends, however it ends.
#pragma once
#define API(r, n, ...) typedef r(WINAPI* n##_t)(__VA_ARGS__); static n##_t o##n;
API(HANDLE, CreateFileW, LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE)
API(HANDLE, FindFirstFileW, LPCWSTR, LPWIN32_FIND_DATAW)
API(BOOL, FindNextFileW, HANDLE, LPWIN32_FIND_DATAW)
API(BOOL, FindClose, HANDLE)
API(DWORD, GetFileAttributesW, LPCWSTR)
API(BOOL, GetFileAttributesExW, LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID)

static std::wstring g_cache;                              // <Writable>\_cache
static std::map<std::wstring, std::wstring> g_served;     // lower-case name -> our copy
static std::vector<std::wstring> g_listed;                // the ones no override folder has itself: added to the listing
static std::vector<HANDLE> g_held;
static std::map<HANDLE, size_t> g_finds;                  // running listings of override folders -> how many of ours were given
static const size_t kNoExtras = 1 << 30;                  // a listing that gets none of ours
static CRITICAL_SECTION g_vfsLock;
static thread_local int t_own;                            // our own file calls pass through
static INIT_ONCE g_mergeOnce = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK MergeNow(PINIT_ONCE, PVOID, PVOID*); // framework.cpp
struct Own { Own() { t_own++; } ~Own() { t_own--; } };

// Where in the path the part behind "packages\core\override" starts, npos if it isn't there. The game mixes / and \.
static size_t InOverride(std::wstring& p) {
    for (auto& c : p) c = c == L'/' ? L'\\' : towlower(c);
    size_t at = p.find(L"packages\\core\\override");
    return at == p.npos ? at : at + 22;
}
static const std::wstring* Served(LPCWSTR path) {
    if (!path || t_own) return nullptr;
    std::wstring p = path;
    if (InOverride(p) == p.npos) return nullptr;
    InitOnceExecuteOnce(&g_mergeOnce, MergeNow, nullptr, nullptr);
    auto f = g_served.find(p.substr(p.find_last_of(L'\\') + 1));
    return f == g_served.end() ? nullptr : &f->second;
}
static HANDLE WINAPI hCreateFileW(LPCWSTR p, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD d, DWORD f, HANDLE t) {
    if (const std::wstring* v = Served(p)) if (!(a & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA)))
        return oCreateFileW(v->c_str(), a, s | FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, sa, OPEN_EXISTING, f, t);
    return oCreateFileW(p, a, s, sa, d, f, t);
}
// The game reads as many bytes as the listing says, so a file we replace is listed with the size of ours
static void Describe(const std::wstring& path, LPWIN32_FIND_DATAW d) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!oGetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return;
    d->ftCreationTime = a.ftCreationTime; d->ftLastAccessTime = a.ftLastAccessTime; d->ftLastWriteTime = a.ftLastWriteTime;
    d->nFileSizeHigh = 0; d->nFileSizeLow = a.nFileSizeLow;
}
static void Replaced(LPWIN32_FIND_DATAW d) {
    auto s = g_served.find(Low(d->cFileName));
    if (s != g_served.end() && !(d->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) Describe(s->second, d);
}
static HANDLE WINAPI hFindFirstFileW(LPCWSTR p, LPWIN32_FIND_DATAW d) {
    if (!p || t_own) return oFindFirstFileW(p, d);
    std::wstring l = p;
    size_t rest = InOverride(l);
    if (rest == l.npos) return oFindFirstFileW(p, d);
    InitOnceExecuteOnce(&g_mergeOnce, MergeNow, nullptr, nullptr);
    HANDLE h = oFindFirstFileW(p, d);
    // the folder in the game's own directory gets ours; the one in Documents is left alone, or the game would see them twice
    bool ours = !g_listed.empty() && (!l.compare(rest, l.npos, L"\\*") || !l.compare(rest, l.npos, L"\\*.*")) && StartsWith(l, Low(g_game));
    if (h == INVALID_HANDLE_VALUE) return h;
    Replaced(d);
    EnterCriticalSection(&g_vfsLock); g_finds[h] = ours ? 0 : kNoExtras; LeaveCriticalSection(&g_vfsLock);
    return h;
}
static BOOL WINAPI hFindNextFileW(HANDLE h, LPWIN32_FIND_DATAW d) {
    BOOL ok = oFindNextFileW(h, d);
    DWORD e = GetLastError();
    if (t_own || !ok && e != ERROR_NO_MORE_FILES) return ok;
    size_t i = kNoExtras;
    EnterCriticalSection(&g_vfsLock);
    auto f = g_finds.find(h);
    bool known = f != g_finds.end();
    if (known && !ok) i = f->second++;
    LeaveCriticalSection(&g_vfsLock);
    if (ok) { if (known) Replaced(d); return ok; }
    if (i < g_listed.size()) {
        memset(d, 0, sizeof *d);
        d->dwFileAttributes = FILE_ATTRIBUTE_ARCHIVE;
        Describe(g_served[g_listed[i]], d);
        wcscpy_s(d->cFileName, g_listed[i].c_str());
        return TRUE;
    }
    SetLastError(e);
    return FALSE;
}
static BOOL WINAPI hFindClose(HANDLE h) {
    if (!t_own) { EnterCriticalSection(&g_vfsLock); g_finds.erase(h); LeaveCriticalSection(&g_vfsLock); }
    return oFindClose(h);
}
// The cache files are open for deleting, so nobody can open them without sharing that
static bool ReadShared(const std::wstring& path, Bytes& out) {
    HANDLE h = oCreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(h, nullptr), n = 0;
    bool ok = size != INVALID_FILE_SIZE;
    if (ok) { out.resize(size); ok = !size || ReadFile(h, out.data(), size, &n, nullptr) && n == size; }
    CloseHandle(h);
    return ok;
}
static DWORD WINAPI hGetFileAttributesW(LPCWSTR p) { const std::wstring* v = Served(p); return oGetFileAttributesW(v ? v->c_str() : p); }
static BOOL WINAPI hGetFileAttributesExW(LPCWSTR p, GET_FILEEX_INFO_LEVELS i, LPVOID d) { const std::wstring* v = Served(p); return oGetFileAttributesExW(v ? v->c_str() : p, i, d); }

// Where the log and the cache go: the Mods folder, or one in the temp folder if nothing can be written there
static std::wstring Writable(const std::wstring& mods) {
    std::wstring dir = mods + L"\\_cache";
    CreateDirectoryW(dir.c_str(), nullptr);
    HANDLE h = CreateFileW((dir + L"\\try").c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    RemoveDirectoryW(dir.c_str());
    wchar_t t[MAX_PATH + 1];
    if (h != INVALID_HANDLE_VALUE || !GetTempPathW(MAX_PATH, t)) return mods;
    dir = std::wstring(t) + L"DA2ModFramework";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
static void ClearCache() {  // left over from a run that lost its power
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((g_cache + L"\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do if (!(d.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) DeleteFileW((g_cache + L"\\" + d.cFileName).c_str()); while (FindNextFileW(h, &d));
    FindClose(h);
    RemoveDirectoryW(g_cache.c_str());
}
static bool Serve(const std::wstring& name, const Bytes& b, bool listed) {
    CreateDirectoryW(g_cache.c_str(), nullptr);
    std::wstring path = g_cache + L"\\" + name;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    DWORD n = 0;
    if (h == INVALID_HANDLE_VALUE) return false;
    if (!WriteFile(h, b.data(), (DWORD)b.size(), &n, nullptr) || n != b.size()) { CloseHandle(h); return false; }
    g_held.push_back(h);
    g_served[name] = path;
    if (listed) return true;
    g_listed.push_back(name);
    // The game watches this folder for changes and crashes at the start if it is listed but not there (a fresh install has none)
    std::wstring over = g_game + L"\\packages\\core\\override";
    if (!CreateDirectoryW(over.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS && g_listed.size() == 1) Log("ERROR the folder packages\\core\\override is missing and cannot be created (error %lu): new files of mods stay unseen", GetLastError());
    return true;
}
// CreateFileW last: until it is in place nothing is merged, and the other hooks pass everything on
static bool HookFiles() {
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    struct { const char* name; void* hook; void** orig; } all[] = {
        {"FindClose", (void*)hFindClose, (void**)&oFindClose}, {"FindNextFileW", (void*)hFindNextFileW, (void**)&oFindNextFileW},
        {"GetFileAttributesExW", (void*)hGetFileAttributesExW, (void**)&oGetFileAttributesExW}, {"GetFileAttributesW", (void*)hGetFileAttributesW, (void**)&oGetFileAttributesW},
        {"FindFirstFileW", (void*)hFindFirstFileW, (void**)&oFindFirstFileW}, {"CreateFileW", (void*)hCreateFileW, (void**)&oCreateFileW}};
    for (auto& a : all) if (!CanDetour((void*)GetProcAddress(k, a.name))) { Log("kernel32 %s starts in an unknown way: nothing is merged", a.name); return false; }
    for (auto& a : all) if (!Detour((void*)GetProcAddress(k, a.name), a.hook, a.orig)) { Log("kernel32 %s could not be hooked: nothing is merged", a.name); return false; }
    return true;
}
