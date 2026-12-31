// Recover event calls around a script entry point, then compare the bodies against
// the installed game. Never run two complete replacements for the same event.
#pragma once
#include "ncs.h"

struct NcsParts {
    Bytes body;
    std::vector<std::wstring> before, after;
};

static bool NcsEntry(const Bytes& b, size_t& pos) {
    if (b.size() < 21 || memcmp(b.data(), "NCS V1.0B", 9) || Big(Get<uint32_t>(b, 9)) != b.size()) return false;
    pos = b[13] == 2 && b[14] == 3 ? 15 : 13;
    return true;
}

// Only accept the exact GetCurrentEvent / HandleEventRef / stack cleanup sequence.
// Re-encoding validates the instructions as well as the resource string.
static bool ReadCalls(const Bytes& b, size_t& p, std::vector<std::wstring>& calls) {
    while (b.size() - p >= 9 && b[p] == 5) {
        size_t n = b[p + 7] * 256u + b[p + 8];
        if (n <= 4 || n > 64 || n > b.size() - p - 9) return false;
        std::string name(b.begin() + p + 9, b.begin() + p + 9 + n - 4);
        if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos) return false;
        Bytes expected;
        NcsCall(expected, Wide(name));
        if (expected.size() > b.size() - p || !std::equal(expected.begin(), expected.end(), b.begin() + p)) return false;
        p += expected.size();
        calls.push_back(Low(Wide(name)));
    }
    return true;
}

static bool SplitNcs(const Bytes& b, size_t entry, NcsParts& out) {
    size_t p;
    if (!NcsEntry(b, p) || p != entry || !ReadCalls(b, p, out.before)) return false;
    size_t jump = p;
    if (b.size() - p < 8 || b[p] != 0x1e || b[p+1]) return false;
    p += 6;
    if (!ReadCalls(b, p, out.after) || b.size() - p < 3 || b[p] != 0x20 || b[p+1] ||
        Big(Get<uint32_t>(b, jump + 2)) != p + 2 - jump) return false;
    out.body.assign(b.begin(), b.begin() + entry);
    out.body.insert(out.body.end(), b.begin() + jump, b.begin() + jump + 6);
    Put(out.body, entry + 2, Big(8));
    out.body.insert(out.body.end(), b.begin() + p, b.end());
    Put(out.body, 9, Big((uint32_t)out.body.size()));
    return true;
}

// Decode only known DA2 instruction widths. Never scan for byte patterns inside
// strings, and never combine separate bytes of a single constant.
static size_t NcsWidth(const Bytes& b, size_t i) {
    if (b.size() - i < 2) return 0;
    unsigned type = b[i+1];
    switch (b[i]) {
    case 0x01: case 0x03: case 0x21: case 0x30: case 0x32: case 0x37: case 0x39: return 8;
    case 0x04:
        if (type == 3 || type == 4 || type == 6) return 6;
        if ((type == 5 || type == 0x60) && b.size() - i >= 4) return 4 + b[i+2] * 256u + b[i+3];
        return 0;
    case 0x05: return 5;
    case 0x0b: case 0x0c: return type >= 0x20 && type <= 0x23 ? 2 : 0;
    case 0x1b: case 0x1d: case 0x1e: case 0x1f: case 0x23: case 0x24: case 0x25: return 6;
    case 0x02: case 0x06: case 0x07: case 0x08: case 0x09: case 0x0a:
    case 0x0d: case 0x0e: case 0x0f: case 0x10: case 0x11: case 0x12: case 0x13:
    case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
    case 0x20: case 0x22: case 0x2a: case 0x2b: case 0x2d: return 2;
    default: return 0;
    }
}

