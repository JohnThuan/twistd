#include "twistd/twophase.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <mutex>

namespace twistd {
namespace {

// ---------------------------------------------------------------------------
// Coordinate sizes
// ---------------------------------------------------------------------------
constexpr int kTwist = 2187;        // 3^7 corner orientations
constexpr int kFlip = 2048;         // 2^11 edge orientations
constexpr int kSlice = 495;         // C(12,4) positions of the 4 middle-slice edges
constexpr int kCorners = 40320;     // 8! corner permutations          (phase 2)
constexpr int kUDEdges = 40320;     // 8! U/D-layer edge permutations  (phase 2)
constexpr int kSliceSorted = 24;    // 4! middle-slice edge permutations (phase 2)

// Moves allowed in phase 2: U U2 U' R2 F2 D D2 D' L2 B2.
constexpr std::array<int, 10> kPhase2Moves = {0, 1, 2, 4, 7, 9, 10, 11, 13, 16};
constexpr bool is_phase2_move(int m) {
    for (int p : kPhase2Moves)
        if (p == m) return true;
    return false;
}

// Phase 2 can need up to 18 moves, but deep phase-2 searches are expensive:
// it's much cheaper to look for a longer phase-1 path that leaves an easier
// phase-2 position. Capping at 12 cut mean latency ~2.3x in benchmarks.
constexpr int kMaxPhase2 = 12;

int cnk(int n, int k) {
    if (k < 0 || k > n) return 0;
    int r = 1;
    for (int i = 0; i < k; ++i) r = r * (n - i) / (i + 1);
    return r;
}

template <typename A>
void rotate_left(A& a, int l, int r) {
    auto t = a[l];
    for (int i = l; i < r; ++i) a[i] = a[i + 1];
    a[r] = t;
}
template <typename A>
void rotate_right(A& a, int l, int r) {
    auto t = a[r];
    for (int i = r; i > l; --i) a[i] = a[i - 1];
    a[l] = t;
}

// --- coordinate getters/setters (CubieCube <-> integer) ---------------------

int get_twist(const CubieCube& c) {
    int r = 0;
    for (int i = 0; i < 7; ++i) r = 3 * r + c.co[i];
    return r;
}
void set_twist(CubieCube& c, int v) {
    int sum = 0;
    for (int i = 6; i >= 0; --i) {
        c.co[i] = static_cast<uint8_t>(v % 3);
        sum += c.co[i];
        v /= 3;
    }
    c.co[7] = static_cast<uint8_t>((3 - sum % 3) % 3);
}

int get_flip(const CubieCube& c) {
    int r = 0;
    for (int i = 0; i < 11; ++i) r = 2 * r + c.eo[i];
    return r;
}
void set_flip(CubieCube& c, int v) {
    int sum = 0;
    for (int i = 10; i >= 0; --i) {
        c.eo[i] = static_cast<uint8_t>(v & 1);
        sum += c.eo[i];
        v >>= 1;
    }
    c.eo[11] = static_cast<uint8_t>(sum & 1);
}

// Which 4 of the 12 edge slots hold FR/FL/BL/BR (order ignored). 0 = solved.
int get_slice(const CubieCube& c) {
    int a = 0, x = 0;
    for (int j = 11; j >= 0; --j)
        if (c.ep[j] >= FR) a += cnk(11 - j, ++x);
    return a;
}
void set_slice(CubieCube& c, int idx) {
    constexpr uint8_t slice_edge[4] = {FR, FL, BL, BR};
    constexpr uint8_t other_edge[8] = {UR, UF, UL, UB, DR, DF, DL, DB};
    c.ep.fill(255);
    int x = 4;
    for (int j = 0; j < 12; ++j)
        if (x > 0 && idx - cnk(11 - j, x) >= 0) {
            c.ep[j] = slice_edge[4 - x];
            idx -= cnk(11 - j, x);
            --x;
        }
    int y = 0;
    for (int j = 0; j < 12; ++j)
        if (c.ep[j] == 255) c.ep[j] = other_edge[y++];
}

// Rank of a permutation of 0..n-1 (n <= 8), 0 = identity.
template <size_t N>
int perm_rank(std::array<uint8_t, N> p) {
    int b = 0;
    for (int j = static_cast<int>(N) - 1; j > 0; --j) {
        int k = 0;
        while (p[j] != j) {
            rotate_left(p, 0, j);
            ++k;
        }
        b = (j + 1) * b + k;
    }
    return b;
}
template <size_t N>
std::array<uint8_t, N> perm_unrank(int idx) {
    std::array<uint8_t, N> p;
    for (size_t i = 0; i < N; ++i) p[i] = static_cast<uint8_t>(i);
    for (int j = 0; j < static_cast<int>(N); ++j) {
        int k = idx % (j + 1);
        idx /= j + 1;
        while (k-- > 0) rotate_right(p, 0, j);
    }
    return p;
}

int get_corners(const CubieCube& c) { return perm_rank(c.cp); }
void set_corners(CubieCube& c, int v) { c.cp = perm_unrank<8>(v); }

int get_ud_edges(const CubieCube& c) {
    std::array<uint8_t, 8> p;
    for (int i = 0; i < 8; ++i) p[i] = c.ep[i];
    return perm_rank(p);
}
void set_ud_edges(CubieCube& c, int v) {
    auto p = perm_unrank<8>(v);
    for (int i = 0; i < 8; ++i) c.ep[i] = p[i];
    for (int i = 8; i < 12; ++i) c.ep[i] = static_cast<uint8_t>(i);
}

int get_slice_sorted(const CubieCube& c) {
    std::array<uint8_t, 4> p;
    for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(c.ep[8 + i] - 8);
    return perm_rank(p);
}
void set_slice_sorted(CubieCube& c, int v) {
    auto p = perm_unrank<4>(v);
    for (int i = 0; i < 8; ++i) c.ep[i] = static_cast<uint8_t>(i);
    for (int i = 0; i < 4; ++i) c.ep[8 + i] = static_cast<uint8_t>(p[i] + 8);
}

// ---------------------------------------------------------------------------
// Tables
// ---------------------------------------------------------------------------
struct Tables {
    // Move tables: next coordinate after each of the 18 moves.
    std::vector<uint16_t> twist_move, flip_move, slice_move;
    std::vector<uint16_t> corners_move, ud_edges_move, slice_sorted_move;
    // Pruning tables (pattern databases): exact depth of each projected state.
    std::vector<uint8_t> twist_slice_prun, flip_slice_prun;
    std::vector<uint8_t> corners_slice_prun, edges_slice_prun;
    TableStats stats;
};

template <typename Get, typename Set>
std::vector<uint16_t> build_move_table(int size, Get get, Set set, bool phase2_only) {
    std::vector<uint16_t> t(static_cast<size_t>(size) * kNumMoves, 0);
    const auto& base = basic_moves();
    for (int i = 0; i < size; ++i) {
        CubieCube c;
        set(c, i);
        for (int f = 0; f < 6; ++f) {
            CubieCube d = c;
            for (int p = 0; p < 3; ++p) {
                d.multiply(base[f]);
                int m = 3 * f + p;
                if (phase2_only && !is_phase2_move(m)) continue;
                t[static_cast<size_t>(i) * kNumMoves + m] = static_cast<uint16_t>(get(d));
            }
        }
    }
    return t;
}

// BFS from the solved state over the product of two coordinates (a x b).
template <typename Moves>
std::vector<uint8_t> build_prune_table(int na, int nb, const std::vector<uint16_t>& ma,
                                       const std::vector<uint16_t>& mb, const Moves& moves) {
    const size_t n = static_cast<size_t>(na) * nb;
    std::vector<uint8_t> depth(n, 255);
    std::vector<uint32_t> frontier{0}, next;
    depth[0] = 0;
    uint8_t d = 0;
    while (!frontier.empty()) {
        next.clear();
        for (uint32_t idx : frontier) {
            int a = static_cast<int>(idx / nb), b = static_cast<int>(idx % nb);
            for (int m : moves) {
                size_t j = static_cast<size_t>(ma[static_cast<size_t>(a) * kNumMoves + m]) * nb +
                           mb[static_cast<size_t>(b) * kNumMoves + m];
                if (depth[j] == 255) {
                    depth[j] = static_cast<uint8_t>(d + 1);
                    next.push_back(static_cast<uint32_t>(j));
                }
            }
        }
        frontier.swap(next);
        ++d;
    }
    return depth;
}

Tables* g_tables = nullptr;
std::once_flag g_once;

void build_all() {
    auto start = std::chrono::steady_clock::now();
    auto* t = new Tables;
    t->twist_move = build_move_table(kTwist, get_twist, set_twist, false);
    t->flip_move = build_move_table(kFlip, get_flip, set_flip, false);
    t->slice_move = build_move_table(kSlice, get_slice, set_slice, false);
    t->corners_move = build_move_table(kCorners, get_corners, set_corners, true);
    t->ud_edges_move = build_move_table(kUDEdges, get_ud_edges, set_ud_edges, true);
    t->slice_sorted_move =
        build_move_table(kSliceSorted, get_slice_sorted, set_slice_sorted, true);

    std::array<int, kNumMoves> all{};
    for (int m = 0; m < kNumMoves; ++m) all[m] = m;
    t->twist_slice_prun = build_prune_table(kTwist, kSlice, t->twist_move, t->slice_move, all);
    t->flip_slice_prun = build_prune_table(kFlip, kSlice, t->flip_move, t->slice_move, all);
    t->corners_slice_prun = build_prune_table(kCorners, kSliceSorted, t->corners_move,
                                              t->slice_sorted_move, kPhase2Moves);
    t->edges_slice_prun = build_prune_table(kUDEdges, kSliceSorted, t->ud_edges_move,
                                            t->slice_sorted_move, kPhase2Moves);

    auto bytes = [](const auto& v) { return v.size() * sizeof(v[0]); };
    t->stats.bytes = bytes(t->twist_move) + bytes(t->flip_move) + bytes(t->slice_move) +
                     bytes(t->corners_move) + bytes(t->ud_edges_move) +
                     bytes(t->slice_sorted_move) + bytes(t->twist_slice_prun) +
                     bytes(t->flip_slice_prun) + bytes(t->corners_slice_prun) +
                     bytes(t->edges_slice_prun);
    t->stats.build_ms = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - start).count();
    g_tables = t;
}

// ---------------------------------------------------------------------------
// Search
// ---------------------------------------------------------------------------

// Skip move m after `prev` if it turns the same face, or the opposite face in
// the "wrong" order (U D == D U, so only allow one ordering per axis).
inline bool redundant(int prev, int m) {
    if (prev < 0) return false;
    int pf = move_face(prev), f = move_face(m);
    return pf % 3 == f % 3 && f <= pf;
}

class Search {
public:
    Search(const Tables& t, const CubieCube& cube, const SolveOptions& o)
        : t_(t), cube_(cube), opts_(o), start_(std::chrono::steady_clock::now()) {}

