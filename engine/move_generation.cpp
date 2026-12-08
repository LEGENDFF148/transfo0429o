#include "move_generation.h"
#include <algorithm>

// uint64_t pseudomove_sliding(int sq_idx, const std::vector<std::pair<int, int>>& directions, bool is_white) {
//     uint64_t moves = 0;
//     uint64_t enemy = is_white ? Board.BLACK_OCCUPANCY : Board.WHITE_OCCUPANCY;
//     uint64_t own = is_white ? Board.WHITE_OCCUPANCY : Board.BLACK_OCCUPANCY;
//     int file = sq_idx & 7;
//     int rank = sq_idx >> 3;
//     for (const auto& dir : directions) {
//         int new_r = rank + dir.first;
//         int new_f = file + dir.second;
//         while (0 <= new_r && new_r < 8 && 0 <= new_f && new_f < 8) {
//             int idx = (new_r * 8) + new_f;
//             uint64_t bit = 1ULL << idx;
//             if (own & bit) {
//                 break;
//             }
//             moves |= bit & MASK_64;
//             if (enemy & bit) {
//                 break;
//             }
//             new_r += dir.first;
//             new_f += dir.second;
//         }
//     }
//     return moves;
// }

uint64_t pseudomove_attack(int sq_idx, const std::vector<std::pair<int, int>>& directions) {
    uint64_t moves = 0;
    uint64_t own = Board.TOTAL_OCCUPANCY;
    int rank = sq_idx >> 3;
    int file = sq_idx & 7;
    for (const auto& dir : directions) {
        int new_r = rank + dir.first;
        int new_f = file + dir.second;
        while (0 <= new_r && new_r < 8 && 0 <= new_f && new_f < 8) {
            int idx = (new_r * 8) + new_f;
            uint64_t bit = 1ULL << idx;
            moves |= bit & MASK_64;
            if (own & bit) {
                break;
            }
            new_r += dir.first;
            new_f += dir.second;
        }
    }
    return moves;
}

// uint64_t pseudomove_knight(int sq_idx, bool is_white) {
//     int OFFSET_KNIGHT[8][2] = {{2, -1}, {2, 1}, {1, 2}, {1, -2}, {-1, 2}, {-1, -2}, {-2, 1}, {-2, -1}};
//     uint64_t moves = 0;
//     int rank = sq_idx >> 3;
//     int file = sq_idx & 7;
//     for (int i = 0; i < 8; ++i) {
//         int new_rank = rank + OFFSET_KNIGHT[i][0];
//         int new_file = file + OFFSET_KNIGHT[i][1];
//         if (0 <= new_rank && new_rank < 8 && 0 <= new_file && new_file < 8) {
//             uint64_t new_idx = 1ULL<<(new_rank * 8 + new_file);
//             if (is_white) {
//                 if (Board.WHITE_OCCUPANCY & new_idx) {
//                     continue;
//                 }
//             } else {
//                 if (Board.BLACK_OCCUPANCY & new_idx) {
//                     continue;
//                 }
//             }
//             moves |=new_idx;
//         }
//     }
//     return moves & MASK_64;
// }

// uint64_t pseudomove_king(int sq_idx, bool is_white) {
//     int OFFSET_KING[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
//     uint64_t moves = 0;
//     int rank = sq_idx >> 3;
//     int file = sq_idx & 7;
//     uint64_t own_occupancy = is_white ? Board.WHITE_OCCUPANCY:Board.BLACK_OCCUPANCY;
//     for (int i = 0; i < 8; ++i) {
//         int new_rank = rank + OFFSET_KING[i][0];
//         int new_file = file + OFFSET_KING[i][1];
//         int new_idx = new_rank * 8 + new_file;
//         if (0 <= new_rank && new_rank < 8 && 0 <= new_file && new_file < 8) {
//             if (own_occupancy&(1ULL << new_idx)) {
//                 continue;
//             }
//             moves |= (1ULL << new_idx);
//         }
//     }

