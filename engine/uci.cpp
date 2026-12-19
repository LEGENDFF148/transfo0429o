#include "uci.h"
#include <algorithm>
#include <climits>
#include <atomic>
#include <chrono>
#include <new>
#include <fstream>
#include <thread>
#include "nnue.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <thread>
#endif

namespace {
#ifdef _WIN32
HANDLE search_thread = nullptr;
#else
std::thread search_thread;
#endif
std::atomic<bool> search_thread_running{false};
int move_overhead_ms = 30;

struct SearchThreadArgs {
    int depth;
    int time_limit_ms;
    int soft_time_ms;
    long long node_limit;
    int threads;
    board root_board;
    bool infinite;
};

std::string move_to_uci(const Move& move) {
    std::string text = idx_to_sq(move.from_idx()) + idx_to_sq(move.to_idx());
    const int promotion = move.promotion();
    if (promotion == WQ || promotion == BQ) text += 'q';
    else if (promotion == WR || promotion == BR) text += 'r';
    else if (promotion == WB || promotion == BB) text += 'b';
    else if (promotion == WN || promotion == BN) text += 'n';
    return text;
}

// The reply to ponder on: from the PV, else from the hash table.
// Only a legal move is returned.
Move find_ponder_move(const Move& best) {
    const Move from_pv = get_ponder_move(best);
    make_move(best.from_idx(), best.to_idx(), Board.WHITES_MOVE, best.promotion(), false);
    MoveList replies = genrate_all_legal_list(Board.WHITES_MOVE);
    auto is_legal = [&](const Move& move) {
        for (size_t i = 0; i < replies.size(); ++i)
            if (replies[i] == move) return true;
        return false;
    };
    Move reply(-1, -1, -1);
    TTEntry entry;
    if (from_pv.is_valid() && is_legal(from_pv)) {
        reply = from_pv;
    } else if (probe(get_key(), entry)) {
        const Move from_tt = entry.best_move();
        if (from_tt.is_valid() && is_legal(from_tt)) reply = from_tt;
    }
    undo_move();
    return reply;
}

void perform_search(const SearchThreadArgs& args) {
    const auto smp_start = std::chrono::steady_clock::now();
    const board& root_board = args.root_board;
    Board = root_board;
    new_tt_generation();
    SEARCH_HELPER_NODE_COUNT.store(0);
    set_search_node_limit(args.node_limit);
    std::vector<Move> helper_moves(args.threads);
    std::vector<int> helper_scores(args.threads, 0);
    std::vector<int> helper_depths(args.threads, 0);
    std::vector<std::thread> helpers;
    for (int i = 0; i < args.threads; ++i) helper_moves[i] = Move(-1,-1,-1);

    if (args.threads > 1) {
        for (int thread_id = 1; thread_id < args.threads; ++thread_id) {
            helpers.emplace_back([&, thread_id]() {
                SEARCH_HELPER = true;
                SEARCH_THREAD_ID = thread_id;
                Board = root_board;
                const auto result = find_best_move(
                    args.depth, args.time_limit_ms, false, -1);
                helper_moves[thread_id] = result.first;
                helper_scores[thread_id] = result.second;
                helper_depths[thread_id] = get_search_completed_depth();
                const long long count = get_search_node_count();
                SEARCH_HELPER_NODE_COUNT.fetch_add(count);
            });
        }
    }

    SEARCH_HELPER = false;
    auto result = find_best_move(args.depth, args.time_limit_ms, false, args.soft_time_ms);
    Move best_move = result.first;
    helper_moves[0] = best_move;
    helper_scores[0] = result.second;
    helper_depths[0] = get_search_completed_depth();
    // UCI: no bestmove while pondering or in "go infinite", even if the search
    // has finished. This must stay before the stop/reset of the helpers below.
    while ((args.infinite || PONDERING.load(std::memory_order_acquire)) &&
           !STOP_SEARCH.load(std::memory_order_relaxed)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (!helpers.empty()) request_stop_search();
    for (auto& helper : helpers) helper.join();
    if (!helpers.empty()) reset_stop_search();
    set_search_node_limit(-1);

    if (SEARCH_OPTIONS.thread_voting && args.threads > 1) {
        int min_score = INT_MAX;
        for (int i = 0; i < args.threads; ++i) {
            if (helper_moves[i].is_valid() && helper_depths[i] > 0)
                min_score = std::min(min_score, helper_scores[i]);
        }
        if (min_score != INT_MAX) {
            Move vote_moves[MoveList::CAPACITY];
            long long votes[MoveList::CAPACITY];
            int vote_count = 0;
            int mate_thread = -1;
            for (int i = 0; i < args.threads; ++i) {
                if (!helper_moves[i].is_valid() || helper_depths[i] <= 0) continue;
                if (helper_scores[i] > MATE_SCORE - 1000 &&
                    (mate_thread < 0 || helper_scores[i] > helper_scores[mate_thread]))
                    mate_thread = i;
                const long long weight =
                    static_cast<long long>(helper_scores[i] - min_score + 14) * helper_depths[i];
                int found = -1;
                for (int v = 0; v < vote_count; ++v) {
                    if (vote_moves[v] == helper_moves[i]) { found = v; break; }
                }
                if (found >= 0) votes[found] += weight;
                else if (vote_count < static_cast<int>(MoveList::CAPACITY)) {
                    vote_moves[vote_count] = helper_moves[i];
                    votes[vote_count] = weight;
                    ++vote_count;
                }
            }
            if (mate_thread >= 0) {
                best_move = helper_moves[mate_thread];
            } else if (vote_count > 0) {
                int winning = 0;
                for (int v = 1; v < vote_count; ++v)
                    if (votes[v] > votes[winning]) winning = v;
                best_move = vote_moves[winning];
            }
        }
    }
    if (args.threads > 1) {
        long long total_nodes = get_search_node_count() +
                                SEARCH_HELPER_NODE_COUNT.load();
        const auto end = std::chrono::steady_clock::now();
        const double milliseconds =
            std::chrono::duration<double, std::milli>(end - smp_start).count();
        const long long nps = milliseconds > 0.0
            ? static_cast<long long>(total_nodes * 1000.0 / milliseconds)
            : 0;
        std::cout << "info nodes " << total_nodes << " nps " << nps << std::endl;
    }
    if (!best_move.is_valid()) {
        std::cout << "bestmove 0000" << std::endl;
    } else {
        std::cout << "bestmove " << move_to_uci(best_move);
        const Move reply = find_ponder_move(best_move);
        if (reply.is_valid()) std::cout << " ponder " << move_to_uci(reply);
        std::cout << std::endl;
    }
    search_thread_running.store(false);
}

#ifdef _WIN32
DWORD WINAPI run_search_thread(LPVOID data) {
    SearchThreadArgs* args = static_cast<SearchThreadArgs*>(data);
    perform_search(*args);
    delete args;
    return 0;
}

bool search_thread_joinable() {
    return search_thread != nullptr;
}

void join_search_thread() {
    if (search_thread != nullptr) {
        WaitForSingleObject(search_thread, INFINITE);
        CloseHandle(search_thread);
        search_thread = nullptr;
    }
}

bool start_search_thread(const SearchThreadArgs& args) {
    SearchThreadArgs* thread_args = new (std::nothrow) SearchThreadArgs(args);
    if (!thread_args) return false;
    search_thread = CreateThread(nullptr, 0, run_search_thread, thread_args, 0, nullptr);
    if (!search_thread) {
        delete thread_args;
        return false;
    }
    return true;
}
#else
bool search_thread_joinable() {
    return search_thread.joinable();
}

void join_search_thread() {
    if (search_thread.joinable()) search_thread.join();
}

bool start_search_thread(const SearchThreadArgs& args) {
    search_thread = std::thread(perform_search, args);
    return true;
}
#endif

void stop_and_join_search() {
    if (search_thread_joinable()) {
        request_stop_search();
        join_search_thread();
    }
    start_search_clock_state(false);
}

long long read_go_value(std::istringstream& input) {
    std::string text;
    long long value;
    char extra;
    if (!(input >> text)) return -1;
    std::istringstream value_stream(text);
    if (!(value_stream >> value) || (value_stream >> extra)) return -1;
    return value;
}

int bounded_time_budget(long long milliseconds) {
    return static_cast<int>(std::min<long long>(
        INT_MAX, std::max(1LL, milliseconds)));
}

std::pair<int, int> calculate_time_limits_ms(
    bool white_to_move,
    long long white_time,
    long long black_time,
    long long white_increment,
    long long black_increment,
    long long moves_to_go
) {
    const long long remaining = white_to_move ? white_time : black_time;
    const long long increment = white_to_move ? white_increment : black_increment;
    if (remaining < 0) return {-1, -1};

    const long long avail = std::max(1LL, remaining - move_overhead_ms);
    const long long inc = std::max(0LL, increment);
    long long budget;
    if (moves_to_go > 0) {
        budget = avail / moves_to_go + inc * 3 / 4;
        if (moves_to_go == 1) budget = avail;
    } else {
        budget = avail / 25 + inc * 3 / 4;
    }
    budget = std::clamp(budget, 1LL, avail);

    const long long hard_cap = std::max(1LL, avail * 9 / 10);
    const long long soft_cap = (moves_to_go == 1) ? hard_cap : std::max(1LL, avail * 3 / 4);
    const int hard_ms = bounded_time_budget(std::min(hard_cap, std::max(1LL, budget * 5 / 2)));
    const long long raw_soft = (moves_to_go == 1) ? (budget * 7 / 10) : (budget / 2);
    int soft_ms = bounded_time_budget(std::min(soft_cap, std::max(1LL, raw_soft)));
    if (soft_ms > hard_ms) soft_ms = hard_ms;
    return {soft_ms, hard_ms};
}

bool parse_option_value(const std::string& text, int& value) {
    std::istringstream input(text);
    char extra;
    return (input >> value) && !(input >> extra);
}

void print_uci_options() {
    std::cout << "option name UseNNUE type check default true" << std::endl;
    std::cout << "option name EvalFile type string default "
              << NNUE_EVAL_FILE << std::endl;
    std::cout << "option name Hash type spin default " << SEARCH_OPTIONS.hash_mb << " min 1 max 4096" << std::endl;
    std::cout << "option name Threads type spin default " << SEARCH_OPTIONS.threads
              << " min 1 max 64" << std::endl;
    std::cout << "option name ThreadVoting type check default "
              << (SEARCH_OPTIONS.thread_voting ? "true" : "false") << std::endl;
    std::cout << "option name Move Overhead type spin default " << move_overhead_ms
              << " min 0 max 5000" << std::endl;
    std::cout << "option name Clear Hash type button" << std::endl;
    std::cout << "option name Ponder type check default false" << std::endl;
    std::cout << "option name UseNullMove type check default " << (SEARCH_OPTIONS.use_null_move ? "true" : "false") << std::endl;
    std::cout << "option name UseLMR type check default " << (SEARCH_OPTIONS.use_lmr ? "true" : "false") << std::endl;
    std::cout << "option name UseFutilityPruning type check default " << (SEARCH_OPTIONS.use_futility_pruning ? "true" : "false") << std::endl;
    std::cout << "option name UseLateMovePruning type check default " << (SEARCH_OPTIONS.use_late_move_pruning ? "true" : "false") << std::endl;
    std::cout << "option name UseAspiration type check default " << (SEARCH_OPTIONS.use_aspiration ? "true" : "false") << std::endl;
    std::cout << "option name LMRScale type spin default " << SEARCH_OPTIONS.lmr_scale_percent << " min 25 max 300" << std::endl;
    std::cout << "option name NullMoveReduction type spin default " << SEARCH_OPTIONS.null_move_reduction << " min 1 max 5" << std::endl;
    std::cout << "option name FutilityMargin type spin default " << SEARCH_OPTIONS.futility_margin << " min 0 max 500" << std::endl;
    std::cout << "option name LateMoveFutilityMargin type spin default " << SEARCH_OPTIONS.late_move_futility_margin << " min 0 max 500" << std::endl;
    std::cout << "option name AspirationWindow type spin default " << SEARCH_OPTIONS.aspiration_window << " min 10 max 500" << std::endl;
    std::cout << "option name AspirationDepth type spin default " << SEARCH_OPTIONS.aspiration_depth << " min 2 max 10" << std::endl;
    std::cout << "option name NullMoveMargin type spin default " << SEARCH_OPTIONS.null_move_margin
              << " min 0 max 500" << std::endl;
    std::cout << "option name DeltaBaseMargin type spin default " << SEARCH_OPTIONS.delta_base_margin
              << " min 0 max 500" << std::endl;
    std::cout << "option name DeltaPieceMargin type spin default " << SEARCH_OPTIONS.delta_piece_margin
              << " min 0 max 2000" << std::endl;
    std::cout << "option name UseSingularExt type check default "
              << (SEARCH_OPTIONS.use_singular_extensions ? "true" : "false") << std::endl;
    std::cout << "option name SEMinDepth type spin default " << SEARCH_OPTIONS.se_min_depth
              << " min 1 max 20" << std::endl;
    std::cout << "option name SEBetaMargin type spin default " << SEARCH_OPTIONS.se_beta_margin
              << " min 0 max 200" << std::endl;
    std::cout << "option name SEDoubleMargin type spin default " << SEARCH_OPTIONS.se_double_margin
              << " min 0 max 300" << std::endl;
    std::cout << "option name SEDoubleLimit type spin default " << SEARCH_OPTIONS.se_double_limit
              << " min 0 max 5" << std::endl;
}

void handle_setoption(const std::string& command) {
    const size_t name_pos = command.find("name ");
    if (command.compare(0, 9, "setoption") != 0 || name_pos == std::string::npos) {
        std::cout << "info string invalid setoption syntax" << std::endl;
        return;
    }
    const size_t value_pos = command.find(" value ", name_pos + 5);
    std::string name;
    std::string value;
    if (value_pos == std::string::npos) {
        name = command.substr(name_pos + 5);
        while (!name.empty() && (name.back() == ' ' || name.back() == '\r')) name.pop_back();
    } else {
        name = command.substr(name_pos + 5, value_pos - (name_pos + 5));
        value = command.substr(value_pos + 7);
    }
    if (name == "Clear Hash") {
        clear();
        return;
    }
    if (name == "Hash") {
        int parsed;
        if (!parse_option_value(value, parsed) || parsed < 1 || parsed > 4096) {
            std::cout << "info string value out of range for Hash" << std::endl;
            return;
        }
        SEARCH_OPTIONS.hash_mb = parsed;
        resize_tt(static_cast<size_t>(parsed));
        return;
    }
    if (name == "Ponder") {
        // Nothing to store: the GUI decides when to send "go ponder".
        return;
    }
    if (name == "UseNNUE") {
        if (value != "true" && value != "false") {
            std::cout << "info string invalid boolean value for UseNNUE" << std::endl;
            return;
        }
        NNUE_USE = value == "true";
        if (!NNUE_USE) Board.eval_initialized = false;
        return;
    }
    if (name == "EvalFile") {
        if (value.size() >= sizeof(NNUE_EVAL_FILE)) {
            std::cout << "info string EvalFile path too long" << std::endl;
            return;
        }
        if (!nnue_load(value.c_str())) {
            std::cout << "info string failed to load EvalFile; keeping the current network"
                      << std::endl;
        }
        return;
    }

    if (name == "UseNullMove" || name == "UseLMR" ||
        name == "UseFutilityPruning" || name == "UseLateMovePruning" ||
        name == "UseAspiration" || name == "ThreadVoting" ||
        name == "UseSingularExt") {
        if (value != "true" && value != "false") {
            std::cout << "info string invalid boolean value for " << name << std::endl;
            return;
        }
        const bool enabled = value == "true";
        if (name == "UseNullMove") SEARCH_OPTIONS.use_null_move = enabled;
        else if (name == "UseLMR") SEARCH_OPTIONS.use_lmr = enabled;
        else if (name == "UseFutilityPruning") SEARCH_OPTIONS.use_futility_pruning = enabled;
        else if (name == "UseLateMovePruning") SEARCH_OPTIONS.use_late_move_pruning = enabled;
        else if (name == "UseAspiration") SEARCH_OPTIONS.use_aspiration = enabled;
        else if (name == "ThreadVoting") SEARCH_OPTIONS.thread_voting = enabled;
        else SEARCH_OPTIONS.use_singular_extensions = enabled;
        return;
    }

    int parsed;
    if (!parse_option_value(value, parsed)) {
        std::cout << "info string invalid integer value for " << name << std::endl;
        return;
    }
    int minimum = 0;
    int maximum = 0;
    int* option = nullptr;
    if (name == "LMRScale") {
        option = &SEARCH_OPTIONS.lmr_scale_percent; minimum = 25; maximum = 300;
    } else if (name == "Threads") {
        option = &SEARCH_OPTIONS.threads; minimum = 1; maximum = 64;
    } else if (name == "Move Overhead") {
        option = &move_overhead_ms; minimum = 0; maximum = 5000;
    } else if (name == "NullMoveReduction") {
        option = &SEARCH_OPTIONS.null_move_reduction; minimum = 1; maximum = 5;
    } else if (name == "FutilityMargin") {
        option = &SEARCH_OPTIONS.futility_margin; maximum = 500;
    } else if (name == "LateMoveFutilityMargin") {
        option = &SEARCH_OPTIONS.late_move_futility_margin; maximum = 500;
    } else if (name == "AspirationWindow") {
        option = &SEARCH_OPTIONS.aspiration_window; minimum = 10; maximum = 500;
    } else if (name == "AspirationDepth") {
        option = &SEARCH_OPTIONS.aspiration_depth; minimum = 2; maximum = 10;
    } else if (name == "NullMoveMargin") {
        option = &SEARCH_OPTIONS.null_move_margin; minimum = 0; maximum = 500;
    } else if (name == "DeltaBaseMargin") {
        option = &SEARCH_OPTIONS.delta_base_margin; minimum = 0; maximum = 500;
    } else if (name == "DeltaPieceMargin") {
        option = &SEARCH_OPTIONS.delta_piece_margin; minimum = 0; maximum = 2000;
    } else if (name == "SEMinDepth") {
        option = &SEARCH_OPTIONS.se_min_depth; minimum = 1; maximum = 20;
    } else if (name == "SEBetaMargin") {
        option = &SEARCH_OPTIONS.se_beta_margin; minimum = 0; maximum = 200;
    } else if (name == "SEDoubleMargin") {
        option = &SEARCH_OPTIONS.se_double_margin; minimum = 0; maximum = 300;
    } else if (name == "SEDoubleLimit") {
        option = &SEARCH_OPTIONS.se_double_limit; minimum = 0; maximum = 5;
    }else {
        std::cout << "info string unknown option " << name << std::endl;
        return;
    }
    if (parsed < minimum || parsed > maximum) {
        std::cout << "info string value out of range for " << name << std::endl;
        return;
    }
    *option = parsed;
    if (name == "LMRScale") initialize_LMR();
}

std::string promotion_to_uci(int promotion) {
    switch (promotion) {
    case WQ:
    case BQ: return "q";
    case WR:
    case BR: return "r";
    case WB:
    case BB: return "b";
    case WN:
    case BN: return "n";
    default: return "";
    }
}

}

void uci_loop() {
    std::string command;
    while (std::getline(std::cin, command)) {
        size_t first = command.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) {
            continue;
        }
        size_t last = command.find_last_not_of(" \t\r\n");
        command = command.substr(first, last - first + 1);

        if (command == "uci") {
            std::cout << "id name transfo0429o" << std::endl;
            std::cout << "id author Ranjeet" << std::endl;
            print_uci_options();
            std::cout << "uciok" << std::endl;
        } else if (command == "isready") {
            std::cout << "readyok" << std::endl;
        } else if (command == "ucinewgame") {
            stop_and_join_search();
            handle_newgame();
        } else if (command.compare(0, 9, "setoption") == 0) {
            stop_and_join_search();
            handle_setoption(command);
        } else if (command == "bench" || command.compare(0, 6, "bench ") == 0) {
            stop_and_join_search();
            set_search_node_limit(-1);
            std::istringstream bench_stream(command);
            std::string bench_token;
            int bench_depth = 10;
            bench_stream >> bench_token >> bench_depth;
            bench_depth = std::max(1, bench_depth);
            static const char* bench_fens[] = {
                "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
                "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
                "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
                "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
                "k7/8/8/8/8/8/4Q3/4K3 w - - 0 1",
                "4k3/8/8/8/8/8/8/4K3 w - - 0 1",
                "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1",
                "r1bqkbnr/pppp1ppp/2n5/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq - 2 3",
                "r1bq1rk1/ppp2ppp/2np1n2/4p3/2B1P3/2NP1N2/PPP2PPP/R1BQ1RK1 w - - 4 8",
                "r2q1rk1/pp2bppp/2npbn2/2p1p3/2B1P3/2NP1N1P/PPP2PP1/R1BQ1RK1 w - - 6 10",
                "rnbq1rk1/ppp1bppp/3p1n2/4p3/4P3/2NP1N2/PPP1BPPP/R1BQ1RK1 w - - 8 12",
                "r3r1k1/ppp2ppp/2npbn2/3Np1b1/2B1P3/2PP1N2/PP3PPP/R1BQR1K1 w - - 10 14",
                "2rq1rk1/pp1n1ppp/2n1pb2/3p4/2PP4/2N1PN2/PP2BPPP/R2Q1RK1 w - - 12 16",
                "r1q2rk1/pp1bbppp/2nppn2/8/2BPP3/2N2N2/PP2QPPP/R1B2RK1 w - - 14 18",
                "r4rk1/1bq1bppp/p2ppn2/1p6/2B1P3/2NPBN2/PPQ2PPP/R4RK1 w - - 16 20",
                "5rk1/pp1q1ppp/2n1bn2/3pp3/8/1PP1PN2/PBQ1BPPP/3R1RK1 w - - 18 22",
                "3rr1k1/pp3ppp/2n1bn2/2pqp3/8/PP1PPN2/2N1BPPP/R2QRRK1 w - - 20 24",
                "r2qr1k1/1p3ppp/p1b1bn2/2pp4/8/PP1PPN2/2BNBPPP/R2QR1K1 w - - 22 26",
                "2b2rk1/r4ppp/p1nppn2/1pp1p3/4P3/PPNPBN2/2P1BPPP/R2QR1K1 w - - 24 28",
                "6k1/5ppp/8/8/8/8/5PPP/6K1 w - - 0 1",
                "8/8/8/3k4/8/3P4/4K3/8 w - - 0 1",
                "8/8/8/3k4/8/3P4/5K2/8 w - - 0 1",
                "8/5k2/8/8/8/8/5P2/6K1 w - - 0 1",
                "8/8/4k3/8/8/4P3/8/4K3 w - - 0 1",
                "k7/2P5/8/8/8/8/8/7K w - - 0 1",
                "7k/8/5P2/8/8/8/8/7K w - - 0 1",
                "8/8/8/8/1p6/1P6/1K6/7k w - - 0 1",
                "8/2k5/8/8/8/8/8/3K4 w - - 0 1",
                "8/8/8/8/8/8/2K5/7k w - - 0 1",
                "4k3/8/8/8/8/8/8/3RK3 w - - 0 1",
                "k7/8/8/8/8/8/8/3QR2K w - - 0 1",
                "k7/8/8/8/8/8/8/3BN2K w - - 0 1",
                "k7/8/8/8/8/8/8/3BB2K w - - 0 1",
                "k7/8/8/8/8/8/8/3NN2K w - - 0 1",
                "k7/8/8/8/8/8/8/3RP2K w - - 0 1",
                "k7/8/8/8/8/8/8/3PP2K w - - 0 1",
                "4k3/8/8/8/8/8/8/R3K3 w - - 0 1",
                "4k3/8/8/8/8/8/8/1R2K3 w - - 0 1",
                "4k3/8/8/8/8/8/1R6/4K3 w - - 0 1",
                "4k3/8/8/8/8/8/2R5/4K3 w - - 0 1",
                "4k3/8/8/8/8/8/8/3RKB2 w - - 0 1",
                "4k3/8/8/8/8/8/8/3RKN2 w - - 0 1",
                "4k3/8/8/8/8/8/8/3RKP2 w - - 0 1",
                "4k3/8/8/8/8/8/8/1Q2K3 w - - 0 1",
                "4k3/8/8/8/8/8/8/2B1K3 w - - 0 1",
                "4k3/8/8/8/8/8/8/2N1K3 w - - 0 1",
                "4k3/8/8/8/8/8/8/3PK3 w - - 0 1",
                "4k3/8/8/8/8/8/1P6/4K3 w - - 0 1",
                "4k3/8/8/8/8/8/1P6/4K2R w - - 0 1",
                "4k3/8/8/8/8/8/1P6/4K2Q w - - 0 1",
                "4k3/8/8/8/8/8/1P6/4K2B w - - 0 1",
                "4k3/8/8/8/8/8/1P6/4K2N w - - 0 1",
                "4k3/8/8/8/8/8/1P6/4K3 w - - 0 1"
            };
            long long total_nodes = 0;
            reset_stop_search();
            auto bench_start = std::chrono::steady_clock::now();
            for (const char* fen : bench_fens) {
                load_fen(fen);
                node = 0;
                find_best_move(bench_depth, -1);
                total_nodes += node;
            }
            auto bench_end = std::chrono::steady_clock::now();
            const double milliseconds = std::chrono::duration<double, std::milli>(bench_end - bench_start).count();
            const long long nps = milliseconds > 0.0 ? static_cast<long long>(total_nodes * 1000.0 / milliseconds) : 0;
            std::cout << "bench " << (sizeof(bench_fens) / sizeof(bench_fens[0]))
                      << " positions " << total_nodes << " nodes "
                      << static_cast<long long>(milliseconds)
                      << " ms " << nps << " nps" << std::endl;
        } else if (command == "eval") {
            std::cout << "info string eval cp " << nnue_evaluate() << std::endl;
        } else if (command.compare(0, 8, "evalfens") == 0) {
            std::istringstream input(command);
            std::string token, path;
            input >> token >> path;
            if (path.empty()) {
                std::cout << "info string evalfens requires a file" << std::endl;
            } else {
                std::ifstream file(path);
                std::string fen;
                int count = 0;
                while (std::getline(file, fen)) {
                    if (fen.empty()) continue;
                    load_fen(fen);
                    std::cout << "info string fen " << ++count
                              << " eval " << nnue_evaluate() << '\n';
                }
            }
        } else if (command.compare(0, 8, "position") == 0) {
            handle_position(command);
        } else if (command.compare(0, 2, "go") == 0) {
            handle_go(command);
        } else if (command == "stop") {
            request_stop_search();
        } else if (command == "ponderhit") {
            ponderhit();
        } else if (command == "quit") {
            request_stop_search();
            if (search_thread_joinable()) join_search_thread();
            break;
        }
    }
    stop_and_join_search();  // stdin closed without "quit"
}

