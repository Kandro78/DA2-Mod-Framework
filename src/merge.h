// Reads Mods\*\mod.json, merges what they and the loose override files change, and hands back the files the game should see instead.
// No engine code and no hooks, so test\offline.cpp runs all of it without the game.
#pragma once
#include <algorithm>
#include <list>
#include <set>
#include "gamefiles.h"
#include "gda.h"
#include "gff.h"
#include "gfx.h"
#include "json.h"
#include "ncs.h"
#include "tlk.h"

struct Mod { std::wstring id, dir; std::string name, version, author; Json json; bool enabled = true; int problems = 0; std::vector<std::wstring> dlls; };
struct Key { int mod; std::string id, action; Json label; uint32_t code; };  // mod -1: our own; code: 0x10000000 | DirectInput key
// name in lower case; mod: index, -1 for an override folder; pack: the loose .erf it lies in, if any
struct Loose {
    std::wstring name, path; std::string owner; int mod = -1; const Erf* pack = nullptr;
    bool Load(Bytes& b) const { return pack ? pack->Read(name, b) : ReadFileAll(path, b); }
};

struct Merger {
    std::wstring game, modsDir;           // install folder and its Mods
    std::vector<std::wstring> overrides;  // the game's override folders; the last one wins
    std::vector<Mod> mods;                // in load order
    std::map<std::wstring, Bytes> files;  // what to serve, by lower-case name
    std::vector<Key> keys;                // rows for the game's Key Bindings screen
    bool keyRows = false;                 // whether the exe is the known one, so that a row would work
    std::vector<std::string> log;
    int strings = 0, cells = 0, hooks = 0, edits = 0, conflicts = 0, errors = 0;

    void Run(const std::vector<std::wstring>& own) {  // own: folders in an override that belong to us
        skip = own;
        LoadMods();
        for (auto& r : overrides) List(r, L"", -1);
        for (size_t i = 0; i < mods.size(); i++) if (mods[i].enabled) List(mods[i].dir + L"\\override", L"", (int)i);
        Packs();
        WholeFiles();
        Talk();
        Sheets();
        Scripts();
        Resources();
        Keys();
        archives.clear();
    }
    const Loose* Winner(const std::wstring& name) const { const Loose* w = nullptr; for (auto& l : loose) if (l.name == name) w = &l; return w; }
    bool OnDisk(const std::wstring& name) const { return std::any_of(loose.begin(), loose.end(), [&](const Loose& l) { return l.name == name && l.mod < 0 && !l.pack; }); }  // in an override folder

private:
    std::vector<std::wstring> skip;
    std::list<Loose> loose;  // a list, so that pointers to its entries stay good
    struct Pack { Erf erf; std::string owner; int mod; };
    std::list<Pack> packs;
    std::vector<std::unique_ptr<Erf>> archives;
    int opened = 0;
    struct Value { std::string owner, text; };
    std::map<std::string, Value> ledger;       // who set what last
    std::map<std::string, int> pairs;          // conflict lines per pair, so that a translation doesn't fill the log

    void Say(const std::string& s) { log.push_back(s); }
    void Error(Mod& m, int line, const std::string& what) { errors++; m.problems++; Say("ERROR " + Utf8(m.id) + "\\mod.json" + (line ? " line " + std::to_string(line) : "") + ": " + what); }
    static std::string Short(std::string s) {
        for (char& c : s) if ((uint8_t)c < 32) c = ' ';
        if (s.size() > 70) { size_t n = 67; while (n && ((uint8_t)s[n] & 0xC0) == 0x80) n--; s = s.substr(0, n) + "..."; }
        return "\"" + s + "\"";
    }
    // Every change goes through here. The same value twice is no conflict; another one is, and the later one stays.
    void Claim(const std::string& what, const std::string& owner, const std::string& text) {
        auto it = ledger.find(what);
        if (it != ledger.end() && it->second.owner != owner && it->second.text != text) {
            conflicts++;
            int n = ++pairs[it->second.owner + "\n" + owner];
            if (n <= 40) Say("CONFLICT " + what + ": " + owner + " " + Short(text) + " wins over " + it->second.owner + " " + Short(it->second.text));
            else if (n == 41) Say("CONFLICT more between " + owner + " and " + it->second.owner + ": " + owner + " wins every one, not listed");
        }
        ledger[what] = {owner, text};
    }

    template <class F> static void Dir(const std::wstring& dir, F f) {  // sorted, so the order never depends on the disk
        std::map<std::wstring, std::pair<std::wstring, bool>> all;
        WIN32_FIND_DATAW d;
        HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &d);
        if (h == INVALID_HANDLE_VALUE) return;
        do if (wcscmp(d.cFileName, L".") && wcscmp(d.cFileName, L"..")) all[Low(d.cFileName)] = {d.cFileName, (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0};
        while (FindNextFileW(h, &d));
        FindClose(h);
        for (auto& e : all) f(e.second.first, e.second.second);
    }
    void List(const std::wstring& root, const std::wstring& sub, int mod) {
        for (auto& s : skip) if (Low(root + sub) == Low(s)) return;
        std::vector<std::wstring> dirs;
        Dir(root + sub, [&](const std::wstring& n, bool dir) {
            if (dir) dirs.push_back(n);
            else loose.push_back({Low(n), root + sub + L"\\" + n, mod < 0 ? "override" + Utf8(sub) + "\\" + Utf8(n) : Utf8(mods[mod].id), mod});
        });
        for (auto& d : dirs) List(root, sub + L"\\" + d, mod);
    }

