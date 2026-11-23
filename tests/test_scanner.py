"""Scanner tests on synthetic photos. Skipped if OpenCV/SciPy aren't installed."""

from __future__ import annotations

import random

import numpy as np
import pytest

pytest.importorskip("cv2")
pytest.importorskip("scipy")

from scanner.colors import classify, sample_face
from scanner.render import synthetic_face
from twistd.cube import SOLVED, apply_moves, random_scramble


def _scan(cube: str, rng: np.random.Generator, **kw: float) -> str:
    samples = []
    for f in range(6):
        img, box = synthetic_face(cube[9 * f : 9 * f + 9], rng, **kw)
        samples.append(sample_face(img, box))
    return classify(np.concatenate(samples)).facelets


@pytest.mark.parametrize("seed", range(20))
def test_reads_scrambled_cube(seed: int) -> None:
    cube = apply_moves(SOLVED, random_scramble(30, random.Random(seed)))
    assert _scan(cube, np.random.default_rng(seed)) == cube


def test_survives_harsh_lighting_and_noise() -> None:
    rng = np.random.default_rng(99)
    ok = 0
    for seed in range(20):
        cube = apply_moves(SOLVED, random_scramble(30, random.Random(seed)))
        ok += _scan(cube, rng, noise=14.0, light_gradient=0.45) == cube
    assert ok >= 18  # a stray misread is what the click-to-fix screen is for


def test_balanced_assignment_fixes_ambiguous_sticker() -> None:
    # Nine stickers per color, but one red sticker reads slightly closer to orange
    # than to red. Nearest-center would give 10 oranges; the assignment keeps 9/9.
    centers = {  # LAB-ish values per face
        "U": (250, 128, 128),
        "R": (110, 185, 160),
        "F": (140, 80, 170),
        "D": (230, 110, 210),
        "L": (165, 165, 190),
        "B": (90, 140, 70),
    }
    cube = apply_moves(SOLVED, random_scramble(30, random.Random(3)))
    samples = np.array([centers[ch] for ch in cube], dtype=np.float32)
    victim = next(i for i, ch in enumerate(cube) if ch == "R" and i % 9 != 4)
    r, o = np.array(centers["R"], np.float32), np.array(centers["L"], np.float32)
    samples[victim] = r + 0.52 * (o - r)  # just past the midpoint toward orange
    # Make the real oranges unambiguous so the 9-per-color constraint decides.
    result = classify(samples)
    assert result.facelets == cube
    assert victim in result.least_confident(3)