//     int shift = is_white?0:56;
//     uint64_t k_empty_sq=((1ULL<<5)|(1ULL<<6))<<shift;
//     uint64_t k_attack_sq=((1ULL<<4)|(1ULL<<5)|(1ULL<<6))<<shift;
//     uint64_t q_empty_sq=((1ULL<<1)|(1ULL<<2)|(1ULL<<3))<<shift;
//     uint64_t q_attack_sq=((1ULL<<2)|(1ULL<<3)|(1ULL<<4))<<shift;
//     uint64_t k_dest=(1ULL<<6)<<shift;
//     uint64_t q_dest=(1ULL<<2)<<shift;
//     uint64_t attack_mask= attacks(!is_white);
//     uint64_t r1_home=1ULL<<(shift);
//     uint64_t r2_home=1ULL<<(7+shift);
//     bool k_side=Board.bitboard[is_white?WR:BR] & r2_home;
//     bool q_side=Board.bitboard[is_white?WR:BR] & r1_home;
//     std::array<int, 2> castle = is_white
//     ? std::array<int, 2>{0, 1}
//     : std::array<int, 2>{2, 3};
//     if(Board.CASTLING_RIGHTS[castle[0]] && !(Board.TOTAL_OCCUPANCY & k_empty_sq) && !(k_attack_sq & attack_mask) && k_side){
//         moves|=(k_dest);
//     }
//     if(Board.CASTLING_RIGHTS[castle[1]] && !(Board.TOTAL_OCCUPANCY & q_empty_sq) && !(q_attack_sq & attack_mask) && q_side){
//         moves|=(q_dest);
//     }

//     return moves & MASK_64;
// }

// uint64_t pseudomove_rook(int sq_idx, bool is_white) {
//     uint64_t moves = pseudomove_sliding(sq_idx, ROOK_DIRECTIONS, is_white);
//     return moves & MASK_64;
// }

// uint64_t pseudomove_bishop(int sq_idx, bool is_white) {
//     uint64_t moves = pseudomove_sliding(sq_idx, BISHOP_DIRECTIONS, is_white);
//     return moves & MASK_64;
// }

// uint64_t pseudomove_queen(int sq_idx, bool is_white) {
//     uint64_t moves = pseudomove_sliding(sq_idx, QUEEN_DIRECTIONS, is_white);
//     return moves & MASK_64;
// }

// uint64_t pseudomove_pawn(int sq_idx, bool is_white) {
//     uint64_t moves = 0;
//     int OFFSET_PAWN = is_white ? 1 : -1;
//     uint64_t enemy = is_white ? Board.BLACK_OCCUPANCY : Board.WHITE_OCCUPANCY;
//     int rank = sq_idx >> 3;
//     int file = sq_idx & 7;
//     int new_rank = rank + OFFSET_PAWN;
    
//     if (!(0 <= new_rank && new_rank < 8)) {
//         return 0;
//     }
    
//     int new_idx = new_rank * 8 + file;
    
//     if (!get_bit(Board.TOTAL_OCCUPANCY, new_idx)) {
//         moves |= (1ULL << new_idx);
//         int Starting_rank = is_white ? 1 : 6;
//         int double_rank = rank + 2 * OFFSET_PAWN;
//         int double_idx = double_rank * 8 + file;
//         if (rank == Starting_rank) {
//             uint64_t double_mask = 1ULL<<double_idx;
//             if (!(Board.TOTAL_OCCUPANCY & (double_mask))) {
//                 moves |= double_mask;
//             }
//         }
//     }
    
//     int target_files[2] = {file - 1, file + 1};
//     for (int i = 0; i < 2; ++i) {
//         int target_file = target_files[i];
//         if (!(0 <= target_file && target_file < 8)) {
//             continue;
//         }
//         int target_idx = new_rank * 8 + target_file;
//         if (get_bit(enemy, target_idx)) {
//             moves |= (1ULL << target_idx);
//         } else if (Board.EN_PASANT != -1) {
//             int ep_idx = Board.EN_PASANT;
//             if (target_idx == ep_idx) {
//                 moves |= (1ULL << target_idx);
//             }
//         }
//     }
//     return moves & MASK_64;
// }

uint64_t attack_knight(bool is_white) {
    uint64_t board = is_white ? Board.bitboard[WN] : Board.bitboard[BN];
    uint64_t moves = 0;
    while (board) {
        const int sq = static_cast<int>(__builtin_ctzll(board));
        board &= board - 1;
        moves |= KNIGHT_ATT[sq];
    }
    return moves;
}

