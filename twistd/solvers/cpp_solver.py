"""Solver backed by twistd's own C++ two-phase engine (see engine/).

The engine is a shared library with a plain C ABI, loaded with ctypes:

- vs. a pybind11/cffi extension: no compiled binding layer or extra build
  dependency; the library is just a .so/.dll/.dylib next to the service.
- ctypes releases the GIL for the duration of each foreign call, so the
  service's solver thread pool gets real parallelism across CPU cores.
"""

from __future__ import annotations

import ctypes
import os
import sys
from pathlib import Path

from twistd.cube import MalformedCubeError, UnsolvableCubeError
from twistd.solvers.base import Solver

_ERR_MALFORMED = -1
_ERR_UNSOLVABLE = -2
_ERR_NOT_FOUND = -3

_REPO_ROOT = Path(__file__).resolve().parents[2]


def _library_name() -> str:
    if sys.platform == "win32":
        return "twistd_engine.dll"
    if sys.platform == "darwin":
        return "libtwistd_engine.dylib"
    return "libtwistd_engine.so"


def find_library() -> Path:
    """TWISTD_ENGINE_LIB if set, else the default CMake build locations."""
    env = os.getenv("TWISTD_ENGINE_LIB")
    if env:
        return Path(env)
    name = _library_name()
    candidates = [
        _REPO_ROOT / "engine" / "build" / name,
        _REPO_ROOT / "engine" / "build" / "Release" / name,  # MSVC multi-config
        Path("/usr/local/lib") / name,
    ]
    for path in candidates:
        if path.exists():
            return path
    raise FileNotFoundError(
        f"C++ engine library {name} not found; build it with "
        "`cmake -S engine -B engine/build && cmake --build engine/build` "
        "or set TWISTD_ENGINE_LIB"
    )


class EngineLibrary:
    """Thin typed wrapper over the C ABI in engine/include/twistd/twistd_c.h."""

    def __init__(self, path: Path | None = None) -> None:
        self._lib = ctypes.CDLL(str(path or find_library()))
        self._lib.twistd_init.argtypes = [ctypes.POINTER(ctypes.c_double)]
        self._lib.twistd_init.restype = ctypes.c_longlong
        self._lib.twistd_solve.argtypes = [
            ctypes.c_char_p,
            ctypes.c_int,
            ctypes.c_double,
            ctypes.c_char_p,
            ctypes.c_int,
            ctypes.POINTER(ctypes.c_ulonglong),
            ctypes.c_char_p,
            ctypes.c_int,
        ]
        self._lib.twistd_solve.restype = ctypes.c_int
        self._lib.twistd_apply.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p]
        self._lib.twistd_apply.restype = ctypes.c_int

    def init(self) -> tuple[int, float]:
        """Build tables; returns (bytes, build_ms)."""
        build_ms = ctypes.c_double()
        size = self._lib.twistd_init(ctypes.byref(build_ms))
        return int(size), build_ms.value

    def solve(self, cube: str, max_length: int, timeout_ms: float) -> tuple[str, int]:
        """Returns (solution, nodes expanded). Raises InvalidCubeError subclasses."""
        out = ctypes.create_string_buffer(256)
        err = ctypes.create_string_buffer(128)
        nodes = ctypes.c_ulonglong()
        rc = self._lib.twistd_solve(
            cube.encode(),
            max_length,
            timeout_ms,
            out,
            len(out),
            ctypes.byref(nodes),
            err,
            len(err),
        )
        if rc >= 0:
            return out.value.decode(), int(nodes.value)
        reason = err.value.decode() or "invalid cube"
        if rc == _ERR_MALFORMED:
            raise MalformedCubeError(reason)
        if rc == _ERR_UNSOLVABLE:
            raise UnsolvableCubeError(f"cube state is not solvable ({reason})")
        if rc == _ERR_NOT_FOUND:
            raise UnsolvableCubeError("no solution found within the search limits")
        raise RuntimeError(f"twistd engine error {rc}")

    def apply(self, cube: str, moves: str) -> str:
        out = ctypes.create_string_buffer(55)
        rc = self._lib.twistd_apply(cube.encode(), moves.encode(), out)
        if rc != 0:
            raise ValueError(f"twistd_apply failed with code {rc}")
        return out.value.decode()


class CppSolver(Solver):
    """Two-phase IDA* in C++. Anytime search: returns once a solution of at most
    `max_length` moves is found, or the best found when `timeout_ms` runs out."""

    name = "cpp"

    def __init__(self, max_length: int | None = None, timeout_ms: float | None = None) -> None:
        self.max_length = max_length or int(os.getenv("CPP_MAX_LENGTH", "22"))
        self.timeout_ms = timeout_ms or float(os.getenv("CPP_TIMEOUT_MS", "1000"))
        self.engine = EngineLibrary()

    def warmup(self) -> None:
        self.engine.init()

    def solve(self, cube: str) -> str:
        solution, _nodes = self.engine.solve(cube, self.max_length, self.timeout_ms)
        return solution
