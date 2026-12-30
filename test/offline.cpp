// Test only: the merger without the game. offline.exe roundtrip <in dir> <out dir> | merge <game> <Mods> <out dir> [override folder]...
#include "../src/merge.h"
#include "../src/gfx.h"

static bool Save(const std::wstring& p, const Bytes& b) { FILE* f = nullptr; if (_wfopen_s(&f, p.c_str(), L"wb")) return false; fwrite(b.data(), 1, b.size(), f); fclose(f); return true; }

int wmain(int n, wchar_t** a) {
    std::wstring mode = n > 1 ? a[1] : L"";
    if (mode == L"roundtrip" && n == 4) {
        WIN32_FIND_DATAW d;
        std::wstring in = std::wstring(a[2]) + L"\\", out = std::wstring(a[3]) + L"\\";
        HANDLE h = FindFirstFileW((in + L"*").c_str(), &d);
        int done = 0, bad = 0;
        do {
            std::wstring name = Low(d.cFileName);
            Bytes b, o;
            if (name[0] == L'.' || !ReadFileAll(in + name, b)) continue;
            if (EndsWith(name, L".gda")) { Table t; if (GdaRead(b, t)) o = GdaWrite(t); }
            else if (EndsWith(name, L".tlk")) { Texts t; if (TlkRead(b, t)) o = TlkWrite(t); }
            else if (EndsWith(name, L".ncs")) { Bytes pre, post; NcsCall(pre, L"aa_pre"); NcsCall(pre, L"bb_pre"); NcsCall(post, L"cc_post"); if (!NcsAround(b, pre, post, o)) o.clear(); }
            else if (EndsWith(name, L".gfx")) { std::string e = GfxAddRows(b, {"MF_ModA_hello", "MF_ModB_x"}, o); if (!e.empty()) printf("%s\n", e.c_str()); }
            else { Gff3 g; if (g.Read(b)) o = g.Write(); }
            if (o.empty()) { bad++; wprintf(L"cannot read %s\n", name.c_str()); continue; }
            Save(out + name, o); done++;
        } while (FindNextFileW(h, &d));
        wprintf(L"%d written, %d not read\n", done, bad);
        return bad != 0;
    }
    if (mode == L"merge" && n >= 5) {
        Merger m;
        m.game = a[2]; m.modsDir = a[3];
        for (int i = 5; i < n; i++) m.overrides.push_back(a[i]);
        DWORD t = GetTickCount();
        m.Run({});
        for (auto& l : m.log) printf("%s\n", l.c_str());
        printf("%d files, %d strings, %d cells, %d hooks, %d edits, %d conflicts, %d errors, %lu ms\n", (int)m.files.size(), m.strings, m.cells, m.hooks, m.edits, m.conflicts, m.errors, GetTickCount() - t);
        for (auto& f : m.files) Save(std::wstring(a[4]) + L"\\" + f.first, f.second);
        return 0;
    }
    return 2;
}
