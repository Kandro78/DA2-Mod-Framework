// Reading the game's own files: ERF V3.0 archives (.erf, .rim, .rimp), found by name hash. No engine code here.
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "inflate.h"

typedef std::vector<uint8_t> Bytes;
template <class T> static T Get(const Bytes& b, size_t at) { T v{}; if (at <= b.size() && sizeof v <= b.size() - at) memcpy(&v, &b[at], sizeof v); return v; }
template <class T> static void Put(Bytes& b, size_t at, T v) { if (at + sizeof v > b.size()) b.resize(at + sizeof v); memcpy(&b[at], &v, sizeof v); }
template <class T> static void Add(Bytes& b, T v) { Put(b, b.size(), v); }

static std::wstring Wide(const std::string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w; }
static std::string Utf8(const std::wstring& w) { int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s; }
static std::wstring Low(std::wstring s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static bool StartsWith(const std::wstring& s, const std::wstring& p) { return !s.compare(0, p.size(), p); }
static bool EndsWith(const std::wstring& s, const std::wstring& p) { return s.size() >= p.size() && !s.compare(s.size() - p.size(), p.size(), p); }

static bool ReadFileAll(const std::wstring& path, Bytes& out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
    bool ok = !fseek(f, 0, SEEK_END);
    long n = ok ? ftell(f) : -1;
    if (n >= 0) { out.resize(n); rewind(f); ok = !n || fread(out.data(), 1, n, f) == (size_t)n; } else ok = false;
    fclose(f);
    return ok;
}

// name (lower case) as the archives store it: FNV-1, multiply first
static uint64_t NameHash(const std::wstring& name) { uint64_t h = 0xcbf29ce484222325; for (wchar_t c : name) { h *= 0x100000001b3; h ^= (uint8_t)c; } return h; }

struct Erf {
    struct Entry { uint32_t type, at, packed, size; };
    std::wstring path;
    uint32_t flags = 0;
    std::unordered_map<uint64_t, Entry> entries;
    std::vector<std::wstring> names;  // the stored ones, lower case

    // false for something else than an ERF V3.0, or an encrypted one (EA's DLC key): those stay closed
    bool Open(const std::wstring& p) {
        path = p;
        FILE* f = nullptr;
        if (_wfopen_s(&f, p.c_str(), L"rb") || !f) return false;
        Bytes h(48), t;
        bool ok = fread(h.data(), 1, 48, f) == 48 && !memcmp(h.data(), L"ERF V3.0", 16);
        uint32_t text = Get<uint32_t>(h, 16), n = Get<uint32_t>(h, 20);
        flags = Get<uint32_t>(h, 24);
        ok = ok && !(flags & 0x1FFFFFFF) && n < 1u << 20 && text < 64u << 20;
        if (ok) { t.resize(text + (size_t)n * 28); ok = t.empty() || fread(t.data(), 1, t.size(), f) == t.size(); }
        fclose(f);
        for (uint32_t i = 0; ok && i < n; i++) {
            size_t e = text + (size_t)i * 28;
            uint32_t name = Get<uint32_t>(t, e);
            entries[Get<uint64_t>(t, e + 4)] = {Get<uint32_t>(t, e + 12), Get<uint32_t>(t, e + 16), Get<uint32_t>(t, e + 20), Get<uint32_t>(t, e + 24)};
            if (name < text) { std::wstring s; for (size_t c = name; c < text && t[c]; c++) s += (wchar_t)t[c]; names.push_back(Low(s)); }
        }
        return ok;
    }
    bool Read(const std::wstring& name, Bytes& out) const {
        return ReadHash(NameHash(name), out);
    }
    bool ReadHash(uint64_t hash, Bytes& out) const {
        auto it = entries.find(hash);
        if (it == entries.end()) return false;
        const Entry& e = it->second;
        FILE* f = nullptr;
        if (e.size > 256u << 20 || e.packed > 256u << 20 || _wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
        Bytes raw(e.packed);
        bool ok = !_fseeki64(f, e.at, SEEK_SET) && (raw.empty() || fread(raw.data(), 1, raw.size(), f) == raw.size());
        fclose(f);
        if (!ok) return false;
        if (flags >> 29 == 0 || e.packed == e.size) { out = std::move(raw); return true; }
        if (flags >> 29 != 1 || raw.size() < 2) return false;  // scheme 1: one byte, then deflate; no other one seen in DA2
        out.resize(e.size);
        Inflater z;
        z.p = raw.data() + 1; z.end = raw.data() + raw.size(); z.out = z.o = out.data(); z.oend = out.data() + out.size();
        return z.Run();
    }
};
