// The rows of the game's Key Bindings screen. optionsmenu.gfx fills it with AddKeyBinding("<action>", 1) calls; ours go behind
// the last one, IgnoreKeyBinding("PerformPrimaryAction"), which stays as it is: the DA2 Cheat Menu looks for exactly that call.
#pragma once
#include "gamefiles.h"

// "" when done, else what was wrong
static std::string GfxAddRows(const Bytes& d, const std::vector<std::string>& actions, Bytes& out) {
    if (d.size() < 12 || memcmp(d.data(), "CFX", 3) && memcmp(d.data(), "GFX", 3)) return "not a movie";
    Bytes b;
    if (d[0] == 'C') {
        uint32_t size = Get<uint32_t>(d, 4);
        if (size < 12 || size > 64u << 20) return "odd movie size";
        b.resize(size); memcpy(b.data(), d.data(), 8); b[0] = 'G';
        Inflater z;
        z.p = d.data() + 10; z.end = d.data() + d.size(); z.out = z.o = b.data() + 8; z.oend = b.data() + size;  // 2 bytes zlib header
        if (!z.Run()) return "the movie does not unpack";
    } else b = d;
    size_t tag = 8 + (5 + (b[8] >> 3) * 4 + 7) / 8 + 4, end = b.size();
    while (tag + 2 <= end) {
        uint16_t v = Get<uint16_t>(b, tag);
        bool wide = (v & 63) == 63;
        size_t len = wide ? Get<uint32_t>(b, tag + 2) : v & 63, body = tag + (wide ? 6 : 2), stop = body + len;
        if (stop > end) return "damaged movie";
        if (v >> 6 != 59 || !wide) { tag = stop; continue; }  // DoInitAction: u16 sprite, then the code
        // one pass over the code: the names, the function bodies and the jumps
        struct Size { size_t at, from, to; };
        std::vector<Size> bodies, jumps;
        std::vector<std::string> pool;
        size_t place = 0;
        int add = -1;
        for (size_t p = body + 2; p < stop;) {
            uint8_t op = b[p];
            size_t n = op & 0x80 ? Get<uint16_t>(b, p + 1) : 0, next = p + (op & 0x80 ? 3 + n : 1);
            if (next > stop) return "damaged code";
            if (op == 0x88) {
                pool.clear(); add = -1;
                for (size_t s = p + 5; s < next;) { size_t e = s; while (e < next && b[e]) e++; pool.emplace_back((char*)&b[s], e - s); s = e + 1; }
                for (size_t i = 0; i < pool.size(); i++) if (pool[i] == "AddKeyBinding") add = (int)i;
            } else if (op == 0x9B || op == 0x8E) bodies.push_back({next - 2, next, next + Get<uint16_t>(b, next - 2)});
            else if (op == 0x99 || op == 0x9D) jumps.push_back({p + 3, next, next + Get<int16_t>(b, p + 3)});
            else if (op == 0x96 && n == 9 && b[p + 3] == 8 && b[p + 10] == 8 && b[p + 5] == 7 && next + 2 <= stop && b[next] == 0x3D && b[next + 1] == 0x17
                     && b[p + 4] < pool.size() && b[p + 11] < pool.size() && pool[b[p + 11]] == "IgnoreKeyBinding" && pool[b[p + 4]] == "PerformPrimaryAction") place = next + 2;
            p = next;
        }
        if (!place || add < 0 || add > 255) { tag = stop; continue; }
        Bytes code;
        for (auto& a : actions) {
            code.push_back(0x96); Add(code, (uint16_t)(a.size() + 9));
            code.push_back(0); code.insert(code.end(), a.begin(), a.end()); code.push_back(0);
            code.push_back(7); Add(code, 1u); code.push_back(8); code.push_back((uint8_t)add);
            code.push_back(0x3D); code.push_back(0x17);
        }
        uint32_t grow = (uint32_t)code.size();
        for (auto& f : bodies) if (f.from <= place && place <= f.to) { uint32_t s = Get<uint16_t>(b, f.at) + grow; if (s > 0xFFFF) return "too many rows"; Put(b, f.at, (uint16_t)s); }
        for (auto& j : jumps) {
            int by = j.from <= place && j.to > place ? (int)grow : j.from > place && j.to <= place ? -(int)grow : 0, to = Get<int16_t>(b, j.at) + by;
            if (to > 32767 || to < -32768) return "too many rows";
            Put(b, j.at, (int16_t)to);
        }
        Put(b, tag + 2, (uint32_t)len + grow);
        Put(b, 4, (uint32_t)b.size() + grow);
        out.assign(b.begin(), b.begin() + place);
        out.insert(out.end(), code.begin(), code.end());
        out.insert(out.end(), b.begin() + place, b.end());
        return "";
    }
    return "no key list in the movie";
}
