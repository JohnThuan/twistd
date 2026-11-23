#include "twistd/cube.hpp"

#include <sstream>

namespace twistd {
namespace {

constexpr char kFaces[] = "URFDLB";

// Sticker indices of each corner slot, starting with its U/D sticker and going clockwise.
constexpr uint8_t kCornerFacelet[8][3] = {
    {8, 9, 20},   // URF: U9 R1 F3
    {6, 18, 38},  // UFL: U7 F1 L3
    {0, 36, 47},  // ULB: U1 L1 B3
    {2, 45, 11},  // UBR: U3 B1 R3
    {29, 26, 15}, // DFR: D3 F9 R7
    {27, 44, 24}, // DLF: D1 L9 F7
    {33, 53, 42}, // DBL: D7 B9 L7
    {35, 17, 51}, // DRB: D9 R9 B7
};
constexpr uint8_t kEdgeFacelet[12][2] = {
    {5, 10}, {7, 19}, {3, 37}, {1, 46},    // UR UF UL UB
    {32, 16}, {28, 25}, {30, 43}, {34, 52}, // DR DF DL DB
    {23, 12}, {21, 41}, {50, 39}, {48, 14}, // FR FL BL BR
};
// Face colors of each corner/edge piece, in the same sticker order.
constexpr char kCornerColor[8][3] = {
    {'U', 'R', 'F'}, {'U', 'F', 'L'}, {'U', 'L', 'B'}, {'U', 'B', 'R'},
    {'D', 'F', 'R'}, {'D', 'L', 'F'}, {'D', 'B', 'L'}, {'D', 'R', 'B'},
};
constexpr char kEdgeColor[12][2] = {
    {'U', 'R'}, {'U', 'F'}, {'U', 'L'}, {'U', 'B'}, {'D', 'R'}, {'D', 'F'},
    {'D', 'L'}, {'D', 'B'}, {'F', 'R'}, {'F', 'L'}, {'B', 'L'}, {'B', 'R'},
};

CubieCube make(std::array<uint8_t, 8> cp, std::array<uint8_t, 8> co, std::array<uint8_t, 12> ep,
               std::array<uint8_t, 12> eo) {
    CubieCube c;
    c.cp = cp;
    c.co = co;
    c.ep = ep;
    c.eo = eo;
    return c;
}

template <size_t N>
int permutation_parity(const std::array<uint8_t, N>& p) {
    int s = 0;
    for (size_t i = 0; i < N; ++i)
        for (size_t j = i + 1; j < N; ++j)
            if (p[i] > p[j]) ++s;
    return s & 1;
}

}  // namespace

const std::array<CubieCube, 6>& basic_moves() {
    // "Replaced-by" form: after the move, slot i holds the piece that was in slot cp[i].
    static const std::array<CubieCube, 6> moves = {
        // U
        make({UBR, URF, UFL, ULB, DFR, DLF, DBL, DRB}, {0, 0, 0, 0, 0, 0, 0, 0},
             {UB, UR, UF, UL, DR, DF, DL, DB, FR, FL, BL, BR}, {}),
        // R
        make({DFR, UFL, ULB, URF, DRB, DLF, DBL, UBR}, {2, 0, 0, 1, 1, 0, 0, 2},
             {FR, UF, UL, UB, BR, DF, DL, DB, DR, FL, BL, UR}, {}),
        // F
        make({UFL, DLF, ULB, UBR, URF, DFR, DBL, DRB}, {1, 2, 0, 0, 2, 1, 0, 0},
             {UR, FL, UL, UB, DR, FR, DL, DB, UF, DF, BL, BR},
             {0, 1, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0}),
        // D
        make({URF, UFL, ULB, UBR, DLF, DBL, DRB, DFR}, {0, 0, 0, 0, 0, 0, 0, 0},
             {UR, UF, UL, UB, DF, DL, DB, DR, FR, FL, BL, BR}, {}),
        // L
        make({URF, ULB, DBL, UBR, DFR, UFL, DLF, DRB}, {0, 1, 2, 0, 0, 2, 1, 0},
             {UR, UF, BL, UB, DR, DF, FL, DB, FR, UL, DL, BR}, {}),
        // B
        make({URF, UFL, UBR, DRB, DFR, DLF, ULB, DBL}, {0, 0, 1, 2, 0, 0, 2, 1},
             {UR, UF, UL, BR, DR, DF, DL, BL, FR, FL, UB, DB},
             {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 1}),
    };
    return moves;
}

void CubieCube::multiply(const CubieCube& b) {
    std::array<uint8_t, 8> ncp, nco;
    for (int c = 0; c < 8; ++c) {
        ncp[c] = cp[b.cp[c]];
        nco[c] = static_cast<uint8_t>((co[b.cp[c]] + b.co[c]) % 3);
    }
    std::array<uint8_t, 12> nep, neo;
    for (int e = 0; e < 12; ++e) {
        nep[e] = ep[b.ep[e]];
        neo[e] = static_cast<uint8_t>((eo[b.ep[e]] + b.eo[e]) & 1);
    }
    cp = ncp;
    co = nco;
    ep = nep;
    eo = neo;
}

void CubieCube::apply_move(int m) {
    const CubieCube& q = basic_moves()[move_face(m)];
    for (int i = 0; i <= m % 3; ++i) multiply(q);
}

std::optional<std::string> CubieCube::invalid_reason() const {
    std::array<int, 12> seen_e{};
    for (auto e : ep) ++seen_e[e];
    for (int n : seen_e)
        if (n != 1) return "an edge piece appears more than once";
    std::array<int, 8> seen_c{};
    for (auto c : cp) ++seen_c[c];
    for (int n : seen_c)
        if (n != 1) return "a corner piece appears more than once";
    int flips = 0;
    for (auto o : eo) flips += o;
    if (flips % 2) return "flipped edge (edge orientations don't add up)";
    int twists = 0;
    for (auto o : co) twists += o;
    if (twists % 3) return "twisted corner (corner orientations don't add up)";
    if (permutation_parity(cp) != permutation_parity(ep))
        return "parity error (two pieces swapped)";
    return std::nullopt;
}

std::optional<CubieCube> from_facelets(std::string_view s, FaceletError* err, std::string* why) {
    auto fail = [&](FaceletError e, std::string msg) -> std::optional<CubieCube> {
        if (err) *err = e;
        if (why) *why = std::move(msg);
        return std::nullopt;
    };
    if (s.size() != 54) return fail(FaceletError::kMalformed, "cube must be 54 characters");
    std::array<int, 6> counts{};
    for (char ch : s) {
        auto pos = std::string_view(kFaces).find(ch);
        if (pos == std::string_view::npos)
            return fail(FaceletError::kMalformed, "invalid facelet character");
        ++counts[pos];
    }
    for (int n : counts)
        if (n != 9) return fail(FaceletError::kMalformed, "each face must appear 9 times");
    for (int f = 0; f < 6; ++f)
        if (s[9 * f + 4] != kFaces[f])
            return fail(FaceletError::kMalformed, "centers must be in URFDLB order");

    CubieCube c;
    for (int i = 0; i < 8; ++i) {
        int ori = 0;
        for (; ori < 3; ++ori) {
            char ch = s[kCornerFacelet[i][ori]];
            if (ch == 'U' || ch == 'D') break;
        }
        if (ori == 3) return fail(FaceletError::kUnsolvable, "corner has no U/D sticker");
        char c1 = s[kCornerFacelet[i][(ori + 1) % 3]];
        char c2 = s[kCornerFacelet[i][(ori + 2) % 3]];
        int found = -1;
        for (int j = 0; j < 8; ++j)
            if (kCornerColor[j][1] == c1 && kCornerColor[j][2] == c2 &&
                kCornerColor[j][0] == s[kCornerFacelet[i][ori]])
                found = j;
        if (found < 0) return fail(FaceletError::kUnsolvable, "impossible corner colors");
        c.cp[i] = static_cast<uint8_t>(found);
        c.co[i] = static_cast<uint8_t>(ori);
    }
    for (int i = 0; i < 12; ++i) {
        int found = -1;
        for (int j = 0; j < 12; ++j) {
            char a = s[kEdgeFacelet[i][0]], b = s[kEdgeFacelet[i][1]];
            if (a == kEdgeColor[j][0] && b == kEdgeColor[j][1]) {
                found = j;
                c.eo[i] = 0;
            } else if (a == kEdgeColor[j][1] && b == kEdgeColor[j][0]) {
                found = j;
                c.eo[i] = 1;
            }
            if (found >= 0) break;
        }
        if (found < 0) return fail(FaceletError::kUnsolvable, "impossible edge colors");
        c.ep[i] = static_cast<uint8_t>(found);
    }
    if (auto reason = c.invalid_reason()) return fail(FaceletError::kUnsolvable, *reason);
    if (err) *err = FaceletError::kNone;
    return c;
}

std::string to_facelets(const CubieCube& c) {
    std::string s(54, '?');
    for (int f = 0; f < 6; ++f) s[9 * f + 4] = kFaces[f];
    for (int i = 0; i < 8; ++i)
        for (int n = 0; n < 3; ++n)
            s[kCornerFacelet[i][(n + c.co[i]) % 3]] = kCornerColor[c.cp[i]][n];
    for (int i = 0; i < 12; ++i)
        for (int n = 0; n < 2; ++n)
            s[kEdgeFacelet[i][(n + c.eo[i]) % 2]] = kEdgeColor[c.ep[i]][n];
    return s;
}

std::optional<std::vector<int>> parse_moves(std::string_view s) {
    std::vector<int> out;
    std::istringstream in{std::string(s)};
    std::string tok;
    while (in >> tok) {
        auto face = std::string_view(kFaces).find(tok[0]);
        if (face == std::string_view::npos || tok.size() > 2) return std::nullopt;
        int power = 0;
        if (tok.size() == 1) power = 0;
        else if (tok[1] == '2') power = 1;
        else if (tok[1] == '\'') power = 2;
        else return std::nullopt;
        out.push_back(static_cast<int>(face) * 3 + power);
    }
    return out;
}

std::string format_moves(const std::vector<int>& moves) {
    static constexpr const char* kSuffix[] = {"", "2", "'"};
    std::string out;
    for (int m : moves) {
        if (!out.empty()) out += ' ';
        out += kFaces[move_face(m)];
        out += kSuffix[m % 3];
    }
    return out;
}

}  // namespace twistd