void handle_position(const std::string& command) {
    std::istringstream iss(command);
    std::vector<std::string> parts;
    std::string token;
    while (iss >> token) {
        parts.push_back(token);
    }
    if (parts.size() < 2) {
        return;
    }
    if (parts[1] != "startpos" && parts[1] != "fen") {
        return;
    }
    size_t move_idx = 0;
    if (parts[1] == "startpos") {
        load_fen(
            "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
        );
        move_idx = (parts.size() > 2 && parts[2] == "moves") ? 3 : parts.size();
    } else if (parts[1] == "fen") {
        auto it = std::find(parts.begin(), parts.end(), "fen");
        size_t fen_idx = std::distance(parts.begin(), it) + 1;
        auto it_moves = std::find(parts.begin(), parts.end(), "moves");
        std::string fen = "";
        if (it_moves != parts.end()) {
            move_idx = std::distance(parts.begin(), it_moves);
            for (size_t idx = 2; idx < move_idx; ++idx) {
                if (idx > 2) fen += " ";
                fen += parts[idx];
            }
            move_idx += 1;
        } else {
            for (size_t idx = fen_idx; idx < parts.size(); ++idx) {
                if (idx > fen_idx) fen += " ";
                fen += parts[idx];
            }
            move_idx = parts.size();
        }
        load_fen(fen);
    }

    auto it_moves = std::find(parts.begin(), parts.end(), "moves");
    if (it_moves != parts.end()) {
        for (size_t idx = move_idx; idx < parts.size(); ++idx) {
            std::string i = parts[idx];
            if (i.size() < 4 || i.size() > 5 ||
                (i.size() == 5 &&
                 i[4] != 'q' && i[4] != 'r' &&
                 i[4] != 'b' && i[4] != 'n')) {
                std::cout << "info string invalid move" << std::endl;
                return;
            }
            std::string fromsq = i.substr(0, 2);
            std::string tosq = i.substr(2, 2);
            const int from_idx_check = sq_to_idx(fromsq);
            const int to_idx_check = sq_to_idx(tosq);
            if (from_idx_check < 0 || to_idx_check < 0) {
                std::cout << "info string invalid move" << std::endl;
                return;
            }
            int from_idx = sq_to_idx(fromsq);
            int to_idx=sq_to_idx(tosq);
            int promotion = -1;
            if (i.length() == 5) {
                char p = i[4];
                if (Board.WHITES_MOVE) {
                    if (p == 'q') promotion = WQ;
                    else if (p == 'r') promotion = WR;
                    else if (p == 'b') promotion = WB;
                    else if (p == 'n') promotion = WN;
                } else {
                    if (p == 'q') promotion = BQ;
                    else if (p == 'r') promotion = BR;
                    else if (p == 'b') promotion = BB;
                    else if (p == 'n') promotion = BN;
                }
            }
            bool sucess = make_move(from_idx, to_idx, Board.WHITES_MOVE, promotion, true);
            if (!sucess) {
                std::cerr << "ERROR: Invalid UCI move: " << i << std::endl;
                return;
            }
        }
    }
}

