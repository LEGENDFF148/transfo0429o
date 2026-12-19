#include "nnue.h"

#include "board.h"
#include "fen.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(__AVX2__)
#include <immintrin.h>
#elif defined(__SSE4_1__)
#include <smmintrin.h>
#elif defined(__SSSE3__)
#include <tmmintrin.h>
#endif

#if !defined(NNUE_EMBEDDING_OFF)
extern "C" {
    extern const unsigned char _binary_quantised_bin_start[];
    extern const unsigned char _binary_quantised_bin_end[];
}
#endif

namespace {

constexpr int F = 768;
constexpr int H = 1024;
constexpr int B = 10;
constexpr int M = 8;
constexpr int P = 2;
constexpr int OW = 0;
constexpr int OB1 = OW + B * H * F;
constexpr int OW2 = OB1 + H;
constexpr int OB2 = OW2 + P * H * M;
constexpr int EI = OB2 + M;
constexpr int SC = 256;
constexpr int OS = 400;
constexpr int64_t DEN = 255LL * 255LL * 64LL;

constexpr int KB[64] = {
    0, 1, 2, 3, 3, 2, 1, 0,
    4, 4, 5, 5, 5, 5, 4, 4,
    6, 6, 6, 6, 6, 6, 6, 6,
    7, 7, 7, 7, 7, 7, 7, 7,
    8, 8, 8, 8, 8, 8, 8, 8,
    8, 8, 8, 8, 8, 8, 8, 8,
    9, 9, 9, 9, 9, 9, 9, 9,
    9, 9, 9, 9, 9, 9, 9, 9
};

struct AlDel {
    void operator()(int16_t* p) const {
        ::operator delete[](p, std::align_val_t(32));
    }
};
using AlArr = std::unique_ptr<int16_t[], AlDel>;

AlArr alloc_i16(size_t n) {
    return AlArr(static_cast<int16_t*>(
        ::operator new[](n * sizeof(int16_t), std::align_val_t(32))));
}

AlArr w1;
AlArr b1;
AlArr w2;
int16_t b2[M]{};
std::mutex mx;
std::atomic<bool> nl{false};
std::atomic<uint64_t> ng{1};

struct alignas(32) Acc {
    int16_t v[2][H];
    uint8_t wk;
    uint8_t bk;
    uint8_t cnt;
    bool ok[2];
    bool nul;
    int8_t pc;
    int8_t cp;
    int8_t pr;
    int8_t fr;
    int8_t to;
    int8_t cs;
    int8_t rf;
    int8_t rt;
    bool cas;
};

struct alignas(32) Fin {
    int16_t v[H];
    uint64_t bb[12];
};

struct alignas(32) TS {
    Acc st[SC];
    Fin fn[2][B * 2];
    uint64_t gen = 0;
    int sp = 0;
    bool init = false;
    std::string fb;
};

struct TsDel {
    void operator()(TS* p) const {
        if (p) {
            p->~TS();
            ::operator delete(p, std::align_val_t(32));
        }
    }
};

thread_local TS* ts = nullptr;
thread_local std::unique_ptr<TS, TsDel> tso;

inline int fi(int c, int ks, int pc, int sq) {
    if (c == 0) {
        int hm = (ks & 7) >= 4 ? 7 : 0;
        return (KB[ks] * F + pc * 64 + (sq ^ hm)) * H;
    }
    int hm = (ks & 7) >= 4 ? 7 : 0;
    int bp = pc < 6 ? pc + 6 : pc - 6;
    return (KB[ks ^ 56] * F + bp * 64 + ((sq ^ 56) ^ hm)) * H;
}

inline int bk(int c, int ks) {
    int hm = (ks & 7) >= 4 ? 1 : 0;
    int b = c == 0 ? KB[ks] : KB[ks ^ 56];
    return b * 2 + hm;
}

void rst_fn(TS& t) {
    const int16_t* bp = b1.get();
    for (int c = 0; c < 2; ++c) {
        for (int k = 0; k < B * 2; ++k) {
            std::memcpy(t.fn[c][k].v, bp, H * sizeof(int16_t));
            std::memset(t.fn[c][k].bb, 0, sizeof(t.fn[c][k].bb));
        }
    }
    t.gen = ng.load(std::memory_order_acquire);
}

void es() {
    if (!ts) {
        void* raw = ::operator new(sizeof(TS), std::align_val_t(32));
        TS* p = new (raw) TS();
        tso.reset(p);
        ts = p;
    }
    uint64_t cg = ng.load(std::memory_order_acquire);
    if (ts->gen != cg) {
        rst_fn(*ts);
        ts->init = false;
    }
}

void ap_vec(const int16_t* src, int16_t* dst,
            const int16_t* const* sb, int ns,
            const int16_t* const* ad, int na) {
#if defined(__AVX2__)
    if (ns == 1 && na == 1) {
        const int16_t* s0 = sb[0];
        const int16_t* a0 = ad[0];
        for (int h = 0; h < H; h += 64) {
            __m256i x0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + h));
            __m256i x1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + h + 16));
            __m256i x2 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + h + 32));
            __m256i x3 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + h + 48));
            x0 = _mm256_sub_epi16(x0, _mm256_load_si256(reinterpret_cast<const __m256i*>(s0 + h)));
            x1 = _mm256_sub_epi16(x1, _mm256_load_si256(reinterpret_cast<const __m256i*>(s0 + h + 16)));
            x2 = _mm256_sub_epi16(x2, _mm256_load_si256(reinterpret_cast<const __m256i*>(s0 + h + 32)));
            x3 = _mm256_sub_epi16(x3, _mm256_load_si256(reinterpret_cast<const __m256i*>(s0 + h + 48)));
            x0 = _mm256_add_epi16(x0, _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + h)));
            x1 = _mm256_add_epi16(x1, _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + h + 16)));
            x2 = _mm256_add_epi16(x2, _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + h + 32)));
            x3 = _mm256_add_epi16(x3, _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + h + 48)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + h), x0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + h + 16), x1);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + h + 32), x2);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + h + 48), x3);
        }
        return;
    }
    if (ns == 2 && na == 1) {
        const int16_t* s0 = sb[0];
        const int16_t* s1 = sb[1];
        const int16_t* a0 = ad[0];
        for (int h = 0; h < H; h += 64) {
            __m256i x0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + h));
            __m256i x1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + h + 16));
            __m256i x2 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + h + 32));
            __m256i x3 = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + h + 48));
            x0 = _mm256_sub_epi16(x0, _mm256_load_si256(reinterpret_cast<const __m256i*>(s0 + h)));
            x1 = _mm256_sub_epi16(x1, _mm256_load_si256(reinterpret_cast<const __m256i*>(s0 + h + 16)));
            x2 = _mm256_sub_epi16(x2, _mm256_load_si256(reinterpret_cast<const __m256i*>(s0 + h + 32)));
            x3 = _mm256_sub_epi16(x3, _mm256_load_si256(reinterpret_cast<const __m256i*>(s0 + h + 48)));
            x0 = _mm256_sub_epi16(x0, _mm256_load_si256(reinterpret_cast<const __m256i*>(s1 + h)));
            x1 = _mm256_sub_epi16(x1, _mm256_load_si256(reinterpret_cast<const __m256i*>(s1 + h + 16)));
            x2 = _mm256_sub_epi16(x2, _mm256_load_si256(reinterpret_cast<const __m256i*>(s1 + h + 32)));
            x3 = _mm256_sub_epi16(x3, _mm256_load_si256(reinterpret_cast<const __m256i*>(s1 + h + 48)));
            x0 = _mm256_add_epi16(x0, _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + h)));
            x1 = _mm256_add_epi16(x1, _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + h + 16)));
            x2 = _mm256_add_epi16(x2, _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + h + 32)));
            x3 = _mm256_add_epi16(x3, _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + h + 48)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + h), x0);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + h + 16), x1);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + h + 32), x2);
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + h + 48), x3);
        }
        return;
    }
    if (ns == 2 && na == 2) {
        const int16_t* s0 = sb[0];
        const int16_t* s1 = sb[1];
        const int16_t* a0 = ad[0];
        const int16_t* a1 = ad[1];
        for (int h = 0; h < H; h += 16) {
            __m256i x = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + h));
            x = _mm256_sub_epi16(x, _mm256_load_si256(reinterpret_cast<const __m256i*>(s0 + h)));
            x = _mm256_sub_epi16(x, _mm256_load_si256(reinterpret_cast<const __m256i*>(s1 + h)));
            x = _mm256_add_epi16(x, _mm256_load_si256(reinterpret_cast<const __m256i*>(a0 + h)));
            x = _mm256_add_epi16(x, _mm256_load_si256(reinterpret_cast<const __m256i*>(a1 + h)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(dst + h), x);
        }
        return;
    }
    for (int h = 0; h < H; h += 16) {
        __m256i x = _mm256_load_si256(reinterpret_cast<const __m256i*>(src + h));
        for (int i = 0; i < ns; ++i)
            x = _mm256_sub_epi16(x, _mm256_load_si256(reinterpret_cast<const __m256i*>(sb[i] + h)));
        for (int i = 0; i < na; ++i)
            x = _mm256_add_epi16(x, _mm256_load_si256(reinterpret_cast<const __m256i*>(ad[i] + h)));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + h), x);
    }
