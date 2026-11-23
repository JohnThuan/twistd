"""Tests for the C++ engine. Skipped if the shared library hasn't been built."""

from __future__ import annotations

import random

import pytest
from fastapi.testclient import TestClient

from twistd.config import Settings
from twistd.cube import (
    SOLVED,
    MalformedCubeError,
    UnsolvableCubeError,
    apply_moves,
    random_scramble,
)
from twistd.main import create_app

cpp = pytest.importorskip("twistd.solvers.cpp_solver")

try:
    cpp.find_library()
except FileNotFoundError:
    pytest.skip("C++ engine not built", allow_module_level=True)


@pytest.fixture(scope="module")
def solver() -> cpp.CppSolver:
    s = cpp.CppSolver()
    s.warmup()
    return s


def test_move_semantics_match_python_model(solver: cpp.CppSolver) -> None:
    # The C++ cubie model and the Python facelet model were written independently;
    # they must agree on what every move does.
    rng = random.Random(0)
    for _ in range(300):
        seq = random_scramble(rng.randint(1, 30), rng)
        assert solver.engine.apply(SOLVED, seq) == apply_moves(SOLVED, seq)


def test_solves_random_scrambles(solver: cpp.CppSolver) -> None:
    rng = random.Random(1)
    for _ in range(100):
        cube = apply_moves(SOLVED, random_scramble(30, rng))
        solution = solver.solve(cube)
        assert len(solution.split()) <= solver.max_length
        assert apply_moves(cube, solution) == SOLVED


def test_solved_cube_needs_no_moves(solver: cpp.CppSolver) -> None:
    assert solver.solve(SOLVED) == ""


def test_rejects_unsolvable(solver: cpp.CppSolver) -> None:
    flipped = list(SOLVED)
    flipped[1], flipped[46] = flipped[46], flipped[1]  # flip the UB edge in place
    with pytest.raises(UnsolvableCubeError):
        solver.solve("".join(flipped))


def test_rejects_malformed(solver: cpp.CppSolver) -> None:
    with pytest.raises(MalformedCubeError):
        solver.solve("UUU")


def test_api_with_cpp_solver() -> None:
    cube = "DRLUUBFBRBLURRLRUBLRDDFDLFUFUFFDBRDUBRUFLLFDDBFLUBLRBD"
    with TestClient(create_app(Settings(solver="cpp"))) as client:
        resp = client.post("/solve", json={"cube": cube})
    assert resp.status_code == 200
    body = resp.json()
    assert body["solver"] == "cpp"
    assert apply_moves(cube, body["solution"]) == SOLVED
