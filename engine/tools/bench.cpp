// twistd-bench: solve N uniformly random cubes and report latency/throughput.
//   twistd-bench [n=1000] [max_length=21] [threads=1] [seed=42]
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <thread>
#include <vector>

#include "random_cube.hpp"
#include "twistd/twophase.hpp"

int main(int argc, char** argv) {
    int n = argc > 1 ? std::atoi(argv[1]) : 1000;
    int max_len = argc > 2 ? std::atoi(argv[2]) : 21;
    int threads = argc > 3 ? std::atoi(argv[3]) : 1;
    uint64_t seed = argc > 4 ? std::strtoull(argv[4], nullptr, 10) : 42;

    const auto& stats = twistd::init_tables();
    std::printf("tables: built in %.0f ms, %.1f MB\n", stats.build_ms, stats.bytes / 1e6);

    std::mt19937_64 rng(seed);
    std::vector<twistd::CubieCube> cubes;
    for (int i = 0; i < n; ++i) cubes.push_back(twistd::random_cube(rng));

    std::vector<double> ms(n);
    std::vector<int> len(n);
    std::vector<uint64_t> nodes(n);
    std::atomic<int> next{0};
    twistd::SolveOptions opts;
    opts.max_length = max_len;
    opts.timeout_ms = 5000;

    auto wall_start = std::chrono::steady_clock::now();
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t)
        pool.emplace_back([&] {
            for (int i; (i = next++) < n;) {
                auto r = twistd::solve(cubes[i], opts);
                ms[i] = r.solve_ms;
                len[i] = static_cast<int>(r.moves.size());
                nodes[i] = r.nodes;
                if (!r.found) std::fprintf(stderr, "cube %d: not found\n", i);
            }
        });
    for (auto& th : pool) th.join();
    double wall_s =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - wall_start).count();

    auto sorted = ms;
    std::sort(sorted.begin(), sorted.end());
    auto pct = [&](double p) { return sorted[std::min(n - 1, static_cast<int>(p * n))]; };
    double total_ms = std::accumulate(ms.begin(), ms.end(), 0.0);
    double total_nodes = static_cast<double>(std::accumulate(nodes.begin(), nodes.end(), 0ULL));
    double mean_len = std::accumulate(len.begin(), len.end(), 0.0) / n;
    int max_seen = *std::max_element(len.begin(), len.end());

    std::printf("cubes: %d random states, max_length=%d, threads=%d\n", n, max_len, threads);
    std::printf("moves: mean %.2f, max %d\n", mean_len, max_seen);
    std::printf("latency ms: mean %.3f  p50 %.3f  p99 %.3f  max %.3f\n", total_ms / n, pct(0.5),
                pct(0.99), sorted.back());
    std::printf("search: %.1f M nodes/sec per thread, %.0f nodes/solve\n",
                total_nodes / (total_ms / 1000) / 1e6, total_nodes / n);
    std::printf("throughput: %.0f solves/sec\n", n / wall_s);
    return 0;
}
