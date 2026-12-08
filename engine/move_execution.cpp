#include "move_execution.h"
#include "nnue.h"
#include "transposition.h"
#include <iostream>
#include <cmath>

void verify_hash(const char* operation) {
    uint64_t calculated = calculate_hash();

    if (Board.position_hash != calculated) {
        std::cout << "HASH MISMATCH after " << operation
                  << "\nIncremental: " << Board.position_hash
                  << "\nCalculated:  " << calculated << '\n';
    }

}

void verify_hash() {
#ifndef NDEBUG
    verify_hash("move");
#endif
}

std::array<uint64_t, 64> get_enemy_bitmask(bool is_white) {
    std::array<uint64_t, 64> pinned{};
    uint64_t king = is_white ? Board.bitboard[WK] : Board.bitboard[BK];
    
    if (!king) {
        return pinned;
    }
    
    uint64_t own_occupancy = is_white ? Board.WHITE_OCCUPANCY : Board.BLACK_OCCUPANCY;
    int e_bishop = is_white ? BB : WB;
    int e_rook = is_white ? BR : WR;
    int e_queen = is_white ? BQ : WQ;
    
    int k_idx = __builtin_ctzll(king);
    int rank = k_idx >> 3;
    int file = k_idx & 7;
    for (const auto& dir : QUEEN_DIRECTIONS) {
        int dr = dir.first;
        int df = dir.second;
        int candidate = -1;
        int new_r = rank + dr;
        int new_f = file + df;
        uint64_t pin_ray = 0;
        while (0 <= new_r && new_r < 8 && 0 <= new_f && new_f < 8) {
            int idx = (new_r << 3) + new_f;
            uint64_t bit = 1ULL << idx;
            pin_ray |= bit;
            if (Board.TOTAL_OCCUPANCY & bit) {
                if (candidate == -1) {
                    if (own_occupancy & bit) {
                        candidate = idx;
                    } else {
                        break;
                    }
                } else {
                    int piece = get_piece_at_sq(idx);
                    if (piece == -1) {
                        break;
                    }
                    bool valid_attacker = false;
                    if (dr == 0 || df == 0) {
                        valid_attacker = (piece == e_rook || piece == e_queen);
                    } else {
                        valid_attacker = (piece == e_bishop || piece == e_queen);
                    }
                    if (valid_attacker) {
                        pinned[candidate] = pin_ray;
                    }
                    break;
                }
            }
            new_r += dr;
            new_f += df;
        }
    }
    return pinned;
}

// void compute_pins(bool is_white, uint64_t pin[64]) {
//     for (int i = 0; i < 64; ++i) pin[i] = 0;
// }