    // The game reads texts, tables and scripts from a loose .erf too; a loose file of the same name wins over it (in-game, 2026-12-30)
    static bool Before(const Loose& a, const Loose& b) { return a.mod != b.mod ? a.mod < b.mod : a.pack && !b.pack; }
    void Packs() {
        for (auto& l : std::list<Loose>(loose)) if (EndsWith(l.name, L".erf")) {
            packs.push_back({{}, l.owner, l.mod});
            Erf& e = packs.back().erf;
            if (!e.Open(l.path)) { packs.pop_back(); Say("NOTE " + l.owner + ": " + Utf8(l.name) + " is no archive the framework can read, what is in it is not merged"); continue; }
            size_t named = 0, tables = 0;
            for (auto& n : e.names) { loose.push_back({n, l.path, l.owner, l.mod, &e}); named += EndsWith(n, L".gda"); }
            for (auto& x : e.entries) tables += x.second.type == 0x258CF505;  // "gda"
            if (tables > named) Say("NOTE " + l.owner + ": " + Utf8(l.name) + " has " + std::to_string(tables - named) + " tables without a name, they are not merged");
        }
        loose.sort(Before);
    }
    void Unnamed(const std::wstring& name) {  // an archive need not store its names, so ask it for this one
        for (auto& p : packs) if (p.erf.entries.count(NameHash(name)) && std::none_of(loose.begin(), loose.end(), [&](const Loose& l) { return l.pack == &p.erf && l.name == name; })) {
            Loose l{name, p.erf.path, p.owner, p.mod, &p.erf};
            loose.insert(std::upper_bound(loose.begin(), loose.end(), l, Before), l);
        }
    }

    // ---- the game's own files, newest first: patches, then data, then the areas' own archives
    void Archives(int stage) {
        for (; opened <= stage; opened++) {
            std::vector<std::wstring> dirs;
            if (opened == 0) dirs = {L"\\modules\\campaign_base\\patch", L"\\packages\\core\\patch"};
            else if (opened == 1) dirs = {L"\\modules\\campaign_base\\data", L"\\packages\\core\\data"};
            for (auto& d : dirs) Dir(game + d, [&](const std::wstring& n, bool dir) {
                std::wstring l = Low(n);
                if (dir || !EndsWith(l, L".erf") && !EndsWith(l, L".rim") && !EndsWith(l, L".rimp") || StartsWith(l, L"al_")) return;
                auto e = std::make_unique<Erf>();
                if (e->Open(game + d + L"\\" + n)) archives.push_back(std::move(e));
            });
            if (opened == 2) Dir(game + L"\\modules\\campaign_base\\data", [&](const std::wstring& n, bool dir) {
                if (dir || !StartsWith(Low(n), L"al_")) return;
                auto e = std::make_unique<Erf>();
                if (e->Open(game + L"\\modules\\campaign_base\\data\\" + n)) archives.push_back(std::move(e));
            });
        }
    }
    bool Vanilla(const std::wstring& name, Bytes& out) {
        size_t from = 0;
        for (int stage = 0; stage < 3; stage++) {
            Archives(stage);
            for (; from < archives.size(); from++) if (archives[from]->Read(name, out)) return true;
        }
        return false;
    }
    // The copy a change starts from: what we already made, a mod's whole file, a loose one, the game's
    bool Base(const std::wstring& name, Bytes& out, std::string& from) {
        auto f = files.find(name);
        if (f != files.end()) { out = f->second; from = "the merged file"; return true; }
        Unnamed(name);
        if (const Loose* l = Winner(name)) if (l->Load(out)) { from = l->owner; return true; }
        from = "the game";
        return Vanilla(name, out);
    }