#elif defined(__SSE4_1__) || defined(__SSSE3__)
    if (ns == 1 && na == 1) {
        const int16_t* s0 = sb[0];
        const int16_t* a0 = ad[0];
        for (int h = 0; h < H; h += 32) {
            __m128i x0 = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h));
            __m128i x1 = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h + 8));
            __m128i x2 = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h + 16));
            __m128i x3 = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h + 24));
            x0 = _mm_sub_epi16(x0, _mm_load_si128(reinterpret_cast<const __m128i*>(s0 + h)));
            x1 = _mm_sub_epi16(x1, _mm_load_si128(reinterpret_cast<const __m128i*>(s0 + h + 8)));
            x2 = _mm_sub_epi16(x2, _mm_load_si128(reinterpret_cast<const __m128i*>(s0 + h + 16)));
            x3 = _mm_sub_epi16(x3, _mm_load_si128(reinterpret_cast<const __m128i*>(s0 + h + 24)));
            x0 = _mm_add_epi16(x0, _mm_load_si128(reinterpret_cast<const __m128i*>(a0 + h)));
            x1 = _mm_add_epi16(x1, _mm_load_si128(reinterpret_cast<const __m128i*>(a0 + h + 8)));
            x2 = _mm_add_epi16(x2, _mm_load_si128(reinterpret_cast<const __m128i*>(a0 + h + 16)));
            x3 = _mm_add_epi16(x3, _mm_load_si128(reinterpret_cast<const __m128i*>(a0 + h + 24)));
            _mm_store_si128(reinterpret_cast<__m128i*>(dst + h), x0);
            _mm_store_si128(reinterpret_cast<__m128i*>(dst + h + 8), x1);
            _mm_store_si128(reinterpret_cast<__m128i*>(dst + h + 16), x2);
            _mm_store_si128(reinterpret_cast<__m128i*>(dst + h + 24), x3);
        }
        return;
    }
    if (ns == 2 && na == 1) {
        const int16_t* s0 = sb[0];
        const int16_t* s1 = sb[1];
        const int16_t* a0 = ad[0];
        for (int h = 0; h < H; h += 32) {
            __m128i x0 = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h));
            __m128i x1 = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h + 8));
            __m128i x2 = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h + 16));
            __m128i x3 = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h + 24));
            x0 = _mm_sub_epi16(x0, _mm_load_si128(reinterpret_cast<const __m128i*>(s0 + h)));
            x1 = _mm_sub_epi16(x1, _mm_load_si128(reinterpret_cast<const __m128i*>(s0 + h + 8)));
            x2 = _mm_sub_epi16(x2, _mm_load_si128(reinterpret_cast<const __m128i*>(s0 + h + 16)));
            x3 = _mm_sub_epi16(x3, _mm_load_si128(reinterpret_cast<const __m128i*>(s0 + h + 24)));
            x0 = _mm_sub_epi16(x0, _mm_load_si128(reinterpret_cast<const __m128i*>(s1 + h)));
            x1 = _mm_sub_epi16(x1, _mm_load_si128(reinterpret_cast<const __m128i*>(s1 + h + 8)));
            x2 = _mm_sub_epi16(x2, _mm_load_si128(reinterpret_cast<const __m128i*>(s1 + h + 16)));
            x3 = _mm_sub_epi16(x3, _mm_load_si128(reinterpret_cast<const __m128i*>(s1 + h + 24)));
            x0 = _mm_add_epi16(x0, _mm_load_si128(reinterpret_cast<const __m128i*>(a0 + h)));
            x1 = _mm_add_epi16(x1, _mm_load_si128(reinterpret_cast<const __m128i*>(a0 + h + 8)));
            x2 = _mm_add_epi16(x2, _mm_load_si128(reinterpret_cast<const __m128i*>(a0 + h + 16)));
            x3 = _mm_add_epi16(x3, _mm_load_si128(reinterpret_cast<const __m128i*>(a0 + h + 24)));
            _mm_store_si128(reinterpret_cast<__m128i*>(dst + h), x0);
            _mm_store_si128(reinterpret_cast<__m128i*>(dst + h + 8), x1);
            _mm_store_si128(reinterpret_cast<__m128i*>(dst + h + 16), x2);
            _mm_store_si128(reinterpret_cast<__m128i*>(dst + h + 24), x3);
        }
        return;
    }
    if (ns == 2 && na == 2) {
        const int16_t* s0 = sb[0];
        const int16_t* s1 = sb[1];
        const int16_t* a0 = ad[0];
        const int16_t* a1 = ad[1];
        for (int h = 0; h < H; h += 16) {
            __m128i x0 = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h));
            __m128i x1 = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h + 8));
            x0 = _mm_sub_epi16(x0, _mm_load_si128(reinterpret_cast<const __m128i*>(s0 + h)));
            x1 = _mm_sub_epi16(x1, _mm_load_si128(reinterpret_cast<const __m128i*>(s0 + h + 8)));
            x0 = _mm_sub_epi16(x0, _mm_load_si128(reinterpret_cast<const __m128i*>(s1 + h)));
            x1 = _mm_sub_epi16(x1, _mm_load_si128(reinterpret_cast<const __m128i*>(s1 + h + 8)));
            x0 = _mm_add_epi16(x0, _mm_load_si128(reinterpret_cast<const __m128i*>(a0 + h)));
            x1 = _mm_add_epi16(x1, _mm_load_si128(reinterpret_cast<const __m128i*>(a0 + h + 8)));
            x0 = _mm_add_epi16(x0, _mm_load_si128(reinterpret_cast<const __m128i*>(a1 + h)));
            x1 = _mm_add_epi16(x1, _mm_load_si128(reinterpret_cast<const __m128i*>(a1 + h + 8)));
            _mm_store_si128(reinterpret_cast<__m128i*>(dst + h), x0);
            _mm_store_si128(reinterpret_cast<__m128i*>(dst + h + 8), x1);
        }
        return;
    }
    for (int h = 0; h < H; h += 8) {
        __m128i x = _mm_load_si128(reinterpret_cast<const __m128i*>(src + h));
        for (int i = 0; i < ns; ++i)
            x = _mm_sub_epi16(x, _mm_load_si128(reinterpret_cast<const __m128i*>(sb[i] + h)));
        for (int i = 0; i < na; ++i)
            x = _mm_add_epi16(x, _mm_load_si128(reinterpret_cast<const __m128i*>(ad[i] + h)));
        _mm_store_si128(reinterpret_cast<__m128i*>(dst + h), x);
    }
