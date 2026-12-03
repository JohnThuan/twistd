// Two-phase IDA* solver (Kociemba's algorithm), written from scratch.
//
// Phase 1 searches until the cube is in the subgroup G1 = <U, D, R2, F2, L2, B2>
// (all corners/edges oriented, middle-slice edges in the middle slice).
// Phase 2 solves within G1 using only those moves.
//
// Each phase is an IDA* search over small integer "coordinates" with
// precomputed move tables (coordinate x move -> coordinate) and
// pattern-database pruning tables (exact distance-to-goal for a projection of
// the state). A pruning table value is a lower bound on the moves left, so
// IDA* can cut any branch where depth + bound exceeds the current limit.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "twistd/cube.hpp"

namespace twistd {

struct SolveOptions {
    int max_length = 21;        // stop as soon as a solution this short is found
    double timeout_ms = 1000;   // give up improving after this long
};

struct SolveResult {
    std::vector<int> moves;
    bool found = false;
    uint64_t nodes = 0;         // search nodes expanded, both phases
    double solve_ms = 0;
};

struct TableStats {
    double build_ms = 0;
    size_t bytes = 0;
};

// Build all move/pruning tables once (thread-safe, idempotent).
const TableStats& init_tables();

// Anytime two-phase search: returns the shortest solution found before
// max_length is reached or the timeout expires. Thread-safe after init_tables().
SolveResult solve(const CubieCube& cube, const SolveOptions& opts = {});

}  // namespace twistd