bool make_move(int from_idx, int to_idx, bool is_white, int promotion, bool validate) {
    if (Board.WHITES_MOVE != is_white) {
        return false;
    }
    if (validate && !is_pseudolegal(from_idx, to_idx, is_white)) {
        return false;
    }
    int piece = get_piece_at_sq(from_idx);
    int captured = get_piece_at_sq(to_idx);
    int captured_idx = to_idx;
    
    int prv_ep = Board.EN_PASANT;
    bool prv_turn = Board.WHITES_MOVE;
    
    bool is_promotion = (
        (piece == WP && to_idx / 8 == 7) ||
        (piece == BP && to_idx / 8 == 0)
    );
    
    if (is_promotion) {
        bool allowed = is_white ? (promotion == WN || promotion == WB || promotion == WR || promotion == WQ)
                                : (promotion == BN || promotion == BB || promotion == BR || promotion == BQ);
        if (!allowed) {
            return false;
        }
    } else if (promotion != -1) {
        return false;
    }
        
    bool is_en_passant = (
        (piece == WP || piece == BP) &&
        to_idx == prv_ep &&
        captured == -1
    );
    
    if (is_en_passant) {
        captured_idx =piece == WP ? to_idx - 8 : to_idx + 8;
        captured = get_piece_at_sq(captured_idx);
        if (captured != (piece == WP ? BP : WP)) {
            return false;
        }
    }

    int king = WK;
    int rook = WR;
    int o_rook = BR;
    int r1_home=0;
    int r2_home=7;
    int f_pos_r1=3;
    int f_pos_r2=5;
    int o_r1_home=56;
    int o_r2_home=63;
    std::array<int, 2> castle = is_white
    ? std::array<int, 2>{0, 1}
    : std::array<int, 2>{2, 3};
    if(!is_white){
        king =BK;
        rook = BR;
        o_rook = WR;
        r1_home=56;
        r2_home=63;
        f_pos_r1=59;
        f_pos_r2=61;
        o_r1_home=0;
        o_r2_home=7;
    }
    bool is_castling=(piece == king && abs(from_idx - to_idx) == 2);

    int new_ep = -1;
    if (piece == WP || piece == BP) {
        if (std::abs(from_idx - to_idx) == 16) {
            new_ep = piece == WP ? from_idx + 8 : from_idx - 8;
            if (piece == WP) {
                const uint64_t capturers =
                    ((new_ep & 7) > 0 ? (1ULL << (new_ep - 1 + 8)) : 0) |
                    ((new_ep & 7) < 7 ? (1ULL << (new_ep + 1 + 8)) : 0);
                if ((capturers & Board.bitboard[BP]) == 0) new_ep = -1;
            } else {
                const uint64_t capturers =
                    ((new_ep & 7) > 0 ? (1ULL << (new_ep - 1 - 8)) : 0) |
                    ((new_ep & 7) < 7 ? (1ULL << (new_ep + 1 - 8)) : 0);
                if ((capturers & Board.bitboard[WP]) == 0) new_ep = -1;
            }
        }
    }

    if (Board.nnue_synced)
        nnue_do_move(from_idx, to_idx, promotion, is_castling, is_en_passant);
    MoveState move_state;
    move_state.piece = piece;
    move_state.move = Move(from_idx, to_idx, promotion);
    move_state.captured = captured;
    move_state.captured_idx = captured_idx;
    move_state.pturn = prv_turn;
    move_state.E_idx = prv_ep;
    move_state.half_move = Board.HALF_MOVECOUNTER;
    move_state.full_move = Board.FULL_MOVECOUNTER;
    move_state.pcr =get_castle_idx();
    move_state.isEP = is_en_passant;
    move_state.is_promotion = is_promotion;
    move_state.prev_eval_mg = Board.eval_mg;
    move_state.prev_eval_eg = Board.eval_eg;
    move_state.prev_eval_phase = Board.eval_phase;
    move_state.prev_white_occupancy = Board.WHITE_OCCUPANCY;
    move_state.prev_black_occupancy = Board.BLACK_OCCUPANCY;
    move_state.is_castling=is_castling;
    move_state.prv_hash=Board.position_hash;
    Board.MOVE_HISTORY.push_back(move_state);
    
    uint64_t hash = Board.position_hash;

    Board.bitboard[piece] = Board.bitboard[piece]&= ~(1ULL<<from_idx);
    Board.mailbox[from_idx] = -1;
    hash^=piece_key[piece][from_idx];
    if (captured != -1) {
        Board.bitboard[captured] = Board.bitboard[captured]&= ~(1ULL<<captured_idx);
        Board.mailbox[captured_idx] = -1;
        hash^=piece_key[captured][captured_idx];
    }

    if (piece == WP || piece == BP || captured != -1) {
        Board.HALF_MOVECOUNTER = 0;
    } else {
        Board.HALF_MOVECOUNTER += 1;
    }
    hash^=castle_key[get_castle_idx()];
    if(piece==king){
        Board.CASTLING_RIGHTS &= is_white ? ~0x03U : ~0x0CU;
    }
    if (piece==rook){
        if(from_idx==r1_home){
            Board.CASTLING_RIGHTS &= ~((1U) << castle[1]);
        }else if (from_idx==r2_home){
            Board.CASTLING_RIGHTS &= ~((1U) << castle[0]);
        }
    }
    if(captured==o_rook){
        if(to_idx==o_r1_home){
            Board.CASTLING_RIGHTS &= ~((1U) << ((castle[1]+2)%4));
        }else if (to_idx==o_r2_home){
            Board.CASTLING_RIGHTS &= ~((1U) << ((castle[0]+2)%4));
        }
    }
    hash^=castle_key[get_castle_idx()];
    if(piece!=king){
        if (is_promotion) {
            Board.bitboard[promotion] |= (1ULL<<to_idx) ;
            Board.mailbox[to_idx] = static_cast<int8_t>(promotion);
            hash^=piece_key[promotion][to_idx];

        } else {
            Board.bitboard[piece] |= (1ULL<<to_idx) ;
            Board.mailbox[to_idx] = static_cast<int8_t>(piece);
            hash^=piece_key[piece][to_idx];
        }
    }else{
        Board.bitboard[piece] |= (1ULL<<to_idx) ;
        Board.mailbox[to_idx] = static_cast<int8_t>(piece);
        hash^=piece_key[piece][to_idx];
        if(abs(from_idx-to_idx)==2){
            if(to_idx-from_idx==2){
                Board.bitboard[rook] &= ~(1ULL << r2_home);
                Board.bitboard[rook] |= (1ULL << f_pos_r2);
                Board.mailbox[r2_home] = -1;
                Board.mailbox[f_pos_r2] = static_cast<int8_t>(rook);
                hash^=piece_key[rook][r2_home];
                hash^=piece_key[rook][f_pos_r2];
            }else {
                Board.bitboard[rook] &= ~(1ULL << r1_home);
                Board.bitboard[rook] |= (1ULL << f_pos_r1);
                Board.mailbox[r1_home] = -1;
                Board.mailbox[f_pos_r1] = static_cast<int8_t>(rook);
                hash^=piece_key[rook][r1_home];
                hash^=piece_key[rook][f_pos_r1];
            }
        }
    }

    if(Board.EN_PASANT!=-1)
        hash^=ep_key[Board.EN_PASANT];
    Board.EN_PASANT = new_ep;
    Board.WHITES_MOVE = !Board.WHITES_MOVE;
    hash^=is_white_key;
    if(Board.EN_PASANT!=-1)
        hash^=ep_key[Board.EN_PASANT];
    if (!is_white) {
        Board.FULL_MOVECOUNTER += 1;
    }
    Board.position_hash=hash;
    prefetch_tt(hash);
    if (is_castling){
        if(to_idx - from_idx == 2){
            board_update_occupancyv2(from_idx, to_idx, piece, captured, captured_idx,r2_home,f_pos_r2);
        }else{
            board_update_occupancyv2(from_idx, to_idx, piece, captured, captured_idx,r1_home,f_pos_r1);
        }
    }else{
        board_update_occupancyv2(from_idx, to_idx, piece, captured, captured_idx);
    }
    
    Board.POSITION_HISTORY.push_back(Board.position_hash);
    return true;
}