uint64_t attack_king(bool is_white) {
    uint64_t board = is_white ? Board.bitboard[WK] : Board.bitboard[BK];
    uint64_t moves = 0;
    while (board) {
        const int sq = static_cast<int>(__builtin_ctzll(board));
        board &= board - 1;
        moves |= KING_ATT[sq];
    }
    return moves;
}

uint64_t attack_rook(bool is_white) {
    uint64_t board = is_white ? Board.bitboard[WR] : Board.bitboard[BR];
    uint64_t moves = 0;
    while (board) {
        const int sq = static_cast<int>(__builtin_ctzll(board));
        board &= board - 1;
        moves |= rook_att(sq, Board.TOTAL_OCCUPANCY);
    }
    return moves;
}

uint64_t attack_bishop(bool is_white) {
    uint64_t board = is_white ? Board.bitboard[WB] : Board.bitboard[BB];
    uint64_t moves = 0;
    while (board) {
        const int sq = static_cast<int>(__builtin_ctzll(board));
        board &= board - 1;
        moves |= bishop_att(sq, Board.TOTAL_OCCUPANCY);
    }
    return moves;
}

uint64_t attack_queen(bool is_white) {
    uint64_t board = is_white ? Board.bitboard[WQ] : Board.bitboard[BQ];
    uint64_t moves = 0;
    while (board) {
        const int sq = static_cast<int>(__builtin_ctzll(board));
        board &= board - 1;
        moves |= rook_att(sq, Board.TOTAL_OCCUPANCY) | bishop_att(sq, Board.TOTAL_OCCUPANCY);
    }
    return moves;
}

uint64_t attack_pawn(bool is_white) {
    uint64_t board = is_white ? Board.bitboard[WP] : Board.bitboard[BP];
    uint64_t moves = 0;
    while (board) {
        const int sq = static_cast<int>(__builtin_ctzll(board));
        board &= board - 1;
        moves |= PAWN_ATT[is_white ? 0 : 1][sq];
    }
    return moves;
}

MoveGenFunc MOVE_GENERATORS[12] = {
    pseudomove_pawn,
    pseudomove_knight,
    pseudomove_bishop,
    pseudomove_rook,
    pseudomove_queen,
    pseudomove_king,

    pseudomove_pawn,
    pseudomove_knight,
    pseudomove_bishop,
    pseudomove_rook,
    pseudomove_queen,
    pseudomove_king
};

bool is_pseudolegal(int from_idx, int to_idx, bool is_white) {
    int piece = get_piece_at_sq(from_idx);
    if (piece == -1) {
        return false;
    }
    if (Board.WHITES_MOVE != is_white) {
        return false;
    }
    uint64_t OCCUPANCY = is_white ? Board.WHITE_OCCUPANCY : Board.BLACK_OCCUPANCY;
    if (!get_bit(OCCUPANCY, from_idx)) {
        return false;
    }
    
    auto genrater = MOVE_GENERATORS[piece];
    uint64_t moves = genrater(from_idx, is_white);
    if (!get_bit(moves, to_idx)) {
        return false;
    }
    return true;
}

uint64_t attacks(bool is_white) {
    typedef uint64_t (*AttackGenFunc)(bool);
    AttackGenFunc ATTACK_GENERATORS[6] = {
        attack_pawn,
        attack_knight,
        attack_bishop,
        attack_rook,
        attack_queen,
        attack_king
    };
    uint64_t attacks = 0;
    for (int i = 0; i < 6; ++i) {
        auto genrator = ATTACK_GENERATORS[i];
        attacks |= genrator(is_white);
    }
    return attacks;
}

int count_pseudomove(bool is_white){
    int perk=4;
    int gain=0;
    for(int i=1;i<5;i++){
        int piece = is_white?i:i+6;
        uint64_t piece_board = Board.bitboard[piece];
        while(piece_board){
            int piece_idx;
            std::tie (piece_idx,piece_board)=pop_lsb(piece_board);
            int count =__builtin_popcountll(MOVE_GENERATORS[piece](piece_idx,is_white));
            gain+=count*perk;
        }
        perk--;
    }
    return gain;
}

