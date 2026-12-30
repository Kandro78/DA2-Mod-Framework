// A small JSON reader for mod.json. Allows // comments and a comma before a closing bracket, since people write these by hand.
#pragma once
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

struct Json {
    enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
    double num = 0;
    std::string str;  // UTF-8
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;
    int line = 0;

    const Json& operator[](const char* key) const {
        static const Json none;
        for (auto& m : members) if (m.first == key) return m.second;
        return none;
    }
    explicit operator bool() const { return kind != Null; }
    bool True() const { return kind == Bool && num != 0; }
};

struct JsonReader {
    const char *p, *end;
    int line = 1, depth = 0;
    std::string error;

    bool Fail(const char* what) { if (error.empty()) error = "line " + std::to_string(line) + ": " + what; return false; }
    void Space() {
        for (; p < end; p++) {
            if (*p == '\n') line++;
            else if (*p == '/' && p + 1 < end && p[1] == '/') { while (p < end && *p != '\n') p++; if (p == end) return; line++; }
            else if (*p != ' ' && *p != '\t' && *p != '\r') return;
        }
    }
    bool Hex(unsigned& v) {
        v = 0;
        for (int i = 0; i < 4; i++, p++) {
            if (p >= end) return false;
            int c = *p, d = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
            if (d < 0) return false;
            v = v * 16 + d;
        }
        return true;
    }
    bool Str(std::string& out) {
        for (p++; p < end && *p != '"'; p++) {
            if (*p == '\n') return Fail("a text is not closed");
            if (*p != '\\') { out += *p; continue; }
            if (++p >= end) break;
            const char* from = "nrtbf", *to = "\n\r\t\b\f", *at = *p ? strchr(from, *p) : nullptr;
            if (at) { out += to[at - from]; continue; }
            if (*p != 'u') { if (!strchr("\"\\/", *p)) return Fail("unknown \\ sequence"); out += *p; continue; }
            unsigned c, d;
            if (++p, !Hex(c)) return Fail("bad \\u sequence");
            if (c >= 0xD800 && c < 0xDC00 && end - p > 6 && p[0] == '\\' && p[1] == 'u') {
                p += 2;
                if (!Hex(d) || d < 0xDC00 || d > 0xDFFF) return Fail("bad \\u sequence");
                c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
            }
            p--;
            if (c < 0x80) out += (char)c;
            else if (c < 0x800) { out += (char)(0xC0 | c >> 6); out += (char)(0x80 | (c & 63)); }
            else if (c < 0x10000) { out += (char)(0xE0 | c >> 12); out += (char)(0x80 | (c >> 6 & 63)); out += (char)(0x80 | (c & 63)); }
            else { out += (char)(0xF0 | c >> 18); out += (char)(0x80 | (c >> 12 & 63)); out += (char)(0x80 | (c >> 6 & 63)); out += (char)(0x80 | (c & 63)); }
        }
        if (p >= end) return Fail("a text is not closed");
        p++;
        return true;
    }
    bool Value(Json& v) {
        Space();
        if (p >= end) return Fail("the file ends too early");
        v.line = line;
        if (*p == '"') { v.kind = Json::String; return Str(v.str); }
        if (*p == '{' || *p == '[') {
            bool obj = *p++ == '{';
            v.kind = obj ? Json::Object : Json::Array;
            if (++depth > 64) return Fail("too deeply nested");
            for (;;) {
                Space();
                if (p < end && *p == (obj ? '}' : ']')) { p++; depth--; return true; }
                std::string key; Json item;
                if (obj) {
                    if (p >= end || *p != '"') return Fail("a name in quotes is missing");
                    if (!Str(key)) return false;
                    if (v[key.c_str()].line) return Fail(("\"" + key + "\" is there twice").c_str());
                    Space();
                    if (p >= end || *p++ != ':') return Fail("a : is missing");
                }
                if (!Value(item)) return false;
                if (obj) v.members.emplace_back(std::move(key), std::move(item)); else v.items.push_back(std::move(item));
                Space();
                if (p < end && *p == ',') p++;
                else if (p >= end || *p != (obj ? '}' : ']')) return Fail("a comma or a closing bracket is missing");
            }
        }
        auto word = [&](const char* w) { size_t n = strlen(w); if ((size_t)(end - p) < n || strncmp(p, w, n)) return false; p += n; return true; };
        if (word("true")) { v.kind = Json::Bool; v.num = 1; return true; }
        if (word("false")) { v.kind = Json::Bool; return true; }
        if (word("null")) return true;
        std::string n;
        while (p < end && *p && strchr("+-0123456789.eE", *p)) n += *p++;
        char* stop;
        v.num = strtod(n.c_str(), &stop);
        if (n.empty() || *stop) return Fail("not a value");
        v.kind = Json::Number;
        return true;
    }
};

// false with the reason in error
static bool ReadJson(const std::string& text, Json& out, std::string& error) {
    JsonReader r{text.data(), text.data() + text.size()};
    if (!text.compare(0, 3, "\xEF\xBB\xBF")) r.p += 3;
    if (r.Value(out)) { r.Space(); if (r.p != r.end) r.Fail("something follows the closing bracket"); }
    error = r.error;
    return error.empty();
}
