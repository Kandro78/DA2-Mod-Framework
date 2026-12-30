// DA2 tables: GFF V4.0 "G2DA V0.2". Layout: DA2 Community Patch\tools\gda.py.
#pragma once
#include "gamefiles.h"

struct Cell {
    uint32_t bits = 0;     // int, float or bool
    bool none = true;      // of a text cell
    std::wstring text;
    bool operator==(const Cell& o) const { return bits == o.bits && none == o.none && text == o.text; }
};
struct Column { uint32_t hash; uint8_t kind; uint32_t type, at; };  // type: 5 int, 8 float, 0 bool, 14 text
struct Table {
    std::vector<Column> cols;
    std::vector<std::vector<Cell>> rows;
    int Col(uint32_t hash) const { for (size_t i = 0; i < cols.size(); i++) if (cols[i].hash == hash) return (int)i; return -1; }
};
static const uint32_t kIdColumn = 1727777078;  // "ID"

// CRC32 of the lower-case name in UTF-16LE; "#123" is a hash itself, for the columns whose name nobody knows
static uint32_t ColumnHash(const std::wstring& name) {
    if (!name.empty() && name[0] == L'#') return wcstoul(name.c_str() + 1, nullptr, 10);
    uint32_t c = ~0u;
    for (wchar_t w : Low(name)) for (uint8_t b : {(uint8_t)w, (uint8_t)(w >> 8)}) { c ^= b; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0); }
    return ~c;
}

static bool GdaRead(const Bytes& b, Table& t) {
    if (b.size() < 84 || memcmp(b.data(), "GFF V4.0PC  G2DAV0.2", 20) || Get<uint32_t>(b, 20) != 3) return false;
    uint32_t data = Get<uint32_t>(b, 24), fields = Get<uint32_t>(b, 64), at = Get<uint32_t>(b, 68), size = Get<uint32_t>(b, 72);
    uint32_t step = Get<uint32_t>(b, 56);  // 8 in the game's own tables, 5 in those of the common modding tools
    size_t cols = (size_t)data + Get<uint32_t>(b, data);
    uint32_t rowsAt = Get<uint32_t>(b, (size_t)data + 4), n = Get<uint32_t>(b, cols);
    if (n != fields || step < 5 || step > 64 || cols + 4 + (uint64_t)n * step > b.size() || at + (uint64_t)n * 12 > b.size()) return false;
    for (uint32_t i = 0; i < n; i++) {
        Column c{Get<uint32_t>(b, cols + 4 + (size_t)step * i), Get<uint8_t>(b, cols + 8 + (size_t)step * i), Get<uint32_t>(b, at + 12 * i + 4), Get<uint32_t>(b, at + 12 * i + 8)};
        if (c.type != 5 && c.type != 8 && c.type != 0 && c.type != 14) return false;
        if (c.at + (c.type ? 4 : 1) > size) return false;
        t.cols.push_back(c);
    }
    if (rowsAt == 0xFFFFFFFF) return true;
    size_t rows = (size_t)data + rowsAt;
    uint32_t count = Get<uint32_t>(b, rows);
    if (rows + 4 + (uint64_t)count * size > b.size()) return false;
    for (uint32_t r = 0; r < count; r++) {
        std::vector<Cell> row(n);
        for (uint32_t i = 0; i < n; i++) {
            size_t p = rows + 4 + (size_t)r * size + t.cols[i].at;
            uint32_t v = t.cols[i].type ? Get<uint32_t>(b, p) : Get<uint8_t>(b, p);
            if (t.cols[i].type != 14) { row[i].bits = v; continue; }
            if (v == 0xFFFFFFFF) continue;
            uint32_t len = Get<uint32_t>(b, (size_t)data + v);
            if ((uint64_t)data + v + 4 + (uint64_t)len * 2 > b.size()) return false;
            row[i].none = false;
            for (uint32_t c = 0; c + 1 < len; c++) row[i].text += (wchar_t)Get<uint16_t>(b, (size_t)data + v + 4 + 2 * c);
        }
        t.rows.push_back(std::move(row));
    }
    return true;
}

static Bytes GdaWrite(const Table& t) {
    uint32_t n = (uint32_t)t.cols.size(), size = 0;
    for (auto& c : t.cols) size = (std::max)(size, c.at + (c.type ? 4 : 1));
    size = (size + 3) & ~3u;
    Bytes b(20), d;
    memcpy(b.data(), "GFF V4.0PC  G2DAV0.2", 20);
    Add(b, 3u); Add(b, 76 + 48 + 12 * n);
    auto def = [&](const char* name, uint32_t fields, uint32_t at, uint32_t bytes) { b.insert(b.end(), name, name + 4); Add(b, fields); Add(b, at); Add(b, bytes); };
    def("gtop", 2, 76, 8); def("colm", 2, 100, 8); def("rows", n, 124, size);
    for (uint32_t v : {10002u, 0xC0000001u, 0u, 10003u, 0xC0000002u, 4u, 10001u, 4u, 0u, 10999u, 0u, 4u}) Add(b, v);
    for (uint32_t i = 0; i < n; i++) { Add(b, 10005 + i); Add(b, t.cols[i].type); Add(b, t.cols[i].at); }
    Add(d, 8u); Add(d, t.rows.empty() ? 0xFFFFFFFF : 12 + 8 * n); Add(d, n);
    for (auto& c : t.cols) { Add(d, c.hash); Add(d, (uint32_t)(0xFFFFFF00 | c.kind)); }
    if (!t.rows.empty()) {
        Add(d, (uint32_t)t.rows.size());
        size_t rows = d.size();
        d.resize(rows + t.rows.size() * size, 0xFF);
        std::map<std::wstring, uint32_t> seen;
        for (size_t r = 0; r < t.rows.size(); r++) for (uint32_t i = 0; i < n; i++) {
            const Cell& c = t.rows[r][i];
            size_t p = rows + r * size + t.cols[i].at;
            if (!t.cols[i].type) { d[p] = (uint8_t)c.bits; continue; }
            if (t.cols[i].type != 14) { Put(d, p, c.bits); continue; }
            if (c.none) continue;
            auto s = seen.find(c.text);
            if (s == seen.end()) {
                while (d.size() % 4) d.push_back(0xFF);
                s = seen.emplace(c.text, (uint32_t)d.size()).first;
                Add(d, (uint32_t)c.text.size() + 1);
                for (wchar_t w : c.text) Add(d, (uint16_t)w);
                Add(d, (uint16_t)0);
            }
            Put(d, p, s->second);
        }
    }
    b.insert(b.end(), d.begin(), d.end());
    return b;
}