    // ---- mods
    static bool Name(const std::string& s) { return !s.empty() && s.size() < 128 && s.find_first_of("\\/:*?\"<>|") == std::string::npos && s[0] != '.'; }
    void LoadMods() {
        std::map<std::wstring, Mod> found;
        Dir(modsDir, [&](const std::wstring& n, bool dir) {
            std::wstring path = modsDir + L"\\" + n;
            if (!dir || n[0] == L'_') return;  // _cache is ours
            Mod m; m.id = n; m.dir = path; m.name = Utf8(n);
            Bytes b;
            if (GetFileAttributesW((path + L"\\mod.json").c_str()) == INVALID_FILE_ATTRIBUTES) { Say("SKIPPED " + Utf8(n) + ": no mod.json in it"); return; }
            std::string error = "cannot be read";
            if (!ReadFileAll(path + L"\\mod.json", b) || !ReadJson(std::string(b.begin(), b.end()), m.json, error) || m.json.kind != Json::Object) {
                m.enabled = false; m.json = {};
                Error(m, 0, error.empty() ? "the file must start with {" : error);
            }
            if (m.json["name"].kind == Json::String) m.name = m.json["name"].str;
            m.version = m.json["version"].str; m.author = m.json["author"].str;
            Dir(path, [&](const std::wstring& f, bool d) { if (!d && EndsWith(Low(f), L".dll")) m.dlls.push_back(path + L"\\" + f); });
            found[Low(n)] = std::move(m);
        });
        std::vector<std::wstring> order;
        Bytes b;
        if (ReadFileAll(modsDir + L"\\loadorder.txt", b)) {
            std::string text(b.begin(), b.end());
            if (!text.compare(0, 3, "\xEF\xBB\xBF")) text.erase(0, 3);
            for (size_t p = 0; p < text.size();) {
                size_t e = (std::min)(text.find('\n', p), text.size());
                std::string l = text.substr(p, e - p);
                p = e + 1;
                while (!l.empty() && (uint8_t)l.back() <= 32) l.pop_back();
                l.erase(0, (std::min)(l.find_first_not_of(" \t"), l.size()));
                if (l.empty() || l[0] == '#') continue;
                bool off = l[0] == '-';
                std::wstring id = Low(Wide(l.substr(off)));
                auto it = found.find(id);
                if (it == found.end()) { Say("loadorder.txt names " + Utf8(id) + ", which is not in Mods"); continue; }
                if (off) it->second.enabled = false;
                if (std::find(order.begin(), order.end(), id) == order.end()) order.push_back(id);
            }
        }
        // the ones the file doesn't name come first, by name, so that the file has the last word
        for (auto& f : found) if (std::find(order.begin(), order.end(), f.first) == order.end()) mods.push_back(std::move(f.second));
        for (auto& id : order) mods.push_back(std::move(found[id]));
        int n = 0;
        for (auto& m : mods) Say((m.enabled ? "MOD " + std::to_string(++n) + ": " : "MOD off: ") + m.name + " " + m.version + (m.author.empty() ? "" : " by " + m.author) + " (Mods\\" + Utf8(m.id) + ")");
        for (auto& m : mods) for (auto& k : m.json.members) if (!std::set<std::string>{"name", "version", "author", "description", "text", "scripts", "tables", "resources", "keys"}.count(k.first))
            Error(m, k.second.line, "unknown part \"" + k.first + "\", ignored");
    }
    template <class F> void Each(const char* part, F f) {
        for (auto& m : mods) if (m.enabled) {
            const Json& a = m.json[part];
            if (a && a.kind != Json::Array) { Error(m, a.line, std::string("\"") + part + "\" must be a list [ ]"); continue; }
            for (auto& e : a.items) f(m, e);
        }
    }

    void Lost(const Loose& winner, const Loose& l) {  // names the whole file that is not used, if it says something else
        Bytes a, b;
        if (!winner.Load(a) || !l.Load(b) || a == b) return;
        conflicts++; Say("CONFLICT whole file " + Utf8(l.name) + ": " + winner.owner + " wins over " + l.owner);
    }
    void WholeFiles() {
        std::map<std::wstring, const Loose*> seen;
        for (auto& l : loose) {
            bool merged = EndsWith(l.name, L".gda") || EndsWith(l.name, L".tlk") && (StartsWith(l.name, L"core_") || StartsWith(l.name, L"campaign_base_"));  // by content, below
            auto s = seen.find(l.name);
            if (s != seen.end() && !merged && (l.mod >= 0 || s->second->mod >= 0 || s->second->pack || EndsWith(l.name, L".ncs"))) Lost(l, *s->second);
            seen[l.name] = &l;
        }
        for (auto& s : seen) if (s.second->mod >= 0 && !s.second->pack) {
            Bytes b;
            if (s.second->Load(b)) { files[s.first] = std::move(b); Say("FILE " + Utf8(s.first) + ": " + s.second->owner); }
        }
        // a script, or a file of an archive, that the game would find twice is served from one place, so the winner does not depend on the engine
        for (auto& s : seen) if (!files.count(s.first)) {
            int copies = 0;
            bool packed = false;
            for (auto& l : loose) if (l.name == s.first) { copies++; packed = packed || l.pack; }
            Bytes b;
            if (copies > 1 && (packed || EndsWith(s.first, L".ncs")) && s.second->Load(b)) files[s.first] = std::move(b);
        }
    }