#else
    for (int h = 0; h < H; ++h) {
        int32_t x = src[h];
        for (int i = 0; i < ns; ++i) x -= sb[i][h];
        for (int i = 0; i < na; ++i) x += ad[i][h];
        dst[h] = static_cast<int16_t>(x);
    }
#endif
}

void rf(TS& t, int c, int sp) {
    Acc& a = t.st[sp];
    int ks = c == 0 ? a.wk : a.bk;
    Fin& f = t.fn[c][bk(c, ks)];
    const int16_t* sb[64];
    const int16_t* ad[64];
    int ns = 0, na = 0;
    const int16_t* wp = w1.get();
    for (int pc = 0; pc < 12; ++pc) {
        uint64_t nb = Board.bitboard[pc];
        uint64_t ob = f.bb[pc];
        uint64_t rm = ob & ~nb;
        uint64_t ad_b = nb & ~ob;
        while (rm) {
            int sq = static_cast<int>(__builtin_ctzll(rm));
            rm &= rm - 1;
            sb[ns++] = wp + fi(c, ks, pc, sq);
        }
        while (ad_b) {
            int sq = static_cast<int>(__builtin_ctzll(ad_b));
            ad_b &= ad_b - 1;
            ad[na++] = wp + fi(c, ks, pc, sq);
        }
        f.bb[pc] = nb;
    }
    if (ns > 0 || na > 0) {
        ap_vec(f.v, f.v, sb, ns, ad, na);
    }
    std::memcpy(a.v[c], f.v, H * sizeof(int16_t));
    a.ok[c] = true;
}