    SolveResult run() {
        int tw = get_twist(cube_), fl = get_flip(cube_), sl = get_slice(cube_);
        best_len_ = 99;
        for (int d1 = phase1_h(tw, fl, sl); d1 < best_len_ && !stop_; ++d1) {
            phase1(tw, fl, sl, 0, d1);
            if (best_len_ <= opts_.max_length) break;
        }
        SolveResult r;
        r.found = best_len_ < 99;
        r.moves = best_;
        r.nodes = nodes_;
        r.solve_ms = elapsed_ms();
        return r;
    }

private:
    double elapsed_ms() const {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                         start_).count();
    }
    void tick() {
        if ((++nodes_ & 4095) == 0 && best_len_ < 99 && elapsed_ms() > opts_.timeout_ms)
            stop_ = true;
    }
    int phase1_h(int tw, int fl, int sl) const {
        return std::max(t_.twist_slice_prun[static_cast<size_t>(tw) * kSlice + sl],
                        t_.flip_slice_prun[static_cast<size_t>(fl) * kSlice + sl]);
    }
    int phase2_h(int co, int ed, int ss) const {
        return std::max(t_.corners_slice_prun[static_cast<size_t>(co) * kSliceSorted + ss],
                        t_.edges_slice_prun[static_cast<size_t>(ed) * kSliceSorted + ss]);
    }

