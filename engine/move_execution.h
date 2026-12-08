#ifndef MOVE_EXECUTION_H
#define MOVE_EXECUTION_H

#include "constants.h"
#include "board.h"
#include "move_generation.h"
#include <map>
#include <stdexcept>
#include <vector>
#include <string>

class MoveList {
public:
    static constexpr size_t CAPACITY = 256;
    void push_back(const Move& move) {
        if (count_ < CAPACITY) raw_[count_++] = move.packed();
    }

    bool empty() const { return count_ == 0; }
    size_t size() const { return count_; }
    Move operator[](size_t idx) const { return Move::from_packed(raw_[idx]); }

private:
    uint16_t raw_[CAPACITY];
    uint32_t count_ = 0;
};
void verify_hash();
std::array<uint64_t, 64> get_enemy_bitmask(bool is_white);

bool make_move(int from_idx, int to_idx, bool is_white, int promotion = -1, bool validate = true);
bool undo_move();
void make_null_move(NullMovestate &state);
void undo_null_move(const NullMovestate &state);
// bool is_legal(int from_idx, int to_idx, bool is_white, int promotion = -1, bool validate = true);
std::vector<Move> genrate_all_legal(bool is_white);
std::vector<Move> genrate_all_captures(bool is_white);
MoveList genrate_all_legal_list(bool is_white);
MoveList genrate_all_captures_list(bool is_white);
long long perft(int depth);
// void debug_move_generation(bool is_white = true);

#endif
