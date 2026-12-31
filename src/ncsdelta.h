// Map small edits onto a recompiled script. Instruction offsets are relative
// to the opcode. Never copy a branch displacement between different layouts.
#pragma once
#include "ncsmerge.h"

namespace delta {
static bool Branch(int op) {
    return op == 0x1d || op == 0x1e || op == 0x1f || op == 0x25;
}
static size_t Destination(const Bytes& b, size_t p) {
    return p + (int32_t)Big(Get<uint32_t>(b, p + 2));
}
// Call only after NcsLayout. A sentinel gives the final instruction its width.
struct Code {
    const Bytes& b;
    std::vector<size_t> pos;
    explicit Code(const Bytes& data) : b(data) {
        for (size_t i = 13; i < b.size(); i += NcsWidth(b, i)) pos.push_back(i);
        pos.push_back(b.size());
    }
    bool Same(size_t i, const Code& other, size_t j) const {
        size_t p = pos[i], q = other.pos[j], len = pos[i+1] - p;
        return len == other.pos[j+1] - q &&
            !memcmp(b.data()+p, other.b.data()+q, Branch(b[p]) ? 2 : len);
    }
    // Require a unique seven-instruction context in both scripts.
    bool Locate(size_t i, const Code& other, size_t& found) const {
        if (i < 3 || i+4 >= pos.size()) return false;
        bool seen = false;
        for (size_t j = 3; j+4 < other.pos.size(); ++j) {
            if (!Same(i, other, j)) continue;
            size_t k = 0;
            while (k < 7 && Same(i-3+k, other, j-3+k)) ++k;
            if (k != 7) continue;
            if (seen) return false;
            found = other.pos[j];
            seen = true;
        }
        return seen;
    }
    bool Map(size_t p, const Code& host, size_t& q) const {
        auto it = std::lower_bound(pos.begin(), pos.end(), p);
        size_t i = it - pos.begin(), self;
        return it != pos.end() && *it == p && Locate(i, *this, self) && Locate(i, host, q);
    }
    bool Incoming(size_t p) const {
        for (auto x : pos) if (x < b.size() && Branch(b[x]) && Destination(b,x) == p) return true;
        return false;
    }
};

static bool Apply(const Code& base, const Bytes& donor, const Code& host, Bytes& result) {
    const auto& b = base.b;
    if (donor.size() != b.size()) return false;
    Bytes out = host.b;
    unsigned edits = 0;
    for (size_t i = 0; i+1 < base.pos.size(); ++i) {
        size_t p = base.pos[i], n = base.pos[i+1]-p, q;
        if (!memcmp(b.data()+p, donor.data()+p, n)) continue;
        if (++edits > 32 || donor[p+1] != b[p+1] || NcsWidth(donor,p) != n ||
            !base.Map(p,host,q)) return false;
        if ((b[p] == 4 && donor[p] == 4 && b[p+1] != 6) ||
            (b[p] == 0x0b && b[p+1] == 0x20 && donor[p] == 7)) {
            std::copy_n(donor.begin()+p,n,out.begin()+q);
            continue;
        }
        size_t oldTarget, newTarget;
        if ((b[p] != 0x25 && b[p] != 0x1f) || b[p+1] ||
            !base.Map(Destination(b,p),host,oldTarget) || Destination(host.b,q) != oldTarget ||
            !base.Map(Destination(donor,p),host,newTarget)) return false;
        if (donor[p] == b[p]) {
            if (!base.Incoming(Destination(donor,p)) || !host.Incoming(newTarget)) return false;
            Put(out,q+2,Big((uint32_t)(newTarget-q)));
        } else {
            // JZ pops the comparison result. When forcing this branch, drop
            // the input integer instead of leaking a stack slot with JMP.
            if (donor[p] != 0x1d || oldTarget != newTarget || base.pos[i-2] != p-8 ||
                b[p-8] != 4 || b[p-7] != 3 || b[p-2] != 0x0b || b[p-1] != 0x20 ||
                memcmp(b.data()+p-8,donor.data()+p-8,8) ||
                base.Incoming(p-2) || base.Incoming(p) || host.Incoming(q-2) || host.Incoming(q)) return false;
            static const uint8_t drop[] = {0x1b,0,255,255,255,252,0x2d,0,0x1d};
            std::copy_n(drop,sizeof(drop),out.begin()+q-8);
        }
    }
    if (!edits || !NcsLayout(out,13,out.size(),false)) return false;
    result.swap(out);
    return true;
}

static bool Merge(const Bytes& base, const Bytes& a, const Bytes& b, Bytes& out) {
    if (!NcsLayout(base,13,base.size(),false)) return false;
    Code original(base);
    Bytes left, right;
    bool l = a.size() == base.size() && Apply(original,a,Code(b),left);
    bool r = b.size() == base.size() && Apply(original,b,Code(a),right);
    if ((!l && !r) || (l && r && left != right)) return false;
    out.swap(l ? left : right);
    return true;
}

// Keep an existing conditional wrapper intact when its literal event call
// already forwards to the other replacement under a private resource name.
static std::wstring Delegate(const Bytes& b) {
    std::wstring file;
    for (size_t p = 13; p < b.size(); p += NcsWidth(b,p)) {
        if (b[p] != 4 || b[p+1] != 0x60) continue;
        size_t q = p+NcsWidth(b,p);
        if (q-p > 68 || b.size()-q < 13 || b[q+1] != 1 || b[q+6] || b[q+7] != 4) continue;
        if (!((b[q] == 0x37 && !memcmp(b.data()+q+8,"\x05\x00\x02\xcd\x02",5)) ||
              (b[q] == 3 && !memcmp(b.data()+q+8,"\x05\x00\x00\x79\x02",5)))) continue;
        std::string name(b.begin()+p+4,b.begin()+q);
        if (!file.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.") != std::string::npos) return {};
        file = Low(Wide(name));
    }
    return EndsWith(file,L".ncs") ? file : L"";
}
}
