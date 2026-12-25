// Tiny baseline JPEG decoder, just enough for the game icons (256x256, baseline, YCbCr or gray) that
// the system keeps in each game's control data. No dependencies. Progressive / arithmetic coded files are
// rejected (JpegDecode returns false) and the app shows "no icon" instead.
#pragma once

#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <cmath>

namespace jpg {

struct HuffTable {
    bool    present = false;
    uint8_t bits[17] = {};
    uint8_t vals[256] = {};
    int     mincode[17] = {}, maxcode[18] = {}, valptr[17] = {};
};

struct Component {
    int id = 0, h = 1, v = 1, tq = 0, td = 0, ta = 0;
    int pred = 0;
    int bw = 0, bh = 0;          // plane size in blocks (padded to whole MCUs)
    uint8_t *plane = nullptr;    // bw*8 x bh*8
};

class Decoder {
  public:
    ~Decoder() { for (auto &c : comp_) free(c.plane); }

    // Decodes into `rgb` (w*h*3, allocated by the caller for at most max_w*max_h pixels). Returns false on any
    // problem. On success w/h hold the image size.
    bool Decode(const uint8_t *data, size_t size, int max_w, int max_h, int &w, int &h, uint8_t *rgb) {
        data_ = data; size_ = size; pos_ = 0;
        if (size < 4 || data[0] != 0xFF || data[1] != 0xD8) return false;
        pos_ = 2;
        bool have_frame = false;
        for (;;) {
            int m = NextMarker();
            if (m < 0) return false;
            if (m == 0xD9) return false;                       // EOI before any scan
            if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) continue;
            const int len = Be16();
            if (len < 2 || pos_ + static_cast<size_t>(len - 2) > size_) return false;
            const size_t seg_end = pos_ + static_cast<size_t>(len - 2);
            switch (m) {
                case 0xDB: if (!ReadDqt(seg_end)) return false; break;
                case 0xC4: if (!ReadDht(seg_end)) return false; break;
                case 0xDD: if (len != 4) return false; restart_ = Be16(); break;
                case 0xC0: case 0xC1:
                    if (!ReadSof(seg_end, max_w, max_h)) return false;
                    have_frame = true;
                    break;
                case 0xC2: case 0xC3: case 0xC5: case 0xC6: case 0xC7: case 0xC9: case 0xCA: case 0xCB: case 0xCD: case 0xCE: case 0xCF:
                    return false;                              // progressive, lossless, arithmetic: not supported
                case 0xDA: {
                    if (!have_frame) return false;
                    if (!ReadSos(seg_end)) return false;
                    if (!DecodeScan()) return false;
                    w = width_; h = height_;
                    ColorConvert(rgb);
                    return true;
                }
                default: break;
            }
            pos_ = seg_end;
        }
    }

  private:
    const uint8_t *data_ = nullptr;
    size_t size_ = 0, pos_ = 0;
    uint16_t qt_[4][64] = {};
    bool     qt_ok_[4] = {};
    HuffTable dc_[4], ac_[4];
    Component comp_[3];
    int ncomp_ = 0, width_ = 0, height_ = 0, hmax_ = 1, vmax_ = 1, mcux_ = 0, mcuy_ = 0, restart_ = 0;
    // bit reader
    uint32_t bitbuf_ = 0; int bitcnt_ = 0; bool hit_marker_ = false;

