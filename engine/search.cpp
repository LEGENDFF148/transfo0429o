#include "search.h"
#include "nnue.h"
#include <cmath>
#include <algorithm>
#include <iostream>
#include <chrono>
#include <atomic>
#include <mutex>

thread_local long long node = 0;
thread_local bool SEARCH_HELPER = false;
thread_local int SEARCH_THREAD_ID = 0;
thread_local int lcd = 0;
int get_search_completed_depth() { return lcd; }
int LMR_TABLE[65][257];
SearchOptions SEARCH_OPTIONS;
std::atomic<bool> STOP_SEARCH{false};
std::atomic<bool> PONDERING{false};
namespace {
// steady_clock ticks at ponderhit; 0 = no ponderhit in this search.
std::atomic<std::chrono::steady_clock::rep> PONDERHIT_AT{0};
}
void start_search_clock_state(bool ponder) {
    PONDERHIT_AT.store(0, std::memory_order_relaxed);
    PONDERING.store(ponder, std::memory_order_release);
}
void ponderhit() {
    if (!PONDERING.load(std::memory_order_relaxed)) return;
    PONDERHIT_AT.store(std::chrono::steady_clock::now().time_since_epoch().count(),
                       std::memory_order_relaxed);
    PONDERING.store(false, std::memory_order_release);
}
std::atomic<long long> SEARCH_HELPER_NODE_COUNT{0};
std::atomic<long long> NODE_LIMIT{-1};
void request_stop_search() { STOP_SEARCH.store(true, std::memory_order_relaxed); }
void reset_stop_search() { STOP_SEARCH.store(false, std::memory_order_relaxed); }
void set_search_node_limit(long long lim) { NODE_LIMIT.store(lim, std::memory_order_relaxed); }

namespace {
// ---- Feature switches: flip one to false and rebuild to A/B test it ----
constexpr bool TT_CUT_IN_PV                   = false; // false: no TT cutoffs in PV nodes
constexpr bool USE_IIR                        = true;  // internal iterative reduction
constexpr bool USE_IMPROVING                  = true;  // "improving" flag (RFP / LMP / LMR)
constexpr bool USE_LMR_HISTORY                = true;  // history + killer adjustment in LMR
constexpr bool USE_INSUFFICIENT_MATERIAL_DRAW = true;  // return draw for insufficient material in negamax
constexpr bool USE_FIFTY_MOVE_SCALING         = true;  // scale eval by (220 - halfmove) / 220
constexpr bool USE_DRAW_RANDOMIZATION         = true;  // +/-1 draw-score randomization

constexpr int MH = 8192;
constexpr int PLY_SLOTS = MAX_PLY + 2;
constexpr int SEV_NONE = -INF_SCORE;

// History and killer tables live OUTSIDE the search threads so they survive across moves.
constexpr int MAX_HEUR_THREADS = 64;
struct HeurTables {
    int hs[2][64][64]{};
    std::pair<int, int> killers[MAX_PLY][2];
    Move pvt[MAX_PLY][MAX_PLY]{};
    int pvl[MAX_PLY + 1]{};

