// Edits in the game's resource files. GFF V3.2 (.utc .uti .utp): read into a tree, edit, write.
// GFF V4.0 plots (.plo): only the conditions, by adding new lists at the end of the file. Nothing in it moves.
#pragma once
#include <functional>
#include "gamefiles.h"
#include "json.h"

struct G3Struct;
struct G3Field { uint32_t type = 0; std::string label; uint32_t v = 0; Bytes raw; std::vector<G3Struct> kids; };
struct G3Struct {
    uint32_t id = 0;
    std::vector<G3Field> fields;
    G3Field* Find(const std::string& label) { for (auto& f : fields) if (!_stricmp(f.label.c_str(), label.c_str())) return &f; return nullptr; }
};

struct Gff3 {
    char magic[8] = {};
    G3Struct root;

    bool Read(const Bytes& b) {
        if (b.size() < 56 || memcmp(&b[4], "V3.2", 4)) return false;
        memcpy(magic, b.data(), 8);
        for (int i = 0; i < 12; i++) h[i] = Get<uint32_t>(b, 8 + 4 * i);
        for (int i = 0; i < 6; i++) if (h[2 * i] > b.size()) return false;
        budget = b.size();
        return Struct(b, 0, root, 0);
    }
    Bytes Write() const {
        Out o;
        o.structs.resize(12);
        Emit(o, root, 0);
        Bytes b(magic, magic + 8);
        uint32_t at = 56;
        auto part = [&](size_t bytes, uint32_t count) { Add(b, at); Add(b, count); at += (uint32_t)bytes; };
        part(o.structs.size(), (uint32_t)o.structs.size() / 12);
        part(o.fields.size(), (uint32_t)o.fields.size() / 12);
        part(o.labels.size() * 16, (uint32_t)o.labels.size());
        part(o.data.size(), (uint32_t)o.data.size());
        part(o.index.size(), (uint32_t)o.index.size());
        part(o.lists.size(), (uint32_t)o.lists.size());
        b.insert(b.end(), o.structs.begin(), o.structs.end());
        b.insert(b.end(), o.fields.begin(), o.fields.end());
        for (auto& l : o.labels) { char n[16] = {}; memcpy(n, l.data(), (std::min)(l.size(), sizeof n)); b.insert(b.end(), n, n + 16); }
        b.insert(b.end(), o.data.begin(), o.data.end());
        b.insert(b.end(), o.index.begin(), o.index.end());
        b.insert(b.end(), o.lists.begin(), o.lists.end());
        return b;
    }

private:
    uint32_t h[12] = {};
    size_t budget = 0;  // against a damaged file whose lists point at each other
    struct Out { Bytes structs, fields, data, index, lists; std::vector<std::string> labels; };

