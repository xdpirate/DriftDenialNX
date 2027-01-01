// Minimal ZIP support for exporting / importing the settings: a writer (stored entries, no compression) and a
// reader (stored and deflate entries, so zips made by any tool can be imported). No Switch dependencies, so
// it is unit tested on a PC. No Zip64, no encryption, no multi-disk archives.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dz::zip {

inline uint32_t Crc32(const void *data, size_t n, uint32_t crc = 0) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : (c >> 1);
            table[i] = c;
        }
        init = true;
    }
    const uint8_t *p = static_cast<const uint8_t *>(data);
    crc = ~crc;
    for (size_t i = 0; i < n; i++) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

// ---- Writer -------------------------------------------------------------------------------------------
struct Writer {
    struct Rec { char name[64]; uint32_t crc, size, offset; };
    FILE *f = nullptr;
    Rec *recs = nullptr;
    int count = 0, cap = 0;
    uint32_t pos = 0;
    uint16_t dos_time = 0, dos_date = 0x21;   // 1980-01-01 unless set
    bool ok = true;
};

inline void PutLe(uint8_t *&p, uint32_t v, int bytes) {
    for (int i = 0; i < bytes; i++) *p++ = static_cast<uint8_t>(v >> (8 * i));
}

inline bool WriterPut(Writer &w, const void *d, size_t n) {
    if (!w.ok) return false;
    if (n > 0 && fwrite(d, 1, n, w.f) != n) { w.ok = false; return false; }
    w.pos += static_cast<uint32_t>(n);
    return true;
}

inline void WriterBegin(Writer &w, FILE *f, int year, int month, int day, int hour, int minute, int second) {
    w = Writer{};
    w.f = f;
    if (year < 1980) year = 1980;
    w.dos_date = static_cast<uint16_t>(((year - 1980) << 9) | (month << 5) | day);
    w.dos_time = static_cast<uint16_t>((hour << 11) | (minute << 5) | (second / 2));
}

// `name` uses '/' separators and must be shorter than 64 characters.
inline bool WriterAdd(Writer &w, const char *name, const void *data, size_t size) {
    if (!w.ok || strlen(name) >= sizeof(Writer::Rec::name) || size > 0x7FFFFFFFu) { w.ok = false; return false; }
    if (w.count == w.cap) {
        const int ncap = w.cap ? w.cap * 2 : 64;
        Writer::Rec *n = static_cast<Writer::Rec *>(realloc(w.recs, sizeof(Writer::Rec) * static_cast<size_t>(ncap)));
        if (!n) { w.ok = false; return false; }
        w.recs = n;
        w.cap = ncap;
    }
    Writer::Rec &r = w.recs[w.count++];
    snprintf(r.name, sizeof r.name, "%s", name);
    r.crc = Crc32(data, size);
    r.size = static_cast<uint32_t>(size);
    r.offset = w.pos;
    uint8_t h[30], *p = h;
    PutLe(p, 0x04034b50, 4); PutLe(p, 20, 2); PutLe(p, 0x0800, 2); PutLe(p, 0, 2);   // flags: names are UTF-8
    PutLe(p, w.dos_time, 2); PutLe(p, w.dos_date, 2);
    PutLe(p, r.crc, 4); PutLe(p, r.size, 4); PutLe(p, r.size, 4);
    PutLe(p, static_cast<uint32_t>(strlen(name)), 2); PutLe(p, 0, 2);
    return WriterPut(w, h, sizeof h) && WriterPut(w, name, strlen(name)) && WriterPut(w, data, size);
}

// Writes the central directory and the end record. Frees the writer's memory. Returns false if anything failed.
inline bool WriterFinish(Writer &w) {
    const uint32_t cd_start = w.pos;
    for (int i = 0; i < w.count && w.ok; i++) {
        const Writer::Rec &r = w.recs[i];
        uint8_t h[46], *p = h;
        PutLe(p, 0x02014b50, 4); PutLe(p, 20, 2); PutLe(p, 20, 2); PutLe(p, 0x0800, 2); PutLe(p, 0, 2);
        PutLe(p, w.dos_time, 2); PutLe(p, w.dos_date, 2);
        PutLe(p, r.crc, 4); PutLe(p, r.size, 4); PutLe(p, r.size, 4);
        PutLe(p, static_cast<uint32_t>(strlen(r.name)), 2); PutLe(p, 0, 2); PutLe(p, 0, 2);
        PutLe(p, 0, 2); PutLe(p, 0, 2); PutLe(p, 0, 4); PutLe(p, r.offset, 4);
        WriterPut(w, h, sizeof h);
        WriterPut(w, r.name, strlen(r.name));
    }
    const uint32_t cd_size = w.pos - cd_start;
    uint8_t e[22], *p = e;
    PutLe(p, 0x06054b50, 4); PutLe(p, 0, 2); PutLe(p, 0, 2);
    PutLe(p, static_cast<uint32_t>(w.count), 2); PutLe(p, static_cast<uint32_t>(w.count), 2);
    PutLe(p, cd_size, 4); PutLe(p, cd_start, 4); PutLe(p, 0, 2);
    WriterPut(w, e, sizeof e);
    free(w.recs);
    w.recs = nullptr;
    return w.ok;
}