    HeurTables() {
        for (int ply = 0; ply < MAX_PLY; ++ply) {
            killers[ply][0] = {-1, -1};
            killers[ply][1] = {-1, -1};
        }
    }
};
HeurTables* g_heur[MAX_HEUR_THREADS] = {};
std::mutex g_heur_mutex;
thread_local HeurTables* H = nullptr;

HeurTables* get_heur(int id) {
    if (id < 0 || id >= MAX_HEUR_THREADS) id = 0;
    std::lock_guard<std::mutex> lock(g_heur_mutex);
    if (!g_heur[id]) g_heur[id] = new HeurTables();  // value-init: all zero
    return g_heur[id];
}

thread_local Move rbm(-1, -1, -1);
thread_local Move rht(-1, -1, -1);

struct OM {
    Move mv;
    int sc;
    int see;
    bool cap;
};

thread_local bool tmd = false;
thread_local bool stp = false;
thread_local int hard_limit_ms = -1;
thread_local std::chrono::steady_clock::time_point srt;
thread_local Move exm[PLY_SLOTS]{};
thread_local int dec[PLY_SLOTS]{};
thread_local int sev[PLY_SLOTS]{};   // static eval per ply (SEV_NONE if in check)

// Time limits count from the search start, or from ponderhit if that is later.
std::chrono::steady_clock::time_point clock_start() {
    const std::chrono::steady_clock::time_point hit{std::chrono::steady_clock::duration(
        PONDERHIT_AT.load(std::memory_order_relaxed))};
    return std::max(srt, hit);
}

bool texp(bool fc = false) {
    if (!fc && (node & 1023) != 0) return false;
    if (STOP_SEARCH.load(std::memory_order_relaxed)) {
        stp = true;
        return true;
    }
    long long nl = NODE_LIMIT.load(std::memory_order_relaxed);
    if (nl >= 0 && !SEARCH_HELPER && node >= nl) {
        stp = true;
        STOP_SEARCH.store(true, std::memory_order_relaxed);
        return true;
    }
    if (!tmd || PONDERING.load(std::memory_order_acquire)) return false;
    if (std::chrono::steady_clock::now() <
        clock_start() + std::chrono::milliseconds(hard_limit_ms)) return false;
    stp = true;
    return true;
}

inline bool is_cap(const Move& m) {
    const int to = m.to_idx();
    if (Board.mailbox[to] != -1) return true;
    const int pc = Board.mailbox[m.from_idx()];
    return (pc == WP || pc == BP) && Board.EN_PASANT == to;
}

inline int cap_val(const Move& m) {
    const int to = m.to_idx();
    const int cp = Board.mailbox[to];
    if (cp != -1) return RAW_VALUES[cp % 6];
    return RAW_VALUES[WP];
}

bool gchk(int fr, int to, bool iw) {
    uint64_t kb = iw ? Board.bitboard[BK] : Board.bitboard[WK];
    if (!kb) return false;
    const int ksq = static_cast<int>(__builtin_ctzll(kb));
    const int pc = Board.mailbox[fr];
    if (pc == -1) return false;
    const uint64_t occ = (Board.TOTAL_OCCUPANCY & ~(1ULL << fr)) | (1ULL << to);
    const int pt = pc % 6;
    if (pt == WP) return (PAWN_ATT[iw ? 0 : 1][to] & (1ULL << ksq)) != 0;
    if (pt == WN) return (KNIGHT_ATT[to] & (1ULL << ksq)) != 0;
    if (pt == WK) return (KING_ATT[to] & (1ULL << ksq)) != 0;
    if ((pt == WB || pt == WQ) && (bishop_att(to, occ) & (1ULL << ksq))) return true;
    if ((pt == WR || pt == WQ) && (rook_att(to, occ) & (1ULL << ksq))) return true;
    return false;
}

bool is_rep(int ply) {
    if (ply <= 0) return false;
    const int sz = static_cast<int>(Board.POSITION_HISTORY.size());
    const int mn = std::max(0, sz - 1 - Board.HALF_MOVECOUNTER);
    for (int i = sz - 3; i >= mn; i -= 2) {
        if (Board.POSITION_HISTORY[i] == Board.position_hash) return true;
    }
    return false;
}

inline int draw_score() {
    return USE_DRAW_RANDOMIZATION ? (1 - static_cast<int>((node & 1) * 2)) : 0;
}

inline int scale_eval(int ev) {
    if (!USE_FIFTY_MOVE_SCALING) return ev;
    const int hm = std::clamp(Board.HALF_MOVECOUNTER, 0, 220);
    return ev * (220 - hm) / 220;
}

inline bool is_insufficient_material() {
    if (Board.bitboard[WP] | Board.bitboard[WR] | Board.bitboard[WQ] |
        Board.bitboard[BP] | Board.bitboard[BR] | Board.bitboard[BQ]) {
        return false;
    }
    const uint64_t knights = Board.bitboard[WN] | Board.bitboard[BN];
    const uint64_t bishops = Board.bitboard[WB] | Board.bitboard[BB];
    if (knights) {
        return !bishops && (knights & (knights - 1)) == 0;
    }
    constexpr uint64_t DARK_SQ = 0xAA55AA55AA55AA55ULL;
    return (bishops & DARK_SQ) == 0 || (bishops & ~DARK_SQ) == 0;
}

inline int hsc(bool w, const Move& m) {
    if (!H) return 0;
    return H->hs[w ? 0 : 1][m.from_idx()][m.to_idx()];
}

int scm(const Move& m, int ply, const Move& tt, bool cap, int& see) {
    if (m == tt && tt.is_valid()) return 1000000;
    int sc = 0;
    if (cap) {
        const int pc = Board.mailbox[m.from_idx()];
        const int cp = Board.mailbox[m.to_idx()];
        const int cv = (cp != -1) ? RAW_VALUES[cp % 6] : RAW_VALUES[WP];
        const int pv = (pc != -1) ? RAW_VALUES[pc % 6] : RAW_VALUES[WP];
        if (cv >= pv) {
            see = cv - pv;
            sc = 100000 + cv * 16 - pv;
        } else {
            see = static_exchange_evaluation(m);
            sc = (see >= 0) ? (100000 + see) : (see - 100000);
        }
    } else {
        see = -INF_SCORE;
        sc = hsc(Board.WHITES_MOVE, m);
        if (H && ply < MAX_PLY) {
            for (int k = 0; k < 2; ++k) {
                const auto& kl = H->killers[ply][k];
                if (m.from_idx() == kl.first && m.to_idx() == kl.second) {
                    sc += 10000 - k * 1000;
                }
            }
        }
    }
    if (m.promotion() != -1) {
        sc += 50000 + RAW_VALUES[m.promotion() % 6] - RAW_VALUES[WP];
    }
    return sc;
}

void omv(const MoveList& ms, std::array<OM, MoveList::CAPACITY>& om,
         int ply, const Move& tt) {
    const size_t n = ms.size();
    for (size_t i = 0; i < n; ++i) {
        const Move m = ms[i];
        const bool cap = is_cap(m);
        int see = -INF_SCORE;
        int sc = scm(m, ply, tt, cap, see);
        om[i] = {m, sc, see, cap};
    }
}

inline void pnx(std::array<OM, MoveList::CAPACITY>& om, size_t cnt, size_t idx) {
    size_t bi = idx;
    int bs = om[idx].sc;
    for (size_t i = idx + 1; i < cnt; ++i) {
        if (om[i].sc > bs) {
            bs = om[i].sc;
            bi = i;
        }
    }
    if (bi != idx) std::swap(om[idx], om[bi]);
}

void uhs(bool w, const Move& m, int bns) {
    if (!H) return;
    int& sc = H->hs[w ? 0 : 1][m.from_idx()][m.to_idx()];
    sc += bns - sc * std::abs(bns) / MH;
    sc = std::clamp(sc, -MH, MH);
}
}