    // ---- text
    static std::wstring Unescape(const std::wstring& s) {
        std::wstring o;
        for (size_t i = 0; i < s.size(); i++) if (s[i] == L'\\' && i + 1 < s.size() && (s[i + 1] == L'n' || s[i + 1] == L't' || s[i + 1] == L'\\')) { i++; o += s[i] == L'n' ? L'\n' : s[i] == L't' ? L'\t' : L'\\'; } else o += s[i];
        return o;
    }
    bool TextFile(Mod& m, const Json& e, Texts& out) {
        const Json* map = &e["strings"];
        Json file;
        auto number = [&](const std::string& s, int line, uint32_t& id) {
            char* stop;
            unsigned long long v = strtoull(s.c_str(), &stop, 10);
            id = (uint32_t)v;
            if (s.empty() || *stop || v > 0xFFFFFFFE || s[0] == '-') { Error(m, line, "not a string number: " + Short(s)); return false; }
            return true;
        };
        if (const Json& f = e["file"]) {
            Bytes b;
            if (!Name(f.str) || !ReadFileAll(m.dir + L"\\" + Wide(f.str), b)) { Error(m, f.line, "no file " + Short(f.str) + " in the mod's folder"); return false; }
            std::string text(b.begin(), b.end()), error;
            if (EndsWith(Low(Wide(f.str)), L".json")) {
                if (!ReadJson(text, file, error)) { Error(m, f.line, f.str + ": " + error); return false; }
                map = &file;
            } else {
                if (!text.compare(0, 3, "\xEF\xBB\xBF")) text.erase(0, 3);
                int line = 0;
                for (size_t p = 0; p < text.size();) {
                    size_t end = (std::min)(text.find('\n', p), text.size());
                    std::string l = text.substr(p, end - p);
                    p = end + 1; line++;
                    if (!l.empty() && l.back() == '\r') l.pop_back();
                    if (l.empty() || l[0] == '#') continue;
                    size_t tab = l.find('\t');
                    uint32_t id;
                    if (tab == std::string::npos) { Error(m, f.line, f.str + " line " + std::to_string(line) + ": no tab after the number"); continue; }
                    if (number(l.substr(0, tab), f.line, id)) out[id] = Unescape(Wide(l.substr(tab + 1)));
                }
                return true;
            }
        }
        for (auto& s : map->members) {
            uint32_t id;
            if (s.second.kind != Json::String) Error(m, s.second.line, "string " + s.first + " is no text in quotes");
            else if (number(s.first, s.second.line, id)) out[id] = Wide(s.second.str);
        }
        return true;
    }
    void Talk() {
        struct Part { std::wstring name, base, patch; Texts plain, vanilla, now; bool changed = false; std::vector<std::pair<std::string, Texts>> loose; };
        std::map<std::wstring, std::vector<Part>> locales;  // by "en-us": core, campaign
        for (int c = 0; c < 2; c++) {
            std::wstring dir = game + (c ? L"\\modules\\campaign_base" : L"\\packages\\core"), stem = c ? L"campaign_base_" : L"core_";
            Dir(dir + L"\\data\\talktables", [&](const std::wstring& n, bool d) {
                std::wstring l = Low(n);
                if (d || !StartsWith(l, stem) || l.size() != stem.size() + 9) return;  // xx-xx.tlk
                Part p; p.name = l; p.base = dir + L"\\data\\talktables\\" + n; p.patch = dir + L"\\patch\\" + l.substr(0, l.size() - 4) + L"_p.tlk";
                locales[l.substr(stem.size(), 5)].push_back(std::move(p));
            });
        }
        struct Change { Mod* mod; Texts texts; std::string locale; bool yield; int line; };
        std::vector<Change> changes;
        Each("text", [&](Mod& m, const Json& e) {
            Change c{&m, {}, Utf8(Low(Wide(e["locale"].str))), e["yield"].True(), e.line};
            if (TextFile(m, e, c.texts) && !c.texts.empty()) changes.push_back(std::move(c));
        });
        for (auto& lang : locales) {
            std::string loc = Utf8(lang.first);
            bool ours = std::any_of(changes.begin(), changes.end(), [&](const Change& c) { return c.locale.empty() || c.locale == loc; });
            size_t copies = 0;
            for (auto& p : lang.second) {
                Unnamed(p.name);
                for (auto& l : loose) if (l.name == p.name) { Bytes b; Texts t; if (l.Load(b) && TlkRead(b, t)) p.loose.push_back({l.owner, std::move(t)}); else { errors++; Say("ERROR " + l.owner + " is no talk table, ignored"); } }
                copies = (std::max)(copies, p.loose.size());
            }
            if (!ours && copies < 2) continue;
            for (auto& p : lang.second) {
                Bytes b;
                if (!ReadFileAll(p.base, b) || !TlkRead(b, p.plain)) { errors++; Say("ERROR " + Utf8(p.base) + " cannot be read, no text merged"); return; }
                p.vanilla = p.plain;
                Texts patch;
                if (ReadFileAll(p.patch, b) && TlkRead(b, patch)) for (auto& t : patch) p.vanilla[t.first] = t.second;
                p.now = p.vanilla;
                // text equal to the table without the game's own patch is no change either: many mods were built from that one
                for (auto& l : p.loose) for (auto it = l.second.begin(); it != l.second.end();) {
                    auto v = p.vanilla.find(it->first), o = p.plain.find(it->first);
                    if (v != p.vanilla.end() && v->second == it->second || o != p.plain.end() && o->second == it->second) it = l.second.erase(it); else ++it;
                }
                // the table with the most changes last: a translation wins over a few corrections in English
                std::stable_sort(p.loose.begin(), p.loose.end(), [](auto& a, auto& b) { return a.second.size() < b.second.size(); });
                for (auto& l : p.loose) {
                    for (auto& t : l.second) { Claim("text " + loc + " " + std::to_string(t.first), l.first, Utf8(t.second)); p.now[t.first] = t.second; }
                    Say("TEXT " + Utf8(p.name) + ": " + std::to_string(l.second.size()) + " strings from " + l.first);
                    strings += (int)l.second.size();
                    p.changed = p.changed || p.loose.size() > 1;
                }
            }
            for (auto& c : changes) if (c.locale.empty() || c.locale == loc) {
                std::string owner = Utf8(c.mod->id);
                for (auto& t : c.texts) {
                    size_t at = 0;  // a number nobody knows yet goes into the first table, core
                    for (size_t i = 0; i < lang.second.size(); i++) if (lang.second[i].vanilla.count(t.first)) at = i;
                    Part& p = lang.second[at];
                    std::string key = "text " + loc + " " + std::to_string(t.first);
                    auto done = ledger.find(key);
                    if (c.yield && done != ledger.end() && done->second.owner != owner) { Say("TEXT " + loc + " " + std::to_string(t.first) + ": " + owner + " leaves it to " + done->second.owner); continue; }
                    Claim(key, owner, Utf8(t.second));
                    p.now[t.first] = t.second;
                    p.changed = true; strings++;
                    Say("TEXT " + loc + " " + std::to_string(t.first) + ": " + owner + (p.vanilla.count(t.first) ? "" : " (new)"));
                }
            }
            for (auto& p : lang.second) if (p.changed) files[p.name] = TlkWrite(p.now);
        }
        for (auto& c : changes) if (!c.locale.empty() && !locales.count(Wide(c.locale))) Say("TEXT " + Utf8(c.mod->id) + ": " + std::to_string(c.texts.size()) + " strings for " + c.locale + ", a language that is not installed");
    }

