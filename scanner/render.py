"""Drawing helpers: the 2D cube net preview, and synthetic face photos for tests/demo."""

from __future__ import annotations

import cv2
import numpy as np
from numpy.typing import NDArray

FACES = "URFDLB"

# Typical sticker colors (BGR) for the standard Western color scheme.
# Only used for drawing; classification never relies on these.
DISPLAY_BGR = {
    "U": (245, 245, 245),  # white
    "R": (40, 40, 200),  # red
    "F": (60, 170, 40),  # green
    "D": (40, 220, 240),  # yellow
    "L": (30, 130, 250),  # orange
    "B": (200, 90, 20),  # blue
}

# Where each face sits in the net, in units of faces:   U / L F R B / D
NET_POS = {"U": (1, 0), "L": (0, 1), "F": (1, 1), "R": (2, 1), "B": (3, 1), "D": (1, 2)}


def net_sticker_rects(cell: int = 28, margin: int = 10) -> list[tuple[int, int, int, int]]:
    """(x, y, w, h) of each of the 54 stickers in the net image, in facelet order."""
    rects = []
    for f in FACES:
        fx, fy = NET_POS[f]
        for i in range(9):
            r, c = divmod(i, 3)
            x = margin + (3 * fx + c) * cell
            y = margin + (3 * fy + r) * cell
            rects.append((x, y, cell, cell))
    return rects


def draw_net(
    facelets: str,
    face_colors: dict[str, tuple[int, int, int]] | None = None,
    highlight: set[int] | None = None,
    cell: int = 28,
    margin: int = 10,
) -> NDArray[np.uint8]:
    colors = face_colors or DISPLAY_BGR
    img = np.full((margin * 2 + 9 * cell, margin * 2 + 12 * cell, 3), 30, np.uint8)
    for idx, (x, y, w, h) in enumerate(net_sticker_rects(cell, margin)):
        cv2.rectangle(img, (x + 1, y + 1), (x + w - 2, y + h - 2), colors[facelets[idx]], -1)
        if highlight and idx in highlight:
            cv2.rectangle(img, (x, y), (x + w - 1, y + h - 1), (0, 0, 255), 2)
    return img


def synthetic_face(
    stickers: str,
    rng: np.random.Generator,
    size: int = 300,
    noise: float = 6.0,
    light_gradient: float = 0.25,
) -> tuple[NDArray[np.uint8], tuple[int, int, int]]:
    """Fake photo of one face: 9 stickers with per-sticker shade jitter, sensor
    noise and an uneven lighting gradient. Returns (image, grid box)."""
    img = np.full((size + 80, size + 80, 3), 90, np.float32)
    x0 = y0 = 40
    cell = size / 3
    for i, ch in enumerate(stickers):
        r, c = divmod(i, 3)
        base = np.array(DISPLAY_BGR[ch], np.float32) + rng.normal(0, 8, 3)
        x1, y1 = int(x0 + c * cell + 6), int(y0 + r * cell + 6)
        x2, y2 = int(x0 + (c + 1) * cell - 6), int(y0 + (r + 1) * cell - 6)
        img[y1:y2, x1:x2] = base
    # Lighting falls off from top-left to bottom-right.
    yy, xx = np.mgrid[0 : img.shape[0], 0 : img.shape[1]]
    shade = 1.0 - light_gradient * (xx + yy) / (img.shape[0] + img.shape[1])
    img = img * shade[..., None] + rng.normal(0, noise, img.shape)
    return np.clip(img, 0, 255).astype(np.uint8), (x0, y0, size)
