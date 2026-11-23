"""Scan a real cube with a webcam (or photos) and solve it.

    python -m scanner.scan                    # webcam, guided capture
    python -m scanner.scan --images photos/   # U.jpg R.jpg F.jpg D.jpg L.jpg B.jpg
    python -m scanner.scan --demo             # synthetic photos, no camera needed
    python -m scanner.scan --url http://localhost:8000   # solve via the running service

Webcam controls: SPACE capture face, BACKSPACE redo previous face, Q/ESC quit.
On the review screen: click a sticker to cycle its color, ENTER to solve.
"""

from __future__ import annotations

import argparse
import json
import sys
import urllib.request
from pathlib import Path

import cv2
import numpy as np

from scanner.colors import FACES, Box, classify, sample_face
from scanner.render import draw_net, net_sticker_rects, synthetic_face
from twistd.cube import SOLVED, InvalidCubeError, apply_moves, random_scramble, validate_facelets

# Friendly capture order: spin the cube left for the 4 side faces, then tilt.
# Each instruction keeps the face in the orientation the facelet format expects.
SCAN_STEPS: list[tuple[str, str]] = [
    ("F", "Front face toward camera, top face up"),
    ("R", "Turn the cube left: right face toward camera, top up"),
    ("B", "Turn left again: back face toward camera, top up"),
    ("L", "Turn left again: left face toward camera, top up"),
    ("U", "Back to front, then tilt the TOP toward camera (front face at bottom)"),
    ("D", "Back to front, then tilt the BOTTOM toward camera (front face at top)"),
]

WINDOW = "twistd scanner"


# --- solving ---------------------------------------------------------------


def solve(facelets: str, solver_name: str, url: str | None) -> str:
    validate_facelets(facelets)
    if url:
        req = urllib.request.Request(  # noqa: S310 - user-supplied local service URL
            url.rstrip("/") + "/solve",
            data=json.dumps({"cube": facelets}).encode(),
            headers={"content-type": "application/json"},
        )
        with urllib.request.urlopen(req, timeout=10) as resp:  # noqa: S310
            return str(json.load(resp)["solution"])

    from twistd.solvers import get_solver

    try:
        solver = get_solver(solver_name)
    except (FileNotFoundError, OSError):
        print("C++ engine not built, falling back to kociemba", file=sys.stderr)
        solver = get_solver("kociemba")
    solver.warmup()
    return solver.solve(facelets)


# --- capture ---------------------------------------------------------------


def centered_box(shape: tuple[int, ...], frac: float = 0.55) -> Box:
    h, w = shape[:2]
    size = int(min(h, w) * frac)
    return (w - size) // 2, (h - size) // 2, size


