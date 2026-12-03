"""Sticker sampling and color classification. Pure functions, no camera needed.

Pipeline per scan: 6 face images -> 54 LAB colors -> 54 face labels (a facelet string).

Why these choices:

- LAB instead of RGB/HSV: Euclidean distance in LAB roughly matches how different
  two colors look, so red vs. orange (the classic failure) separates better.
  HSV hue thresholds break as soon as the lighting changes.
- Classify relative to the 6 *center* stickers instead of fixed reference colors:
  centers never move, so they're a free per-scan calibration for whatever
  lighting and sticker shades this particular cube has.
- Balanced assignment instead of nearest-center: every color appears exactly 9
  times on a real cube. Solving it as an assignment problem (Hungarian algorithm)
  enforces that, so one ambiguous orange sticker can't steal a red slot when the
  other 8 reds are unambiguous.
"""

from __future__ import annotations

from dataclasses import dataclass

import cv2
import numpy as np
from numpy.typing import NDArray
from scipy.optimize import linear_sum_assignment

FACES = "URFDLB"

Box = tuple[int, int, int]  # x, y, size (square grid region in the image)


def sample_face(image_bgr: NDArray[np.uint8], box: Box, patch_frac: float = 0.3) -> NDArray:
    """Mean LAB color of the middle of each of the 9 cells, row by row.

    Only the central `patch_frac` of each cell is used, which skips the black
    plastic between stickers and most edge glare. The median (not mean) of the
    patch ignores specular highlights.
    """
    x, y, size = box
    cell = size / 3
    half = max(1, int(cell * patch_frac / 2))
    lab = cv2.cvtColor(image_bgr, cv2.COLOR_BGR2LAB).astype(np.float32)
    out = np.empty((9, 3), dtype=np.float32)
    for r in range(3):
        for c in range(3):
            cx = int(x + (c + 0.5) * cell)
            cy = int(y + (r + 0.5) * cell)
            patch = lab[cy - half : cy + half + 1, cx - half : cx + half + 1]
            out[3 * r + c] = np.median(patch.reshape(-1, 3), axis=0)
    return out


@dataclass(frozen=True)
class Classification:
    facelets: str  # 54 chars in URFDLB order
    confidence: NDArray  # per sticker, 0..1: margin between best and runner-up face

    def least_confident(self, n: int = 3) -> list[int]:
        return [int(i) for i in np.argsort(self.confidence)[:n]]


def classify(samples: NDArray) -> Classification:
    """Label 54 LAB samples (faces in URFDLB order, 9 each) with face letters."""
    if samples.shape != (54, 3):
        raise ValueError(f"expected 54x3 samples, got {samples.shape}")
    centers = samples[[9 * f + 4 for f in range(6)]]  # (6, 3)
    dist = np.linalg.norm(samples[:, None, :] - centers[None, :, :], axis=2)  # (54, 6)

    # Each face is a "bin" with 9 slots; assign stickers to slots at minimum total distance.
    cost = np.repeat(dist, 9, axis=1)  # (54, 54)
    rows, cols = linear_sum_assignment(cost)
    labels = np.empty(54, dtype=np.int64)
    labels[rows] = cols // 9

    # Confidence: how much closer the chosen face is than the next-best face.
    chosen = dist[np.arange(54), labels]
    others = dist.copy()
    others[np.arange(54), labels] = np.inf
    runner_up = others.min(axis=1)
    confidence = np.clip((runner_up - chosen) / (runner_up + 1e-6), 0.0, 1.0)

    facelets = "".join(FACES[i] for i in labels)
    return Classification(facelets, confidence)