void sm(TS& t) {
    t.sp = 0;
    Acc& a = t.st[0];
    a.wk = Board.bitboard[WK] ? static_cast<uint8_t>(__builtin_ctzll(Board.bitboard[WK])) : 0;
    a.bk = Board.bitboard[BK] ? static_cast<uint8_t>(__builtin_ctzll(Board.bitboard[BK])) : 56;
    int cnt = 0;
    for (int pc = 0; pc < 12; ++pc) cnt += __builtin_popcountll(Board.bitboard[pc]);
    a.cnt = static_cast<uint8_t>(cnt);
    a.ok[0] = false;
    a.ok[1] = false;
    a.nul = false;
    rf(t, 0, 0);
    rf(t, 1, 0);
    t.init = true;
}

void ens(TS& t, int c) {
    int sp = t.sp;
    if (t.st[sp].ok[c]) return;
    int p = sp;
    int cb = bk(c, c == 0 ? t.st[sp].wk : t.st[sp].bk);
    while (p > 0 && !t.st[p].ok[c]) {
        if (!t.st[p].nul) {
            int pk = c == 0 ? t.st[p - 1].wk : t.st[p - 1].bk;
            if (bk(c, pk) != cb) {
                rf(t, c, sp);
                return;
            }
        }
        --p;
    }
    if (!t.st[p].ok[c] || sp - p > 4) {
        rf(t, c, sp);
        return;
    }
    const int16_t* wp = w1.get();
    for (int k = p + 1; k <= sp; ++k) {
        const Acc& pr = t.st[k - 1];
        Acc& cu = t.st[k];
        if (cu.nul) {
            std::memcpy(cu.v[c], pr.v[c], H * sizeof(int16_t));
            cu.ok[c] = true;
            continue;
        }
        int ks = c == 0 ? cu.wk : cu.bk;
        const int16_t* sb[4];
        const int16_t* ad[4];
        int ns = 0, na = 0;
        sb[ns++] = wp + fi(c, ks, cu.pc, cu.fr);
        if (cu.cp != -1) sb[ns++] = wp + fi(c, ks, cu.cp, cu.cs);
        int np = cu.pr >= 0 ? cu.pr : cu.pc;
        ad[na++] = wp + fi(c, ks, np, cu.to);
        if (cu.cas) {
            int rk = (cu.pc == WK) ? WR : BR;
            sb[ns++] = wp + fi(c, ks, rk, cu.rf);
            ad[na++] = wp + fi(c, ks, rk, cu.rt);
        }
        ap_vec(pr.v[c], cu.v[c], sb, ns, ad, na);
        cu.ok[c] = true;
    }
}