    static const uint8_t *Zigzag() {
        static const uint8_t z[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
                                      35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
        return z;
    }

    int Be16() { if (pos_ + 2 > size_) return -1; const int v = (data_[pos_] << 8) | data_[pos_ + 1]; pos_ += 2; return v; }

    int NextMarker() {
        while (pos_ < size_ && data_[pos_] != 0xFF) pos_++;
        while (pos_ < size_ && data_[pos_] == 0xFF) pos_++;
        if (pos_ >= size_) return -1;
        return data_[pos_++];
    }

    bool ReadDqt(size_t end) {
        while (pos_ < end) {
            const int pq = data_[pos_] >> 4, tq = data_[pos_] & 15;
            pos_++;
            if (tq > 3 || pq > 1) return false;
            const size_t need = pq ? 128 : 64;
            if (pos_ + need > end) return false;
            for (int i = 0; i < 64; i++) {
                const int v = pq ? (data_[pos_] << 8) | data_[pos_ + 1] : data_[pos_];
                pos_ += pq ? 2 : 1;
                qt_[tq][Zigzag()[i]] = static_cast<uint16_t>(v);
            }
            qt_ok_[tq] = true;
        }
        return true;
    }

    bool ReadDht(size_t end) {
        while (pos_ + 17 <= end) {
            const int tc = data_[pos_] >> 4, th = data_[pos_] & 15;
            pos_++;
            if (tc > 1 || th > 3) return false;
            HuffTable &t = tc ? ac_[th] : dc_[th];
            int total = 0;
            for (int i = 1; i <= 16; i++) { t.bits[i] = data_[pos_++]; total += t.bits[i]; }
            if (total > 256 || pos_ + static_cast<size_t>(total) > end) return false;
            for (int i = 0; i < total; i++) t.vals[i] = data_[pos_++];
            int code = 0, k = 0;
            for (int l = 1; l <= 16; l++) {
                t.valptr[l] = k;
                t.mincode[l] = code;
                code += t.bits[l];
                k += t.bits[l];
                t.maxcode[l] = t.bits[l] ? code - 1 : -1;
                code <<= 1;
            }
            t.maxcode[17] = 0x7FFFFFFF;
            t.present = true;
        }
        return true;
    }

    bool ReadSof(size_t end, int max_w, int max_h) {
        if (pos_ + 6 > end) return false;
        if (data_[pos_] != 8) return false;                    // 8 bit samples only
        height_ = (data_[pos_ + 1] << 8) | data_[pos_ + 2];
        width_  = (data_[pos_ + 3] << 8) | data_[pos_ + 4];
        ncomp_  = data_[pos_ + 5];
        pos_ += 6;
        if (width_ <= 0 || height_ <= 0 || width_ > max_w || height_ > max_h) return false;
        if ((ncomp_ != 1 && ncomp_ != 3) || pos_ + static_cast<size_t>(ncomp_) * 3 > end) return false;
        hmax_ = vmax_ = 1;
        for (int i = 0; i < ncomp_; i++) {
            Component &c = comp_[i];
            c.id = data_[pos_]; c.h = data_[pos_ + 1] >> 4; c.v = data_[pos_ + 1] & 15; c.tq = data_[pos_ + 2];
            pos_ += 3;
            if (c.h < 1 || c.h > 2 || c.v < 1 || c.v > 2 || c.tq > 3) return false;
            if (c.h > hmax_) hmax_ = c.h;
            if (c.v > vmax_) vmax_ = c.v;
        }
        mcux_ = (width_  + 8 * hmax_ - 1) / (8 * hmax_);
        mcuy_ = (height_ + 8 * vmax_ - 1) / (8 * vmax_);
        for (int i = 0; i < ncomp_; i++) {
            Component &c = comp_[i];
            c.bw = mcux_ * c.h; c.bh = mcuy_ * c.v;
            free(c.plane);
            c.plane = static_cast<uint8_t *>(malloc(static_cast<size_t>(c.bw) * 8 * c.bh * 8));
            if (!c.plane) return false;
        }
        return true;
    }

    bool ReadSos(size_t end) {
        if (pos_ >= end) return false;
        const int n = data_[pos_++];
        if (n != ncomp_ || pos_ + static_cast<size_t>(n) * 2 + 3 > end) return false;   // one interleaved scan only
        for (int i = 0; i < n; i++) {
            const int id = data_[pos_], t = data_[pos_ + 1];
            pos_ += 2;
            int k = -1;
            for (int j = 0; j < ncomp_; j++) if (comp_[j].id == id) k = j;
            if (k < 0) return false;
            comp_[k].td = t >> 4; comp_[k].ta = t & 15;
            if (comp_[k].td > 3 || comp_[k].ta > 3) return false;
        }
        pos_ = end;   // spectral selection / approximation bytes are irrelevant for baseline
        return true;
    }

    // ---- entropy decoding ----
    void ResetBits() { bitbuf_ = 0; bitcnt_ = 0; hit_marker_ = false; }

    int GetBit() {
        if (bitcnt_ == 0) {
            int b = 0;
            if (!hit_marker_ && pos_ < size_) {
                b = data_[pos_];
                if (b == 0xFF) {
                    const int b2 = pos_ + 1 < size_ ? data_[pos_ + 1] : 0xD9;
                    if (b2 == 0) pos_ += 2;
                    else { hit_marker_ = true; b = 0; }       // a marker: feed zeros until the scan logic handles it
                } else pos_++;
            } else hit_marker_ = true;
            bitbuf_ = static_cast<uint32_t>(b);
            bitcnt_ = 8;
        }
        bitcnt_--;
        return (bitbuf_ >> bitcnt_) & 1;
    }

    int Receive(int n) { int v = 0; while (n-- > 0) v = (v << 1) | GetBit(); return v; }
    static int Extend(int v, int n) { return n && v < (1 << (n - 1)) ? v - (1 << n) + 1 : v; }

    int DecodeHuff(const HuffTable &t) {
        int code = 0;
        for (int l = 1; l <= 16; l++) {
            code = (code << 1) | GetBit();
            if (t.maxcode[l] >= 0 && code <= t.maxcode[l] && code >= t.mincode[l]) return t.vals[t.valptr[l] + code - t.mincode[l]];
        }
        return -1;
    }

    static void Idct(const int *in, uint8_t *out, int stride) {
        static float cosv[8][8]; static bool init = false;
        if (!init) {
            for (int x = 0; x < 8; x++) for (int u = 0; u < 8; u++)
                cosv[x][u] = static_cast<float>((u == 0 ? std::sqrt(0.125) : 0.5) * std::cos((2 * x + 1) * u * 3.14159265358979323846 / 16.0));
            init = true;
        }
        float tmp[64];
        for (int y = 0; y < 8; y++)            // rows: along u
            for (int x = 0; x < 8; x++) {
                float s = 0;
                for (int u = 0; u < 8; u++) s += cosv[x][u] * static_cast<float>(in[y * 8 + u]);
                tmp[y * 8 + x] = s;
            }
        for (int x = 0; x < 8; x++)            // columns: along v
            for (int y = 0; y < 8; y++) {
                float s = 0;
                for (int v = 0; v < 8; v++) s += cosv[y][v] * tmp[v * 8 + x];
                int p = static_cast<int>(std::lround(s)) + 128;
                out[y * stride + x] = static_cast<uint8_t>(p < 0 ? 0 : (p > 255 ? 255 : p));
            }
    }

    bool DecodeBlock(Component &c, int bx, int by) {
        if (!qt_ok_[c.tq] || !dc_[c.td].present || !ac_[c.ta].present) return false;
        int coef[64] = {};
        const int t = DecodeHuff(dc_[c.td]);
        if (t < 0 || t > 11) return false;
        c.pred += Extend(Receive(t), t);
        coef[0] = c.pred * qt_[c.tq][0];
        for (int k = 1; k < 64;) {
            const int rs = DecodeHuff(ac_[c.ta]);
            if (rs < 0) return false;
            const int r = rs >> 4, s = rs & 15;
            if (s == 0) { if (r == 15) { k += 16; continue; } break; }
            k += r;
            if (k > 63) return false;
            coef[Zigzag()[k]] = Extend(Receive(s), s) * qt_[c.tq][Zigzag()[k]];
            k++;
        }
        Idct(coef, c.plane + (static_cast<size_t>(by) * 8) * (c.bw * 8) + bx * 8, c.bw * 8);
        return true;
    }

    bool DecodeScan() {
        ResetBits();
        for (int i = 0; i < ncomp_; i++) comp_[i].pred = 0;
        int until_restart = restart_;
        for (int my = 0; my < mcuy_; my++) {
            for (int mx = 0; mx < mcux_; mx++) {
                if (restart_ && until_restart == 0) {
                    // Skip to the RSTn marker, then reset the decoder state.
                    ResetBits();
                    while (pos_ + 1 < size_ && !(data_[pos_] == 0xFF && data_[pos_ + 1] >= 0xD0 && data_[pos_ + 1] <= 0xD7)) pos_++;
                    if (pos_ + 1 >= size_) return false;
                    pos_ += 2;
                    for (int i = 0; i < ncomp_; i++) comp_[i].pred = 0;
                    until_restart = restart_;
                }
                for (int i = 0; i < ncomp_; i++) {
                    Component &c = comp_[i];
                    for (int v = 0; v < c.v; v++)
                        for (int h = 0; h < c.h; h++)
                            if (!DecodeBlock(c, mx * c.h + h, my * c.v + v)) return false;
                }
                until_restart--;
            }
        }
        return true;
    }

    void ColorConvert(uint8_t *rgb) {
        for (int y = 0; y < height_; y++) {
            for (int x = 0; x < width_; x++) {
                int s[3];
                for (int i = 0; i < ncomp_; i++) {
                    const Component &c = comp_[i];
                    const int cx = x * c.h / hmax_, cy = y * c.v / vmax_;
                    s[i] = c.plane[static_cast<size_t>(cy) * (c.bw * 8) + cx];
                }
                uint8_t *o = rgb + (static_cast<size_t>(y) * width_ + x) * 3;
                if (ncomp_ == 1) { o[0] = o[1] = o[2] = static_cast<uint8_t>(s[0]); continue; }
                const float Y = static_cast<float>(s[0]), cb = static_cast<float>(s[1] - 128), cr = static_cast<float>(s[2] - 128);
                const int r = static_cast<int>(std::lround(Y + 1.402f * cr));
                const int g = static_cast<int>(std::lround(Y - 0.344136f * cb - 0.714136f * cr));
                const int b = static_cast<int>(std::lround(Y + 1.772f * cb));
                o[0] = static_cast<uint8_t>(r < 0 ? 0 : (r > 255 ? 255 : r));
                o[1] = static_cast<uint8_t>(g < 0 ? 0 : (g > 255 ? 255 : g));
                o[2] = static_cast<uint8_t>(b < 0 ? 0 : (b > 255 ? 255 : b));
            }
        }
    }
};

// Convenience wrapper.
inline bool Decode(const uint8_t *data, size_t size, int max_w, int max_h, int &w, int &h, uint8_t *rgb) {
    Decoder d;
    return d.Decode(data, size, max_w, max_h, w, h, rgb);
}

// Area-average resize of an RGB image (used to fit the 256x256 icon into the dialog).
inline void ResizeRgb(const uint8_t *src, int sw, int sh, uint8_t *dst, int dw, int dh) {
    for (int y = 0; y < dh; y++) {
        const int y0 = y * sh / dh, y1 = ((y + 1) * sh + dh - 1) / dh > sh ? sh : ((y + 1) * sh + dh - 1) / dh;
        for (int x = 0; x < dw; x++) {
            const int x0 = x * sw / dw, x1 = ((x + 1) * sw + dw - 1) / dw > sw ? sw : ((x + 1) * sw + dw - 1) / dw;
            int sum[3] = {0, 0, 0}, n = 0;
            for (int yy = y0; yy < (y1 > y0 ? y1 : y0 + 1); yy++)
                for (int xx = x0; xx < (x1 > x0 ? x1 : x0 + 1); xx++) {
                    const uint8_t *p = src + (static_cast<size_t>(yy) * sw + xx) * 3;
                    sum[0] += p[0]; sum[1] += p[1]; sum[2] += p[2]; n++;
                }
            uint8_t *o = dst + (static_cast<size_t>(y) * dw + x) * 3;
            o[0] = static_cast<uint8_t>(sum[0] / n); o[1] = static_cast<uint8_t>(sum[1] / n); o[2] = static_cast<uint8_t>(sum[2] / n);
        }
    }
}

}  // namespace jpg
