"""Interactive piecewise-linear tone curve editor."""

from __future__ import annotations

import tkinter as tk
from tkinter import ttk
from typing import Callable, Sequence

import numpy as np

from .constants import CURVE_POINT_LIMIT, IDENTITY_CURVE
from .process import lut_from_points


class CurveEditor(tk.Frame):
    def __init__(
        self,
        master: tk.Misc,
        title: str,
        color: str,
        on_change: Callable[[], None],
        size: int = 220,
    ) -> None:
        super().__init__(master)
        self._color = color
        self._on_change = on_change
        self._size = size
        self._pad = 18
        self._points: list[list[int]] = [list(IDENTITY_CURVE[0]), list(IDENTITY_CURVE[1])]
        self._histogram: np.ndarray | None = None
        self._drag_index: int | None = None
        self._lut = lut_from_points(self._points)

        header = tk.Frame(self)
        header.pack(fill=tk.X)
        tk.Label(header, text=title, font=("Segoe UI", 9, "bold"), fg=color).pack(
            side=tk.LEFT
        )
        ttk.Button(header, text="Reset", command=self.reset, width=6).pack(side=tk.RIGHT)

        self.canvas = tk.Canvas(
            self,
            width=size + self._pad * 2,
            height=size + self._pad * 2,
            highlightthickness=1,
            highlightbackground="#888888",
            bg="#f7f7f7",
        )
        self.canvas.pack(padx=2, pady=2)
        self.canvas.bind("<Button-1>", self._on_press)
        self.canvas.bind("<B1-Motion>", self._on_drag)
        self.canvas.bind("<ButtonRelease-1>", self._on_release)
        self.canvas.bind("<Double-Button-1>", self._on_delete)
        self.canvas.bind("<Button-3>", self._on_delete)
        self.redraw()

    def points(self) -> list[tuple[int, int]]:
        return [(int(x), int(y)) for x, y in self._points]

    def lut(self) -> np.ndarray:
        return self._lut

    def set_points(self, points: Sequence[tuple[int, int]], notify: bool = False) -> None:
        cleaned = [[int(x), int(y)] for x, y in points]
        cleaned.sort(key=lambda item: item[0])
        if not cleaned or cleaned[0][0] != 0:
            cleaned.insert(0, [0, cleaned[0][1] if cleaned else 0])
        if cleaned[-1][0] != 255:
            cleaned.append([255, cleaned[-1][1]])
        self._points = cleaned
        self._rebuild(notify=notify)

    def set_histogram(self, counts: np.ndarray | None) -> None:
        self._histogram = counts
        self.redraw()

    def reset(self) -> None:
        self.set_points(IDENTITY_CURVE, notify=True)

    def _plot_x(self, value: int) -> float:
        return self._pad + value * self._size / 255.0

    def _plot_y(self, value: int) -> float:
        return self._pad + (255 - value) * self._size / 255.0

    def _from_canvas(self, x: float, y: float) -> tuple[int, int]:
        vx = int(round((x - self._pad) * 255.0 / self._size))
        vy = int(round(255.0 - (y - self._pad) * 255.0 / self._size))
        return max(0, min(255, vx)), max(0, min(255, vy))

    def _nearest_point(self, x: float, y: float, radius: float = 10.0) -> int | None:
        best = None
        best_dist = radius * radius
        for index, (px, py) in enumerate(self._points):
            dx = self._plot_x(px) - x
            dy = self._plot_y(py) - y
            dist = dx * dx + dy * dy
            if dist <= best_dist:
                best = index
                best_dist = dist
        return best

    def _rebuild(self, notify: bool) -> None:
        self._lut = lut_from_points(self.points())
        self.redraw()
        if notify:
            self._on_change()

    def redraw(self) -> None:
        c = self.canvas
        c.delete("all")
        x0, y0 = self._pad, self._pad
        x1, y1 = self._pad + self._size, self._pad + self._size
        c.create_rectangle(x0, y0, x1, y1, fill="#ffffff", outline="#b0b0b0")
        for step in range(1, 4):
            pos = x0 + self._size * step / 4.0
            c.create_line(pos, y0, pos, y1, fill="#e4e4e4")
            pos = y0 + self._size * step / 4.0
            c.create_line(x0, pos, x1, pos, fill="#e4e4e4")
        c.create_line(x0, y1, x1, y0, fill="#d0d0d0")
        if self._histogram is not None and self._histogram.max() > 0:
            peak = float(self._histogram.max())
            hist_path = [x0, y1]
            for i, count in enumerate(self._histogram.tolist()):
                hx = self._plot_x(i)
                hy = y1 - (count / peak) * self._size * 0.35
                hist_path.extend((hx, hy))
            hist_path.extend((x1, y1))
            c.create_polygon(hist_path, fill="#d9d9d9", outline="")
        curve = []
        for i, value in enumerate(self._lut.tolist()):
            curve.extend((self._plot_x(i), self._plot_y(value)))
        c.create_line(*curve, fill=self._color, width=2, smooth=False)
        for px, py in self._points:
            cx, cy = self._plot_x(px), self._plot_y(py)
            c.create_oval(cx - 4, cy - 4, cx + 4, cy + 4, fill="#ffffff", outline=self._color, width=2)
        c.create_text(x0, y1 + 12, text="in", anchor="w", fill="#666666", font=("Segoe UI", 8))
        c.create_text(x0 - 4, y0, text="out", anchor="e", fill="#666666", font=("Segoe UI", 8))

    def _on_press(self, event: tk.Event) -> None:
        found = self._nearest_point(event.x, event.y)
        if found is not None:
            self._drag_index = found
            return
        if len(self._points) >= CURVE_POINT_LIMIT:
            return
        x, y = self._from_canvas(event.x, event.y)
        if x <= 0 or x >= 255:
            return
        for px, _ in self._points:
            if abs(px - x) < 2:
                return
        self._points.append([x, y])
        self._points.sort(key=lambda item: item[0])
        self._drag_index = next(
            i for i, point in enumerate(self._points) if point[0] == x
        )
        self._rebuild(notify=True)

    def _on_drag(self, event: tk.Event) -> None:
        if self._drag_index is None:
            return
        x, y = self._from_canvas(event.x, event.y)
        if self._drag_index == 0:
            x = 0
        elif self._drag_index == len(self._points) - 1:
            x = 255
        else:
            left = self._points[self._drag_index - 1][0] + 1
            right = self._points[self._drag_index + 1][0] - 1
            x = min(max(x, left), right)
        self._points[self._drag_index] = [x, y]
        self._rebuild(notify=True)

    def _on_release(self, _event: tk.Event) -> None:
        self._drag_index = None

    def _on_delete(self, event: tk.Event) -> None:
        found = self._nearest_point(event.x, event.y)
        if found is None or found in (0, len(self._points) - 1):
            return
        del self._points[found]
        self._drag_index = None
        self._rebuild(notify=True)
