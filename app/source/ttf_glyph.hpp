// Minimal TrueType glyph renderer, just enough to draw game titles with the console's shared system fonts:
// 'cmap' (formats 4 and 12), 'glyf' outlines (simple and composite glyphs), 'hmtx' advances, anti-aliased by
// exact area coverage. No hinting, kerning or shaping. Every read is bounds checked, so a font that is not what
// it is expected to be simply yields "no glyph" instead of crashing.
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cmath>

namespace ttf {

struct Font {
    const uint8_t *d = nullptr;
    size_t n = 0;
    uint32_t glyf = 0, loca = 0, cmap = 0, hmtx = 0;
    uint32_t cmap_sub = 0;     // offset of the chosen cmap subtable
    int cmap_fmt = 0;          // 4 or 12
    int loca_fmt = 0;          // 0: 16 bit offsets (x2), 1: 32 bit
    int num_glyphs = 0, num_hm = 0, units = 1000;
    bool ok = false;
};

struct Bitmap {
    static constexpr int Max = 26;
    int w = 0, h = 0, left = 0, top = 0;   // top: pixels above the baseline
    float advance = 0;
    uint8_t cov[Max * Max];
};

namespace detail {
inline bool In(const Font &f, uint32_t off, uint32_t len) { return off <= f.n && len <= f.n - off; }
inline uint32_t U16(const Font &f, uint32_t o) { return In(f, o, 2) ? static_cast<uint32_t>((f.d[o] << 8) | f.d[o + 1]) : 0; }
inline int32_t  S16(const Font &f, uint32_t o) { return static_cast<int16_t>(U16(f, o)); }
inline uint32_t U32(const Font &f, uint32_t o) { return In(f, o, 4) ? (static_cast<uint32_t>(f.d[o]) << 24) | (f.d[o + 1] << 16) | (f.d[o + 2] << 8) | f.d[o + 3] : 0; }

struct Pt { float x, y; };

// Collects the outline as line segments into an area-accumulation buffer (stride = w + 2).
struct Raster {
    float *a;
    int w, h, stride;
    float sx, sy, ox, oy;   // font units -> bitmap pixels: px = x*sx + ox, py = oy - y*sy
    float m[4] = {1, 0, 0, 1};
    float dx = 0, dy = 0;   // component transform (font units)

    Pt Map(float x, float y) const {
        const float tx = x * m[0] + y * m[2] + dx, ty = x * m[1] + y * m[3] + dy;
        return {tx * sx + ox, oy - ty * sy};
    }

    void Line(Pt p0, Pt p1) {
        if (p0.y == p1.y) return;
        float dir = 1.0f;
        if (p0.y > p1.y) { Pt t = p0; p0 = p1; p1 = t; dir = -1.0f; }
        const float dxdy = (p1.x - p0.x) / (p1.y - p0.y);
        float x = p0.x;
        if (p0.y < 0) x -= p0.y * dxdy;
        const int y0 = p0.y < 0 ? 0 : static_cast<int>(p0.y);
        int y1 = static_cast<int>(std::ceil(p1.y));
        if (y1 > h) y1 = h;
        for (int y = y0; y < y1; y++) {
            float *row = a + y * stride;
            const float top = p0.y > y ? p0.y : static_cast<float>(y);
            const float bot = p1.y < y + 1 ? p1.y : static_cast<float>(y + 1);
            const float dy_ = bot - top;
            const float xn = x + dxdy * dy_;
            const float d = dy_ * dir;
            float xa = x < xn ? x : xn, xb = x < xn ? xn : x;
            if (xa < 0) xa = 0;
            if (xb < 0) xb = 0;
            if (xa > w) xa = static_cast<float>(w);
            if (xb > w) xb = static_cast<float>(w);
            const float xaf = std::floor(xa);
            const int xai = static_cast<int>(xaf);
            const int xbi = static_cast<int>(std::ceil(xb));
            if (xbi <= xai + 1) {
                const float xmf = 0.5f * (xa + xb) - xaf;
                row[xai] += d - d * xmf;
                row[xai + 1] += d * xmf;
            } else {
                const float s = 1.0f / (xb - xa);
                const float xa_f = xa - xaf;
                const float a0 = 0.5f * s * (1.0f - xa_f) * (1.0f - xa_f);
                const float xb_f = xb - std::ceil(xb) + 1.0f;
                const float am = 0.5f * s * xb_f * xb_f;
                row[xai] += d * a0;
                if (xbi == xai + 2) {
                    row[xai + 1] += d * (1.0f - a0 - am);
                } else {
                    const float a1 = s * (1.5f - xa_f);
                    row[xai + 1] += d * (a1 - a0);
                    for (int xi = xai + 2; xi < xbi - 1; xi++) row[xi] += d * s;
                    const float a2 = a1 + static_cast<float>(xbi - xai - 3) * s;
                    row[xbi - 1] += d * (1.0f - a2 - am);
                }
                row[xbi] += d * am;
            }
            x = xn;
        }
    }

