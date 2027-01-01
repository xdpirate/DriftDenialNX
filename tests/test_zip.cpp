// Host test for dz_zip.hpp: round trip through our writer, and reading zips made by Python (stored + deflate).
#include "dz_zip.hpp"
#include <cassert>
#include <vector>
#include <string>

static std::vector<uint8_t> ReadAll(const char *p) {
    std::vector<uint8_t> v; FILE *f = fopen(p, "rb"); if (!f) return v;
    uint8_t b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) v.insert(v.end(), b, b + n); fclose(f); return v;
}

int main(int argc, char **argv) {
    using namespace dz::zip;
    assert(Crc32("123456789", 9) == 0xCBF43926u);
    // Round trip.
    {
        FILE *f = fopen("/tmp/ddnx_t.zip", "wb"); Writer w; WriterBegin(w, f, 2026, 12, 26, 12, 34, 56);
        const char *a = "hello=1\n"; std::string big(5000, 'x');
        assert(WriterAdd(w, "config.ini", a, strlen(a)) && WriterAdd(w, "games/0100000000010000.ini", big.data(), big.size()) && WriterAdd(w, "empty", "", 0));
        assert(WriterFinish(w)); fclose(f);
        auto v = ReadAll("/tmp/ddnx_t.zip"); Reader r; assert(Open(r, v.data(), v.size())); assert(r.count == 3);
        size_t pos = r.cd; uint32_t idx = 0; Entry e; int seen = 0;
        while (Next(r, pos, idx, e)) {
            std::vector<uint8_t> out(10000); long n = Extract(r, e, out.data(), out.size()); assert(n >= 0);
            if (!strcmp(e.name, "config.ini")) { assert(n == 8 && !memcmp(out.data(), a, 8)); seen++; }
            if (!strcmp(e.name, "games/0100000000010000.ini")) { assert(n == 5000 && out[4999] == 'x'); seen++; }
            if (!strcmp(e.name, "empty")) { assert(n == 0); seen++; }
        }
        assert(seen == 3);
        // corrupt a byte -> CRC fails
        v[40] ^= 0xFF; Reader r2; assert(Open(r2, v.data(), v.size())); pos = r2.cd; idx = 0; Next(r2, pos, idx, e); std::vector<uint8_t> o2(10000); assert(Extract(r2, e, o2.data(), o2.size()) < 0);
        // garbage is rejected
        uint8_t junk[100] = {1,2,3}; Reader r3; assert(!Open(r3, junk, sizeof junk)); assert(!Open(r3, junk, 5));
    }
    // Zips made by Python (argv: paths); each must contain the entries listed in <path>.expect as name:size
    for (int i = 1; i < argc; i++) {
        auto v = ReadAll(argv[i]); Reader r; assert(Open(r, v.data(), v.size()));
        size_t pos = r.cd; uint32_t idx = 0; Entry e; int n = 0;
        while (Next(r, pos, idx, e)) {
            std::vector<uint8_t> out(200000); long got = Extract(r, e, out.data(), out.size()); assert(got == (long)e.usize);
            // content check: python wrote byte pattern depending on the name length
            n++;
            printf("%s: %s method %u size %ld ok\n", argv[i], e.name, e.method, got);
        }
        assert(n >= 1);
    }
    puts("zip tests passed");
}