    // ---- tables
    typedef std::vector<Cell> Row;
    static std::string CellText(const Cell& c, uint32_t type) {
        if (type == 14) return c.none ? "null" : Utf8(c.text);
        if (type == 8) { float f; memcpy(&f, &c.bits, 4); char s[32]; sprintf_s(s, "%g", f); return s; }
        return std::to_string((int)c.bits);
    }
    static bool CellSet(Cell& c, uint32_t type, const Json& v) {
        bool number = v.kind == Json::Number || v.kind == Json::Bool;
        if (type == 14) { if (v.kind != Json::String && v) return false; c.none = !v; c.text = Wide(v.str); return true; }
        if (!number) return false;
        if (type == 8) { float f = (float)v.num; memcpy(&c.bits, &f, 4); return true; }
        if (v.num != (double)(long long)v.num || v.num < (type ? -2147483648.0 : 0) || v.num > (type ? 4294967295.0 : 1)) return false;
        c.bits = (uint32_t)(long long)v.num;
        return true;
    }
    void Sheets() {
        struct Sheet { std::string title; std::vector<std::pair<const Loose*, Table>> loose; std::vector<std::pair<Mod*, const Json*>> edits; };
        std::map<std::wstring, Sheet> sheets;  // by file prefix, lower case
        bool wanted = std::any_of(loose.begin(), loose.end(), [](const Loose& l) { return EndsWith(l.name, L".gda"); }) || std::any_of(mods.begin(), mods.end(), [](const Mod& m) { return m.enabled && m.json["tables"]; });
        if (!wanted) return;
        Bytes b;
        Table base;
        if (!Vanilla(L"m2da_base.gda", b) || !GdaRead(b, base) || base.cols.size() < 3) { errors++; Say("ERROR the game's m2da_base.gda cannot be read, no tables merged"); return; }
        for (auto& r : base.rows) if (!r[2].text.empty()) sheets[Low(r[2].text)].title = Utf8(r[1].text);
        sheets[L"m2da_base"].title = "m2da_base";
        auto find = [&](std::wstring name) {
            if (EndsWith(name, L".gda")) name.resize(name.size() - 4);
            auto best = sheets.end();
            for (auto s = sheets.begin(); s != sheets.end(); ++s) if (StartsWith(name, s->first) && (best == sheets.end() || s->first.size() > best->first.size())) best = s;
            return best;
        };
        for (auto& l : loose) if (EndsWith(l.name, L".gda")) {
            auto s = find(l.name);
            Table t;
            if (s == sheets.end()) { if (Winner(l.name) != &l) Lost(*Winner(l.name), l); continue; }  // a table the game doesn't merge: a whole file like any other
            if (!l.Load(b) || !GdaRead(b, t) || t.Col(kIdColumn) < 0) { errors++; Say("ERROR " + l.owner + ": " + Utf8(l.name) + " is no table, ignored"); continue; }
            s->second.loose.push_back({&l, std::move(t)});
        }
        Each("tables", [&](Mod& m, const Json& e) {
            std::wstring name = Low(Wide(e["table"].str));
            auto s = find(name);
            if (s == sheets.end()) for (auto it = sheets.begin(); it != sheets.end(); ++it) if (Low(Wide(it->second.title)) == name || it->first == name + L"_") s = it;
            if (name.empty() || s == sheets.end()) { Error(m, e.line, "no table " + Short(e["table"].str)); return; }
            if (e["id"].kind != Json::Number || e["set"].kind != Json::Object) { Error(m, e.line, "a table edit needs id and set"); return; }
            s->second.edits.push_back({&m, &e});
        });
        Archives(1);
        const Erf* rim = nullptr;
        for (auto& a : archives) if (EndsWith(Low(a->path), L"\\packages\\core\\data\\2da.rim")) rim = a.get();
        for (auto& entry : sheets) {
            Sheet& s = entry.second;
            if (s.edits.empty() && s.loose.size() < 2) continue;
            const std::wstring& prefix = entry.first;
            std::vector<Column> cols;
            std::map<uint32_t, Row> vanilla, now;
            bool strange = false;
            auto remap = [&](const Table& t, const Row& r) {
                Row o(cols.size());
                for (size_t i = 0; i < t.cols.size(); i++) for (size_t k = 0; k < cols.size(); k++) if (cols[k].hash == t.cols[i].hash && cols[k].type == t.cols[i].type) o[k] = r[i];
                return o;
            };
            auto take = [&](const std::wstring& name) {
                Table t;
                if (!Vanilla(name, b) || !GdaRead(b, t) || t.Col(kIdColumn) < 0) return;
                if (cols.empty()) cols = t.cols;
                for (auto& r : t.rows) vanilla[r[t.Col(kIdColumn)].bits] = remap(t, r);
            };
            if (rim) for (auto& n : rim->names) if (EndsWith(n, L".gda") && StartsWith(n, prefix)) take(n);
            if (vanilla.empty() && cols.empty()) { if (s.loose.empty()) { for (auto& e : s.edits) Error(*e.first, e.second->line, "the game has no table for " + s.title); continue; } cols = s.loose[0].second.cols; }
            std::map<uint32_t, Row> plain = vanilla;
            // BioWare's own patch tables have no name in the archive; these two spellings are the ones it uses
            for (auto* tail : {L"patch.gda", L"_patch.gda"}) { Bytes p; Archives(0); std::wstring n = prefix + tail; for (auto& a : archives) if (a->entries.count(NameHash(n))) { take(n); break; } }
            std::map<uint32_t, std::string> names;
            for (auto& e : s.edits) for (auto& c : (*e.second)["set"].members) names[ColumnHash(Wide(c.first))] = c.first;
            auto cell = [&](uint32_t id, size_t c) { auto n = names.find(cols[c].hash); return "table " + s.title + " row " + std::to_string(id) + " column " + (n == names.end() ? "#" + std::to_string(cols[c].hash) : n->second); };
            int idc = -1;
            for (size_t i = 0; i < cols.size(); i++) if (cols[i].hash == kIdColumn) idc = (int)i;
            for (auto& l : s.loose) {
                const Table& t = l.second;
                int changed = 0;
                for (auto& c : t.cols) if (std::none_of(cols.begin(), cols.end(), [&](const Column& k) { return k.hash == c.hash && k.type == c.type; })) strange = true;
                for (auto& r : t.rows) {
                    uint32_t id = r[t.Col(kIdColumn)].bits;
                    Row in = remap(t, r);
                    auto v = vanilla.find(id), o = plain.find(id);
                    Row& to = now.emplace(id, v == vanilla.end() ? in : v->second).first->second;
                    for (size_t c = 0; c < cols.size(); c++) {
                        if ((int)c == idc || t.Col(cols[c].hash) < 0 || v != vanilla.end() && v->second[c] == in[c]) continue;
                        if (o != plain.end() && o->second[c] == in[c]) continue;  // copied from the table without BioWare's patch: no change, as with texts
                        Claim(cell(id, c), l.first->owner, CellText(in[c], cols[c].type));
                        to[c] = in[c]; changed++;
                    }
                }
                cells += changed;
                Say("TABLE " + s.title + ": " + std::to_string(t.rows.size()) + " rows, " + std::to_string(changed) + " changed cells from " + l.first->owner + (l.first->mod < 0 && !l.first->pack ? "" : "\\" + Utf8(l.first->name)));
            }
            if (strange) Say("NOTE table " + s.title + ": a loose table has columns the game's own doesn't have; they are left out");
            for (auto& e : s.edits) {
                Mod& m = *e.first;
                const Json& j = *e.second;
                uint32_t id = (uint32_t)(long long)j["id"].num;
                auto get = [&](uint32_t from) -> const Row* { auto n = now.find(from); if (n != now.end()) return &n->second; auto v = vanilla.find(from); return v == vanilla.end() ? nullptr : &v->second; };
                const Row* have = get(id);
                Row r;
                bool done = false;
                if (have) r = *have;
                else {
                    const Json& copy = j["copy"];
                    const Row* from = copy.kind == Json::Number ? get((uint32_t)(long long)copy.num) : nullptr;
                    if (!from) { Error(m, j.line, "table " + s.title + " has no row " + std::to_string(id) + (copy ? " and no row to copy" : "; a new row needs copy") + " (rows of the DLCs are encrypted and can't be read)"); continue; }
                    r = *from;
                    if (idc >= 0) r[idc].bits = id;
                    done = true;
                    Say("TABLE " + s.title + " row " + std::to_string(id) + ": new, from " + Utf8(m.id));
                }
                for (auto& c : j["set"].members) {
                    uint32_t h = ColumnHash(Wide(c.first));
                    size_t k = 0;
                    while (k < cols.size() && cols[k].hash != h) k++;
                    Cell v;
                    if (k == cols.size() || (int)k == idc) { Error(m, c.second.line, "table " + s.title + " has no column " + Short(c.first)); continue; }
                    if (!CellSet(v, cols[k].type, c.second)) { Error(m, c.second.line, "column " + c.first + " needs " + (cols[k].type == 14 ? "a text" : cols[k].type == 8 ? "a number" : cols[k].type ? "a whole number" : "true or false")); continue; }
                    std::string before = CellText(r[k], cols[k].type), after = CellText(v, cols[k].type);
                    Claim(cell(id, k), Utf8(m.id), after);
                    r[k] = v; cells++; done = true;
                    Say("TABLE " + s.title + " row " + std::to_string(id) + " " + c.first + ": " + Short(before) + " to " + Short(after) + ", " + Utf8(m.id));
                }
                if (done) now[id] = std::move(r);
            }
            if (now.empty()) continue;
            Table out;
            out.cols = cols;
            for (auto& r : now) out.rows.push_back(r.second);
            // every loose row is in our table now, so the loose tables themselves go empty: no row in two places
            for (auto& l : s.loose) { l.second.rows.clear(); files[l.first->name] = GdaWrite(l.second); }
            files[prefix + (prefix.back() == L'_' ? L"" : L"_") + L"aa_mf.gda"] = GdaWrite(out);
        }
    }

