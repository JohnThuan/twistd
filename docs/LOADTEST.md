# Load test results

Closed-loop load test (`scripts/loadtest.py`) against one uvicorn worker, with the
cache disabled (`CACHE_SIZE=0`) so every request does a real solve on a distinct
random cube.

**Setup:** 2 vCPU Intel Xeon @ 2.1 GHz, `SOLVER_THREADS=2`. The load generator ran on the
same 2 vCPUs, so absolute throughput is a lower bound on what the server can do.

## C++ engine vs kociemba, end to end over HTTP

| solver | concurrency | throughput | p50 | p99 |
|---|---:|---:|---:|---:|
| cpp | 1 | 175 req/s | 4.4 ms | 18.5 ms |
| cpp | 8 | 333 req/s | 22.6 ms | 53.6 ms |
| cpp | 32 | 337 req/s | 90.9 ms | 184 ms |
| kociemba | 1 | 50 req/s | 14.3 ms | 91.4 ms |
| kociemba | 8 | 106 req/s | 71.5 ms | 167 ms |
| kociemba | 32 | 95 req/s | 326 ms | 560 ms |

- The C++ engine serves **3.2x the throughput** of the kociemba library at saturation,
  with lower latency at every concurrency level.
- Both CPUs saturate around concurrency 8. Past that, extra concurrency only adds
  queueing: at c=32, p50 ≈ 32 / 337 req/s ≈ 95 ms, exactly what Little's law predicts.

## Overload: why server-side histograms matter

At concurrency 128 the client reported p99 = 4.4 s, and throughput *dropped*. It
looked like overload collapse, but tightening load shedding (`MAX_PENDING=16`) barely
changed the client-side numbers. The server's own metrics told a different story:

| measured by | p50 | p99 |
|---|---:|---:|
| client (loadtest) | 575 ms | 4,360 ms |
| server (`/metrics`, total) | 8.5 ms | 102 ms |
| server (queue wait) | 0.8 ms | 80 ms |
| server (solve) | 3.5 ms | 49 ms |

With shedding on, the server kept p99 at ~100 ms and returned fast `503 Retry-After`
for the excess (~4% of requests). The remaining ~4 s was the **load generator itself**:
128 async Python clients competing with the server for the same 2 CPUs. Lessons:

1. Always cross-check client latency against server-side histograms
   (`/metrics/prometheus`) before blaming the server.
2. Generate load from a separate machine (or several) when testing past saturation.
3. Size `MAX_PENDING` per pod to a few multiples of the solver threads, so overload turns
   into fast 503s (which a load balancer or client can retry elsewhere) instead of a
   growing queue. The GKE manifests use `MAX_PENDING=16` for 1-vCPU pods, and the HPA
   adds pods before shedding starts.

## Reproduce

```bash
SOLVER=cpp CACHE_SIZE=0 SOLVER_THREADS=2 uvicorn twistd.main:app --port 8000 &
python -m scripts.loadtest --concurrency 32 --requests 1500
curl -s localhost:8000/metrics | python -m json.tool   # server-side view
```
