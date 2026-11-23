// twistd-solve: solve one cube from the command line.
//   twistd-solve DRLUUBFBRBLURRLRUBLRDDFDLFUFUFFDBRDUBRUFLLFDDBFLUBLRBD [max_length] [timeout_ms]
#include <cstdio>
#include <cstdlib>
#include <string>

#include "twistd/cube.hpp"
#include "twistd/twophase.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <54-char facelets> [max_length] [timeout_ms]\n", argv[0]);
        return 2;
    }
    twistd::FaceletError err;
    std::string why;
    auto cube = twistd::from_facelets(argv[1], &err, &why);
    if (!cube) {
        std::fprintf(stderr, "invalid cube: %s\n", why.c_str());
        return 1;
    }
    twistd::SolveOptions opts;
    if (argc > 2) opts.max_length = std::atoi(argv[2]);
    if (argc > 3) opts.timeout_ms = std::atof(argv[3]);
    const auto& stats = twistd::init_tables();
    auto r = twistd::solve(*cube, opts);
    if (!r.found) {
        std::fprintf(stderr, "no solution found\n");
        return 1;
    }
    std::printf("%s\n", twistd::format_moves(r.moves).c_str());
    std::fprintf(stderr, "%zu moves, %.2f ms, %llu nodes (tables: %.0f ms, %.1f MB)\n",
                 r.moves.size(), r.solve_ms, static_cast<unsigned long long>(r.nodes),
                 stats.build_ms, stats.bytes / 1e6);
    return 0;
}