int move_ordering(const Move& m) {
    const bool cap = is_cap(m);
    int see = 0;
    return scm(m, 0, Move(), cap, see);
}

// Clears the history tables of every search thread and the killers.
// Call it only when no search is running (ucinewgame, bench start).
void clear_search_heuristics() {
    {
        std::lock_guard<std::mutex> lock(g_heur_mutex);
        for (int t = 0; t < MAX_HEUR_THREADS; ++t) {
            if (!g_heur[t]) continue;
            for (int c = 0; c < 2; ++c) {
                for (int f = 0; f < 64; ++f) {
                    std::fill(g_heur[t]->hs[c][f], g_heur[t]->hs[c][f] + 64, 0);
                }
            }
            for (int ply = 0; ply < MAX_PLY; ++ply) {
                g_heur[t]->killers[ply][0] = {-1, -1};
                g_heur[t]->killers[ply][1] = {-1, -1};
            }
        }
    }
    for (int ply = 0; ply < MAX_PLY; ++ply) {
        KILLER_MOVES[ply][0] = {-1, -1};
        KILLER_MOVES[ply][1] = {-1, -1};
    }
}

void initialize_LMR() {
    for (int i = 0; i < 65; i++) {
        for (int j = 0; j < 257; j++) {
            if (i < 2 || j < 3) {
                LMR_TABLE[i][j] = 0;
            } else {
                LMR_TABLE[i][j] = static_cast<int>(
                    1.0 + std::log(i) * std::log(j) *
                    SEARCH_OPTIONS.lmr_scale_percent / 200.0);
            }
        }
    }
}

