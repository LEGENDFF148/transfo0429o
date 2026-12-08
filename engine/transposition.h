#ifndef TRANSPOSITION_H
#define TRANSPOSITION_H

#include "board.h"
#include "constants.h"
#include <atomic>
#include <memory>

constexpr int MATE_SCORE =  100000;
constexpr int TT_NONE  = 0;
constexpr int TT_EXACT = 1;
constexpr int TT_LOWER = 2;
constexpr int TT_UPPER = 3;

struct TTSlot {
    std::atomic<uint64_t> data{0};
    std::atomic<uint64_t> keyx{0};
};

struct alignas(64) TTBucket {
    TTSlot slots[4];
};

uint64_t get_key();

bool probe(uint64_t hash, TTEntry& entry);
void store(uint64_t hash, int depth, int score, int flag, const Move& best_move,
           int eval = TT_NO_EVAL);
int score_from_tt(int score,int ply);
int score_to_tt(int score,int ply);
void new_tt_generation();
void clear();
void resize_tt(size_t megabytes);
void prefetch_tt(uint64_t hash);

#endif