void handle_go(const std::string& command) {
    std::istringstream iss(command);
    std::string token;
    iss >> token;
    int depth = 14;
    long long node_limit = -1;
    long long white_time = -1;
    long long black_time = -1;
    long long white_increment = 0;
    long long black_increment = 0;
    long long moves_to_go = -1;
    long long move_time = -1;
    bool depth_given = false;
    bool clock_given = false;
    bool infinite = false;
    bool ponder = false;
    bool perft_mode = false;
    int perft_depth = 0;

    while (iss >> token) {
        if (token == "depth") {
            const long long value = read_go_value(iss);
            if (value > 0) {
                depth = static_cast<int>(std::min<long long>(value, MAX_PLY - 2));
                depth_given = true;
            }
        } else if (token == "wtime") {
            white_time = read_go_value(iss);
            clock_given = white_time >= 0;
        } else if (token == "btime") {
            black_time = read_go_value(iss);
            clock_given = clock_given || black_time >= 0;
        } else if (token == "winc") {
            white_increment = std::max(0LL, read_go_value(iss));
        } else if (token == "binc") {
            black_increment = std::max(0LL, read_go_value(iss));
        } else if (token == "movestogo") {
            const long long value = read_go_value(iss);
            if (value > 0) moves_to_go = value;
        } else if (token == "movetime") {
            move_time = read_go_value(iss);
        } else if (token == "nodes") {
            node_limit = read_go_value(iss);
        } else if (token == "infinite") {
            infinite = true;
        } else if (token == "ponder") {
            ponder = true;
        } else if (token == "perft") {
            const long long value = read_go_value(iss);
            if (value >= 0) {
                perft_mode = true;
                perft_depth = static_cast<int>(value);
            }
        }
    }

    int time_limit_ms = -1;
    int soft_time_ms = -1;
    if (move_time >= 0) {
        time_limit_ms = bounded_time_budget(move_time - move_overhead_ms);
    } else if (clock_given) {
        const auto limits = calculate_time_limits_ms(
            Board.WHITES_MOVE, white_time, black_time,
            white_increment, black_increment, moves_to_go);
        soft_time_ms = limits.first;
        time_limit_ms = limits.second;
    }
    if (time_limit_ms > 0 && !depth_given) depth = MAX_PLY - 2;
    if (perft_mode) {
        MoveList moves = genrate_all_legal_list(Board.WHITES_MOVE);
        long long total = 0;
        for (size_t i = 0; i < moves.size(); ++i) {
            Move m = moves[i];
            make_move(m.from_idx(), m.to_idx(), Board.WHITES_MOVE, m.promotion(), false);
            long long count = perft(perft_depth - 1);
            undo_move();
            std::cout << idx_to_sq(m.from_idx()) << idx_to_sq(m.to_idx())
                      << promotion_to_uci(m.promotion()) << ": " << count << std::endl;
            total += count;
        }
        std::cout << "Nodes " << total << std::endl;
        return;
    }
    if (infinite) {
        time_limit_ms = -1;
        soft_time_ms = -1;
    }
    if (node_limit >= 0 || ((infinite || ponder) && !depth_given)) depth = MAX_PLY - 2;

    if (search_thread_joinable()) {
        request_stop_search();
        join_search_thread();
    }
    reset_stop_search();
    start_search_clock_state(ponder);
    search_thread_running.store(true);
    if (!start_search_thread(SearchThreadArgs{
            depth, time_limit_ms, soft_time_ms, node_limit, SEARCH_OPTIONS.threads, Board, infinite})) {
        search_thread_running.store(false);
        std::cout << "info string failed to start search thread" << std::endl;
        std::cout << "bestmove 0000" << std::endl;
    }
}

void handle_newgame() {
    clear_search_heuristics();
    clear();
    load_fen(
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
    );
}