    // ---- scripts
    void Scripts() {
        struct Hook { std::string who, script; };
        std::map<std::wstring, std::pair<std::vector<Hook>, std::vector<Hook>>> all;
        Each("scripts", [&](Mod& m, const Json& e) {
            std::string s = e["script"].str;
            std::wstring name = Low(Wide(s));
            if (EndsWith(name, L".ncs")) name.resize(name.size() - 4);
            if (!Name(s) || !e["pre"] && !e["post"]) { Error(m, e.line, "a script hook needs script and pre or post"); return; }
            for (auto* when : {"pre", "post"}) if (e[when]) {
                std::wstring h = Low(Wide(e[when].str));
                if (EndsWith(h, L".ncs")) h.resize(h.size() - 4);
                Bytes b;
                if (!Name(e[when].str) || h.size() > 60) { Error(m, e.line, "not a script name: " + Short(e[when].str)); continue; }
                if (h == name) { Error(m, e.line, "a script can't hook itself"); continue; }
                if (!files.count(h + L".ncs") && !Winner(h + L".ncs") && !Vanilla(h + L".ncs", b)) { Error(m, e.line, "no " + Utf8(h) + ".ncs in the mod's override folder"); continue; }
                (when[1] == 'r' ? all[name].first : all[name].second).push_back({Utf8(m.id), Utf8(h)});
            }
        });
        for (auto& s : all) {
            Bytes in, pre, post, out;
            std::string from;
            std::wstring name = s.first + L".ncs";
            if (!Base(name, in, from)) { errors++; Say("ERROR SCRIPT " + Utf8(name) + ": the game has no such script"); continue; }
            for (auto& h : s.second.first) NcsCall(pre, Wide(h.script));
            for (auto& h : s.second.second) NcsCall(post, Wide(h.script));
            if (!NcsAround(in, pre, post, out)) { errors++; Say("ERROR SCRIPT " + Utf8(name) + " from " + from + " does not start like a DA2 script, not hooked"); continue; }
            files[name] = std::move(out);
            for (int w = 0; w < 2; w++) for (auto& h : w ? s.second.second : s.second.first) { hooks++; Say("SCRIPT " + Utf8(name) + (w ? " after: " : " before: ") + h.script + ", " + h.who); }
            if (from != "the game") Say("SCRIPT " + Utf8(name) + ": hooked in the copy from " + from);
        }
    }