    void phase1(int tw, int fl, int sl, int depth, int togo) {
        if (stop_) return;
        if (togo == 0) {
            // A phase-1 path ending in a phase-2 move was already found one move shorter.
            if (depth == 0 || !is_phase2_move(path_[depth - 1])) start_phase2(depth);
            return;
        }
        for (int m = 0; m < kNumMoves; ++m) {
            if (redundant(depth ? path_[depth - 1] : -1, m)) continue;
            int ntw = t_.twist_move[static_cast<size_t>(tw) * kNumMoves + m];
            int nfl = t_.flip_move[static_cast<size_t>(fl) * kNumMoves + m];
            int nsl = t_.slice_move[static_cast<size_t>(sl) * kNumMoves + m];
            tick();
            if (phase1_h(ntw, nfl, nsl) >= togo) continue;  // can't finish in togo-1
            path_[depth] = m;
            phase1(ntw, nfl, nsl, depth + 1, togo - 1);
            if (stop_ || best_len_ <= opts_.max_length) return;
        }
    }

    void start_phase2(int len1) {
        int budget = std::min(best_len_ - 1 - len1, kMaxPhase2);
        if (budget < 0) return;
        CubieCube c = cube_;
        for (int i = 0; i < len1; ++i) c.apply_move(path_[i]);
        int co = get_corners(c), ed = get_ud_edges(c), ss = get_slice_sorted(c);
        for (int d2 = phase2_h(co, ed, ss); d2 <= budget && !stop_; ++d2) {
            if (phase2(co, ed, ss, len1, d2)) {
                best_len_ = len1 + d2;
                best_.assign(path_.begin(), path_.begin() + best_len_);
                return;
            }
        }
    }