bool lw_mem(const unsigned char* data, std::size_t bytes, std::string& err) {
    const std::size_t nd = static_cast<std::size_t>(EI) * sizeof(std::int16_t);
    if (!data || bytes < nd) {
        err = "quantised weight data too small (" + std::to_string(bytes) +
              " bytes, need at least " + std::to_string(nd) + ")";
        return false;
    }

    auto nw1 = alloc_i16(OB1);
    auto nb1 = alloc_i16(H);
    auto nw2 = alloc_i16(P * H * M);
    std::memcpy(nw1.get(), data, OB1 * sizeof(int16_t));
    std::memcpy(nb1.get(), data + OB1 * sizeof(int16_t), H * sizeof(int16_t));
    std::memcpy(nw2.get(), data + OW2 * sizeof(int16_t), (P * H * M) * sizeof(int16_t));

    std::lock_guard<std::mutex> lk(mx);
    w1 = std::move(nw1);
    b1 = std::move(nb1);
    w2 = std::move(nw2);
    std::memcpy(b2, data + OB2 * sizeof(int16_t), M * sizeof(int16_t));
    ng.fetch_add(1, std::memory_order_release);
    nl.store(true, std::memory_order_release);
    return true;
}

bool lw(const char* path, std::string& err) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        err = "cannot open quantised weight file: " + std::string(path);
        return false;
    }
    file.seekg(0, std::ios::end);
    auto sz = file.tellg();
    file.seekg(0, std::ios::beg);
    std::size_t nd = static_cast<std::size_t>(EI) * sizeof(std::int16_t);
    if (sz < static_cast<std::streamoff>(nd)) {
        err = "quantised weight file too small (" + std::to_string(sz) +
              " bytes, need at least " + std::to_string(nd) + ")";
        return false;
    }
    std::vector<unsigned char> tot(nd);
    file.read(reinterpret_cast<char*>(tot.data()), static_cast<std::streamsize>(nd));
    if (!file) {
        err = "failed reading quantised weight file: " + std::string(path);
        return false;
    }
    return lw_mem(tot.data(), tot.size(), err);
}

}

