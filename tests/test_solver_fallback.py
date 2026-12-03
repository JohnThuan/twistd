from __future__ import annotations

import pytest
from fastapi.testclient import TestClient

from twistd.config import Settings
from twistd.main import create_app


def test_default_solver_falls_back_when_engine_missing(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("TWISTD_ENGINE_LIB", "/nonexistent/libtwistd_engine.so")
    with TestClient(create_app(Settings(solver="cpp"))) as client:
        assert client.get("/metrics").json()["solver"]["name"] == "kociemba"


def test_explicit_solver_does_not_fall_back(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("TWISTD_ENGINE_LIB", "/nonexistent/libtwistd_engine.so")
    with pytest.raises(OSError), TestClient(create_app(Settings(solver_fallback=None))):
        pass


def test_explicit_env_disables_fallback(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("SOLVER", "cpp")
    assert Settings.from_env().solver_fallback is None
    monkeypatch.delenv("SOLVER")
    assert Settings.from_env().solver_fallback == "kociemba"