int quiscene(int al, int bt, int ply) {
    node++;
    if (ply >= MAX_PLY) return scale_eval(nnue_evaluate());
    if (texp()) return 0;

    uint64_t qk = get_key();
    TTEntry qe;
    bool htt = probe(qk, qe);
    Move ttm(-1, -1, -1);
    if (htt) {
        ttm = qe.best_move();
        if (qe.depth >= 0) {
            int qs = score_from_tt(qe.score, ply);
            if (qe.flag() == TT_EXACT) return qs;
            if (qe.flag() == TT_LOWER && qs >= bt) return qs;
            if (qe.flag() == TT_UPPER && qs <= al) return qs;
        }
    }

    bool ic = is_in_check(Board.WHITES_MOVE);
    int raw_ev = -INF_SCORE;
    int ev = -INF_SCORE;
    if (!ic) {
        raw_ev = (htt && qe.eval != TT_NO_EVAL)
                     ? static_cast<int>(qe.eval)
                     : nnue_evaluate();
        ev = scale_eval(raw_ev);
    }
    const int oa = al;
    if (!ic) {
        if (ev >= bt) {
            store(qk, 0, score_to_tt(ev, ply), TT_LOWER, Move(), raw_ev);
            return ev;
        }
        al = std::max(al, ev);
        if (ev + SEARCH_OPTIONS.delta_base_margin +
                SEARCH_OPTIONS.delta_piece_margin < al) {
            return ev;
        }
    }

    MoveList ms = ic ? genrate_all_legal_list(Board.WHITES_MOVE)
                     : genrate_all_captures_list(Board.WHITES_MOVE);
    if (ms.empty()) {
        if (ic) return -MATE_SCORE + ply;
        store(qk, 0, score_to_tt(al, ply),
              al > oa ? TT_EXACT : TT_UPPER, Move(), raw_ev);
        return al;
    }

    std::array<OM, MoveList::CAPACITY> om;
    omv(ms, om, ply, ttm);
    Move bm(-1, -1, -1);
    int bsc = ic ? -INF_SCORE : ev;
    const int se_ev = ic ? TT_NO_EVAL : raw_ev;

    for (size_t i = 0; i < ms.size(); ++i) {
        pnx(om, ms.size(), i);
        const OM& o = om[i];
        const Move m = o.mv;
        if (!ic && m.promotion() == -1 && o.cap) {
            if (o.see < 0) continue;
            if (ev + cap_val(m) + SEARCH_OPTIONS.delta_base_margin < al &&
                !gchk(m.from_idx(), m.to_idx(), Board.WHITES_MOVE)) {
                continue;
            }
        }
        make_move(m.from_idx(), m.to_idx(), Board.WHITES_MOVE, m.promotion(), false);
        int sc = -quiscene(-bt, -al, ply + 1);
        undo_move();
        if (stp) return bsc;
        if (sc > bsc) {
            bsc = sc;
            bm = m;
        }
        if (sc >= bt) {
            store(qk, 0, score_to_tt(sc, ply), TT_LOWER, m, se_ev);
            return sc;
        }
        al = std::max(al, sc);
    }

    store(qk, 0, score_to_tt(bsc, ply),
          al > oa ? TT_EXACT : TT_UPPER, bm, se_ev);
    return bsc;
}

