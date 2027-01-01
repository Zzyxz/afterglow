// save_pack_test: many random and save-like records through savepack::Pack and back through zlib. Any compiler, with -lz.
#include "../save_pack.h"
#include <zlib.h>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
int main()
{
    std::mt19937 r(7); size_t bad = 0, packed = 0, raw = 0, ours = 0, theirs = 0, small = 0; double tOurs = 0, tTheirs = 0; const int N = 200000; using C = std::chrono::steady_clock;
    for (int i = 0; i < N; ++i) {
        const unsigned n = 32 + (i % 3 == 0 ? r() % 8160 : r() % 400); std::vector<unsigned char> a(n), c(n + 8, 0xcc), d(n);
        switch (i % 5) { case 0: for (auto& v : a) v = (unsigned char)r(); break; case 1: for (auto& v : a) v = (unsigned char)(r() % 4); break; case 2: for (unsigned k = 0; k < n; ++k) a[k] = (unsigned char)(k % 7 ? k / 64 : r()); break;
                         case 3: for (unsigned k = 0; k < n; ++k) a[k] = k > 24 && r() % 9 ? a[k - 1 - r() % 24] : (unsigned char)r(); break; default: memset(a.data(), i & 255, n); a[r() % n] ^= 1; }
        const unsigned room = n - 1; auto t0 = C::now(); const unsigned k = savepack::Pack(a.data(), n, c.data(), room); auto t1 = C::now(); tOurs += std::chrono::duration<double>(t1 - t0).count();
        for (unsigned q = room; q < n + 8; ++q) if (c[q] != 0xcc) { ++bad; printf("wrote past its room (%u)\n", n); break; }
        if (k) { uLongf m = n; const int z = uncompress(d.data(), &m, c.data(), k); if (z != Z_OK || m != n || d != a) { if (++bad < 5) printf("record %d of %u bytes: zlib says %d, %lu bytes\n", i, n, z, (unsigned long)m); } ++packed; raw += n; ours += k; } else ++small;
        if (i < 20000) { std::vector<unsigned char> e(n + 64); z_stream s = {}; t0 = C::now(); deflateInit(&s, -1); s.next_in = a.data(); s.avail_in = n; s.next_out = e.data(); s.avail_out = (uInt)e.size(); deflate(&s, Z_FINISH); const size_t o = s.total_out; deflateEnd(&s); t1 = C::now(); tTheirs += std::chrono::duration<double>(t1 - t0).count(); if (k) theirs += o; }
    }
    printf("%d records: %zu packed (%.1f%% of their size), %zu left as they are, %zu bad; %.2f us each, zlib set up each time %.2f us\n", N, packed, 100.0 * ours / raw, small, bad, tOurs * 1e6 / N, tTheirs * 1e6 / 20000);
    return bad != 0;
}
