#pragma once

#include <algorithm>
#include <random>

#include "twistd/cube.hpp"

namespace twistd {

// Uniformly random *reachable* state (not a random-move scramble, which is biased).
inline CubieCube random_cube(std::mt19937_64& rng) {
    CubieCube c;
    std::shuffle(c.cp.begin(), c.cp.end(), rng);
    std::shuffle(c.ep.begin(), c.ep.end(), rng);
    std::uniform_int_distribution<int> d3(0, 2), d2(0, 1);
    int tw = 0, fl = 0;
    for (int i = 0; i < 7; ++i) tw += c.co[i] = static_cast<uint8_t>(d3(rng));
    c.co[7] = static_cast<uint8_t>((3 - tw % 3) % 3);
    for (int i = 0; i < 11; ++i) fl += c.eo[i] = static_cast<uint8_t>(d2(rng));
    c.eo[11] = static_cast<uint8_t>(fl & 1);
    if (c.invalid_reason()) std::swap(c.ep[0], c.ep[1]);  // fix permutation parity
    return c;
}

}  // namespace twistd