int negamax(int dp, int al, int bt, int ply, bool an, int ext) {
    const bool rt = (ply == 0);
    if (ply >= MAX_PLY) {
        node += 1;
        return scale_eval(nnue_evaluate());
    }
    const bool exn = exm[ply].is_valid();
    if (!exn && H) H->pvl[ply] = ply;

    node += 1;
    if (texp()) return 0;

    if (!rt && !exn) {
        al = std::max(al, -MATE_SCORE + ply);
        bt = std::min(bt, MATE_SCORE - ply - 1);
        if (al >= bt) return al;
        if (is_rep(ply)) return draw_score();
        if (Board.HALF_MOVECOUNTER >= 100 && !is_in_check(Board.WHITES_MOVE)) return draw_score();
        if (USE_INSUFFICIENT_MATERIAL_DRAW && is_insufficient_material()) return draw_score();
    }
    if (dp <= 0)
        return quiscene(al, bt, ply);

    const bool pvn = (bt - al != 1);
    const int oa = al;
    const int ob = bt;
    Move bm(-1, -1, -1);
    uint64_t key = get_key();
    TTEntry te;
    Move ttm(-1, -1, -1);
    bool htt = probe(key, te);
    if (htt && !exn) {
        ttm = te.best_move();
        if (!rt && (TT_CUT_IN_PV || !pvn)) {
            int td = te.depth;
            int ts = score_from_tt(te.score, ply);
            int tf = te.flag();
            if (td >= dp) {
                if (tf == TT_EXACT) return ts;
                if (tf == TT_LOWER && ts >= bt) return ts;
                if (tf == TT_UPPER && ts <= al) return ts;
            }
        }
    }
    if (rt && rht.is_valid()) ttm = rht;

    // Internal iterative reduction: no hash move -> search a bit shallower.
    if (USE_IIR && !exn && dp >= 4 && !ttm.is_valid()) --dp;

    MoveList ms = genrate_all_legal_list(Board.WHITES_MOVE);
    const bool ic = is_in_check(Board.WHITES_MOVE);
    if (ms.empty()) {
        if (exn) return al;
        return ic ? -MATE_SCORE + ply : 0;
    }
    if (exn && ms.size() == 1 && ms[0] == exm[ply]) return al;

    const bool fn = !rt && !exn && SEARCH_OPTIONS.use_futility_pruning &&
                    !ic && !pvn && dp <= 3 && bt < MATE_SCORE - 1000;

    // Static eval (raw value is cached in TT; halfmove scaling is applied on use).
    int raw_se = TT_NO_EVAL;
    int se = TT_NO_EVAL;
    bool improving = true;  // unknown -> treated as improving (no extra pruning)
    if (!exn) {
        if (!ic) {
            raw_se = (htt && te.eval != TT_NO_EVAL)
                         ? static_cast<int>(te.eval)
                         : nnue_evaluate();
            se = scale_eval(raw_se);
            sev[ply] = se;
            if (ply >= 2 && sev[ply - 2] != SEV_NONE) {
                improving = se > sev[ply - 2];
            }
        } else {
            sev[ply] = SEV_NONE;
        }
    }

    if (fn) {
        int fm = SEARCH_OPTIONS.futility_margin * dp;
        if (USE_IMPROVING && improving) fm -= SEARCH_OPTIONS.futility_margin / 2;
        if (se - fm >= bt) return se;
    }

    if (!rt && !exn && SEARCH_OPTIONS.use_null_move && dp >= 3 && !ic &&
        an && !pvn && bt < MATE_SCORE - 1000 &&
        se >= bt && has_non_pawn_material()) {
        NullMovestate st;
        int R = 2 + dp / 3 + (SEARCH_OPTIONS.null_move_reduction - 1);
        if (se - bt > SEARCH_OPTIONS.null_move_margin) ++R;
        const int nd = std::max(0, dp - 1 - R);
        make_null_move(st);
        int ns = -negamax(nd, -bt, -bt + 1, ply + 1, false, ext);
        undo_null_move(st);
        if (stp) return 0;
        if (ns >= bt) return (ns >= MATE_SCORE - 1000) ? bt : ns;
    }

    std::array<OM, MoveList::CAPACITY> om;
    omv(ms, om, ply, ttm);
    int bsc = -INF_SCORE;
    bool fs = true;
    int mn = 0;
    std::array<Move, MoveList::CAPACITY> sq{};
    size_t sqc = 0;
    const bool side = Board.WHITES_MOVE;
    const int hb = std::min(2048, dp * dp * 16);

    for (size_t i = 0; i < ms.size(); ++i) {
        pnx(om, ms.size(), i);
        const OM& o = om[i];
        const Move m = o.mv;
        if (exn && m == exm[ply]) continue;
        ++mn;
        const bool qt = !o.cap && m.promotion() == -1;
        bool km = false;
        if (H && ply < MAX_PLY) {
            for (int k = 0; k < 2; ++k) {
                const auto& kl = H->killers[ply][k];
                if (m.from_idx() == kl.first && m.to_idx() == kl.second) {
                    km = true;
                    break;
                }
            }
        }
        const bool itm = m == ttm && ttm.is_valid();
        if (!rt && !exn) {
            if (fn && qt && mn > 1 &&
                se + SEARCH_OPTIONS.late_move_futility_margin * dp <= al &&
                !itm && !km && !gchk(m.from_idx(), m.to_idx(), side)) {
                continue;
            }
            int lmp_limit = (dp == 1 ? 6 : (dp == 2 ? 10 : 14));
            if (USE_IMPROVING && improving) lmp_limit += lmp_limit / 2;
            if (SEARCH_OPTIONS.use_late_move_pruning &&
                !ic && !pvn && dp <= 3 && qt && !itm && !km &&
                !gchk(m.from_idx(), m.to_idx(), side) &&
                mn > lmp_limit) {
                continue;
            }
        }

        int sxt = 0;
        if (!rt && !exn && SEARCH_OPTIONS.use_singular_extensions &&
            dp >= SEARCH_OPTIONS.se_min_depth && htt && itm &&
            te.depth >= dp - 3 &&
            (te.flag() == TT_LOWER || te.flag() == TT_EXACT)) {
            const int ts = score_from_tt(te.score, ply);
            if (std::abs(ts) < MATE_SCORE - 1000) {
                const int sb = ts - std::max(1, SEARCH_OPTIONS.se_beta_margin * dp / 8);
                const int sd = (dp - 1) / 2;
                const Move pe = exm[ply];
                exm[ply] = ttm;
                const int ss = negamax(sd, sb - 1, sb, ply, false, ext);
                exm[ply] = pe;
                if (stp) return bsc;
                if (ss < sb) {
                    ++sxt;
                    if (ss < sb - SEARCH_OPTIONS.se_double_margin &&
                        dec[ply] < SEARCH_OPTIONS.se_double_limit) {
                        ++sxt;
                    }
                } else if (sb >= bt) {
                    return sb;
                } else if (ts >= bt) {
                    sxt = -1;
                }
            }
        }

        const int mh = qt ? hsc(side, m) : 0;  // history score, read before the move is made

        make_move(m.from_idx(), m.to_idx(), side, m.promotion(), false);
        int sc;
        int cd = dp - 1;
        int ce = ext;
        if (ic && dp > 1 && ext < 2) {
            cd = dp;
            ce++;
        }
        if (sxt > 0) cd += sxt;
        else if (sxt < 0) cd = std::max(1, cd - 1);

        const int pdc = dec[ply + 1];
        dec[ply + 1] = dec[ply] + (sxt >= 2 ? 1 : 0);

        if (fs) {
            sc = -negamax(cd, -bt, -al, ply + 1, true, ce);
            fs = false;
        } else {
            int rd = 0;
            const bool gc = is_in_check(Board.WHITES_MOVE);
            if (SEARCH_OPTIONS.use_lmr && qt && !gc && !ic &&
                dp >= 3 && mn >= (pvn ? 4 : 3)) {
                rd = LMR_TABLE[std::min(dp, 64)][std::min(mn, 256)];
                if (dp >= 5 && mn >= 6) ++rd;
                if (pvn && rd > 0) --rd;
                if (USE_IMPROVING && !improving) ++rd;
                if (USE_LMR_HISTORY) {
                    if (km) --rd;
                    rd -= std::clamp(mh / 4096, -1, 1);
                }
                rd = std::max(0, rd);
                rd = std::min(rd, std::max(0, cd - 1));
            }
            sc = -negamax(cd - rd, -al - 1, -al, ply + 1, true, ce);
            if (rd > 0 && sc > al) {
                sc = -negamax(cd, -al - 1, -al, ply + 1, true, ce);
            }
            if (sc > al && sc < bt) {
                sc = -negamax(cd, -bt, -al, ply + 1, true, ce);
            }
        }

        undo_move();
        dec[ply + 1] = pdc;
        if (stp) return bsc;
        if (exn) {
            if (sc > al) al = sc;
            if (al >= bt) return al;
            continue;
        }

        if (sc > bsc) {
            bsc = sc;
            bm = m;
            if (rt) rbm = m;
            if (H) {
                H->pvt[ply][ply] = m;
                const int cl = H->pvl[ply + 1];
                for (int nx = ply + 1; nx < cl; ++nx) H->pvt[ply][nx] = H->pvt[ply + 1][nx];
                H->pvl[ply] = std::max(ply + 1, cl);
            }
        }
        al = std::max(al, sc);
        if (al >= bt) {
            if (qt) {
                uhs(side, m, hb);
                for (size_t j = 0; j < sqc; ++j) uhs(side, sq[j], -hb / 2);
                if (H && ply < MAX_PLY) {
                    const std::pair<int, int> np{m.from_idx(), m.to_idx()};
                    if (H->killers[ply][0] != np) {
                        H->killers[ply][1] = H->killers[ply][0];
                        H->killers[ply][0] = np;
                    }
                }
            }
            break;
        }
        if (qt) sq[sqc++] = m;
    }

    if (exn) return al;
    int fl;
    if (bsc <= oa) fl = TT_UPPER;
    else if (bsc >= ob) fl = TT_LOWER;
    else fl = TT_EXACT;
    store(key, dp, score_to_tt(bsc, ply), fl, bm, raw_se);
    return bsc;
}