bool NNUE_USE = true;
char NNUE_EVAL_FILE[260] = "quantised.bin";

bool nnue_load(const char* path) {
    std::string err;
    if (!lw(path, err)) {
        std::cerr << "NNUE load failed: " << err << '\n';
        return false;
    }
    const std::size_t ln = std::strlen(path);
    if (ln < sizeof(NNUE_EVAL_FILE)) {
        std::memcpy(NNUE_EVAL_FILE, path, ln + 1);
    }
    return true;
}

void nnue_initialize() {
#if !defined(NNUE_EMBEDDING_OFF)
    std::string err;
    const std::ptrdiff_t span = _binary_quantised_bin_end - _binary_quantised_bin_start;
    if (span > 0 && lw_mem(_binary_quantised_bin_start, static_cast<std::size_t>(span), err)) {
        return;
    }
    std::cerr << "info string ERROR: Failed to load embedded quantised.bin"
              << (err.empty() ? "" : (": " + err)) << '\n';
#else
    const std::array<const char*, 4> paths = {
        NNUE_EVAL_FILE,
        "quantised.bin",
        "engine/quantised.bin",
        "../engine/quantised.bin"
    };
    for (const char* path : paths) {
        std::string err;
        if (lw(path, err)) {
            const std::size_t ln = std::strlen(path);
            if (ln < sizeof(NNUE_EVAL_FILE)) {
                std::memcpy(NNUE_EVAL_FILE, path, ln + 1);
            }
            return;
        }
    }
    std::cerr << "NNUE quantised weight file unavailable; using classical evaluation. "
              "Set EvalFile to the path of a quantised .bin network.\n";
#endif
}

bool nnue_ready() {
    return nl.load(std::memory_order_acquire);
}

void nnue_begin_search() {
    Board.nnue_synced = false;
    if (!NNUE_USE || !nnue_ready()) return;
    es();
    sm(*ts);
    Board.nnue_synced = true;
}

void nnue_end_search() {
    Board.nnue_synced = false;
}

