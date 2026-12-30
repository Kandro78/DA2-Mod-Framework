// DA2 talk tables: GFF V4.0 "TLK V0.5", Huffman-coded UTF-16. Layout: DA2 Community Patch\tools\tlk.py.
#pragma once
#include <queue>
#include "gamefiles.h"

typedef std::map<uint32_t, std::wstring> Texts;

static bool TlkRead(const Bytes& b, Texts& out) {
    if (b.size() < 40 || memcmp(b.data(), "GFF V4.0PC  TLK V0.5", 20)) return false;
    uint32_t data = Get<uint32_t>(b, 24), n[3] = {};
    size_t at[3] = {};
    for (int i = 0; i < 3; i++) {
        uint32_t o = Get<uint32_t>(b, (size_t)data + 4 * i);
        if (o == 0xFFFFFFFF) continue;
        n[i] = Get<uint32_t>(b, (size_t)data + o);
        at[i] = (size_t)data + o + 4;
        if (at[i] + (uint64_t)n[i] * (i ? 4 : 8) > b.size()) return false;
    }
    int nodes = (int)n[1] / 2;
    for (uint32_t i = 0; i < n[0]; i++) {
        uint32_t id = Get<uint32_t>(b, at[0] + 8 * (size_t)i), bit = Get<uint32_t>(b, at[0] + 8 * (size_t)i + 4);
        std::wstring s;
        while (nodes) {
            int e = nodes - 1;
            while (e >= 0) {
                if (bit >> 5 >= n[2]) return false;
                int next = Get<int>(b, at[1] + 4 * (e * 2 + (Get<uint32_t>(b, at[2] + 4 * (size_t)(bit >> 5)) >> (bit & 31) & 1)));
                bit++;
                if (next >= nodes || next == e) return false;
                e = next;
            }
            if (wchar_t c = (wchar_t)~e) s += c; else break;
        }
        out[id] = std::move(s);
    }
    return true;
}

static Bytes TlkWrite(const Texts& texts) {
    std::map<wchar_t, uint32_t> count;
    for (auto& t : texts) { for (wchar_t c : t.second) count[c]++; count[0]++; }
    if (count.size() < 2) count[count.count(0) ? L' ' : 0] += 1;  // every code needs at least one bit
    typedef std::pair<uint64_t, int> Item;  // weight and, to keep the order fixed, age; value below
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> heap;
    std::vector<int> value, tree;
    for (auto& c : count) { heap.push({c.second, (int)value.size()}); value.push_back(~(int)c.first); }
    while (heap.size() > 1) {
        Item a = heap.top(); heap.pop(); Item b = heap.top(); heap.pop();
        tree.push_back(value[a.second]); tree.push_back(value[b.second]);
        heap.push({a.first + b.first, (int)value.size()}); value.push_back((int)tree.size() / 2 - 1);
    }
    std::unordered_map<wchar_t, std::vector<bool>> code;
    std::vector<std::pair<int, std::vector<bool>>> todo{{(int)tree.size() / 2 - 1, {}}};
    while (!todo.empty()) {
        auto t = todo.back(); todo.pop_back();
        for (int bit = 0; bit < 2; bit++) {
            auto path = t.second; path.push_back(bit != 0);
            int v = tree[t.first * 2 + bit];
            if (v >= 0) todo.push_back({v, path}); else code[(wchar_t)~v] = path;
        }
    }
    std::vector<uint32_t> bits; uint32_t used = 0;
    auto put = [&](wchar_t c) { for (bool on : code[c]) { if (used >> 5 >= bits.size()) bits.push_back(0); if (on) bits[used >> 5] |= 1u << (used & 31); used++; } };
    std::unordered_map<std::wstring, uint32_t> seen;
    Bytes list;
    for (auto& t : texts) {
        auto s = seen.emplace(t.second, used);
        Add(list, t.first); Add(list, s.first->second);
        if (s.second) { for (wchar_t c : t.second) put(c); put(0); }
    }
    static const uint8_t head[] =  // two structs, HTLK (three lists) and HSTR (id, offset); data at 0x78
        "GFF V4.0PC  TLK V0.5\2\0\0\0\x78\0\0\0" "HTLK\3\0\0\0\x3C\0\0\0\x0C\0\0\0" "HSTR\2\0\0\0\x60\0\0\0\x08\0\0\0"
        "\x3E\x4A\0\0\1\0\0\xC0\0\0\0\0" "\x3F\x4A\0\0\5\0\0\x80\4\0\0\0" "\x40\x4A\0\0\4\0\0\x80\x08\0\0\0"
        "\x3C\x4A\0\0\4\0\0\0\0\0\0\0" "\x3D\x4A\0\0\4\0\0\0\4\0\0\0";
    static_assert(sizeof head == 0x78 + 1, "header size");
    Bytes b(head, head + 0x78);
    uint32_t at = 12;
    Add(b, at); at += 4 + (uint32_t)list.size(); Add(b, at); at += 4 + 4 * (uint32_t)tree.size(); Add(b, at);
    Add(b, (uint32_t)texts.size()); b.insert(b.end(), list.begin(), list.end());
    Add(b, (uint32_t)tree.size()); for (int v : tree) Add(b, v);
    Add(b, (uint32_t)bits.size()); size_t o = b.size(); b.resize(o + 4 * bits.size()); if (!bits.empty()) memcpy(&b[o], bits.data(), 4 * bits.size());
    return b;
}