    bool Struct(const Bytes& b, uint32_t i, G3Struct& s, int depth) {
        if (i >= h[1] || depth > 32 || !budget--) return false;
        size_t at = h[0] + (size_t)i * 12;
        s.id = Get<uint32_t>(b, at);
        uint32_t d = Get<uint32_t>(b, at + 4), n = Get<uint32_t>(b, at + 8);
        if (n > h[3]) return false;
        for (uint32_t k = 0; k < n; k++) {
            uint32_t f = n == 1 ? d : Get<uint32_t>(b, (size_t)h[8] + d + 4 * k);
            if (f >= h[3] || !budget--) return false;
            size_t p = h[2] + (size_t)f * 12;
            G3Field x;
            x.type = Get<uint32_t>(b, p);
            uint32_t label = Get<uint32_t>(b, p + 4), v = Get<uint32_t>(b, p + 8);
            size_t name = h[4] + (size_t)label * 16, raw = (size_t)h[6] + v, len = 0;
            if (label >= h[5] || name + 16 > b.size()) return false;
            x.label.assign((const char*)&b[name], strnlen((const char*)&b[name], 16));
            if (x.type <= 5 || x.type == 8) x.v = v;
            else if (x.type == 6 || x.type == 7 || x.type == 9) len = 8;
            else if (x.type == 10 || x.type == 12 || x.type == 13) len = 4 + (size_t)Get<uint32_t>(b, raw);
            else if (x.type == 11) len = 1 + (size_t)Get<uint8_t>(b, raw);
            else if (x.type == 14) { x.kids.resize(1); if (!Struct(b, v, x.kids[0], depth + 1)) return false; }
            else if (x.type == 15) {
                size_t l = (size_t)h[10] + v;
                uint32_t c = Get<uint32_t>(b, l);
                if (c > h[1]) return false;
                x.kids.resize(c);
                for (uint32_t e = 0; e < c; e++) if (!Struct(b, Get<uint32_t>(b, l + 4 + 4 * e), x.kids[e], depth + 1)) return false;
            } else return false;  // a type DA2 doesn't use: rather leave the file alone
            if (raw > b.size() && len || len > b.size() - (len ? raw : 0)) return false;
            x.raw.assign(b.begin() + (len ? raw : 0), b.begin() + (len ? raw + len : 0));
            s.fields.push_back(std::move(x));
        }
        return true;
    }
    static void Emit(Out& o, const G3Struct& s, size_t at) {
        std::vector<uint32_t> idx;
        for (auto& f : s.fields) {
            size_t l = 0;
            while (l < o.labels.size() && o.labels[l] != f.label) l++;
            if (l == o.labels.size()) o.labels.push_back(f.label);
            size_t p = o.fields.size();
            idx.push_back((uint32_t)p / 12);
            o.fields.resize(p + 12);
            uint32_t v = f.v;
            if (f.type == 14) { v = (uint32_t)o.structs.size() / 12; o.structs.resize(o.structs.size() + 12); Emit(o, f.kids[0], v * 12); }
            else if (f.type == 15) {
                v = (uint32_t)o.lists.size();
                Add(o.lists, (uint32_t)f.kids.size());
                uint32_t first = (uint32_t)o.structs.size() / 12;
                for (size_t k = 0; k < f.kids.size(); k++) Add(o.lists, first + (uint32_t)k);
                o.structs.resize(o.structs.size() + 12 * f.kids.size());
                for (size_t k = 0; k < f.kids.size(); k++) Emit(o, f.kids[k], (first + k) * 12);
            } else if (!f.raw.empty()) { v = (uint32_t)o.data.size(); o.data.insert(o.data.end(), f.raw.begin(), f.raw.end()); }
            Put(o.fields, p, f.type); Put(o.fields, p + 4, (uint32_t)l); Put(o.fields, p + 8, v);
        }
        uint32_t d = idx.empty() ? 0 : idx[0];
        if (idx.size() > 1) { d = (uint32_t)o.index.size(); for (uint32_t i : idx) Add(o.index, i); }
        Put(o.structs, at, s.id); Put(o.structs, at + 4, d); Put(o.structs, at + 8, (uint32_t)idx.size());
    }
};

// The value as text: for the log and for [Label=value] in a path
static std::string G3Text(const G3Field& f) {
    if (f.type == 10 && f.raw.size() >= 4) return std::string(f.raw.begin() + 4, f.raw.end());
    if (f.type == 11 && !f.raw.empty()) return std::string(f.raw.begin() + 1, f.raw.end());
    if (f.type == 8) { float x; memcpy(&x, &f.v, 4); char s[32]; sprintf_s(s, "%g", x); return s; }
    if (f.type == 0 || f.type == 2 || f.type == 4) return std::to_string(f.v);
    if (f.type == 1) return std::to_string((int8_t)f.v);
    if (f.type == 3) return std::to_string((int16_t)f.v);
    if (f.type == 5) return std::to_string((int32_t)f.v);
    if (f.type == 12 && f.raw.size() >= 8) return "strref " + std::to_string(Get<uint32_t>(f.raw, 4));
    return "(" + std::to_string(f.kids.size()) + " entries)";
}