void nnue_do_move(int fr, int to, int pr, bool cas, bool ep) {
    TS& t = *ts;
    if (t.sp + 1 >= SC) {
        Board.nnue_synced = false;
        return;
    }
    const Acc& pv = t.st[t.sp];
    Acc& nx = t.st[++t.sp];
    int pc = Board.mailbox[fr];
    int cs = ep ? (pc == WP ? to - 8 : to + 8) : to;
    int cp = Board.mailbox[cs];
    nx.wk = (pc == WK) ? static_cast<uint8_t>(to) : pv.wk;
    nx.bk = (pc == BK) ? static_cast<uint8_t>(to) : pv.bk;
    nx.cnt = static_cast<uint8_t>(pv.cnt - (cp != -1 ? 1 : 0));
    nx.ok[0] = false;
    nx.ok[1] = false;
    nx.nul = false;
    nx.pc = static_cast<int8_t>(pc);
    nx.cp = static_cast<int8_t>(cp);
    nx.pr = static_cast<int8_t>(pr);
    nx.fr = static_cast<int8_t>(fr);
    nx.to = static_cast<int8_t>(to);
    nx.cs = static_cast<int8_t>(cs);
    nx.cas = cas;
    if (cas) {
        int sh = (pc == WK) ? 0 : 56;
        nx.rf = static_cast<int8_t>((to > fr ? 7 : 0) + sh);
        nx.rt = static_cast<int8_t>((to > fr ? 5 : 3) + sh);
    }
}

void nnue_undo_move() {
    if (ts && ts->sp > 0) --ts->sp;
}

void nnue_do_null_move() {
    if (!ts || ts->sp + 1 >= SC) return;
    const Acc& pv = ts->st[ts->sp];
    Acc& nx = ts->st[++ts->sp];
    nx.wk = pv.wk;
    nx.bk = pv.bk;
    nx.cnt = pv.cnt;
    nx.ok[0] = false;
    nx.ok[1] = false;
    nx.nul = true;
}

void nnue_undo_null_move() {
    if (ts && ts->sp > 0) --ts->sp;
}

const char* nnue_mirror_fen() {
    if (!ts || !Board.nnue_synced) return "";
    ts->fb = genrate_fen();
    return ts->fb.c_str();
}

int nnue_evaluate() {
    if (!nl.load(std::memory_order_acquire)) {
        throw std::runtime_error("NNUE evaluation requested without a loaded network");
    }
    es();
    if (!ts->init || !Board.nnue_synced) {
        sm(*ts);
    }
    TS& t = *ts;
    ens(t, 0);
    ens(t, 1);

    const Acc& a = t.st[t.sp];
    const bool wtm = Board.WHITES_MOVE;
    const int16_t* ua = a.v[wtm ? 0 : 1];
    const int16_t* ta = a.v[wtm ? 1 : 0];
    int mb = (static_cast<int>(a.cnt) - 2) >> 2;
    if (mb < 0) mb = 0;
    if (mb >= M) mb = M - 1;
    const int16_t* wu = w2.get() + (mb * P + 0) * H;
    const int16_t* wt = w2.get() + (mb * P + 1) * H;

    int64_t dot = 0;
#if defined(__AVX2__)
    const __m256i z = _mm256_setzero_si256();
    const __m256i mxv = _mm256_set1_epi16(255);
    __m256i s0 = z, s1 = z, s2 = z, s3 = z;
    for (int h = 0; h < H; h += 32) {
        __m256i u0 = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256(reinterpret_cast<const __m256i*>(ua + h)), z), mxv);
        __m256i u1 = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256(reinterpret_cast<const __m256i*>(ua + h + 16)), z), mxv);
        __m256i v0 = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256(reinterpret_cast<const __m256i*>(ta + h)), z), mxv);
        __m256i v1 = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256(reinterpret_cast<const __m256i*>(ta + h + 16)), z), mxv);
        __m256i pu0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(wu + h));
        __m256i pu1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(wu + h + 16));
        __m256i pt0 = _mm256_load_si256(reinterpret_cast<const __m256i*>(wt + h));
        __m256i pt1 = _mm256_load_si256(reinterpret_cast<const __m256i*>(wt + h + 16));
        s0 = _mm256_add_epi32(s0, _mm256_madd_epi16(_mm256_mullo_epi16(u0, pu0), u0));
        s1 = _mm256_add_epi32(s1, _mm256_madd_epi16(_mm256_mullo_epi16(u1, pu1), u1));
        s2 = _mm256_add_epi32(s2, _mm256_madd_epi16(_mm256_mullo_epi16(v0, pt0), v0));
        s3 = _mm256_add_epi32(s3, _mm256_madd_epi16(_mm256_mullo_epi16(v1, pt1), v1));
    }
    auto hsum128 = [](__m128i v) -> int64_t {
        __m128i lo = _mm_cvtepi32_epi64(v);
        __m128i hi = _mm_cvtepi32_epi64(_mm_srli_si128(v, 8));
        __m128i s64 = _mm_add_epi64(lo, hi);
        return _mm_cvtsi128_si64(s64) + _mm_cvtsi128_si64(_mm_srli_si128(s64, 8));
    };
    __m256i su = _mm256_add_epi32(s0, s1);
    __m256i st = _mm256_add_epi32(s2, s3);
    dot = hsum128(_mm256_castsi256_si128(su)) + hsum128(_mm256_extracti128_si256(su, 1))
        + hsum128(_mm256_castsi256_si128(st)) + hsum128(_mm256_extracti128_si256(st, 1));
