#pragma once
#include <cstring>
// RFC 1951 (deflate) into a buffer whose size is known; false on bad or short data
struct Inflater {
    const unsigned char *p, *end;
    unsigned char *out, *o, *oend;
    unsigned bits = 0, have = 0;
    bool bad = false;
    struct Huff { unsigned short count[16], sym[288]; };

    int Bits(int n) {
        while ((int)have < n) { if (p >= end) { bad = true; return 0; } bits |= (unsigned)*p++ << have; have += 8; }
        int v = bits & ((1u << n) - 1);
        bits >>= n; have -= n;
        return v;
    }
    static bool Build(Huff& h, const unsigned char* len, int n) {
        unsigned short offs[16] = {};
        memset(h.count, 0, sizeof h.count);
        for (int i = 0; i < n; i++) h.count[len[i]]++;
        h.count[0] = 0;
        int left = 1;
        for (int l = 1; l < 16; l++) { left = left * 2 - h.count[l]; if (left < 0) return false; }
        for (int l = 1; l < 15; l++) offs[l + 1] = offs[l] + h.count[l];
        for (int i = 0; i < n; i++) if (len[i]) h.sym[offs[len[i]]++] = (unsigned short)i;
        return true;
    }
    int Sym(const Huff& h) {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16 && !bad; l++) {
            code |= Bits(1);
            int c = h.count[l];
            if (code - c < first) return h.sym[index + code - first];
            index += c; first = (first + c) << 1; code <<= 1;
        }
        bad = true;
        return 0;
    }
    void Codes(const Huff& lit, const Huff& dist) {
        static const unsigned short lbase[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const unsigned char lext[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const unsigned short dbase[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        while (!bad) {
            int s = Sym(lit);
            if (bad || s == 256) return;
            if (s < 256) { if (o >= oend) { bad = true; return; } *o++ = (unsigned char)s; continue; }
            if ((s -= 257) >= 29) { bad = true; return; }
            int len = lbase[s] + Bits(lext[s]), d = Sym(dist);
            if (bad || d >= 30) { bad = true; return; }
            int back = dbase[d] + Bits(d < 4 ? 0 : d / 2 - 1);
            if (bad || back > o - out || len > oend - o) { bad = true; return; }
            for (; len; len--, o++) *o = o[-back];
        }
    }
    bool Run() {
        for (int last = 0; !last && !bad;) {
            last = Bits(1);
            int type = Bits(2);
            unsigned char len[320] = {};
            Huff lit, dist;
            if (type == 0) {
                bits = have = 0;
                if (end - p < 4) return false;
                int n = p[0] | p[1] << 8;
                p += 4;
                if (n > end - p || n > oend - o) return false;
                memcpy(o, p, n); o += n; p += n;
                continue;
            }
            if (type == 3) return false;
            if (type == 1) {
                for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                Build(lit, len, 288);
                memset(len, 5, 30);
                Build(dist, len, 30);
            } else {
                static const unsigned char order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
                int nl = Bits(5) + 257, nd = Bits(5) + 1, nc = Bits(4) + 4;
                if (nl > 286 || nd > 30) return false;
                for (int i = 0; i < nc; i++) len[order[i]] = (unsigned char)Bits(3);
                if (!Build(lit, len, 19)) return false;
                memset(len, 0, sizeof len);
                for (int i = 0; i < nl + nd && !bad;) {
                    int s = Sym(lit), prev = 0, rep = 1;
                    if (s < 16) prev = s;
                    else if (s == 16) { if (!i) return false; prev = len[i - 1]; rep = 3 + Bits(2); }
                    else rep = s == 17 ? 3 + Bits(3) : 11 + Bits(7);
                    if (i + rep > nl + nd) return false;
                    while (rep--) len[i++] = (unsigned char)prev;
                }
                if (bad || !Build(lit, len, nl) || !Build(dist, len + nl, nd)) return false;
            }
            Codes(lit, dist);
        }
        return !bad && o == oend;
    }
};
