#ifndef SEARCH_H
#define SEARCH_H

#include "move_execution.h"
#include "transposition.h"
#include "nnue.h"
#include "board.h"
#include "game_status.h"
#include "constants.h"
#include <utility>
#include <atomic>

const int INF_SCORE = 1000000000;
constexpr int SE_MIN_DEPTH_DEFAULT = 8;
constexpr int SE_BETA_MARGIN_DEFAULT = 30;
constexpr int SE_DOUBLE_MARGIN_DEFAULT = 60;
constexpr int SE_DOUBLE_LIMIT_DEFAULT = 2;

struct SearchOptions {
    bool use_null_move = true;
    bool use_lmr = true;
    bool use_futility_pruning = true;
    bool use_late_move_pruning = true;
    bool use_aspiration = true;
    int lmr_scale_percent = 98;
    int null_move_reduction = 1;
    int futility_margin = 118;
    int late_move_futility_margin = 98;
    int aspiration_window = 70;
    int aspiration_depth = 2;
    int null_move_margin = 200;
    int delta_base_margin = 200;
    int delta_piece_margin = 900;
    int hash_mb = 64;
    int threads = 4;
    bool thread_voting = false;
    bool use_singular_extensions = true;
    int se_min_depth = SE_MIN_DEPTH_DEFAULT;
    int se_beta_margin = SE_BETA_MARGIN_DEFAULT;
    int se_double_margin = SE_DOUBLE_MARGIN_DEFAULT;
    int se_double_limit = SE_DOUBLE_LIMIT_DEFAULT;
};

extern SearchOptions SEARCH_OPTIONS;
extern std::atomic<bool> STOP_SEARCH;
extern std::atomic<bool> PONDERING;
extern std::atomic<long long> SEARCH_HELPER_NODE_COUNT;
extern thread_local bool SEARCH_HELPER;
extern thread_local int SEARCH_THREAD_ID;
extern thread_local long long node;
void request_stop_search();
void reset_stop_search();
// Call before launching a search (or after joining one, with false).
void start_search_clock_state(bool ponder);
// The opponent played the expected move: the clock starts now.
void ponderhit();
// Second PV move of this thread's search, if the PV starts with `best`.
Move get_ponder_move(const Move& best);
void set_search_node_limit(long long lim);

void initialize_LMR();
int negamax(int depth, int alpha = -INF_SCORE, int beta = INF_SCORE, int ply = 0,
            bool allow_null = true, int extensions = 0);
int move_ordering(const Move& move);
void clear_search_heuristics();

// time_limit_ms: hard deadline (search aborts mid-iteration).
// soft_time_ms : checked only between iterations by the main thread; the
//                search stops early when it has used its (stability-adjusted)
//                share. Pass -1 to disable.
std::pair<Move, int> find_best_move(
    int depth = 15, int time_limit_ms = -1, bool advance_tt_generation = true,
    int soft_time_ms = -1);
long long get_search_node_count();
int get_search_completed_depth();

#endif