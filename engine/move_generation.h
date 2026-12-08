#ifndef MOVE_GENERATION_H
#define MOVE_GENERATION_H

#include "constants.h"
#include "board.h"
#include <vector>
#include <string>

typedef uint64_t (*MoveGenFunc)(int, bool);
extern MoveGenFunc MOVE_GENERATORS[12];

uint64_t pseudomove_sliding(int sq_idx, const std::vector<std::pair<int, int>>& directions, bool is_white);
uint64_t pseudomove_attack(int sq_idx, const std::vector<std::pair<int, int>>& directions);
uint64_t pseudomove_knight(int sq_idx, bool is_white);
uint64_t pseudomove_king(int sq_idx, bool is_white);
uint64_t pseudomove_rook(int sq_idx, bool is_white);
uint64_t pseudomove_bishop(int sq_idx, bool is_white);
uint64_t pseudomove_queen(int sq_idx, bool is_white);
uint64_t pseudomove_pawn(int sq_idx, bool is_white);

uint64_t attack_knight(bool is_white);
uint64_t attack_king(bool is_white);
uint64_t attack_rook(bool is_white);
uint64_t attack_bishop(bool is_white);
uint64_t attack_queen(bool is_white);
uint64_t attack_pawn(bool is_white);

bool is_pseudolegal(int from_idx, int to_idx, bool is_white);
bool is_attacked_after_move(int sq, bool by_white,
                            const std::array<uint64_t, 12>& pieces,
                            uint64_t occupancy);
uint64_t attacks(bool is_white);
int count_pseudomove(bool is_white);
int static_exchange_evaluation(const Move& move);

enum { R_N, R_NE, R_E, R_SE, R_S, R_SW, R_W, R_NW };
extern uint64_t KNIGHT_ATT[64], KING_ATT[64], PAWN_ATT[2][64], RAY[8][64];
extern uint64_t BETWEEN[64][64];
void init_attack_tables();
struct Magic {
    uint64_t mask;
    uint64_t magic;
    const uint64_t* attacks;
    int shift;
};
extern Magic ROOK_MAGICS[64];
extern Magic BISHOP_MAGICS[64];

inline uint64_t rook_att(int sq, uint64_t occ) {
    const Magic& m = ROOK_MAGICS[sq];
    return m.attacks[((occ & m.mask) * m.magic) >> m.shift];
}
inline uint64_t bishop_att(int sq, uint64_t occ) {
    const Magic& m = BISHOP_MAGICS[sq];
    return m.attacks[((occ & m.mask) * m.magic) >> m.shift];
}
inline bool is_attacked(int sq, bool by_white) {
    uint64_t occ = Board.TOTAL_OCCUPANCY;
    int o = by_white ? 0 : 6;
    if (PAWN_ATT[by_white ? 1 : 0][sq] & Board.bitboard[WP + o]) return true;
    if (KNIGHT_ATT[sq] & Board.bitboard[WN + o]) return true;
    if (KING_ATT[sq]   & Board.bitboard[WK + o]) return true;
    if (bishop_att(sq, occ) & (Board.bitboard[WB + o] | Board.bitboard[WQ + o])) return true;
    if (rook_att(sq, occ)   & (Board.bitboard[WR + o] | Board.bitboard[WQ + o])) return true;
    return false;
}

inline bool is_attacked_occ(int sq, bool by_white, uint64_t occ) {
    int o = by_white ? 0 : 6;
    if (PAWN_ATT[by_white ? 1 : 0][sq] & Board.bitboard[WP + o]) return true;
    if (KNIGHT_ATT[sq] & Board.bitboard[WN + o]) return true;
    if (KING_ATT[sq]   & Board.bitboard[WK + o]) return true;
    if (bishop_att(sq, occ) & (Board.bitboard[WB + o] | Board.bitboard[WQ + o])) return true;
    if (rook_att(sq, occ)   & (Board.bitboard[WR + o] | Board.bitboard[WQ + o])) return true;
    return false;
}

#endif