namespace {
uint64_t attackers_to(int sq, bool by_white,
                      const std::array<uint64_t, 12>& pieces, uint64_t occupancy) {
    const int offset = by_white ? 0 : 6;
    uint64_t attackers = PAWN_ATT[by_white ? 1 : 0][sq] & pieces[WP + offset];
    attackers |= KNIGHT_ATT[sq] & pieces[WN + offset];
    attackers |= KING_ATT[sq] & pieces[WK + offset];
    attackers |= rook_att(sq, occupancy) &
                 (pieces[WR + offset] | pieces[WQ + offset]);
    attackers |= bishop_att(sq, occupancy) &
                 (pieces[WB + offset] | pieces[WQ + offset]);
    return attackers;
}
}

bool is_attacked_after_move(int sq, bool by_white,
                            const std::array<uint64_t, 12>& pieces,
                            uint64_t occupancy) {
    return attackers_to(sq, by_white, pieces, occupancy) != 0;
}

int static_exchange_evaluation(const Move& m) {
    const int fr = m.from_idx();
    const int to = m.to_idx();
    const int pr = m.promotion();
    const int mp = Board.mailbox[fr];
    if (mp == -1) return 0;

    int cs = to;
    int cp = Board.mailbox[to];
    if ((mp == WP || mp == BP) && to == Board.EN_PASANT && cp == -1) {
        cs += (mp == WP) ? -8 : 8;
        cp = Board.mailbox[cs];
    }

    const bool ic = cp != -1;
    if (!ic && pr == -1) return 0;

    const int pg = pr == -1 ? 0 : RAW_VALUES[pr % 6] - RAW_VALUES[WP];
    int gn[32]{};
    gn[0] = (ic ? RAW_VALUES[cp % 6] : 0) + pg;
    int val = RAW_VALUES[(pr == -1 ? mp : pr) % 6];

    uint64_t occ = Board.TOTAL_OCCUPANCY ^ (1ULL << fr);
    if (ic && cs != to) occ &= ~(1ULL << cs);

    const uint64_t diag = Board.bitboard[WB] | Board.bitboard[BB] |
                          Board.bitboard[WQ] | Board.bitboard[BQ];
    const uint64_t orth = Board.bitboard[WR] | Board.bitboard[BR] |
                          Board.bitboard[WQ] | Board.bitboard[BQ];
    uint64_t att =
        (PAWN_ATT[1][to] & Board.bitboard[WP]) |
        (PAWN_ATT[0][to] & Board.bitboard[BP]) |
        (KNIGHT_ATT[to] & (Board.bitboard[WN] | Board.bitboard[BN])) |
        (KING_ATT[to] & (Board.bitboard[WK] | Board.bitboard[BK])) |
        (bishop_att(to, occ) & diag) |
        (rook_att(to, occ) & orth);

    bool sd = !Board.WHITES_MOVE;
    int d = 0;
    while (d < 31) {
        att &= occ;
        const int off = sd ? 0 : 6;
        int ap = -1;
        int sq = -1;
        for (int pt = WP; pt <= WK; ++pt) {
            const uint64_t cnd = att & Board.bitboard[pt + off];
            if (cnd) {
                ap = pt;
                sq = __builtin_ctzll(cnd);
                break;
            }
        }
        if (ap == -1) break;

        if (ap == WK) {
            const int eo = sd ? 6 : 0;
            const uint64_t o2 = occ ^ (1ULL << sq);
            const uint64_t ea =
                (att & (sd ? Board.BLACK_OCCUPANCY : Board.WHITE_OCCUPANCY)) |
                (bishop_att(to, o2) & (Board.bitboard[WB + eo] | Board.bitboard[WQ + eo])) |
                (rook_att(to, o2) & (Board.bitboard[WR + eo] | Board.bitboard[WQ + eo]));
            if (ea & o2) break;
        }

        ++d;
        gn[d] = val - gn[d - 1];
        val = RAW_VALUES[ap];
        occ ^= 1ULL << sq;
        if (ap == WP || ap == WB || ap == WQ) att |= bishop_att(to, occ) & diag;
        if (ap == WR || ap == WQ) att |= rook_att(to, occ) & orth;
        sd = !sd;
    }

    while (d > 0) {
        gn[d - 1] = -std::max(-gn[d - 1], gn[d]);
        --d;
    }
    return gn[0];
}

uint64_t KNIGHT_ATT[64], KING_ATT[64], PAWN_ATT[2][64], RAY[8][64];
uint64_t BETWEEN[64][64];
Magic ROOK_MAGICS[64];
Magic BISHOP_MAGICS[64];