def draw_overlay(frame: np.ndarray, box: Box, samples: np.ndarray, text: str) -> None:
    x, y, s = box
    for i in range(4):
        cv2.line(frame, (x + i * s // 3, y), (x + i * s // 3, y + s), (255, 255, 255), 1)
        cv2.line(frame, (x, y + i * s // 3), (x + s, y + i * s // 3), (255, 255, 255), 1)
    # Live preview of what each cell is reading, top-left corner.
    bgr = cv2.cvtColor(samples.reshape(3, 3, 3).astype(np.uint8), cv2.COLOR_LAB2BGR)
    preview = cv2.resize(bgr, (90, 90), interpolation=cv2.INTER_NEAREST)
    frame[10:100, 10:100] = preview
    cv2.putText(
        frame,
        text,
        (10, frame.shape[0] - 15),
        cv2.FONT_HERSHEY_SIMPLEX,
        0.6,
        (255, 255, 255),
        2,
        cv2.LINE_AA,
    )


def capture_webcam(camera: int) -> np.ndarray | None:
    cap = cv2.VideoCapture(camera)
    if not cap.isOpened():
        print(f"could not open camera {camera}", file=sys.stderr)
        return None
    samples: dict[str, np.ndarray] = {}
    step = 0
    try:
        while step < len(SCAN_STEPS):
            ok, frame = cap.read()
            if not ok:
                print("camera read failed", file=sys.stderr)
                return None
            frame = cv2.flip(frame, 1)  # mirror, so moving the cube feels natural
            box = centered_box(frame.shape)
            live = sample_face(cv2.flip(frame, 1), _unmirror(box, frame.shape))
            face, text = SCAN_STEPS[step]
            draw_overlay(frame, box, live, f"[{step + 1}/6 {face}] {text}  (SPACE)")
            cv2.imshow(WINDOW, frame)
            key = cv2.waitKey(1) & 0xFF
            if key in (ord("q"), 27):
                return None
            if key == ord(" "):
                samples[face] = live
                step += 1
            elif key == 8 and step > 0:  # backspace
                step -= 1
    finally:
        cap.release()
    return np.concatenate([samples[f] for f in FACES])


def _unmirror(box: Box, shape: tuple[int, ...]) -> Box:
    # The overlay is drawn on the mirrored frame; sample from the original.
    x, y, s = box
    return shape[1] - x - s, y, s


def load_images(folder: Path) -> np.ndarray:
    out = []
    for f in FACES:
        path = next(
            (p for p in folder.glob(f"{f}.*") if p.suffix.lower() in {".jpg", ".jpeg", ".png"}),
            None,
        )
        if path is None:
            raise FileNotFoundError(f"missing {f}.jpg/.png in {folder}")
        img = cv2.imread(str(path))
        if img is None:
            raise ValueError(f"could not read {path}")
        out.append(sample_face(img, centered_box(img.shape, frac=0.9)))
    return np.concatenate(out)


# --- review (click to fix) -------------------------------------------------


def review(facelets: str, samples: np.ndarray, suspicious: set[int]) -> str | None:
    """Show the scanned net; click a sticker to cycle its face; ENTER accepts."""
    labels = list(facelets)
    # Draw each face in its actual scanned center color.
    centers = samples[[9 * f + 4 for f in range(6)]].astype(np.uint8).reshape(6, 1, 3)
    bgr = cv2.cvtColor(centers, cv2.COLOR_LAB2BGR).reshape(6, 3)
    face_colors = {f: tuple(int(v) for v in bgr[i]) for i, f in enumerate(FACES)}
    rects = net_sticker_rects()

    def on_click(event: int, x: int, y: int, *_: object) -> None:
        if event != cv2.EVENT_LBUTTONDOWN:
            return
        for idx, (rx, ry, rw, rh) in enumerate(rects):
            if rx <= x < rx + rw and ry <= y < ry + rh and idx % 9 != 4:  # centers fixed
                labels[idx] = FACES[(FACES.index(labels[idx]) + 1) % 6]
                suspicious.discard(idx)

    cv2.namedWindow(WINDOW)
    cv2.setMouseCallback(WINDOW, on_click)
    while True:
        img = draw_net("".join(labels), face_colors, suspicious)
        cv2.putText(
            img,
            "click to fix, ENTER to solve",
            (10, img.shape[0] - 4),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.4,
            (200, 200, 200),
            1,
            cv2.LINE_AA,
        )
        cv2.imshow(WINDOW, cv2.resize(img, None, fx=2, fy=2, interpolation=cv2.INTER_NEAREST))
        key = cv2.waitKey(30) & 0xFF
        if key in (13, 10):
            return "".join(labels)
        if key in (ord("q"), 27):
            return None


# --- main ------------------------------------------------------------------


def demo_samples(seed: int) -> tuple[np.ndarray, str]:
    rng = np.random.default_rng(seed)
    import random

    cube = apply_moves(SOLVED, random_scramble(30, random.Random(seed)))
    out = []
    for f in range(6):
        img, box = synthetic_face(cube[9 * f : 9 * f + 9], rng)
        out.append(sample_face(img, box))
    return np.concatenate(out), cube


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--images", type=Path, help="folder with U/R/F/D/L/B photos")
    ap.add_argument("--demo", action="store_true", help="scan synthetic photos")
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--camera", type=int, default=0)
    ap.add_argument("--solver", default="cpp", help="cpp (default) or kociemba")
    ap.add_argument("--url", help="solve via a running twistd service instead")
    ap.add_argument("--no-review", action="store_true", help="skip the click-to-fix screen")
    args = ap.parse_args(argv)

    truth = None
    if args.demo:
        samples, truth = demo_samples(args.seed)
        args.no_review = True
    elif args.images:
        samples = load_images(args.images)
    else:
        captured = capture_webcam(args.camera)
        if captured is None:
            return 1
        samples = captured

    result = classify(samples)
    facelets = result.facelets
    suspicious = set(result.least_confident(3))

    while True:
        if not args.no_review:
            reviewed = review(facelets, samples, suspicious)
            if reviewed is None:
                return 1
            facelets = reviewed
        print(f"scanned: {facelets}")
        if truth is not None:
            print(f"actual:  {truth}  ({'match' if truth == facelets else 'MISMATCH'})")
        try:
            solution = solve(facelets, args.solver, args.url)
            break
        except InvalidCubeError as exc:
            print(f"invalid scan: {exc}", file=sys.stderr)
            if args.no_review:
                return 1
            print("fix the highlighted stickers and press ENTER again", file=sys.stderr)

    print(f"solution ({len(solution.split())} moves): {solution or '(already solved)'}")
    cv2.destroyAllWindows()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