    void Quad(Pt p0, Pt p1, Pt p2) {
        constexpr int Steps = 6;
        Pt prev = p0;
        for (int i = 1; i <= Steps; i++) {
            const float t = static_cast<float>(i) / Steps, u = 1.0f - t;
            const Pt q = {u * u * p0.x + 2 * u * t * p1.x + t * t * p2.x, u * u * p0.y + 2 * u * t * p1.y + t * t * p2.y};
            Line(prev, q);
            prev = q;
        }
    }
};

inline bool GlyphRange(const Font &f, uint32_t gi, uint32_t &off, uint32_t &len) {
    if (gi >= static_cast<uint32_t>(f.num_glyphs)) return false;
    uint32_t a, b;
    if (f.loca_fmt == 0) { a = U16(f, f.loca + gi * 2) * 2; b = U16(f, f.loca + gi * 2 + 2) * 2; }
    else                 { a = U32(f, f.loca + gi * 4);     b = U32(f, f.loca + gi * 4 + 4); }
    if (b <= a) return false;   // empty glyph (space)
    off = f.glyf + a;
    len = b - a;
    return In(f, off, len);
}

// Draws glyph `gi` into the raster; composites recurse (depth limited).
inline bool Outline(const Font &f, uint32_t gi, Raster &r, int depth) {
    uint32_t off, len;
    if (!GlyphRange(f, gi, off, len)) return true;   // nothing to draw is fine
    if (len < 10) return false;
    const int nc = S16(f, off);
    if (nc >= 0) {
        if (nc == 0) return true;
        uint32_t p = off + 10;
        if (!In(f, p, static_cast<uint32_t>(nc) * 2 + 2)) return false;
        const int np = static_cast<int>(U16(f, p + (nc - 1) * 2)) + 1;
        if (np > 2000) return false;
        static thread_local int16_t xs[2000], ys[2000];
        static thread_local uint8_t fl[2000];
        static thread_local uint16_t ends[256];
        if (nc > 256) return false;
        for (int i = 0; i < nc; i++) ends[i] = static_cast<uint16_t>(U16(f, p + i * 2));
        p += nc * 2;
        const uint32_t ilen = U16(f, p);
        p += 2 + ilen;
        for (int i = 0; i < np;) {
            if (!In(f, p, 1)) return false;
            const uint8_t flag = f.d[p++];
            fl[i++] = flag;
            if (flag & 8) {
                if (!In(f, p, 1)) return false;
                int rep = f.d[p++];
                while (rep-- > 0 && i < np) fl[i++] = flag;
            }
        }
        int v = 0;
        for (int i = 0; i < np; i++) {
            if (fl[i] & 2) { if (!In(f, p, 1)) return false; const int dx = f.d[p++]; v += (fl[i] & 16) ? dx : -dx; }
            else if (!(fl[i] & 16)) { v += S16(f, p); p += 2; }
            xs[i] = static_cast<int16_t>(v);
        }
        v = 0;
        for (int i = 0; i < np; i++) {
            if (fl[i] & 4) { if (!In(f, p, 1)) return false; const int dy = f.d[p++]; v += (fl[i] & 32) ? dy : -dy; }
            else if (!(fl[i] & 32)) { v += S16(f, p); p += 2; }
            ys[i] = static_cast<int16_t>(v);
        }
        int start = 0;
        for (int c = 0; c < nc; c++) {
            const int end = ends[c];
            if (end < start || end >= np) return false;
            const int cnt = end - start + 1;
            auto P = [&](int i) { const int k = start + (i % cnt); return r.Map(xs[k], ys[k]); };
            auto On = [&](int i) { return (fl[start + (i % cnt)] & 1) != 0; };
            if (cnt >= 2) {
                // Start on an on-curve point (or the midpoint of two off-curve points).
                int first = -1;
                for (int i = 0; i < cnt; i++) if (On(i)) { first = i; break; }
                Pt cur, s0;
                int i0;
                if (first >= 0) { s0 = P(first); i0 = first + 1; }
                else { const Pt a = P(0), b = P(1); s0 = {(a.x + b.x) / 2, (a.y + b.y) / 2}; i0 = 1; }
                cur = s0;
                const int steps = first >= 0 ? cnt : cnt;   // points to visit after the start
                Pt ctrl{};
                bool have_ctrl = false;
                for (int k = 0; k < steps; k++) {
                    const int i = i0 + k;
                    const Pt q = P(i);
                    if (On(i)) {
                        if (have_ctrl) { r.Quad(cur, ctrl, q); have_ctrl = false; } else r.Line(cur, q);
                        cur = q;
                    } else {
                        if (have_ctrl) {
                            const Pt mid = {(ctrl.x + q.x) / 2, (ctrl.y + q.y) / 2};
                            r.Quad(cur, ctrl, mid);
                            cur = mid;
                        }
                        ctrl = q;
                        have_ctrl = true;
                    }
                }
                if (have_ctrl) r.Quad(cur, ctrl, s0); else r.Line(cur, s0);
            }
            start = end + 1;
        }
        return true;
    }
    // Composite glyph.
    if (depth >= 4) return false;
    uint32_t p = off + 10;
    for (;;) {
        if (!In(f, p, 4)) return false;
        const uint32_t flags = U16(f, p), sub = U16(f, p + 2);
        p += 4;
        float a1, a2;
        if (flags & 1) { a1 = static_cast<float>(S16(f, p)); a2 = static_cast<float>(S16(f, p + 2)); p += 4; }
        else { if (!In(f, p, 2)) return false; a1 = static_cast<int8_t>(f.d[p]); a2 = static_cast<int8_t>(f.d[p + 1]); p += 2; }
        float m[4] = {1, 0, 0, 1};
        auto F2 = [&](uint32_t o) { return static_cast<float>(S16(f, o)) / 16384.0f; };
        if (flags & 8)         { m[0] = m[3] = F2(p); p += 2; }
        else if (flags & 0x40) { m[0] = F2(p); m[3] = F2(p + 2); p += 4; }
        else if (flags & 0x80) { m[0] = F2(p); m[1] = F2(p + 2); m[2] = F2(p + 4); m[3] = F2(p + 6); p += 8; }
        Raster sub_r = r;
        const float pm[4] = {r.m[0], r.m[1], r.m[2], r.m[3]};
        // Combined transform: component matrix first, then the parent's.
        sub_r.m[0] = m[0] * pm[0] + m[1] * pm[2];
        sub_r.m[1] = m[0] * pm[1] + m[1] * pm[3];
        sub_r.m[2] = m[2] * pm[0] + m[3] * pm[2];
        sub_r.m[3] = m[2] * pm[1] + m[3] * pm[3];
        if (flags & 2) {   // offsets (point matching is not supported)
            sub_r.dx = r.dx + a1 * pm[0] + a2 * pm[2];
            sub_r.dy = r.dy + a1 * pm[1] + a2 * pm[3];
        }
        if (!Outline(f, sub, sub_r, depth + 1)) return false;
        if (!(flags & 0x20)) break;
    }
    return true;
}
}  // namespace detail

inline bool Init(Font &f, const void *data, size_t size) {
    f = Font{};
    f.d = static_cast<const uint8_t *>(data);
    f.n = size;
    using namespace detail;
    if (!data || size < 12) return false;
    const uint32_t tag = U32(f, 0);
    if (tag != 0x00010000 && tag != 0x74727565) return false;   // TrueType outlines only
    const uint32_t nt = U16(f, 4);
    uint32_t head = 0, maxp = 0, hhea = 0;
    for (uint32_t i = 0; i < nt; i++) {
        const uint32_t e = 12 + i * 16;
        if (!In(f, e, 16)) return false;
        const uint32_t t = U32(f, e), o = U32(f, e + 8);
        if (t == 0x676C7966) f.glyf = o;
        else if (t == 0x6C6F6361) f.loca = o;
        else if (t == 0x636D6170) f.cmap = o;
        else if (t == 0x686D7478) f.hmtx = o;
        else if (t == 0x68656164) head = o;
        else if (t == 0x6D617870) maxp = o;
        else if (t == 0x68686561) hhea = o;
    }
    if (!f.glyf || !f.loca || !f.cmap || !head || !maxp) return false;
    f.units = static_cast<int>(U16(f, head + 18));
    f.loca_fmt = S16(f, head + 50);
    f.num_glyphs = static_cast<int>(U16(f, maxp + 4));
    if (hhea && f.hmtx) f.num_hm = static_cast<int>(U16(f, hhea + 34));
    if (f.units <= 0 || f.num_glyphs <= 0) return false;
    // Pick a Unicode cmap: prefer format 12 (full range), else format 4 (BMP).
    const uint32_t ns = U16(f, f.cmap + 2);
    for (uint32_t i = 0; i < ns; i++) {
        const uint32_t e = f.cmap + 4 + i * 8;
        const uint32_t plat = U16(f, e), enc = U16(f, e + 2), so = f.cmap + U32(f, e + 4);
        const bool uni = plat == 0 || (plat == 3 && (enc == 1 || enc == 10));
        if (!uni || !In(f, so, 4)) continue;
        const int fmt = static_cast<int>(U16(f, so));
        if (fmt == 12 || (fmt == 4 && f.cmap_fmt != 12)) { if (fmt >= f.cmap_fmt) { f.cmap_sub = so; f.cmap_fmt = fmt; } }
    }
    f.ok = f.cmap_fmt != 0;
    return f.ok;
}

// Glyph index for a Unicode code point, 0 when the font has none.
inline uint32_t GlyphIndex(const Font &f, uint32_t cp) {
    using namespace detail;
    if (!f.ok) return 0;
    const uint32_t s = f.cmap_sub;
    if (f.cmap_fmt == 12) {
        const uint32_t ng = U32(f, s + 12);
        uint32_t lo = 0, hi = ng;
        while (lo < hi) {
            const uint32_t mid = (lo + hi) / 2, g = s + 16 + mid * 12;
            if (!In(f, g, 12)) return 0;
            const uint32_t a = U32(f, g), b = U32(f, g + 4);
            if (cp < a) hi = mid; else if (cp > b) lo = mid + 1; else return U32(f, g + 8) + (cp - a);
        }
        return 0;
    }
    if (cp > 0xFFFF) return 0;
    const uint32_t segx2 = U16(f, s + 6), segs = segx2 / 2;
    const uint32_t ends = s + 14, starts = ends + segx2 + 2, deltas = starts + segx2, ranges = deltas + segx2;
    uint32_t lo = 0, hi = segs;
    while (lo < hi) {   // first segment whose end >= cp
        const uint32_t mid = (lo + hi) / 2;
        if (U16(f, ends + mid * 2) < cp) lo = mid + 1; else hi = mid;
    }
    if (lo >= segs) return 0;
    const uint32_t st = U16(f, starts + lo * 2);
    if (cp < st) return 0;
    const uint32_t delta = U16(f, deltas + lo * 2), ro = U16(f, ranges + lo * 2);
    if (ro == 0) return (cp + delta) & 0xFFFF;
    const uint32_t g = U16(f, ranges + lo * 2 + ro + (cp - st) * 2);
    return g == 0 ? 0 : ((g + delta) & 0xFFFF);
}

// Renders glyph `gi` at `px` pixels per em. Returns false if the glyph is unusable or too large.
inline bool Render(const Font &f, uint32_t gi, float px, Bitmap &out) {
    using namespace detail;
    out.w = out.h = out.left = out.top = 0;
    const float s = px / static_cast<float>(f.units);
    out.advance = 0;
    if (f.num_hm > 0 && f.hmtx) {
        const uint32_t k = gi < static_cast<uint32_t>(f.num_hm) ? gi : static_cast<uint32_t>(f.num_hm - 1);
        out.advance = static_cast<float>(U16(f, f.hmtx + k * 4)) * s;
    } else {
        out.advance = px;
    }
    uint32_t off, len;
    if (!GlyphRange(f, gi, off, len)) return true;   // blank glyph, only an advance
    if (len < 10) return false;
    const float xmin = static_cast<float>(S16(f, off + 2)), ymin = static_cast<float>(S16(f, off + 4));
    const float xmax = static_cast<float>(S16(f, off + 6)), ymax = static_cast<float>(S16(f, off + 8));
    const int left = static_cast<int>(std::floor(xmin * s)) - 1, top = static_cast<int>(std::ceil(ymax * s)) + 1;
    const int right = static_cast<int>(std::ceil(xmax * s)) + 1, bottom = static_cast<int>(std::floor(ymin * s)) - 1;
    const int w = right - left, h = top - bottom;
    if (w <= 0 || h <= 0 || w > Bitmap::Max || h > Bitmap::Max) return false;
    static thread_local float acc[(Bitmap::Max + 2) * Bitmap::Max];
    const int stride = w + 2;
    for (int i = 0; i < stride * h; i++) acc[i] = 0.0f;
    Raster r;
    r.a = acc; r.w = w; r.h = h; r.stride = stride;
    r.sx = s; r.sy = s; r.ox = static_cast<float>(-left); r.oy = static_cast<float>(top);
    if (!Outline(f, gi, r, 0)) return false;
    for (int y = 0; y < h; y++) {
        float sum = 0.0f;
        for (int x = 0; x < w; x++) {
            sum += acc[y * stride + x];
            float c = std::fabs(sum);
            if (c > 1.0f) c = 1.0f;
            out.cov[y * w + x] = static_cast<uint8_t>(c * 255.0f + 0.5f);
        }
    }
    out.w = w; out.h = h; out.left = left; out.top = top;
    return true;
}

}  // namespace ttf