bool undo_move() {
    if (Board.MOVE_HISTORY.empty()) {
        return false;
    }
    
    if (Board.nnue_synced) nnue_undo_move();
    MoveState prv_state = Board.MOVE_HISTORY.back();
    Board.MOVE_HISTORY.pop_back();
    int piece = prv_state.piece;
    const Move move = prv_state.move;
    int from_idx = move.from_idx();
    int to_idx = move.to_idx();
    int captured = prv_state.captured;
    int promotion = move.promotion();
    bool is_promotion = prv_state.is_promotion;
    int captured_idx = prv_state.captured_idx;
    bool is_castling = prv_state.is_castling;
    
    if (is_castling) {
    bool is_white = (piece == WK);
    int rook_from, rook_to;
    int shift = is_white ? 0 : 56;
        if (to_idx > from_idx) {
            rook_from = 5 + shift;
            rook_to = 7 + shift;
        } else {
            rook_from = 3 + shift;
            rook_to = shift;
        }
        int rook = is_white ? WR : BR;
        Board.bitboard[rook] &= ~(1ULL<<rook_from) ;
        Board.bitboard[rook] |= (1ULL<<rook_to);
        Board.mailbox[rook_from] = -1;
        Board.mailbox[rook_to] = static_cast<int8_t>(rook);
    }

    if (is_promotion) {
        Board.bitboard[promotion] &= ~(1ULL<<to_idx);
        Board.mailbox[to_idx] = -1;
    } else {
        Board.bitboard[piece] &= ~(1ULL<<to_idx) ;
        Board.mailbox[to_idx] = -1;
    }
    
    Board.bitboard[piece] |= (1ULL<<from_idx);
    Board.mailbox[from_idx] = static_cast<int8_t>(piece);
    
    if (captured != -1) {
        Board.bitboard[captured] |= (1ULL<<captured_idx) ;
        Board.mailbox[captured_idx] = static_cast<int8_t>(captured);
    }
    
    Board.EN_PASANT = prv_state.E_idx;
    Board.WHITES_MOVE = prv_state.pturn;
    Board.CASTLING_RIGHTS = prv_state.pcr;
    Board.HALF_MOVECOUNTER = prv_state.half_move;
    Board.FULL_MOVECOUNTER = prv_state.full_move;
    Board.WHITE_OCCUPANCY = prv_state.prev_white_occupancy;
    Board.BLACK_OCCUPANCY = prv_state.prev_black_occupancy;
    Board.TOTAL_OCCUPANCY =Board.WHITE_OCCUPANCY | Board.BLACK_OCCUPANCY;
    Board.position_hash=prv_state.prv_hash;
    Board.eval_mg = prv_state.prev_eval_mg;
    Board.eval_eg = prv_state.prev_eval_eg;
    Board.eval_phase = prv_state.prev_eval_phase;
    Board.eval_initialized = true;
    Board.POSITION_HISTORY.pop_back();
    return true;
}