static bool G3Set(G3Field& f, const Json& v, std::string& error) {
    bool number = v.kind == Json::Number || v.kind == Json::Bool;
    static const double lo[] = {0, -128, 0, -32768, 0, -2147483648.0}, hi[] = {255, 127, 65535, 32767, 4294967295.0, 2147483647.0};
    if (f.type <= 5 && number) {
        if (v.num < lo[f.type] || v.num > hi[f.type] || v.num != (double)(long long)v.num) { error = "the number does not fit into " + f.label; return false; }
        f.v = (uint32_t)(long long)v.num;
        return true;
    }
    if (f.type == 8 && number) { float x = (float)v.num; memcpy(&f.v, &x, 4); return true; }
    if (f.type == 10 && v.kind == Json::String) { f.raw.clear(); Add(f.raw, (uint32_t)v.str.size()); f.raw.insert(f.raw.end(), v.str.begin(), v.str.end()); return true; }
    if (f.type == 11 && v.kind == Json::String && v.str.size() < 256) { f.raw.assign(1, (uint8_t)v.str.size()); f.raw.insert(f.raw.end(), v.str.begin(), v.str.end()); return true; }
    if (f.type == 12 && number) { f.raw.clear(); Add(f.raw, 8u); Add(f.raw, (uint32_t)(long long)v.num); Add(f.raw, 0u); return true; }  // a name by string number
    error = f.label + " needs another kind of value";
    return false;
}

// The type of a field that is not in the file yet: the game's own for the known labels, else by the value
static uint32_t G3Type(const std::string& label, const Json& v) {
    static const struct { const char* label; uint32_t type; } known[] = {{"TemplateResRef", 11}, {"Stealable", 0}, {"Droppable", 0},
        {"StackSize", 5}, {"PropertyID", 5}, {"PropertyPower", 8}, {"SetNumber", 5}, {"NoPermDeath", 0}, {"Name", 10}, {"Type", 0}};
    for (auto& k : known) if (!_stricmp(k.label, label.c_str())) return k.type;
    return v.kind == Json::String ? 10 : v.kind == Json::Bool ? 0 : v.num != (double)(long long)v.num ? 8 : 5;
}

// {"path": "ItemList[TemplateResRef=x].StackSize", "set": 3} | {"path": "ItemList", "add": {..}} | {"path": "ItemList[..]", "remove": true}
// before: the old value as text, for the log
static bool G3Edit(Gff3& g, const Json& e, std::string& before, std::string& error) {
    const std::string& path = e["path"].str;
    G3Struct* at = &g.root;
    for (size_t p = 0; p < path.size();) {
        size_t stop = path.find_first_of(".[", p);
        std::string label = path.substr(p, stop == std::string::npos ? stop : stop - p), pick;
        p = stop == std::string::npos ? path.size() : stop;
        bool picked = p < path.size() && path[p] == '[';
        if (picked) {
            size_t end = path.find(']', p);
            if (end == std::string::npos) { error = "a ] is missing"; return false; }
            pick = path.substr(p + 1, end - p - 1);
            p = end + 1;
        }
        bool last = p >= path.size();
        if (!last && path[p++] != '.') { error = "a . is missing after ]"; return false; }
        G3Field* f = at->Find(label);
        if (!f && last && !picked && e["set"]) {
            G3Field n; n.label = label; n.type = G3Type(label, e["set"]);
            if (label.empty() || label.size() > 16) { error = "a field name has 1 to 16 letters"; return false; }
            before = "(new)";
            if (!G3Set(n, e["set"], error)) return false;
            at->fields.push_back(std::move(n));
            return true;
        }
        if (!f) { error = "no field " + label; return false; }
        if (picked) {
            size_t eq = pick.find('='), i = 0;
            if (eq == std::string::npos) i = strtoul(pick.c_str(), nullptr, 10);
            else for (; i < f->kids.size(); i++) { G3Field* k = f->kids[i].Find(pick.substr(0, eq)); if (k && !_stricmp(G3Text(*k).c_str(), pick.c_str() + eq + 1)) break; }
            if (f->type != 15 || i >= f->kids.size()) { error = "no entry [" + pick + "] in " + label; return false; }
            if (last && e["remove"].True()) { before = "(entry)"; f->kids.erase(f->kids.begin() + i); return true; }
            at = &f->kids[i];
            if (last) break;
            continue;
        }
        if (!last) { if (f->type != 14) { error = label + " is no structure"; return false; } at = &f->kids[0]; continue; }
        before = G3Text(*f);
        if (e["set"]) return G3Set(*f, e["set"], error);
        if (e["add"].kind == Json::Object && f->type == 15) {
            G3Struct n;
            if (!f->kids.empty()) n = f->kids.back();  // the same fields as its neighbours
            for (auto& x : n.fields) { if (x.type == 15) x.kids.clear(); else if (x.type != 14) { x.v = 0; if (x.type == 10) x.raw.assign(4, 0); if (x.type == 11) x.raw.assign(1, 0); } }
            for (auto& m : e["add"].members) {
                G3Field* x = n.Find(m.first);
                if (!x) { n.fields.emplace_back(); x = &n.fields.back(); x->label = m.first; x->type = G3Type(m.first, m.second); }
                if (m.first.empty() || m.first.size() > 16) { error = "a field name has 1 to 16 letters"; return false; }
                if (!G3Set(*x, m.second, error)) return false;
            }
            f->kids.push_back(std::move(n));
            return true;
        }
        break;
    }
    error = "say what to do with " + path + ": set, add or remove";
    return false;
}