    bool phase2(int co, int ed, int ss, int depth, int togo) {
        if (togo == 0) return co == 0 && ed == 0 && ss == 0;
        for (int m : kPhase2Moves) {
            if (redundant(depth ? path_[depth - 1] : -1, m)) continue;
            int nco = t_.corners_move[static_cast<size_t>(co) * kNumMoves + m];
            int ned = t_.ud_edges_move[static_cast<size_t>(ed) * kNumMoves + m];
            int nss = t_.slice_sorted_move[static_cast<size_t>(ss) * kNumMoves + m];
            tick();
            if (phase2_h(nco, ned, nss) >= togo) continue;
            path_[depth] = m;
            if (phase2(nco, ned, nss, depth + 1, togo - 1)) return true;
        }
        return false;
    }

    const Tables& t_;
    CubieCube cube_;
    SolveOptions opts_;
    std::chrono::steady_clock::time_point start_;
    std::array<int, 64> path_{};
    std::vector<int> best_;
    int best_len_ = 99;
    uint64_t nodes_ = 0;
    bool stop_ = false;
};

}  // namespace

const TableStats& init_tables() {
    std::call_once(g_once, build_all);
    return g_tables->stats;
}

SolveResult solve(const CubieCube& cube, const SolveOptions& opts) {
    init_tables();
    return Search(*g_tables, cube, opts).run();
}

}  // namespace twistd
