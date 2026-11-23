// Cubie-level cube model.
//
// The facelet layout matches the Python service (kociemba layout): faces in
// U R F D L B order, 9 stickers each, read row by row in the standard net.
//
// A cube state is stored as "cubies": which corner/edge piece sits in each slot
// (permutation) and how it is twisted/flipped there (orientation). That is far
// more compact than 54 stickers and lets a move be a tiny permutation multiply.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace twistd {

enum Corner : uint8_t { URF, UFL, ULB, UBR, DFR, DLF, DBL, DRB };
enum Edge : uint8_t { UR, UF, UL, UB, DR, DF, DL, DB, FR, FL, BL, BR };

constexpr int kNumMoves = 18;  // 6 faces x {quarter, half, inverse quarter}

// Move index = 3 * face + (power - 1), faces in U R F D L B order.
// So 0=U 1=U2 2=U' 3=R 4=R2 5=R' ... 17=B'.
constexpr int move_face(int m) { return m / 3; }

struct CubieCube {
    std::array<uint8_t, 8> cp{URF, UFL, ULB, UBR, DFR, DLF, DBL, DRB};
    std::array<uint8_t, 8> co{};  // 0..2, clockwise twists
    std::array<uint8_t, 12> ep{UR, UF, UL, UB, DR, DF, DL, DB, FR, FL, BL, BR};
    std::array<uint8_t, 12> eo{};  // 0..1, flips

    // this := this * b  (apply b after this)
    void multiply(const CubieCube& b);
    void apply_move(int m);

    bool operator==(const CubieCube&) const = default;

    // Why the state can't be reached by legal turns, or nullopt if it can.
    std::optional<std::string> invalid_reason() const;
};

// Basic quarter turns U R F D L B.
const std::array<CubieCube, 6>& basic_moves();

enum class FaceletError { kNone, kMalformed, kUnsolvable };

// Parse a 54-char facelet string. On failure returns nullopt and sets err/why.
std::optional<CubieCube> from_facelets(std::string_view s, FaceletError* err, std::string* why);
std::string to_facelets(const CubieCube& c);

// "R U2 F'" -> move indices; nullopt on an unknown token.
std::optional<std::vector<int>> parse_moves(std::string_view s);
std::string format_moves(const std::vector<int>& moves);

}  // namespace twistd
