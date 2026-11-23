from __future__ import annotations

from fastapi.testclient import TestClient

README_CUBE = "DRLUUBFBRBLURRLRUBLRDDFDLFUFUFFDBRDUBRUFLLFDDBFLUBLRBD"


def _sample(text: str, name: str) -> float:
    for line in text.splitlines():
        if line.startswith(name + " ") or line.startswith(name + "{"):
            return float(line.rsplit(" ", 1)[1])
    raise AssertionError(f"{name} not found")


def test_prometheus_exposition(client: TestClient) -> None:
    before = client.get("/metrics/prometheus").text
    client.post("/solve", json={"cube": README_CUBE})
    client.post("/solve", json={"cube": "nope"})
    resp = client.get("/metrics/prometheus")
    assert resp.status_code == 200
    assert resp.headers["content-type"].startswith("text/plain")
    text = resp.text

    solved = 'twistd_requests_total{outcome="solved"}'
    invalid = 'twistd_requests_total{outcome="invalid"}'
    assert _sample(text, solved) == _sample(before, solved) + 1
    assert _sample(text, invalid) == _sample(before, invalid) + 1
    # Histograms export cumulative buckets, so p99 can be aggregated across pods.
    assert 'twistd_request_duration_seconds_bucket{le="+Inf"}' in text
    assert "twistd_solver_info{solver=" in text
    assert "twistd_inflight" in text
