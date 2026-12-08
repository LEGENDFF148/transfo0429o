#ifndef BOARD_H
#define BOARD_H
#include "constants.h"
#include <tuple>
#include <cstring>
#if defined(__cpp_constinit) && __cpp_constinit >= 201907L
#define BOARD_CONSTINIT constinit
#else
#define BOARD_CONSTINIT
#endif
template <typename T, size_t N>
struct FixedStack {
    T data_[N]{};
    uint32_t size_ = 0;

    constexpr FixedStack() = default;

    void push_back(const T& value) {
        if (size_ == N) {
            std::memmove(static_cast<void*>(data_), static_cast<const void*>(data_ + N / 2),
                         (N - N / 2) * sizeof(T));
            size_ = static_cast<uint32_t>(N - N / 2);
        }
        data_[size_++] = value;
    }
    void pop_back() { --size_; }
    T& back() { return data_[size_ - 1]; }
    const T& back() const { return data_[size_ - 1]; }
    bool empty() const { return size_ == 0; }
    size_t size() const { return size_; }
    void clear() { size_ = 0; }
    void reserve(size_t) {}
    T& operator[](size_t i) { return data_[i]; }
    const T& operator[](size_t i) const { return data_[i]; }
    T* begin() { return data_; }
    T* end() { return data_ + size_; }
    const T* begin() const { return data_; }
    const T* end() const { return data_ + size_; }
};

struct MoveState {
    uint64_t prev_white_occupancy;
    uint64_t prev_black_occupancy;
    uint64_t prv_hash;
    int32_t prev_eval_mg;
    int32_t prev_eval_eg;
    int32_t full_move;
    Move move;
    int16_t half_move;
    int16_t prev_eval_phase;
    int8_t piece;
    int8_t captured;
    int8_t captured_idx;
    int8_t E_idx;
    uint8_t pcr;
    bool pturn;
    bool isEP;
    bool is_promotion;
    bool is_castling;
};

struct NullMovestate {
    bool whites_move;
    int en_passant;
    uint64_t prv_hash;
    int half_move;
};
class board {
public:
    std::array<uint64_t, 12> bitboard{};
    uint64_t WHITE_OCCUPANCY = 0;
    uint64_t BLACK_OCCUPANCY = 0;
    uint64_t TOTAL_OCCUPANCY = 0;

    bool WHITES_MOVE = true;
    int eval_mg = 0;
    int eval_eg = 0;
    int eval_phase = 0;
    bool eval_initialized = false;
    bool nnue_synced = false;
    uint8_t CASTLING_RIGHTS = 0x0F;
    int8_t mailbox[64]{};
    uint64_t position_hash = 0;
    int EN_PASANT = -1;
    int HALF_MOVECOUNTER = 0;
    int FULL_MOVECOUNTER = 1;

    FixedStack<MoveState, 1024> MOVE_HISTORY;
    FixedStack<uint64_t, 2048> POSITION_HISTORY;

    constexpr board()
        : bitboard{{0x000000000000FF00ULL, 0x0000000000000042ULL, 0x0000000000000024ULL,
                    0x0000000000000081ULL, 0x0000000000000008ULL, 0x0000000000000010ULL,
                    0x00FF000000000000ULL, 0x4200000000000000ULL, 0x2400000000000000ULL,
                    0x8100000000000000ULL, 0x0800000000000000ULL, 0x1000000000000000ULL}},
          WHITE_OCCUPANCY(0x000000000000FFFFULL),
          BLACK_OCCUPANCY(0xFFFF000000000000ULL),
          TOTAL_OCCUPANCY(0xFFFF00000000FFFFULL) {
        for (int sq = 0; sq < 64; ++sq) {
            mailbox[sq] = -1;
            for (int piece = 0; piece < 12; ++piece) {
                if (bitboard[piece] & (1ULL << sq)) {
                    mailbox[sq] = static_cast<int8_t>(piece);
                    break;
                }
            }
        }
    }
};

extern BOARD_CONSTINIT thread_local board Board;
constexpr uint64_t MASK_64 = 0xFFFFFFFFFFFFFFFFULL;

void help_debug();
void print_board(uint64_t bb);
int sq_to_idx(const std::string& sq);
std::string idx_to_sq(int idx);
uint64_t get_bit(uint64_t board, int idx);
uint64_t set_bit(uint64_t board, const std::string& sq);
uint64_t clear_bit(uint64_t board, const std::string& sq);
std::pair<int, uint64_t> pop_lsb(uint64_t board);
int get_piece_at_sq(int idx);
uint64_t get_position_key();
void board_update_occupancyv2(int from_idx, int to_idx, int piece, int captured = -1, int c_idx = -1,int from_r=-1,int to_r = -1);
void update_occupancy();
int get_castle_idx();
void initialize_zobrist();
uint64_t calculate_hash();
#endif
