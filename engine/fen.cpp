#include "fen.h"
#include "nnue.h"
#include <cctype>
#include <algorithm>
#include <stdexcept>

void load_fen(const std::string& fen) {
    Board.bitboard.fill(0);
    Board.CASTLING_RIGHTS = 0;
    std::fill(std::begin(Board.mailbox), std::end(Board.mailbox), -1);
    size_t x = 0;
    for (int i = 7; i >= 0; --i) {
        int file = 0;
        while (x < fen.size() && fen[x] != '/' && fen[x] != ' ') {
            if (isdigit(fen[x])) {
                file += fen[x] - '0';
            } else {
                auto it = std::find(PIECE_NAMES.begin(), PIECE_NAMES.end(), std::string(1, fen[x]));
                if (it != PIECE_NAMES.end()) {
                    int piece_idx = std::distance(PIECE_NAMES.begin(), it);
                    const int sq = i * 8 + file;
                    Board.bitboard[piece_idx] |= (1ULL << sq);
                    Board.mailbox[sq] = static_cast<int8_t>(piece_idx);
                }
                file += 1;
            }
            x += 1;
            if (!(file <= 8)) {
                throw std::invalid_argument("Invalid fen");
            }
        }
        if (i != 0) {
            x = x + 1;
        }
    }
    x += 1;
    Board.WHITES_MOVE = (x < fen.size() && fen[x] == 'w') ? true : false;
    x += 2;
    
    std::string castling = "KQkq";
    while (x < fen.size() && fen[x] != ' ') {
        size_t c_idx = castling.find(fen[x]);
        if (c_idx != std::string::npos) {
            Board.CASTLING_RIGHTS |= (1U << c_idx);
        } else if (fen[x] == '-') {
            x += 1;
            break;
        }
        x += 1;
    }
    
    x += 1;
    if (x < fen.size() && fen[x] != '-') {
        if (x + 1 < fen.size()) {
            const std::string ep_sq = fen.substr(x, 2);
            const int ep_idx = sq_to_idx(ep_sq);
            const bool enemy_pawn = Board.WHITES_MOVE
                ? (ep_idx >= 40 && ep_idx < 48 &&
                   (Board.bitboard[BP] & (1ULL << (ep_idx - 8))))
                : (ep_idx >= 16 && ep_idx < 24 &&
                   (Board.bitboard[WP] & (1ULL << (ep_idx + 8))));
            Board.EN_PASANT = enemy_pawn ? ep_idx : -1;
        } else {
            Board.EN_PASANT = -1;
        }
        x += 2;
    } else {
        Board.EN_PASANT = -1;
        x += 1;
    }
    x += 1;
    std::string half = "";
    while (x < fen.size() && isdigit(fen[x])) {
        half += fen[x];
        x += 1;
    }
    Board.HALF_MOVECOUNTER = (half == "") ? 0 : std::stoi(half);
    x += 1;
    std::string full = "";
    while (x < fen.size() && isdigit(fen[x])) {
        full += fen[x];
        x += 1;
    }
    Board.FULL_MOVECOUNTER = (full == "") ? 1 : std::stoi(full);
    
    Board.MOVE_HISTORY.clear();
    Board.POSITION_HISTORY.clear();
    Board.position_hash=calculate_hash();
    update_occupancy();
    Board.POSITION_HISTORY.push_back(get_position_key());
}

std::string genrate_fen() {
    std::vector<std::string> PIECE_MAP = {"P", "N", "B", "R", "Q", "K", "p", "n", "b", "r", "q", "k"};
    std::string castling = "KQkq";
    std::string result = "";
    for (int rank = 7; rank >= 0; --rank) {
        int n = 0;
        for (int file = 0; file < 8; ++file) {
            int idx = rank * 8 + file;
            int piece = get_piece_at_sq(idx);
            if (piece == -1) {
                n += 1;
            } else {
                if (n != 0) {
                    result += std::to_string(n);
                    result += PIECE_MAP[piece];
                    n = 0;
                } else {
                    result += PIECE_MAP[piece];
                }
            }
        }
        result += (n != 0) ? std::to_string(n) : "";
        result += (rank != 0) ? "/" : "";
    }
    result += " ";
    result += Board.WHITES_MOVE ? "w " : "b ";
    
    int castle_options = 0;
    for (int i = 0; i < 4; ++i) {
        if (Board.CASTLING_RIGHTS & (1U << i)) {
            result += castling[i];
            castle_options = 1;
        }
    }
    if (castle_options == 0) {
        result += "-";
    }
    
    result += " ";
    result += (Board.EN_PASANT == -1) ? "-" : idx_to_sq(Board.EN_PASANT);
    result += " ";
    result += std::to_string(Board.HALF_MOVECOUNTER);
    result += " ";
    result += std::to_string(Board.FULL_MOVECOUNTER);
    
    return result;
}
