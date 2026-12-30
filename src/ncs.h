// Hooks around a compiled script. Every DA2 script starts with JSR <body> / RETN (plot scripts: RSADDI before it, the room for
// their answer), and every jump is relative. So the calls go around that JSR and the script behind it moves as one block.
#pragma once
#include "gamefiles.h"

static uint32_t Big(uint32_t v) { return _byteswap_ulong(v); }

// event ev = GetCurrentEvent(); HandleEventRef(ev, R"<name>.ncs");
static void NcsCall(Bytes& b, const std::wstring& script) {
    std::string name = Utf8(script) + ".ncs";
    static const uint8_t get[] = {5, 0, 0, 0x6C, 0}, call[] = {0x37, 1, 0xFF, 0xFF, 0xFF, 0xF8, 0, 4, 5, 0, 2, 0xCD, 2, 0x1B, 0, 0xFF, 0xFF, 0xFF, 0xFC};
    b.insert(b.end(), get, get + sizeof get);
    b.push_back(4); b.push_back(0x60); b.push_back((uint8_t)(name.size() >> 8)); b.push_back((uint8_t)name.size());
    b.insert(b.end(), name.begin(), name.end());
    b.insert(b.end(), call, call + sizeof call);
}

// PrintToLog("<text>"): the game drops it, a hook of ours hands it to the native mods
static void NcsPrint(Bytes& b, const std::string& text) {
    b.push_back(4); b.push_back(5); b.push_back((uint8_t)(text.size() >> 8)); b.push_back((uint8_t)text.size());
    b.insert(b.end(), text.begin(), text.end());
    for (uint8_t v : {5, 0, 0, 5, 1}) b.push_back(v);
}

static bool NcsAround(const Bytes& in, const Bytes& pre, const Bytes& post, Bytes& out) {
    if (in.size() < 21 || memcmp(in.data(), "NCS V1.0B", 9)) return false;
    size_t jsr = in[13] == 2 && in[14] == 3 ? 15 : 13;
    if (in.size() < jsr + 8 || in[jsr] != 0x1E || in[jsr + 1] || in[jsr + 6] != 0x20 || in[jsr + 7]) return false;
    uint32_t to = Big(Get<uint32_t>(in, jsr + 2));
    if (to < 8 || jsr + to >= in.size()) return false;
    out.assign(in.begin(), in.begin() + jsr);
    out.insert(out.end(), pre.begin(), pre.end());
    out.push_back(0x1E); out.push_back(0); Add(out, Big(to + (uint32_t)post.size()));
    out.insert(out.end(), post.begin(), post.end());
    out.insert(out.end(), in.begin() + jsr + 6, in.end());
    Put(out, 9, Big((uint32_t)out.size()));
    return true;
}