namespace {
uint64_t ROOK_TABLE[102400];
uint64_t BISHOP_TABLE[5248];

uint64_t slow_slider(int sq, uint64_t occ, const int (*dirs)[2]) {
    uint64_t result = 0;
    const int r0 = sq >> 3, f0 = sq & 7;
    for (int d = 0; d < 4; ++d) {
        for (int r = r0 + dirs[d][0], f = f0 + dirs[d][1]; r >= 0 && r < 8 && f >= 0 && f < 8;
             r += dirs[d][0], f += dirs[d][1]) {
            const uint64_t bit = 1ULL << (r * 8 + f);
            result |= bit;
            if (occ & bit) break;
        }
    }
    return result;
}

uint64_t relevant_mask(int sq, const int (*dirs)[2]) {
    uint64_t result = 0;
    const int r0 = sq >> 3, f0 = sq & 7;
    auto in = [](int r, int f) { return r >= 0 && r < 8 && f >= 0 && f < 8; };
    for (int d = 0; d < 4; ++d) {
        for (int r = r0 + dirs[d][0], f = f0 + dirs[d][1]; in(r + dirs[d][0], f + dirs[d][1]);
             r += dirs[d][0], f += dirs[d][1]) {
            result |= 1ULL << (r * 8 + f);
        }
    }
    return result;
}

struct XorShift {
    uint64_t s = 0x9E3779B97F4A7C15ULL;
    uint64_t next() {
        s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
        return s * 2685821657736338717ULL;
    }
    uint64_t sparse() { return next() & next() & next(); }
};

void build_magics(Magic* magics, uint64_t* table, const int (*dirs)[2]) {
    XorShift rng;
    uint64_t occupancies[4096], references[4096];
    int epoch[4096] = {};
    int attempt = 0;
    size_t offset = 0;
    for (int sq = 0; sq < 64; ++sq) {
        Magic& m = magics[sq];
        m.mask = relevant_mask(sq, dirs);
        const int bits = __builtin_popcountll(m.mask);
        m.shift = 64 - bits;
        m.attacks = table + offset;
        const int size = 1 << bits;
        uint64_t subset = 0;
        int n = 0;
        do {
            occupancies[n] = subset;
            references[n] = slow_slider(sq, subset, dirs);
            ++n;
            subset = (subset - m.mask) & m.mask;
        } while (subset);
        uint64_t* slot = table + offset;
        for (;;) {
            const uint64_t candidate = rng.sparse();
            if (__builtin_popcountll((m.mask * candidate) >> 56) < 6) continue;
            ++attempt;
            bool ok = true;
            for (int i = 0; i < size && ok; ++i) {
                const int idx = static_cast<int>((occupancies[i] * candidate) >> m.shift);
                if (epoch[idx] != attempt) {
                    epoch[idx] = attempt;
                    slot[idx] = references[i];
                } else if (slot[idx] != references[i]) {
                    ok = false;
                }
            }
            if (ok) { m.magic = candidate; break; }
        }
        offset += size;
    }
}
}