static bool OverlayConstants(const Bytes& base, const Bytes& mod, Bytes& result,
                             std::vector<size_t>* disputed = nullptr, bool* independent = nullptr) {
    if (mod.size() != base.size()) return false;
    for (size_t i = 13; i < base.size();) {
        size_t n = NcsWidth(base, i);
        if (!n || n > base.size() - i) return false;
        bool previous = !std::equal(base.begin()+i,base.begin()+i+n,result.begin()+i);
        auto start = mod.begin() + i, end = start + n;
        if (!std::equal(start, end, base.begin() + i)) {
            if (base[i] != 4 || base[i+1] == 6 || !std::equal(start, start + 2, base.begin() + i) ||
                NcsWidth(mod, i) != n) return false;
            if (previous && !std::equal(start, end, result.begin() + i)) {
                if (!disputed) return false;
                disputed->push_back(i);
            } else if (!previous && independent) *independent = true;
            std::copy(start, end, result.begin() + i);
        } else if (previous && independent) *independent = true;
        i += n;
    }
    return true;
}

// Validate instruction boundaries before treating an unrelated replacement as
// the body for other mods' entry calls. A straight-line forwarder may branch
// within its own prefix but cannot return early or skip the forwarding call.
static bool NcsLayout(const Bytes& b, size_t start, size_t end, bool prefix) {
    std::vector<bool> boundary(end + 1);
    std::vector<size_t> jumps;
    boundary[end] = prefix;
    for (size_t i = start; i < end;) {
        size_t n = NcsWidth(b, i);
        if (!n || n > end - i) return false;
        boundary[i] = true;
        auto op = b[i];
        if (prefix) {
            // Do not extract code that can overwrite the saved event, pass it
            // by reference, call another subroutine or forward it twice.
            if (op == 1 || op == 0x1e || op == 0x20 || (op >= 0x23 && op != 0x25)) return false;
            if (op == 5) {
                unsigned action = b[i+2] * 256u + b[i+3];
                if (action == 121 || action == 717) return false;
            }
        }
        if (op == 0x1d || op == 0x1e || op == 0x1f || op == 0x25) {
            int64_t dst = (int64_t)i + (int32_t)Big(Get<uint32_t>(b, i + 2));
            if (dst < (int64_t)start || dst > (int64_t)end || (prefix && dst <= (int64_t)i)) return false;
            jumps.push_back((size_t)dst);
        }
        i += n;
    }
    for (auto target : jumps) if (!boundary[target]) return false;
    return true;
}

// event ev = GetCurrentEvent(); ... HandleEvent(ev, R"original.ncs");
// Only one local, standard cleanup, and a void script. No plot return conversion.
static bool Forwarder(const Bytes& b, std::wstring& original, Bytes& prefix) {
    static const Bytes init = {2,16,5,0,0,108,0,1,1,255,255,255,248,0,4,27,0,255,255,255,252};
    static const Bytes tail = {3,1,255,255,255,248,0,4,5,0,0,121,2,27,0,255,255,255,252,32,0};
    if (b.size() < 21 + init.size() + tail.size() + 9 || b[13] != 0x1e ||
        !std::equal(init.begin(), init.end(), b.begin()+21) ||
        !std::equal(tail.rbegin(), tail.rend(), b.rbegin())) return false;
    size_t end = b.size() - tail.size();
    size_t i = 21 + init.size();
    while (i < end) {
        size_t n = NcsWidth(b, i);
        if (!n || n > end - i) return false;
        if (i + n == end) break;
        i += n;
    }
    if (i + 9 > end || end - i > 68 || b[i] != 4 || b[i+1] != 0x60 ||
        !NcsLayout(b, 21 + init.size(), i, true)) return false;
    std::string file(b.begin() + i + 4, b.begin() + end);
    if (file.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.") != std::string::npos) return false;
    original = Low(Wide(file));
    if (!EndsWith(original, L".ncs")) return false;
    prefix.assign(b.begin(), b.begin() + i);
    prefix.insert(prefix.end(), b.end() - 8, b.end());
    Put(prefix, 9, Big((uint32_t)prefix.size()));
    return true;
}