namespace {
struct NnueSearchScope {
    NnueSearchScope() { nnue_begin_search(); }
    ~NnueSearchScope() { nnue_end_search(); }
};

constexpr int SKIP_SIZE[20]  = {1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4};
constexpr int SKIP_PHASE[20] = {0, 1, 0, 1, 2, 3, 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5, 6, 7};
constexpr int HELPER_EXTRA_DEPTH = 12;

inline bool hskip(int it) {
    if (!SEARCH_HELPER || SEARCH_THREAD_ID <= 0) return false;
    const int k = (SEARCH_THREAD_ID - 1) % 20;
    return ((it + SKIP_PHASE[k]) / SKIP_SIZE[k]) % 2 != 0;
}
}

std::pair<Move, int> find_best_move(int dp, int tms, bool adv, int soft_ms) {
    NnueSearchScope nsc;
    H = get_heur(SEARCH_HELPER ? SEARCH_THREAD_ID : 0);
    for (int ply = 0; ply < PLY_SLOTS; ++ply) {
        exm[ply] = Move(-1, -1, -1);
        dec[ply] = 0;
        sev[ply] = SEV_NONE;
    }
    if (adv) new_tt_generation();
    node = 0;
    lcd = 0;
    stp = false;
    srt = std::chrono::steady_clock::now();
    const bool tmd_f = tms > 0;
    tmd = false;
    hard_limit_ms = tms;

    MoveList rm = genrate_all_legal_list(Board.WHITES_MOVE);
    if (rm.empty()) return {Move(-1, -1, -1), 0};

    Move bm = rm[0];
    int bsc = scale_eval(nnue_evaluate());
    rht = Move(-1, -1, -1);
    rbm = Move(-1, -1, -1);

    int mi = SEARCH_HELPER ? std::min(dp + HELPER_EXTRA_DEPTH, MAX_PLY - 8) : dp;
    // Only one legal move under a clock: no point burning time.
    if (!SEARCH_HELPER && tmd_f && rm.size() == 1) mi = std::min(mi, 6);
    bool hs_sc = false;
    int stable = 0;  // consecutive iterations with an unchanged best move

    for (int i = 1; i <= mi; ++i) {
        if (hskip(i)) {
            if (STOP_SEARCH.load(std::memory_order_relaxed)) break;
            continue;
        }
        tmd = tmd_f && i > 1;
        if (i > 1 && texp(true)) break;

        int aw = SEARCH_OPTIONS.aspiration_window;
        const bool asp = SEARCH_OPTIONS.use_aspiration &&
                         i >= SEARCH_OPTIONS.aspiration_depth && hs_sc;
        int al = asp ? bsc - aw : -INF_SCORE;
        int bt = asp ? bsc + aw : INF_SCORE;
        const Move bm_before = bm;
        bool soft_stop = false;

        while (true) {
            rbm = Move(-1, -1, -1);
            const int sc = negamax(i, al, bt, 0, false, 0);
            if (stp) break;

            if (sc <= al && al > -INF_SCORE) {
                aw *= 2;
                al = (aw > 1000) ? -INF_SCORE : std::max(-INF_SCORE, al - aw);
                continue;
            }
            if (sc >= bt && bt < INF_SCORE) {
                if (rbm.is_valid()) {
                    bm = rbm;
                    rht = rbm;
                }
                aw *= 2;
                bt = (aw > 1000) ? INF_SCORE : std::min(INF_SCORE, bt + aw);
                continue;
            }

            const bool had_prev = hs_sc;
            const int prev_sc = bsc;
            bsc = sc;
            hs_sc = true;
            lcd = i;
            bool changed = false;
            if (rbm.is_valid()) {
                changed = had_prev && !(rbm == bm_before);
                bm = rbm;
                rht = bm;
            }
            if (changed) stable = 0;
            else ++stable;

            if (!SEARCH_HELPER) {
                const auto now = std::chrono::steady_clock::now();
                const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - srt).count();
                const long long tn = node + SEARCH_HELPER_NODE_COUNT.load(std::memory_order_relaxed);
                const long long nps = ms > 0 ? (tn * 1000LL / ms) : tn * 1000LL;
                std::string stx;
                if (std::abs(bsc) > MATE_SCORE - 1000) {
                    const int mm = (MATE_SCORE - std::abs(bsc) + 1) / 2;
                    stx = "score mate " + std::to_string(bsc > 0 ? mm : -mm);
                } else {
                    stx = "score cp " + std::to_string(bsc);
                }
                std::cout << "info depth " << i
                          << " " << stx
                          << " nodes " << tn
                          << " time " << ms
                          << " nps " << nps
                          << " pv ";
                for (int pv = 0; pv < H->pvl[0]; ++pv) {
                    if (pv > 0) std::cout << " ";
                    const Move pvm = H->pvt[0][pv];
                    std::cout << idx_to_sq(pvm.from_idx())
                              << idx_to_sq(pvm.to_idx());
                    const int pr = pvm.promotion();
                    if (pr >= 0) {
                        const int pc = pr % 6;
                        if (pc == WQ) std::cout << 'q';
                        else if (pc == WR) std::cout << 'r';
                        else if (pc == WB) std::cout << 'b';
                        else if (pc == WN) std::cout << 'n';
                    }
                }
                std::cout << std::endl;

                // Soft time limit: decide whether to start another iteration.
                if (tmd_f && soft_ms > 0 && !PONDERING.load(std::memory_order_acquire)) {
                    const long long spent = std::chrono::duration_cast<std::chrono::milliseconds>(
                        now - clock_start()).count();
                    double f = 1.0;
                    if (stable >= 8) f = 0.70;
                    else if (stable >= 4) f = 0.85;
                    if (changed) f *= 1.40;
                    if (had_prev && prev_sc - sc > 20) f *= 1.30;
                    f = std::min(f, 2.0);
                    if (static_cast<double>(spent) >= soft_ms * f) soft_stop = true;
                }
            }
            break;
        }
        if (stp || soft_stop) break;
    }
    tmd = false;
    return {bm, bsc};
}

Move get_ponder_move(const Move& best) {
    if (!H || H->pvl[0] < 2 || !(H->pvt[0][0] == best)) return Move(-1, -1, -1);
    return H->pvt[0][1];
}

long long get_search_node_count() {
    return node;
}