void make_null_move(NullMovestate &state){
    if (Board.nnue_synced) nnue_do_null_move();
    state.whites_move=Board.WHITES_MOVE;
    state.en_passant=Board.EN_PASANT;
    state.prv_hash=Board.position_hash;
    state.half_move=Board.HALF_MOVECOUNTER;
    if(Board.EN_PASANT!=-1)
        Board.position_hash^=ep_key[Board.EN_PASANT];
    Board.WHITES_MOVE=!Board.WHITES_MOVE;
    Board.position_hash^=is_white_key;
    Board.EN_PASANT=-1;
    Board.HALF_MOVECOUNTER += 1;
    Board.POSITION_HISTORY.push_back(Board.position_hash);
}

void undo_null_move(const NullMovestate &state){
    if (Board.nnue_synced) nnue_undo_null_move();
    Board.WHITES_MOVE=state.whites_move;
    Board.EN_PASANT=state.en_passant;
    Board.position_hash=state.prv_hash;
    Board.HALF_MOVECOUNTER=state.half_move;
    Board.POSITION_HISTORY.pop_back();
}

bool is_legal(int from_idx, int to_idx, bool is_white, int promotion, bool validate) {
    if (from_idx < 0 || from_idx >= 64 || to_idx < 0 || to_idx >= 64) {
        return false;
    }
    if (validate && !is_pseudolegal(from_idx, to_idx, is_white)) {
        return false;
    }
    const int moving_piece = get_piece_at_sq(from_idx);
    if (moving_piece < 0) return false;

    std::array<uint64_t, 12> pieces = Board.bitboard;
    uint64_t occupancy = Board.TOTAL_OCCUPANCY & ~(1ULL << from_idx);
    pieces[moving_piece] &= ~(1ULL << from_idx);

    int captured_sq = to_idx;
    int captured_piece = get_piece_at_sq(to_idx);
    if ((moving_piece == WP || moving_piece == BP) &&
        to_idx == Board.EN_PASANT && captured_piece < 0) {
        captured_sq += is_white ? -8 : 8;
        captured_piece = get_piece_at_sq(captured_sq);
    }
    if (captured_piece >= 0) {
        pieces[captured_piece] &= ~(1ULL << captured_sq);
        occupancy &= ~(1ULL << captured_sq);
    }

    const bool is_castling =
        (moving_piece == WK || moving_piece == BK) &&
        std::abs(from_idx - to_idx) == 2;
    const int placed_piece = promotion >= 0 ? promotion : moving_piece;
    pieces[placed_piece] |= 1ULL << to_idx;
    occupancy |= 1ULL << to_idx;

    if (is_castling) {
        const int rank_offset = is_white ? 0 : 56;
        const int rook_from = rank_offset + (to_idx > from_idx ? 7 : 0);
        const int rook_to = rank_offset + (to_idx > from_idx ? 5 : 3);
        const int rook = is_white ? WR : BR;
        pieces[rook] &= ~(1ULL << rook_from);
        pieces[rook] |= 1ULL << rook_to;
        occupancy &= ~(1ULL << rook_from);
        occupancy |= 1ULL << rook_to;
    }

    const int king_piece = is_white ? WK : BK;
    const uint64_t king_board = pieces[king_piece];
    if (!king_board) return true;
    const int king_sq = moving_piece == king_piece
        ? to_idx
        : __builtin_ctzll(king_board);
    return !is_attacked_after_move(king_sq, !is_white, pieces, occupancy);
}

