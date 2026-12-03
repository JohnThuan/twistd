# twistd

![CI](https://github.com/JohnThuan/twistd/actions/workflows/ci.yml/badge.svg)

A small HTTP service that solves Rubik's Cubes. Send it a scrambled cube, get back a solution (usually around 20 moves) in a couple of milliseconds.

Built with FastAPI and two interchangeable solvers: twistd's own **C++ two-phase engine** (written from scratch, see [`engine/`](engine/)) and the `kociemba` library. A **camera scanner** ([`scanner/`](scanner/)) reads a real cube from a webcam and sends it to the solver.

## Quick start

```bash
docker build -t twistd .
docker run --rm -p 8000:8000 twistd
```

Then solve a cube:

```bash
curl -X POST localhost:8000/solve \
  -H "content-type: application/json" \
  -d '{"cube": "DRLUUBFBRBLURRLRUBLRDDFDLFUFUFFDBRDUBRUFLLFDDBFLUBLRBD"}'
```

```json
{
  "solution": "D2 R' D' F2 B D R2 D2 R' F2 D' F2 U' B2 L2 U2 D R2 U",
  "move_count": 19,
  "solver": "kociemba",
  "solve_ms": 2.064
}
```

Interactive API docs are at http://localhost:8000/docs.

## API

| Method | Path      | Description                          |
|--------|-----------|--------------------------------------|
| POST   | `/solve`  | Solve a cube (body: `{"cube": "..."}`) |
| GET    | `/health` | Returns `{"status": "ok"}`           |
| GET    | `/metrics` | JSON stats for one instance (rolling-window percentiles) |
| GET    | `/metrics/prometheus` | Prometheus histograms/counters, aggregatable across pods |

Bad input (wrong length, invalid characters, impossible cube states) returns a `400` with a `detail` message explaining what's wrong.

### Cube format

A cube is a 54-character string: 9 stickers for each face, in the order **U R F D L B** (up, right, front, down, left, back). Each sticker is labelled by the face whose center it matches. Each face is read row by row, as seen looking straight at it in this layout:

```
        U
    L   F   R   B
        D
```

A solved cube is `UUUUUUUUURRRRRRRRRFFFFFFFFFDDDDDDDDDLLLLLLLLLBBBBBBBBB`. Lowercase and surrounding whitespace are accepted.

## Configuration

| Env var     | Default    | Description        |
|-------------|------------|--------------------|
| `SOLVER`    | `cpp` | Which solver to use: `cpp` (twistd's C++ engine) or `kociemba`. If unset and the engine isn't built, falls back to `kociemba` |
| `LOG_LEVEL` | `INFO`     | Python log level   |
| `CPP_MAX_LENGTH` | `22` | `cpp` solver: stop at the first solution this short |
| `CPP_TIMEOUT_MS` | `1000` | `cpp` solver: time budget for improving a solution |
| `TWISTD_ENGINE_LIB` | auto | Path to `libtwistd_engine` if not in `engine/build` or `/usr/local/lib` |

## C++ engine

`engine/` is a from-scratch C++20 implementation of Kociemba's two-phase algorithm:

- **Cubie model**: a state is 8 corner + 12 edge pieces with orientations, so a move is a tiny permutation multiply instead of shuffling 54 stickers.
- **Two-phase IDA\***: phase 1 reaches the subgroup `<U, D, R2, F2, L2, B2>`, phase 2 solves inside it. Each phase searches small integer *coordinates* (corner twist, edge flip, slice position, permutations) using precomputed **move tables**.
- **Pattern-database pruning**: four BFS-built tables give an exact distance for a projection of the state, a lower bound IDA\* uses to cut branches (`depth + bound > limit`).
- **Anytime search**: keeps improving until a solution of `max_length` moves is found or the time budget runs out.
- **Phase-2 depth cap**: deep phase-2 searches were 84% of the work. Capping phase 2 at 12 moves and letting phase 1 search longer cut mean latency ~2.3x.
- **C ABI + ctypes**: the service loads `libtwistd_engine.so` with ctypes (no binding layer to compile), and ctypes releases the GIL during each solve, so the solver thread pool scales across cores.

```bash
cmake -S engine -B engine/build -DCMAKE_BUILD_TYPE=Release
cmake --build engine/build -j
ctest --test-dir engine/build            # engine tests
engine/build/twistd-solve DRLUUBFBRBLURRLRUBLRDDFDLFUFUFFDBRDUBRUFLLFDDBFLUBLRBD
engine/build/twistd-bench 1000 22 1      # n, max_length, threads
uvicorn twistd.main:app                  # serves with the C++ engine by default
```

### Benchmarks

1,000 uniformly random cube states, one thread, Intel Xeon @ 2.1 GHz (2 vCPU). Tables build in ~0.25 s and take 7.1 MB.

| max_length | mean moves | p50 | p99 | search speed | throughput |
|-----------:|-----------:|----:|----:|-------------:|-----------:|
| 22 | 21.57 | 2.4 ms | 24 ms | 60 M nodes/s | 233 solves/s (436 on 2 threads) |
| 21 | 20.79 | 6.0 ms | 197 ms | 81 M nodes/s | 53 solves/s |

Against the `kociemba` library on the same 500 cubes (Python, end to end): it averages 20.79 moves at 11.5 ms p50 / 88 ms p99. At matching quality (`max_length=21`) the C++ engine's median is ~2x faster but its p99 tail is worse; at `max_length=22` it's 4.7x faster at p50 and 3.5x at p99 for +0.8 moves. Next step for the tail: stronger phase-1 pruning tables.

## Camera scanner

```bash
pip install -r requirements-scanner.txt
python -m scanner.scan                  # webcam: follow the on-screen prompts
python -m scanner.scan --images photos/ # U.jpg R.jpg F.jpg D.jpg L.jpg B.jpg
python -m scanner.scan --demo           # synthetic photos, no camera needed
python -m scanner.scan --url http://localhost:8000   # solve via the running service
```

How it reads colors:

1. **Guided capture**: a 3x3 overlay; you show each face in a fixed orientation (prompts tell you how to turn the cube).
2. **Sampling**: the median LAB color of the middle of each cell (skips the black plastic and specular glare).
3. **Classification relative to the centers**: centers never move, so they calibrate each scan for the current lighting and sticker shades. LAB distance tracks perceived color, which separates red from orange better than RGB or HSV thresholds.
4. **Balanced assignment**: every color appears exactly 9 times, so labels are assigned with the Hungarian algorithm under that constraint. One ambiguous sticker can't steal another color's slot (a test shows nearest-color matching getting this case wrong).
5. **Review**: the least-confident stickers are highlighted; click one to cycle its color, then ENTER to solve. Impossible states (twisted corner, parity) are rejected before solving.

## Deployment and load testing

- **[deploy/gke/](deploy/gke/)**: GKE Autopilot manifests (autoscaling, zone spread, load shedding, hardened pods), Managed Prometheus scraping, PromQL alerts, a Cloud Monitoring dashboard, and an in-cluster load-test Job. The README there explains each design decision and has a full runbook.
- **[docs/LOADTEST.md](docs/LOADTEST.md)**: end-to-end HTTP results. The C++ engine serves 3.2x the kociemba library's throughput, and there's a write-up of how server-side histograms showed a "4 s p99" was really the load generator starving for CPU.

## Development

Run the tests in Docker (no local Python setup needed):

```bash
docker build --target test -t twistd-test .
docker run --rm twistd-test
```

Or locally with Python 3.11+:

```bash
pip install -r requirements-dev.txt
pytest
```

## Project layout

```
twistd/
  main.py          FastAPI app and routes
  cube.py          cube model: validation, moves, scrambles
  schemas.py       request/response models
  config.py        env-based settings
  solvers/         pluggable solver backends (kociemba, cpp)
engine/            C++ two-phase solver: library, CLI, benchmark, tests
scanner/           webcam/photo cube scanner
tests/             unit and API tests
```

## License

twistd is released under the [MIT License](LICENSE).

It depends on [kociemba](https://github.com/muodov/kociemba), which is licensed under **GPLv2**. Running twistd as a network service is unaffected, but a distributed Docker image bundles kociemba, and that bundle is subject to GPLv2's terms. All other runtime dependencies use permissive licenses (MIT, BSD, Apache-2.0, MPL-2.0).

Rubik's Cube® is a registered trademark of its owner. twistd is an independent project and is not affiliated with or endorsed by the trademark owner; the name is used only to describe what the software does.