// Plot conditions. A condition is a prefix tree (operand index | AND n | OR n | NOT) over a list of (plot GUID, flag).
struct PloCond { std::vector<std::pair<uint32_t, uint16_t>> flags; std::vector<std::pair<uint16_t, uint8_t>> tree; };  // GUID as string offset

static std::string PloGuid(const Bytes& b) {  // of the plot itself, field 13000
    uint32_t data = Get<uint32_t>(b, 24), at = Get<uint32_t>(b, data), n = at == 0xFFFFFFFF ? 0 : Get<uint32_t>(b, (size_t)data + at);
    std::string s;
    for (uint32_t i = 0; i < n && i < 64; i++) if (char c = (char)Get<uint16_t>(b, (size_t)data + at + 4 + 2 * i)) s += c;
    return s;
}

// expr: {"plot": GUID or name, "flag": n} | {"all": [..]} | {"any": [..]} | {"not": {..}}; how: "or", "and" (with what is there), "set".
// guid turns a plot's name into its GUID, "" if there is none.
static bool PloEdit(Bytes& b, uint16_t flag, const std::string& how, const Json& expr, const std::function<std::string(const std::string&)>& guid, std::string& error, std::string& condition) {
    if (b.size() < 96 || memcmp(b.data(), "GFF V4.0", 8) || memcmp(&b[28], "PLOT", 4) || Get<uint32_t>(b, 40) != 68) { error = "not a plot file"; return false; }
    uint32_t data = Get<uint32_t>(b, 24), list = Get<uint32_t>(b, (size_t)data + 60), n = list == 0xFFFFFFFF ? 0 : Get<uint32_t>(b, (size_t)data + list);
    if ((uint64_t)data + list + 4 + (uint64_t)n * 12 > b.size() && n) { error = "damaged plot file"; return false; }
    size_t comp = 0;
    for (uint32_t i = 0; i < n; i++) { size_t at = (size_t)data + list + 4 + 12 * i; if (Get<uint16_t>(b, at + 8) == flag) comp = at; }
    auto pad = [&] { while ((b.size() - data) % 4) b.push_back(0); return (uint32_t)(b.size() - data); };
    PloCond c;
    if (comp && how != "set") {
        uint32_t t = Get<uint32_t>(b, comp), f = Get<uint32_t>(b, comp + 4);
        uint32_t tn = t == 0xFFFFFFFF ? 0 : Get<uint32_t>(b, (size_t)data + t), fn = f == 0xFFFFFFFF ? 0 : Get<uint32_t>(b, (size_t)data + f);
        if (tn > 4096 || fn > 4096) { error = "damaged plot file"; return false; }
        for (uint32_t i = 0; i < fn; i++) c.flags.push_back({Get<uint32_t>(b, (size_t)data + f + 4 + 8 * i), Get<uint16_t>(b, (size_t)data + f + 8 + 8 * i)});
        for (uint32_t i = 0; i < tn; i++) c.tree.push_back({Get<uint16_t>(b, (size_t)data + t + 4 + 4 * i), Get<uint8_t>(b, (size_t)data + t + 6 + 4 * i)});
    }
    PloCond add;
    std::map<std::string, uint32_t> strings;
    std::function<bool(const Json&, int)> walk = [&](const Json& e, int depth) {
        if (depth > 16) return false;
        for (auto* key : {"all", "any"}) if (e[key].kind == Json::Array && !e[key].items.empty()) {
            condition += std::string(key) + "(" + std::to_string(e[key].items.size()) + ") ";
            add.tree.push_back({(uint16_t)e[key].items.size(), (uint8_t)(key[1] == 'l' ? 1 : 2)});
            for (auto& i : e[key].items) if (!walk(i, depth + 1)) return false;
            return true;
        }
        if (e["not"]) { condition += "not "; add.tree.push_back({(uint16_t)1, (uint8_t)3}); return walk(e["not"], depth + 1); }
        if (e["plot"].kind != Json::String || e["flag"].kind != Json::Number || e["flag"].num < 0 || e["flag"].num > 65535) { error = "a condition needs plot and flag, or all, any, not"; return false; }
        std::string id = guid(e["plot"].str);
        if (id.empty()) { error = "no plot " + e["plot"].str; return false; }
        condition += id + "/" + std::to_string((uint16_t)e["flag"].num) + " ";
        auto s = strings.find(id);
        if (s == strings.end()) {
            s = strings.emplace(id, pad()).first;
            Add(b, (uint32_t)id.size() + 1);
            for (char ch : id) Add(b, (uint16_t)(uint8_t)ch);
            Add(b, (uint16_t)0);
        }
        add.tree.push_back({(uint16_t)(c.flags.size() + add.flags.size()), (uint8_t)0});
        add.flags.push_back({s->second, (uint16_t)e["flag"].num});
        return true;
    };
    if (!walk(expr, 0)) return false;
    if (!c.tree.empty()) c.tree.insert(c.tree.begin(), {(uint16_t)2, (uint8_t)(how == "or" ? 2 : 1)});
    c.tree.insert(c.tree.end(), add.tree.begin(), add.tree.end());
    c.flags.insert(c.flags.end(), add.flags.begin(), add.flags.end());
    uint32_t flags = pad();
    Add(b, (uint32_t)c.flags.size());
    for (auto& f : c.flags) { Add(b, f.first); Add(b, f.second); Add(b, (uint16_t)0xFFFF); }
    uint32_t tree = pad();
    Add(b, (uint32_t)c.tree.size());
    for (auto& t : c.tree) { Add(b, t.first); Add(b, t.second); Add(b, (uint8_t)0xFF); }
    if (!comp) {  // a flag without a condition so far: the list with one more entry, at the end
        uint32_t moved = pad();
        Add(b, n + 1);
        for (uint32_t i = 0; i < n * 3; i++) Add(b, Get<uint32_t>(b, (size_t)data + list + 4 + 4 * i));
        comp = b.size();
        Add(b, 0u); Add(b, 0u); Add(b, flag); Add(b, (uint16_t)0xFFFF);
        Put(b, (size_t)data + 60, moved);
    }
    Put(b, comp, tree);
    Put(b, comp + 4, flags);
    return true;
}
