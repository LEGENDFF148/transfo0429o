#ifndef CONSTANTS_H
#define CONSTANTS_H

#include <iostream>
#include <vector>
#include <string>
#include <array>
#include <cstdint>
#include <utility>

constexpr int MAX_PLY = 128;
struct Move {
    Move() = default;
    Move(int from, int to, int promotion = -1) {
        if (from >= 0 && from < 64 && to >= 0 && to < 64 &&
            promotion >= -1 && promotion < 12) {
            pac = static_cast<uint16_t>(
                from | (to << 6) | ((promotion + 1) << 12));
        }
    }

    int from_idx() const { return is_valid() ? pac & 63 : -1; }
    int to_idx() const { return is_valid() ? (pac >> 6) & 63 : -1; }
    int promotion() const {
        return is_valid() ? ((pac >> 12) & 15) - 1 : -1;
    }
    bool is_valid() const { return pac != 0xFFFF; }
    uint16_t packed() const { return pac; }

    static Move from_packed(uint16_t packed) {
        Move move;
        move.pac = packed;
        return move;
    }

    bool operator==(const Move& other) const {
        return pac == other.pac;
    }
    bool operator!=(const Move& other) const {
        return !(*this == other);
    }

private:
    uint16_t pac = 0xFFFF;
};

inline uint16_t pack_move(const Move& m) {
    return m.packed();
}

inline Move unpack_move(uint16_t packed) {
    return Move::from_packed(packed);
}
constexpr int TT_NO_EVAL = -32768;

struct TTEntry {
    uint64_t key;
    int32_t score;
    int16_t eval;
    uint16_t pacmove;
    int8_t depth;
    uint8_t flag_age;

    TTEntry() : key(0), score(0), eval(TT_NO_EVAL), pacmove(0xFFFF), depth(-1), flag_age(0) {}

    int flag() const { return flag_age & 3; }
    int age() const { return flag_age >> 2; }
    Move best_move() const { return unpack_move(pacmove); }
};

extern int LMR_TABLE[65][257];
extern uint64_t piece_key[12][64];
extern uint64_t castle_key[16];
extern uint64_t ep_key[64];
extern uint64_t is_white_key;

const int BOARD_SIZE = 64;

const int WP = 0;
const int WN = 1;
const int WB = 2;
const int WR = 3;
const int WQ = 4;
const int WK = 5;
const int BP = 6;
const int BN = 7;
const int BB = 8;
const int BR = 9;
const int BQ = 10;
const int BK = 11;

const int WKC = 0;
const int WQC = 1;
const int BKC = 2;
const int BQC = 3;

extern const std::string ranks;
extern const std::string files;

extern const std::vector<std::pair<int, int>> ROOK_DIRECTIONS;
extern const std::vector<std::pair<int, int>> BISHOP_DIRECTIONS;
extern const std::vector<std::pair<int, int>> QUEEN_DIRECTIONS;

extern uint8_t TT_AGE;
extern const std::vector<std::string> PIECE_NAMES;
extern const std::vector<std::string> CASTLING;
extern const std::vector<int> VALUES;
extern const int RAW_VALUES[6];
extern const int RAW_PHASE_VALUES[6];

extern thread_local std::pair<int, int> KILLER_MOVES[MAX_PLY][2];

extern const std::vector<int> KNIGHT_PST;
extern const std::vector<int> PAWN_PST;
extern const std::vector<int> BISHOP_PST;
extern const std::vector<int> ROOK_PST;
extern const std::vector<int> QUEEN_PST;
extern const std::vector<int> KING_MG_PST;
extern const std::vector<int> KING_EG_PST;

extern const std::vector<std::vector<int>> PST_MG;
extern const std::vector<std::vector<int>> PST_EG;

extern const int RAW_PST_MG[6][64];
extern const int RAW_PST_EG[6][64];

#endif
