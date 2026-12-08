#include "game_status.h"
#include <set>

//FUNCTIONS
// bool is_in_check(bool is_white) {
//     uint64_t king = is_white ? Board.bitboard[WK] : Board.bitboard[BK];
//     return bool(king & attacks(!is_white))!=0;
// }

bool is_in_check(bool w) {
    uint64_t k = Board.bitboard[w ? WK : BK];
    return k && is_attacked(__builtin_ctzll(k), !w);
}
    
bool has_non_pawn_material()
    {
        if (Board.WHITES_MOVE)
        {
            return (Board.bitboard[WN] |
                    Board.bitboard[WB] |
                    Board.bitboard[WR] |
                    Board.bitboard[WQ]) != 0;
        }   
    return (Board.bitboard[BN] |
            Board.bitboard[BB] |
            Board.bitboard[BR] |
            Board.bitboard[BQ]) != 0;
}

bool is_checkmate(bool is_white) {
    if (!is_in_check(is_white)) {
        return false;
    }
    if (Board.WHITES_MOVE != is_white) {
        return false;
    }
    return genrate_all_legal(is_white).empty();
}
    
bool is_stalemate(bool is_white) {
    if (is_in_check(is_white)) {
        return false;
    }
    if (Board.WHITES_MOVE != is_white) {
        return false; 
    }
    return genrate_all_legal(is_white).empty();
}
    
bool fiftymove() {
    return Board.HALF_MOVECOUNTER >= 100;
}

bool insufficient_material() {
    bool major_pieces = (
        Board.bitboard[WP] > 0 || 
        Board.bitboard[WR] > 0 || 
        Board.bitboard[WQ] > 0 || 
        Board.bitboard[BP] > 0 || 
        Board.bitboard[BR] > 0 || 
        Board.bitboard[BQ] > 0
    );
    if (major_pieces) {
        return false;
    }
    int count = 0;
    int minor_pieces[4] = {WN, WB, BN, BB};
    for (int i : minor_pieces) {
        uint64_t board = Board.bitboard[i];
        while (board) {
            int idx;
            std::tie(idx, board) = pop_lsb(board);
            count += 1;
        }
    }
    if (count < 2) {
        return true;
    }
    
    bool knight_remain = (
        Board.bitboard[WN] > 0 ||
        Board.bitboard[BN] > 0
    );
    if (knight_remain) {
        return false;
    }
    
    std::set<int> bishop_colors;
    uint64_t black_bishop = Board.bitboard[BB];
    uint64_t white_bishop = Board.bitboard[WB];
    while (black_bishop) {
        int idx;
        std::tie(idx, black_bishop) = pop_lsb(black_bishop);
        int color = (idx / 8 + idx % 8) % 2;
        bishop_colors.insert(color); 
    }
    while (white_bishop) {
        int idx;
        std::tie(idx, white_bishop) = pop_lsb(white_bishop);
        int color = (idx / 8 + idx % 8) % 2;
        bishop_colors.insert(color); 
    }

    return bishop_colors.size() == 1;
}

bool threefold_rep() {
    uint64_t current_key = Board.position_hash;
    int count = 0;
    for (const uint64_t key : Board.POSITION_HISTORY) {
        if (key == current_key) {
            count++;
        }
    }
    return count >= 3;
}

bool is_draw() {
    return (insufficient_material() || threefold_rep() || fiftymove());
}
    
std::string get_game_status(bool is_white) {
    if (Board.WHITES_MOVE != is_white) {
        return "false"; 
    }
    bool checked = is_in_check(is_white);
    std::vector<Move> moves = genrate_all_legal(is_white);
    if (moves.empty()) {
        return checked ? "checkmate" : "stalemate";
    }
    if (is_draw()) {
        return "draw";
    }
    return checked ? "checked" : "normal";
}