static MoveList generate_moves(bool is_white, bool captures_only) {
    static constexpr int WHITE_PROMOTIONS[4] = {WN, WB, WR, WQ};
    static constexpr int BLACK_PROMOTIONS[4] = {BN, BB, BR, BQ};
    const int* promos = is_white ? WHITE_PROMOTIONS : BLACK_PROMOTIONS;
    const int us = is_white ? 0 : 6;
    const int them = is_white ? 6 : 0;
    const uint64_t own = is_white ? Board.WHITE_OCCUPANCY : Board.BLACK_OCCUPANCY;
    const uint64_t enemy = is_white ? Board.BLACK_OCCUPANCY : Board.WHITE_OCCUPANCY;
    const uint64_t occ = Board.TOTAL_OCCUPANCY;
    const uint64_t king_bb = Board.bitboard[WK + us];
    const bool have_king = king_bb != 0;
    const int ksq = have_king ? __builtin_ctzll(king_bb) : 0;
    const int pawn_color = is_white ? 0 : 1;

    const uint64_t e_pawns = Board.bitboard[WP + them];
    const uint64_t e_knights = Board.bitboard[WN + them];
    const uint64_t e_bq = Board.bitboard[WB + them] | Board.bitboard[WQ + them];
    const uint64_t e_rq = Board.bitboard[WR + them] | Board.bitboard[WQ + them];

    uint64_t checkers = 0;
    uint64_t pinned = 0;
    uint64_t pin_ray[64];
    if (have_king) {
        checkers = (PAWN_ATT[pawn_color][ksq] & e_pawns) |
                   (KNIGHT_ATT[ksq] & e_knights) |
                   (bishop_att(ksq, occ) & e_bq) |
                   (rook_att(ksq, occ) & e_rq);
        uint64_t pinners = (rook_att(ksq, 0) & e_rq) | (bishop_att(ksq, 0) & e_bq);
        while (pinners) {
            const int psq = __builtin_ctzll(pinners);
            pinners &= pinners - 1;
            const uint64_t between = BETWEEN[ksq][psq];
            const uint64_t blockers = between & occ;
            if (blockers && !(blockers & (blockers - 1)) && (blockers & own)) {
                pinned |= blockers;
                pin_ray[__builtin_ctzll(blockers)] = between | (1ULL << psq);
            }
        }
    }
    const bool checked = checkers != 0;
    const bool double_check = (checkers & (checkers - 1)) != 0;
    uint64_t check_mask = ~0ULL;
    if (checked && !double_check) {
        check_mask = BETWEEN[ksq][__builtin_ctzll(checkers)] | checkers;
    }
    const uint64_t target_mask = (captures_only ? enemy : ~own);

    MoveList list;

    if (!double_check) {
        const int fwd = is_white ? 8 : -8;
        const int start_rank = is_white ? 1 : 6;
        const uint64_t promo_rank = is_white ? 0xFF00000000000000ULL : 0xFFULL;
        const uint64_t ep_bit_global = Board.EN_PASANT != -1 ? (1ULL << Board.EN_PASANT) : 0;
        uint64_t pawns = Board.bitboard[WP + us];
        while (pawns) {
            const int from = __builtin_ctzll(pawns);
            pawns &= pawns - 1;
            uint64_t pushes = 0;
            const int to1 = from + fwd;
            if (to1 >= 0 && to1 < 64 && !(occ & (1ULL << to1))) {
                pushes |= 1ULL << to1;
                if ((from >> 3) == start_rank && !(occ & (1ULL << (to1 + fwd))))
                    pushes |= 1ULL << (to1 + fwd);
            }
            const uint64_t attacks_from = PAWN_ATT[pawn_color][from];
            const uint64_t caps = attacks_from & enemy;
            const uint64_t ep = attacks_from & ep_bit_global;
            uint64_t normal = pushes | caps;
            if (captures_only) normal &= (caps | (pushes & promo_rank));
            normal &= check_mask;
            if ((pinned >> from) & 1) {
                normal &= pin_ray[from];
            }
            uint64_t cand = normal | ep;
            while (cand) {
                const int to = __builtin_ctzll(cand);
                cand &= cand - 1;
                const uint64_t bit = 1ULL << to;
                const bool promotion = (bit & promo_rank) != 0;
                if (ep & bit) {
                    if (!is_legal(from, to, is_white, -1, false)) continue;
                }
                if (promotion) {
                    for (int p = 0; p < 4; ++p) list.push_back(Move(from, to, promos[p]));
                } else {
                    list.push_back(Move(from, to, -1));
                }
            }
        }
        uint64_t knights = Board.bitboard[WN + us] & ~pinned;
        while (knights) {
            const int from = __builtin_ctzll(knights);
            knights &= knights - 1;
            uint64_t t = KNIGHT_ATT[from] & target_mask & check_mask;
            while (t) {
                const int to = __builtin_ctzll(t);
                t &= t - 1;
                list.push_back(Move(from, to, -1));
            }
        }
        uint64_t bishops = Board.bitboard[WB + us];
        while (bishops) {
            const int from = __builtin_ctzll(bishops);
            bishops &= bishops - 1;
            uint64_t t = bishop_att(from, occ) & target_mask & check_mask;
            if ((pinned >> from) & 1) t &= pin_ray[from];
            while (t) {
                const int to = __builtin_ctzll(t);
                t &= t - 1;
                list.push_back(Move(from, to, -1));
            }
        }
        uint64_t rooks = Board.bitboard[WR + us];
        while (rooks) {
            const int from = __builtin_ctzll(rooks);
            rooks &= rooks - 1;
            uint64_t t = rook_att(from, occ) & target_mask & check_mask;
            if ((pinned >> from) & 1) t &= pin_ray[from];
            while (t) {
                const int to = __builtin_ctzll(t);
                t &= t - 1;
                list.push_back(Move(from, to, -1));
            }
        }
        uint64_t queens = Board.bitboard[WQ + us];
        while (queens) {
            const int from = __builtin_ctzll(queens);
            queens &= queens - 1;
            uint64_t t = (rook_att(from, occ) | bishop_att(from, occ)) & target_mask & check_mask;
            if ((pinned >> from) & 1) t &= pin_ray[from];
            while (t) {
                const int to = __builtin_ctzll(t);
                t &= t - 1;
                list.push_back(Move(from, to, -1));
            }
        }
    }
    if (have_king) {
        uint64_t t = captures_only ? (KING_ATT[ksq] & enemy)
                                   : pseudomove_king(ksq, is_white);
        t &= target_mask;
        const uint64_t occ_without_king = occ & ~king_bb;
        while (t) {
            const int to = __builtin_ctzll(t);
            t &= t - 1;
            if (std::abs(to - ksq) == 2) {
                // castling: keep the exhaustive legality test (rare)
                if (!is_legal(ksq, to, is_white, -1, false)) continue;
            } else if (is_attacked_occ(to, !is_white, occ_without_king)) {
                continue;
            }
            list.push_back(Move(ksq, to, -1));
        }
    }
    return list;
}