// ---- Inflate (RFC 1951) -------------------------------------------------------------------------------
namespace detail {

struct Bits {
    const uint8_t *src;
    size_t n, pos;
    uint32_t buf;
    int cnt;
    bool err;
};

inline uint32_t GetBits(Bits &b, int need) {
    while (b.cnt < need) {
        if (b.pos >= b.n) { b.err = true; return 0; }
        b.buf |= static_cast<uint32_t>(b.src[b.pos++]) << b.cnt;
        b.cnt += 8;
    }
    const uint32_t v = b.buf & ((1u << need) - 1);
    b.buf >>= need;
    b.cnt -= need;
    return v;
}

struct Huff {
    uint16_t count[16];
    uint16_t symbol[288];
};

inline void BuildHuff(Huff &h, const uint8_t *len, int n) {
    for (int i = 0; i < 16; i++) h.count[i] = 0;
    for (int i = 0; i < n; i++) h.count[len[i]]++;
    h.count[0] = 0;
    uint16_t offs[16];
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = static_cast<uint16_t>(offs[i] + h.count[i]);
    for (int i = 0; i < n; i++) if (len[i]) h.symbol[offs[len[i]]++] = static_cast<uint16_t>(i);
}

inline int Decode(Bits &b, const Huff &h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
        code |= static_cast<int>(GetBits(b, 1));
        if (b.err) return -1;
        const int count = h.count[len];
        if (code - count < first) return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

}  // namespace detail

// Inflates raw deflate data into out (capacity cap). Returns the number of bytes, or -1 on any error
// (including output that would exceed cap).
inline long Inflate(const uint8_t *src, size_t n, uint8_t *out, size_t cap) {
    using namespace detail;
    static const uint16_t lbase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const uint8_t lext[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t dbase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const uint8_t dext[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    Bits b{src, n, 0, 0, 0, false};
    size_t o = 0;
    int last;
    do {
        last = static_cast<int>(GetBits(b, 1));
        const int type = static_cast<int>(GetBits(b, 2));
        if (b.err) return -1;
        if (type == 0) {
            b.buf = 0; b.cnt = 0;   // drop the rest of the current byte
            if (b.pos + 4 > b.n) return -1;
            const unsigned len = src[b.pos] | (src[b.pos + 1] << 8), nlen = src[b.pos + 2] | (src[b.pos + 3] << 8);
            b.pos += 4;
            if ((len ^ 0xFFFF) != nlen || b.pos + len > b.n || o + len > cap) return -1;
            memcpy(out + o, src + b.pos, len);
            b.pos += len;
            o += len;
        } else if (type == 1 || type == 2) {
            Huff lit, dist;
            if (type == 1) {
                uint8_t l[288];
                for (int i = 0; i < 144; i++) l[i] = 8;
                for (int i = 144; i < 256; i++) l[i] = 9;
                for (int i = 256; i < 280; i++) l[i] = 7;
                for (int i = 280; i < 288; i++) l[i] = 8;
                BuildHuff(lit, l, 288);
                uint8_t d[30];
                for (int i = 0; i < 30; i++) d[i] = 5;
                BuildHuff(dist, d, 30);
            } else {
                const int nlen = static_cast<int>(GetBits(b, 5)) + 257, ndist = static_cast<int>(GetBits(b, 5)) + 1, ncode = static_cast<int>(GetBits(b, 4)) + 4;
                if (b.err || nlen > 286 || ndist > 30) return -1;
                static const uint8_t order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
                uint8_t lens[320] = {};
                for (int i = 0; i < ncode; i++) lens[order[i]] = static_cast<uint8_t>(GetBits(b, 3));
                if (b.err) return -1;
                Huff cl;
                BuildHuff(cl, lens, 19);
                uint8_t all[320] = {};
                int idx = 0;
                while (idx < nlen + ndist) {
                    const int sym = Decode(b, cl);
                    if (sym < 0) return -1;
                    if (sym < 16) { all[idx++] = static_cast<uint8_t>(sym); continue; }
                    int rep, val = 0;
                    if (sym == 16) { if (idx == 0) return -1; val = all[idx - 1]; rep = 3 + static_cast<int>(GetBits(b, 2)); }
                    else if (sym == 17) rep = 3 + static_cast<int>(GetBits(b, 3));
                    else rep = 11 + static_cast<int>(GetBits(b, 7));
                    if (b.err || idx + rep > nlen + ndist) return -1;
                    while (rep--) all[idx++] = static_cast<uint8_t>(val);
                }
                BuildHuff(lit, all, nlen);
                BuildHuff(dist, all + nlen, ndist);
            }
            for (;;) {
                const int sym = Decode(b, lit);
                if (sym < 0) return -1;
                if (sym < 256) {
                    if (o >= cap) return -1;
                    out[o++] = static_cast<uint8_t>(sym);
                } else if (sym == 256) {
                    break;
                } else {
                    const int s = sym - 257;
                    if (s >= 29) return -1;
                    const size_t len = lbase[s] + GetBits(b, lext[s]);
                    const int ds = Decode(b, dist);
                    if (ds < 0 || ds >= 30) return -1;
                    const size_t d = dbase[ds] + GetBits(b, dext[ds]);
                    if (b.err || d > o || o + len > cap) return -1;
                    for (size_t i = 0; i < len; i++) { out[o] = out[o - d]; o++; }
                }
            }
        } else {
            return -1;
        }
    } while (!last);
    return static_cast<long>(o);
}

// ---- Reader -------------------------------------------------------------------------------------------
struct Entry {
    char name[128];
    uint16_t method;
    uint32_t crc, csize, usize, offset;
};

struct Reader {
    const uint8_t *d = nullptr;
    size_t n = 0;
    size_t cd = 0;          // offset of the central directory
    uint32_t count = 0;
};

inline uint32_t Le(const uint8_t *p, int bytes) {
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++) v |= static_cast<uint32_t>(p[i]) << (8 * i);
    return v;
}

// Checks the end-of-archive record and that the central directory lies inside the data.
inline bool Open(Reader &r, const uint8_t *data, size_t n) {
    r = Reader{};
    if (n < 22) return false;
    size_t i = n - 22;
    const size_t lowest = n > 22 + 65535 ? n - 22 - 65535 : 0;
    for (;; i--) {
        if (Le(data + i, 4) == 0x06054b50) break;
        if (i == lowest) return false;
    }
    const uint32_t total = Le(data + i + 10, 2), cd_size = Le(data + i + 12, 4), cd_off = Le(data + i + 16, 4);
    if (total == 0xFFFF || cd_off == 0xFFFFFFFFu) return false;   // Zip64
    if (static_cast<size_t>(cd_off) + cd_size > i) return false;
    r.d = data; r.n = n; r.cd = cd_off; r.count = total;
    return true;
}

// Reads the entry at central directory position `pos` (start with r.cd) and advances pos. False at the end or on
// a damaged directory.
inline bool Next(const Reader &r, size_t &pos, uint32_t &index, Entry &e) {
    if (index >= r.count || pos + 46 > r.n || Le(r.d + pos, 4) != 0x02014b50) return false;
    const uint8_t *h = r.d + pos;
    const uint32_t flags = Le(h + 8, 2), nlen = Le(h + 28, 2), xlen = Le(h + 30, 2), clen = Le(h + 32, 2);
    if (pos + 46 + nlen + xlen + clen > r.n) return false;
    e.method = static_cast<uint16_t>(Le(h + 10, 2));
    e.crc = Le(h + 16, 4);
    e.csize = Le(h + 20, 4);
    e.usize = Le(h + 24, 4);
    e.offset = Le(h + 42, 4);
    size_t k = 0;
    for (; k < nlen && k + 1 < sizeof e.name; k++) { const char ch = static_cast<char>(h[46 + k]); e.name[k] = ch == '\\' ? '/' : ch; }
    e.name[k] = '\0';
    if (nlen >= sizeof e.name) e.name[0] = '\0';   // too long to be one of ours
    if (flags & 1) e.method = 0xFFFF;               // encrypted: cannot be extracted
    pos += 46 + nlen + xlen + clen;
    index++;
    return true;
}

// Extracts one entry into out (capacity cap) and checks its CRC. Returns the size, or -1.
inline long Extract(const Reader &r, const Entry &e, uint8_t *out, size_t cap) {
    if (e.usize > cap || static_cast<size_t>(e.offset) + 30 > r.n || Le(r.d + e.offset, 4) != 0x04034b50) return -1;
    const uint8_t *h = r.d + e.offset;
    const size_t start = static_cast<size_t>(e.offset) + 30 + Le(h + 26, 2) + Le(h + 28, 2);
    if (start > r.n || e.csize > r.n - start) return -1;
    long got;
    if (e.method == 0) {
        if (e.csize != e.usize) return -1;
        memcpy(out, r.d + start, e.csize);
        got = static_cast<long>(e.csize);
    } else if (e.method == 8) {
        got = Inflate(r.d + start, e.csize, out, cap);
        if (got != static_cast<long>(e.usize)) return -1;
    } else {
        return -1;
    }
    if (Crc32(out, static_cast<size_t>(got)) != e.crc) return -1;
    return got;
}

}  // namespace dz::zip