    // ---- keys
    static uint32_t KeyCode(const std::string& s) {
        static const struct { const char* name; uint32_t dik; } all[] = {{"1", 2}, {"2", 3}, {"3", 4}, {"4", 5}, {"5", 6}, {"6", 7}, {"7", 8}, {"8", 9}, {"9", 10}, {"0", 11},
            {"Q", 16}, {"W", 17}, {"E", 18}, {"R", 19}, {"T", 20}, {"Y", 21}, {"U", 22}, {"I", 23}, {"O", 24}, {"P", 25}, {"A", 30}, {"S", 31}, {"D", 32}, {"F", 33}, {"G", 34}, {"H", 35},
            {"J", 36}, {"K", 37}, {"L", 38}, {"Z", 44}, {"X", 45}, {"C", 46}, {"V", 47}, {"B", 48}, {"N", 49}, {"M", 50}, {"F1", 59}, {"F2", 60}, {"F3", 61}, {"F4", 62}, {"F5", 63},
            {"F6", 64}, {"F7", 65}, {"F8", 66}, {"F9", 67}, {"F10", 68}, {"F11", 87}, {"F12", 88}, {"Home", 0xC7}, {"PageUp", 0xC9}, {"End", 0xCF}, {"PageDown", 0xD1}, {"Insert", 0xD2}, {"Delete", 0xD3}};
        for (auto& k : all) if (!_stricmp(k.name, s.c_str())) return 0x10000000 | k.dik;
        return 0;
    }
    void Keys() {
        Each("keys", [&](Mod& m, const Json& e) {
            const std::string& id = e["id"].str;
            bool plain = !id.empty() && id.size() <= 40;
            for (char c : id) plain = plain && (isalnum((uint8_t)c) || c == '_');
            if (!plain) { Error(m, e.line, "a key needs an id of letters, digits and _"); return; }
            uint32_t code = KeyCode(e["default"].str);
            if (e["default"] && !code) Error(m, e.line, "no key " + Short(e["default"].str) + ", " + id + " starts without one");
            std::string action = "MF_";
            for (char c : Utf8(m.id)) if (isalnum((uint8_t)c)) action += c;
            action = action.substr(0, 60) + "_" + id;
            for (auto& k : keys) if (k.action == action) { Error(m, e.line, "two keys with the id " + id); return; }
            keys.push_back({(int)(&m - mods.data()), id, action, e["label"], code});
            Say("KEY " + id + ": " + (code ? e["default"].str : "no key") + ", " + Utf8(m.id));
        });
        if (keys.empty() || !keyRows) return;
        Bytes in, out;
        std::string from, why = "the game's options screen is missing";
        std::vector<std::string> actions;
        for (auto& k : keys) actions.push_back(k.action);
        if (Base(L"optionsmenu.gfx", in, from)) why = GfxAddRows(in, actions, out);
        if (why.empty()) files[L"optionsmenu.gfx"] = std::move(out);
        else { errors++; Say("ERROR no rows in the Key Bindings screen: " + why); }
    }

