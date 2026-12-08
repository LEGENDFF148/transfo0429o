#include "transposition.h"
#include <algorithm>
#include <new>
#if defined(_MSC_VER)
#include <xmmintrin.h>
#endif

namespace {
struct BucketDeleter {
    void operator()(TTBucket* p) const {
        ::operator delete[](p, std::align_val_t(alignof(TTBucket)));
    }
};
std::unique_ptr<TTBucket[], BucketDeleter> tt_buckets;
size_t tt_size = 0;

constexpr int FLAG_MASK = 3;

inline bool key_matches(uint64_t keyx, uint64_t data, uint64_t key) {
    return ((keyx ^ data) >> 16) == (key >> 16);
}

TTBucket* allocate_buckets(size_t count) {
    void* raw = ::operator new[](count * sizeof(TTBucket), std::align_val_t(alignof(TTBucket)));
    TTBucket* buckets = static_cast<TTBucket*>(raw);
    for (size_t i = 0; i < count; ++i) new (&buckets[i]) TTBucket();
    return buckets;
}
}

uint64_t get_key() {
    return get_position_key();
}

bool probe(uint64_t key, TTEntry& entry) {
    if (tt_size == 0) return false;
    TTBucket& bucket = tt_buckets[key & (tt_size - 1)];
    for (int i = 0; i < 4; ++i) {
        const uint64_t data = bucket.slots[i].data.load(std::memory_order_relaxed);
        const uint64_t keyx = bucket.slots[i].keyx.load(std::memory_order_relaxed);
        if (!key_matches(keyx, data, key)) continue;
        const uint8_t flag_age = static_cast<uint8_t>((data >> 56) & 0xFFu);
        if ((flag_age & FLAG_MASK) == TT_NONE) continue;
        entry.key = key;
        entry.score = static_cast<int32_t>(data & 0xFFFFFFFFu);
        entry.eval = static_cast<int16_t>(keyx & 0xFFFFu);
        entry.pacmove = static_cast<uint16_t>((data >> 32) & 0xFFFFu);
        entry.depth = static_cast<int8_t>((data >> 48) & 0xFFu);
        entry.flag_age = flag_age;
        return true;
    }
    return false;
}

void store(uint64_t key, int depth, int score, int flag, const Move& best_move, int eval) {
    if (tt_size == 0) resize_tt(64);
    TTBucket& bucket = tt_buckets[key & (tt_size - 1)];

    TTSlot* target = nullptr;
    uint64_t old_data = 0, old_keyx = 0;
    bool same_key = false;
    int worst_value = 1 << 30;
    for (int i = 0; i < 4; ++i) {
        TTSlot& slot = bucket.slots[i];
        const uint64_t data = slot.data.load(std::memory_order_relaxed);
        const uint64_t keyx = slot.keyx.load(std::memory_order_relaxed);
        const uint8_t flag_age = static_cast<uint8_t>((data >> 56) & 0xFFu);
        if ((flag_age & FLAG_MASK) != TT_NONE && key_matches(keyx, data, key)) {
            target = &slot;
            old_data = data;
            old_keyx = keyx;
            same_key = true;
            break;
        }
        int value;
        if ((flag_age & FLAG_MASK) == TT_NONE) {
            value = -(1 << 20);
        } else {
            const int relative_age = (TT_AGE - (flag_age >> 2)) & 63;
            value = static_cast<int8_t>((data >> 48) & 0xFFu) - 8 * relative_age;
        }
        if (value < worst_value) {
            worst_value = value;
            target = &slot;
            old_data = data;
            old_keyx = keyx;
        }
    }

    if (same_key) {
        const int8_t slot_depth = static_cast<int8_t>((old_data >> 48) & 0xFFu);
        const uint8_t slot_age = static_cast<uint8_t>(((old_data >> 56) & 0xFFu) >> 2);
        const bool replace = flag == TT_EXACT || depth >= slot_depth || slot_age != TT_AGE;
        if (!replace) return;
    }

    uint16_t packed = pack_move(best_move);
    int16_t stored_eval = static_cast<int16_t>(eval);
    if (same_key) {
        const uint16_t old_move = static_cast<uint16_t>((old_data >> 32) & 0xFFFFu);
        if (packed == 0xFFFF && old_move != 0xFFFF) packed = old_move;
        if (eval == TT_NO_EVAL) stored_eval = static_cast<int16_t>(old_keyx & 0xFFFFu);
    }
    if (eval != TT_NO_EVAL && (eval > 32000 || eval < -32000)) stored_eval = static_cast<int16_t>(TT_NO_EVAL);

    const int8_t stored_depth = static_cast<int8_t>(std::max(-1, std::min(depth, 127)));
    const uint8_t flag_age = static_cast<uint8_t>((flag & FLAG_MASK) | ((TT_AGE & 63) << 2));
    uint64_t data = static_cast<uint32_t>(score);
    data |= static_cast<uint64_t>(packed) << 32;
    data |= static_cast<uint64_t>(static_cast<uint8_t>(stored_depth)) << 48;
    data |= static_cast<uint64_t>(flag_age) << 56;
    const uint64_t keyx = ((key ^ data) & ~0xFFFFULL) | static_cast<uint16_t>(stored_eval);
    target->data.store(data, std::memory_order_relaxed);
    target->keyx.store(keyx, std::memory_order_relaxed);
}

int score_to_tt(int score, int ply)
{
    if (score > MATE_SCORE - 1000)
        return score + ply;
    if (score < -MATE_SCORE + 1000)
        return score - ply;
    return score;
}

int score_from_tt(int score, int ply)
{
    if (score > MATE_SCORE - 1000)
        return score - ply;
    if (score < -MATE_SCORE + 1000)
        return score + ply;
    return score;
}

void new_tt_generation() {
    TT_AGE = (TT_AGE + 1) & 63;
}

void clear() {
    if (tt_buckets) {
        for (size_t i = 0; i < tt_size; ++i) {
            for (int s = 0; s < 4; ++s) {
                tt_buckets[i].slots[s].data.store(0, std::memory_order_relaxed);
                tt_buckets[i].slots[s].keyx.store(0, std::memory_order_relaxed);
            }
        }
    }
    TT_AGE = 0;
}

void resize_tt(size_t megabytes) {
    size_t bytes = megabytes * 1024ULL * 1024ULL;
    size_t entries = bytes / sizeof(TTBucket);
    size_t power_two = 1;
    while (power_two * 2 <= entries) power_two *= 2;
    if (power_two < 256) power_two = 256;
    tt_buckets.reset(allocate_buckets(power_two));
    tt_size = power_two;
    TT_AGE = 0;
}

void prefetch_tt(uint64_t hash) {
    if (tt_size == 0) return;
    const TTBucket* bucket = &tt_buckets[hash & (tt_size - 1)];
#if defined(_MSC_VER)
    _mm_prefetch(reinterpret_cast<const char*>(bucket), _MM_HINT_T0);
#else
    __builtin_prefetch(bucket, 0, 3);
#endif
}