void init_attack_tables() {
    static const int dr[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    static const int df[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static const int kn[8][2] = {{2,-1},{2,1},{1,2},{1,-2},{-1,2},{-1,-2},{-2,1},{-2,-1}};
    auto in = [](int r, int f) { return r >= 0 && r < 8 && f >= 0 && f < 8; };
    for (int sq = 0; sq < 64; ++sq) {
        int r = sq >> 3, f = sq & 7;
        KNIGHT_ATT[sq] = KING_ATT[sq] = PAWN_ATT[0][sq] = PAWN_ATT[1][sq] = 0;
        for (int d = 0; d < 8; ++d) {
            RAY[d][sq] = 0;
            for (int rr = r + dr[d], ff = f + df[d]; in(rr, ff); rr += dr[d], ff += df[d])
                RAY[d][sq] |= 1ULL << (rr * 8 + ff);
            if (in(r + dr[d], f + df[d])) KING_ATT[sq] |= 1ULL << ((r + dr[d]) * 8 + f + df[d]);
            if (in(r + kn[d][0], f + kn[d][1])) KNIGHT_ATT[sq] |= 1ULL << ((r + kn[d][0]) * 8 + f + kn[d][1]);
        }
        if (in(r + 1, f - 1)) PAWN_ATT[0][sq] |= 1ULL << ((r + 1) * 8 + f - 1);
        if (in(r + 1, f + 1)) PAWN_ATT[0][sq] |= 1ULL << ((r + 1) * 8 + f + 1);
        if (in(r - 1, f - 1)) PAWN_ATT[1][sq] |= 1ULL << ((r - 1) * 8 + f - 1);
        if (in(r - 1, f + 1)) PAWN_ATT[1][sq] |= 1ULL << ((r - 1) * 8 + f + 1);
    }
    static const int rook_dirs[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
    static const int bishop_dirs[4][2] = {{1,1},{1,-1},{-1,1},{-1,-1}};
    build_magics(ROOK_MAGICS, ROOK_TABLE, rook_dirs);
    build_magics(BISHOP_MAGICS, BISHOP_TABLE, bishop_dirs);
    for (int a = 0; a < 64; ++a) {
        for (int b = 0; b < 64; ++b) {
            BETWEEN[a][b] = 0;
            if (a == b) continue;
            const uint64_t bb = 1ULL << b, ba = 1ULL << a;
            if (rook_att(a, 0) & bb)
                BETWEEN[a][b] = rook_att(a, bb) & rook_att(b, ba);
            else if (bishop_att(a, 0) & bb)
                BETWEEN[a][b] = bishop_att(a, bb) & bishop_att(b, ba);
        }
    }
}
static inline uint64_t own_occ(bool w) { return w ? Board.WHITE_OCCUPANCY : Board.BLACK_OCCUPANCY; }

uint64_t pseudomove_knight(int sq, bool w) { return KNIGHT_ATT[sq] & ~own_occ(w); }
uint64_t pseudomove_rook(int sq, bool w)   { return rook_att(sq, Board.TOTAL_OCCUPANCY) & ~own_occ(w); }
uint64_t pseudomove_bishop(int sq, bool w) { return bishop_att(sq, Board.TOTAL_OCCUPANCY) & ~own_occ(w); }
uint64_t pseudomove_queen(int sq, bool w)  {
    uint64_t o = Board.TOTAL_OCCUPANCY;
    return (rook_att(sq, o) | bishop_att(sq, o)) & ~own_occ(w);
}

uint64_t pseudomove_king(int sq, bool w) {
    uint64_t moves = KING_ATT[sq] & ~own_occ(w);
    int shift = w ? 0 : 56;
    if (sq != 4 + shift) return moves;
    uint64_t occ = Board.TOTAL_OCCUPANCY;
    int rk = w ? WR : BR, cr = w ? 0 : 2;
    bool by = !w;
    if((Board.CASTLING_RIGHTS & (1U << cr)) && (Board.bitboard[rk] >> (7 + shift) & 1) &&
        !(occ & ((1ULL << (5 + shift)) | (1ULL << (6 + shift)))) &&
        !is_attacked(4 + shift, by) && !is_attacked(5 + shift, by) && !is_attacked(6 + shift, by))
        moves |= 1ULL << (6 + shift);
    if ((Board.CASTLING_RIGHTS & (1U << (cr + 1))) && (Board.bitboard[rk] >> shift & 1) &&
        !(occ & ((1ULL << (1 + shift)) | (1ULL << (2 + shift)) | (1ULL << (3 + shift)))) &&
        !is_attacked(4 + shift, by) && !is_attacked(3 + shift, by) && !is_attacked(2 + shift, by))
        moves |= 1ULL << (2 + shift);
    return moves;
}

uint64_t pseudomove_pawn(int sq, bool w) {
    int c = w ? 0 : 1, fwd = w ? 8 : -8;
    uint64_t occ = Board.TOTAL_OCCUPANCY;
    uint64_t enemy = w ? Board.BLACK_OCCUPANCY : Board.WHITE_OCCUPANCY;
    uint64_t moves = 0;
    int to = sq + fwd;
    if (to < 0 || to > 63) return 0;
    if (!(occ & (1ULL << to))) {
        moves |= 1ULL << to;
        if ((sq >> 3) == (w ? 1 : 6) && !(occ & (1ULL << (to + fwd))))
            moves |= 1ULL << (to + fwd);
    }
    uint64_t targets = enemy;
    if (Board.EN_PASANT != -1) targets |= 1ULL << Board.EN_PASANT;
    return moves | (PAWN_ATT[c][sq] & targets);
}