std::vector<Move> genrate_all_legal(bool is_white) {
    const MoveList moves = generate_moves(is_white, false);
    std::vector<Move> result;
    result.reserve(moves.size());
    for (size_t i = 0; i < moves.size(); ++i) result.push_back(moves[i]);
    return result;
}

std::vector<Move> genrate_all_captures(bool is_white){
    const MoveList moves = generate_moves(is_white, true);
    std::vector<Move> result;
    result.reserve(moves.size());
    for (size_t i = 0; i < moves.size(); ++i) result.push_back(moves[i]);
    return result;
}

MoveList genrate_all_legal_list(bool is_white) {
    return generate_moves(is_white, false);
}

MoveList genrate_all_captures_list(bool is_white) {
    return generate_moves(is_white, true);
}

long long perft(int depth) {
    if (depth == 0) {
        return 1;
    }
    long long nodes = 0;
    MoveList moves = genrate_all_legal_list(Board.WHITES_MOVE);
    for (size_t i = 0; i < moves.size(); ++i) {
        const Move m = moves[i];
        make_move(m.from_idx(), m.to_idx(), Board.WHITES_MOVE, m.promotion(), false);
#ifndef NDEBUG
        verify_hash("perft make");
#endif
        nodes += perft(depth - 1);
        undo_move();
#ifndef NDEBUG
        verify_hash("perft undo");
#endif
    }
    return nodes;
}

