"""Static checks on deploy/gke: k8s schemas, PromQL syntax, metric names exist."""

from __future__ import annotations

import json
import re
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

# Optional deps (installed in the native CI job, not in the Docker test image).
yaml = pytest.importorskip("yaml")
kv = pytest.importorskip("kubernetes_validate")
promql = pytest.importorskip("promql_parser")

GKE = Path(__file__).resolve().parents[1] / "deploy" / "gke"
CORE = ["namespace.yaml", "deployment.yaml", "service.yaml", "hpa.yaml", "pdb.yaml",
        "loadtest-job.yaml"]  # fmt: skip


@pytest.mark.parametrize("name", CORE)
def test_manifest_matches_k8s_schema(name: str) -> None:
    for doc in yaml.safe_load_all((GKE / name).read_text()):
        kv.validate(doc, "1.31", strict=True)


def test_kustomization_resources_exist() -> None:
    k = yaml.safe_load((GKE / "kustomization.yaml").read_text())
    for res in k["resources"]:
        assert (GKE / res).exists(), res


def _queries() -> list[str]:
    rules = yaml.safe_load((GKE / "rules.yaml").read_text())
    exprs = [r["expr"] for g in rules["spec"]["groups"] for r in g["rules"]]
    dash = json.loads((GKE / "dashboard.json").read_text())
    exprs += [
        ds["timeSeriesQuery"]["prometheusQuery"]
        for t in dash["mosaicLayout"]["tiles"]
        for ds in t["widget"]["xyChart"]["dataSets"]
    ]
    return exprs


def test_promql_parses() -> None:
    for expr in _queries():
        promql.parse(expr)


def test_queries_only_use_exported_metrics(client: TestClient) -> None:
    client.post("/solve", json={"cube": "DRLUUBFBRBLURRLRUBLRDDFDLFUFUFFDBRDUBRUFLLFDDBFLUBLRBD"})
    text = client.get("/metrics/prometheus").text
    exported = {
        line.split("{")[0].split(" ")[0]
        for line in text.splitlines()
        if line and not line.startswith("#")
    }
    used = set(re.findall(r"\b(twistd_[a-z_]+)", " ".join(_queries())))
    assert used <= exported, used - exported