    // ---- creatures, items, placeables, plots
    void Resources() {
        std::map<std::string, std::string> guids;
        auto guid = [&](const std::string& plot) -> std::string {
            if (plot.size() == 32 && plot.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) { std::string s = plot; for (char& c : s) c = (char)toupper(c); return s; }
            auto g = guids.find(plot);
            if (g != guids.end()) return g->second;
            Bytes b;
            std::string from;
            std::wstring n = Low(Wide(plot));
            if (!EndsWith(n, L".plo")) n += L".plo";
            if (!Name(plot) || !Base(n, b, from) && !Base(L"plt_" + n, b, from)) return "";
            return guids[plot] = PloGuid(b);
        };
        Each("resources", [&](Mod& m, const Json& e) {
            std::wstring name = Low(Wide(e["file"].str));
            std::string from, who = Utf8(m.id), error, before;
            Bytes b;
            if (!Name(e["file"].str) || !Base(name, b, from)) { Error(m, e.line, "no file " + Short(e["file"].str) + " in the game (files of the DLCs are encrypted and can't be read)"); return; }
            int done = 0;
            if (EndsWith(name, L".plo")) {
                for (auto& c : e["conditions"].items) {
                    if (c["flag"].kind != Json::Number || c["flag"].num < 0 || c["flag"].num > 65535) { Error(m, c.line, "a condition needs flag"); continue; }
                    uint16_t flag = (uint16_t)c["flag"].num;
                    for (auto* how : {"set", "and", "or"}) if (c[how]) {
                        error.clear();
                        Bytes tried = b;  // a half-done edit is dropped
                        if (!PloEdit(tried, flag, how, c[how], guid, error)) { Error(m, c.line, Utf8(name) + " flag " + std::to_string(flag) + ": " + (error.empty() ? "too deeply nested" : error)); continue; }
                        b = std::move(tried);
                        std::string key = "plot " + Utf8(name) + " flag " + std::to_string(flag);
                        if (how[0] == 's') Claim(key, who, "condition of line " + std::to_string(c.line)); else ledger[key] = {who, "added condition"};
                        Say("PLOT " + Utf8(name) + " flag " + std::to_string(flag) + ": " + how + ", " + who);
                        done++;
                    }
                }
            } else {
                Gff3 g;
                if (!g.Read(b)) { Error(m, e.line, Utf8(name) + " is no creature, item or placeable file"); return; }
                for (auto& x : e["edits"].items) {
                    error.clear(); before.clear();
                    Gff3 tried = g;
                    if (!G3Edit(tried, x, before, error)) { Error(m, x.line, Utf8(name) + ": " + error); continue; }
                    g = std::move(tried);
                    const Json& v = x["set"];
                    std::string after = v.kind == Json::String ? v.str : v ? (v.num == (double)(long long)v.num ? std::to_string((long long)v.num) : std::to_string(v.num)) : x["add"] ? "added" : "removed";
                    if (!x["add"]) Claim("file " + Utf8(name) + " " + x["path"].str, who, after);
                    Say("FIELD " + Utf8(name) + " " + x["path"].str + ": " + Short(before) + " to " + Short(after) + ", " + who);
                    done++;
                }
                if (done) b = g.Write();
            }
            edits += done;
            if (done) files[name] = std::move(b);
        });
    }
};
