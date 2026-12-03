// Minimal self-contained test runner (no framework dependency).
#include <cstdio>
#include <random>
#include <string>

#include "../tools/random_cube.hpp"
#include "twistd/cube.hpp"
#include "twistd/twophase.hpp"

static int g_failures = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

using namespace twistd;

static const std::string kSolved =
    "UUUUUUUUURRRRRRRRRFFFFFFFFFDDDDDDDDDLLLLLLLLLBBBBBBBBB";

static void test_facelet_roundtrip() {
    std::mt19937_64 rng(1);
    for (int i = 0; i < 2000; ++i) {
        CubieCube c = random_cube(rng);
        CHECK(!c.invalid_reason());
        auto back = from_facelets(to_facelets(c), nullptr, nullptr);
        CHECK(back && *back == c);
    }
}

static void test_move_orders() {
    // Every quarter turn has order 4; the sexy move (R U R' U') has order 6.
    for (int f = 0; f < 6; ++f) {
        CubieCube c;
        for (int i = 0; i < 4; ++i) c.apply_move(3 * f);
        CHECK(c == CubieCube{});
    }
    CubieCube c;
    auto seq = *parse_moves("R U R' U'");
    for (int i = 0; i < 6; ++i)
        for (int m : seq) c.apply_move(m);
    CHECK(c == CubieCube{});
}

static void test_known_facelets() {
    // From the kociemba README: R move on a solved cube.
    CubieCube c;
    c.apply_move(3);  // R
    CHECK(to_facelets(c) == "UUFUUFUUFRRRRRRRRRFFDFFDFFDDDBDDBDDBLLLLLLLLLUBBUBBUBB");
}

static void test_rejects_bad_states() {
    FaceletError err;
    std::string bad = kSolved;
    std::swap(bad[1], bad[46]);  // flip the UB edge
    CHECK(!from_facelets(bad, &err, nullptr) && err == FaceletError::kUnsolvable);
    CHECK(!from_facelets("UUU", &err, nullptr) && err == FaceletError::kMalformed);
}

static void test_solves_random_cubes() {
    std::mt19937_64 rng(7);
    for (int i = 0; i < 300; ++i) {
        CubieCube c = random_cube(rng);
        SolveOptions o;
        o.max_length = 22;
        auto r = solve(c, o);
        CHECK(r.found);
        CHECK(static_cast<int>(r.moves.size()) <= 22);
        for (int m : r.moves) c.apply_move(m);
        CHECK(c == CubieCube{});
    }
    auto r = solve(CubieCube{});
    CHECK(r.found && r.moves.empty());
}

int main() {
    test_facelet_roundtrip();
    test_move_orders();
    test_known_facelets();
    test_rejects_bad_states();
    test_solves_random_cubes();
    if (g_failures) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("all engine tests passed\n");
    return 0;
}