// void debug_move_generation(bool is_white) {
//     int king_piece = is_white ? WK : BK;

//     uint64_t king_board = Board.bitboard[king_piece];
//     uint64_t enemy_attacks = attacks(!is_white);
//     bool checked = bool(king_board & enemy_attacks);

//     std::map<int, uint64_t> pinned = get_enemy_bitmask(is_white);

//     std::cout << "\n========== MOVE GENERATION DEBUG ==========" << std::endl;

//     std::cout << "King in check: " << (checked ? "True" : "False") << std::endl;
//     std::cout << "Pinned count: " << pinned.size() << std::endl;

//     std::vector<int> piece_list = is_white ? std::vector<int>{WP, WN, WB, WR, WQ, WK}
//                                             : std::vector<int>{BP, BN, BB, BR, BQ, BK};

//     int pseudo_count = 0;

//     for (int piece : piece_list) {
//         uint64_t board = Board.bitboard[piece];
//         auto generator = MOVE_GENERATORS[piece];

//         while (board) {
//             int fromidx;
//             std::tie(fromidx, board) = pop_lsb(board);
//             uint64_t moves = generator(fromidx, is_white);

//             while (moves) {
//                 int to_idx;
//                 std::tie(to_idx, moves) = pop_lsb(moves);
//                 pseudo_count += 1;
//             }
//         }
//     }

//     std::cout << "Total pseudo-legal moves: " << pseudo_count << std::endl;

//     auto legal = genrate_all_legal(is_white);

//     std::cout << "Total generated legal moves: " << legal.size() << std::endl;
//     std::cout << "===========================================" << std::endl;
// }