#elif defined(__SSE4_1__) || defined(__SSSE3__)
    const __m128i z = _mm_setzero_si128();
    const __m128i mxv = _mm_set1_epi16(255);
    __m128i s0 = z, s1 = z, s2 = z, s3 = z;
    for (int h = 0; h < H; h += 16) {
        __m128i u0 = _mm_min_epi16(_mm_max_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(ua + h)), z), mxv);
        __m128i u1 = _mm_min_epi16(_mm_max_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(ua + h + 8)), z), mxv);
        __m128i v0 = _mm_min_epi16(_mm_max_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(ta + h)), z), mxv);
        __m128i v1 = _mm_min_epi16(_mm_max_epi16(_mm_load_si128(reinterpret_cast<const __m128i*>(ta + h + 8)), z), mxv);
        __m128i pu0 = _mm_load_si128(reinterpret_cast<const __m128i*>(wu + h));
        __m128i pu1 = _mm_load_si128(reinterpret_cast<const __m128i*>(wu + h + 8));
        __m128i pt0 = _mm_load_si128(reinterpret_cast<const __m128i*>(wt + h));
        __m128i pt1 = _mm_load_si128(reinterpret_cast<const __m128i*>(wt + h + 8));
        s0 = _mm_add_epi32(s0, _mm_madd_epi16(_mm_mullo_epi16(u0, pu0), u0));
        s1 = _mm_add_epi32(s1, _mm_madd_epi16(_mm_mullo_epi16(u1, pu1), u1));
        s2 = _mm_add_epi32(s2, _mm_madd_epi16(_mm_mullo_epi16(v0, pt0), v0));
        s3 = _mm_add_epi32(s3, _mm_madd_epi16(_mm_mullo_epi16(v1, pt1), v1));
    }
#if defined(__SSE4_1__)
    // Widen to 64-bit before summing lanes so accumulation matches scalar int64 exactly.
    auto hsum64 = [](__m128i v) -> int64_t {
        __m128i lo = _mm_cvtepi32_epi64(v);
        __m128i hi = _mm_cvtepi32_epi64(_mm_srli_si128(v, 8));
        __m128i s64 = _mm_add_epi64(lo, hi);
        return _mm_cvtsi128_si64(s64) + _mm_cvtsi128_si64(_mm_srli_si128(s64, 8));
    };
    dot = hsum64(_mm_add_epi32(s0, s1)) + hsum64(_mm_add_epi32(s2, s3));
#else
    __m128i su = _mm_add_epi32(s0, s1);
    __m128i st = _mm_add_epi32(s2, s3);
    __m128i sum = _mm_hadd_epi32(su, st);
    int32_t lanes[4];
    _mm_storeu_si128(reinterpret_cast<__m128i*>(lanes), sum);
    dot = static_cast<int64_t>(lanes[0]) + lanes[1] + lanes[2] + lanes[3];
#endif
#else
    int64_t ds = 0;
    for (int h = 0; h < H; ++h) {
        int32_t u = std::clamp<int32_t>(ua[h], 0, 255);
        int32_t v = std::clamp<int32_t>(ta[h], 0, 255);
        ds += static_cast<int64_t>(u * u) * wu[h] + static_cast<int64_t>(v * v) * wt[h];
    }
    dot = ds;
#endif

    int64_t num = dot + static_cast<int64_t>(b2[mb]) * 255LL;
    return static_cast<int>((num * OS) / DEN);
}
