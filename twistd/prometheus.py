"""Prometheus metrics, served at GET /metrics/prometheus.

The JSON /metrics endpoint computes percentiles inside one process. That's fine
for a single instance but wrong for a fleet: you can't average per-pod p99s into
a fleet p99. Histograms fix that. Each pod exports bucket counters, Prometheus
sums the buckets across pods, and `histogram_quantile` computes the true p99.

Each app gets its own registry, so several apps (e.g. in tests) never clash.
"""

from __future__ import annotations

from prometheus_client import (
    CONTENT_TYPE_LATEST,
    CollectorRegistry,
    Counter,
    Gauge,
    Histogram,
    generate_latest,
)

# Seconds. Dense around the 1-50 ms range where solves actually land.
_LATENCY_BUCKETS = (
    0.0005, 0.001, 0.0025, 0.005, 0.0075, 0.01, 0.025, 0.05, 0.1, 0.25, 0.5, 1.0, 2.5, 5.0, 10.0,
)  # fmt: skip

OUTCOMES = ("solved", "invalid", "overload", "timeout", "fault")

CONTENT_TYPE = CONTENT_TYPE_LATEST


class PromMetrics:
    def __init__(self, solver: str) -> None:
        self.registry = CollectorRegistry()
        r = self.registry
        self.requests = Counter(
            "twistd_requests", "Solve requests by outcome", ["outcome"], registry=r
        )
        for outcome in OUTCOMES:  # export zeros so rate() works before the first error
            self.requests.labels(outcome)
        self.request_seconds = Histogram(
            "twistd_request_duration_seconds",
            "End-to-end /solve latency for successful requests",
            buckets=_LATENCY_BUCKETS,
            registry=r,
        )
        self.solve_seconds = Histogram(
            "twistd_solve_duration_seconds",
            "Time spent inside the solver (excludes queueing)",
            buckets=_LATENCY_BUCKETS,
            registry=r,
        )
        self.queue_seconds = Histogram(
            "twistd_queue_wait_seconds",
            "Time a request waited for a solver thread or batch",
            buckets=_LATENCY_BUCKETS,
            registry=r,
        )
        self.moves = Histogram(
            "twistd_solution_moves",
            "Solution length in moves",
            buckets=tuple(range(0, 27)),
            registry=r,
        )
        self.cache_hits = Counter("twistd_cache_hits", "Solutions served from cache", registry=r)
        self.inflight = Gauge("twistd_inflight", "Solves admitted and not finished", registry=r)
        info = Gauge("twistd_solver_info", "Active solver backend", ["solver"], registry=r)
        info.labels(solver).set(1)

    def observe_solve(
        self, *, total_ms: float, solve_ms: float, queue_ms: float, moves: int, cached: bool
    ) -> None:
        self.requests.labels("solved").inc()
        self.request_seconds.observe(total_ms / 1000)
        self.moves.observe(moves)
        if cached:
            self.cache_hits.inc()
        else:
            self.solve_seconds.observe(solve_ms / 1000)
            self.queue_seconds.observe(queue_ms / 1000)

    def outcome(self, name: str) -> None:
        self.requests.labels(name).inc()

    def render(self, inflight: int) -> bytes:
        self.inflight.set(inflight)
        return generate_latest(self.registry)
