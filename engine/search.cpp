#include "search.h"
#include "nnue.h"
#include <cmath>
#include <algorithm>
#include <iostream>
#include <chrono>
#include <atomic>

thread_local long long node = 0;
thread_local bool SEARCH_HELPER = false;
thread_local int SEARCH_THREAD_ID = 0;
thread_local int lcd = 0;
int get_search_completed_depth() { return lcd; }
int LMR_TABLE[65][257];
SearchOptions SEARCH_OPTIONS;
std::atomic<bool> STOP_SEARCH{false};
std::atomic<long long> SEARCH_HELPER_NODE_COUNT{0};
std::atomic<long long> NODE_LIMIT{-1};
void request_stop_search() { STOP_SEARCH.store(true, std::memory_order_relaxed); }
void reset_stop_search() { STOP_SEARCH.store(false, std::memory_order_relaxed); }
void set_search_node_limit(long long lim) { NODE_LIMIT.store(lim, std::memory_order_relaxed); }

namespace {
constexpr int MH = 8192;
thread_local int hs[2][64][64]{};
thread_local Move pvt[MAX_PLY][MAX_PLY];
thread_local int pvl[MAX_PLY + 1];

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
thread_local std::chrono::steady_clock::time_point ddl;
thread_local std::chrono::steady_clock::time_point srt;
thread_local Move exm[MAX_PLY]{};
thread_local int dec[MAX_PLY]{};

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
    if (!tmd) return false;
    if (std::chrono::steady_clock::now() < ddl) return false;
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

inline int hsc(bool w, const Move& m) {
    return hs[w ? 0 : 1][m.from_idx()][m.to_idx()];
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
        if (ply < MAX_PLY) {
            for (int k = 0; k < 2; ++k) {
                const auto& kl = KILLER_MOVES[ply][k];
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
    int& sc = hs[w ? 0 : 1][m.from_idx()][m.to_idx()];
    sc += bns - sc * std::abs(bns) / MH;
    sc = std::clamp(sc, -MH, MH);
}
}

int move_ordering(const Move& m) {
    const bool cap = is_cap(m);
    int see = 0;
    return scm(m, 0, Move(), cap, see);
}

void clear_search_heuristics() {
    for (int c = 0; c < 2; ++c) {
        for (int f = 0; f < 64; ++f) {
            std::fill(hs[c][f], hs[c][f] + 64, 0);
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
    if (ply >= MAX_PLY) return nnue_evaluate();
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
    int ev = -INF_SCORE;
    if (!ic) {
        ev = (htt && qe.eval != TT_NO_EVAL)
                 ? static_cast<int>(qe.eval)
                 : nnue_evaluate();
    }
    const int oa = al;
    if (!ic) {
        if (ev >= bt) {
            store(qk, 0, score_to_tt(ev, ply), TT_LOWER, Move(), ev);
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
              al > oa ? TT_EXACT : TT_UPPER, Move(), ev);
        return al;
    }

    std::array<OM, MoveList::CAPACITY> om;
    omv(ms, om, ply, ttm);
    Move bm(-1, -1, -1);
    int bsc = ic ? -INF_SCORE : ev;
    const int se_ev = ic ? TT_NO_EVAL : ev;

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
    const bool exn = exm[ply].is_valid();
    if (!exn) pvl[ply] = ply;

    node += 1;
    if (ply >= MAX_PLY) 
    // return quiscene(al,bt,0);
    return nnue_evaluate();
    if (texp()) return 0;

    if (!rt && !exn) {
        al = std::max(al, -MATE_SCORE + ply);
        bt = std::min(bt, MATE_SCORE - ply - 1);
        if (al >= bt) return al;
        if (is_rep(ply)) return 0;
        if (Board.HALF_MOVECOUNTER >= 100 && !is_in_check(Board.WHITES_MOVE)) return 0;
    }
    if (dp <= 0) 
    return quiscene(al, bt, ply);
    // return fast_board_evaluation(al, bt);

    const int oa = al;
    const int ob = bt;
    Move bm(-1, -1, -1);
    uint64_t key = get_key();
    TTEntry te;
    Move ttm(-1, -1, -1);
    bool htt = probe(key, te);
    if (htt && !exn) {
        ttm = te.best_move();
        if (!rt) {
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

    MoveList ms = genrate_all_legal_list(Board.WHITES_MOVE);
    const bool ic = is_in_check(Board.WHITES_MOVE);
    if (ms.empty()) {
        if (exn) return al;
        return ic ? -MATE_SCORE + ply : 0;
    }
    if (exn && ms.size() == 1 && ms[0] == exm[ply]) return al;

    const bool pvn = (bt - al != 1);
    const bool fn = !rt && !exn && SEARCH_OPTIONS.use_futility_pruning &&
                    !ic && !pvn && dp <= 3 && bt < MATE_SCORE - 1000;
    const bool ne = fn || (!rt && !exn && SEARCH_OPTIONS.use_null_move && dp >= 3);
    int se = TT_NO_EVAL;
    if (ne) {
        if (htt && te.eval != TT_NO_EVAL) {
            se = static_cast<int>(te.eval);
        } else {
            se = nnue_evaluate();
        }
    }

    if (fn && se - SEARCH_OPTIONS.futility_margin * dp >= bt) {
        return se;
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
        if (ply < MAX_PLY) {
            for (int k = 0; k < 2; ++k) {
                const auto& kl = KILLER_MOVES[ply][k];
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
            if (SEARCH_OPTIONS.use_late_move_pruning &&
                !ic && !pvn && dp <= 3 && qt && !itm && !km &&
                !gchk(m.from_idx(), m.to_idx(), side) &&
                mn > (dp == 1 ? 6 : (dp == 2 ? 10 : 14))) {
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
            pvt[ply][ply] = m;
            const int cl = pvl[ply + 1];
            for (int nx = ply + 1; nx < cl; ++nx) pvt[ply][nx] = pvt[ply + 1][nx];
            pvl[ply] = std::max(ply + 1, cl);
        }
        al = std::max(al, sc);
        if (al >= bt) {
            if (qt) {
                uhs(side, m, hb);
                for (size_t j = 0; j < sqc; ++j) uhs(side, sq[j], -hb / 2);
                if (ply < MAX_PLY) {
                    const std::pair<int, int> np{m.from_idx(), m.to_idx()};
                    if (KILLER_MOVES[ply][0] != np) {
                        KILLER_MOVES[ply][1] = KILLER_MOVES[ply][0];
                        KILLER_MOVES[ply][0] = np;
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
    store(key, dp, score_to_tt(bsc, ply), fl, bm, se);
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

std::pair<Move, int> find_best_move(int dp, int tms, bool adv) {
    NnueSearchScope nsc;
    for (int ply = 0; ply < MAX_PLY; ++ply) {
        exm[ply] = Move(-1, -1, -1);
        dec[ply] = 0;
    }
    if (adv) new_tt_generation();
    node = 0;
    lcd = 0;
    stp = false;
    srt = std::chrono::steady_clock::now();
    const bool tmd_f = tms > 0;
    tmd = false;
    if (tmd_f) ddl = srt + std::chrono::milliseconds(tms);

    MoveList rm = genrate_all_legal_list(Board.WHITES_MOVE);
    if (rm.empty()) return {Move(-1, -1, -1), 0};

    Move bm = rm[0];
    int bsc = nnue_evaluate();
    rht = Move(-1, -1, -1);
    rbm = Move(-1, -1, -1);

    const int mi = SEARCH_HELPER ? std::min(dp + HELPER_EXTRA_DEPTH, MAX_PLY - 8) : dp;
    bool hs_sc = false;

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

            bsc = sc;
            hs_sc = true;
            lcd = i;
            if (rbm.is_valid()) {
                bm = rbm;
                rht = bm;
            }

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
                for (int pv = 0; pv < pvl[0]; ++pv) {
                    if (pv > 0) std::cout << " ";
                    std::cout << idx_to_sq(pvt[0][pv].from_idx())
                              << idx_to_sq(pvt[0][pv].to_idx());
                    const int pr = pvt[0][pv].promotion();
                    if (pr >= 0) {
                        const int pc = pr % 6;
                        if (pc == WQ) std::cout << 'q';
                        else if (pc == WR) std::cout << 'r';
                        else if (pc == WB) std::cout << 'b';
                        else if (pc == WN) std::cout << 'n';
                    }
                }
                std::cout << std::endl;
            }
            break;
        }
        if (stp) break;
    }
    tmd = false;
    return {bm, bsc};
}

long long get_search_node_count() {
    return node;
}
