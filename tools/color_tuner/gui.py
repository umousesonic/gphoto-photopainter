"""PhotoPainter color tuner GUI."""

from __future__ import annotations

import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
from typing import Optional

import numpy as np
from PIL import Image, ImageTk, ImageOps

from .constants import (
    ADJUSTMENT_MAXIMUM,
    ADJUSTMENT_NEUTRAL,
    DISPLAY_HEIGHT,
    DISPLAY_WIDTH,
    PALETTE_NAMES,
)
from .curve_widget import CurveEditor
from .embed import embed_preset
from .fetch import AlbumSession, FetchError, download_jpeg, load_album
from .preset import ColorPreset, load_preset, save_preset
from .process import (
    channel_histogram,
    decode_jpeg_bytes,
    image_from_rgb,
    luma_histogram,
    process_image,
    rgb_from_image,
)


def _enable_windows_dpi() -> None:
    try:
        from ctypes import windll

        windll.shcore.SetProcessDpiAwareness(1)
    except Exception:
        return


class ColorTunerApp(tk.Tk):
    def __init__(self) -> None:
        _enable_windows_dpi()
        super().__init__()
        self.title("PhotoPainter Color Tuner — Yliluoma 2 + Blue Noise")
        self.minsize(1100, 760)
        self.geometry("1440x880")

        self._session: Optional[AlbumSession] = None
        self._photo_index = 0
        self._original_rgb: Optional[np.ndarray] = None
        self._original_photo: Optional[ImageTk.PhotoImage] = None
        self._processed_photo: Optional[ImageTk.PhotoImage] = None
        self._busy = False
        self._render_job: Optional[str] = None
        self._preview_size = self._choose_preview_size()
        self._processed_rgb: Optional[np.ndarray] = None
        self._zoom_1to1 = False
        self._zoom_center = (DISPLAY_WIDTH // 2, DISPLAY_HEIGHT // 2)
        self._render_lock = threading.Lock()
        self._render_token = 0
        self._render_thread_running = False
        self._pending_render = None

        self.url_var = tk.StringVar()
        self.status_var = tk.StringVar(value="Load a public Google Photos URL or a local JPEG.")
        self.photo_var = tk.StringVar(value="0 / 0")
        self.stats_var = tk.StringVar(value="")
        self.brightness_var = tk.DoubleVar(value=ADJUSTMENT_NEUTRAL)
        self.contrast_var = tk.DoubleVar(value=ADJUSTMENT_NEUTRAL)
        self.saturation_var = tk.DoubleVar(value=ADJUSTMENT_NEUTRAL)
        self.brightness_label = tk.StringVar(value=str(ADJUSTMENT_NEUTRAL))
        self.contrast_label = tk.StringVar(value=str(ADJUSTMENT_NEUTRAL))
        self.saturation_label = tk.StringVar(value=str(ADJUSTMENT_NEUTRAL))

        self._build()
        self._bind_traces()
        self.protocol("WM_DELETE_WINDOW", self.destroy)

    def _choose_preview_size(self) -> tuple[int, int]:
        screen_w = max(self.winfo_screenwidth(), 1024)
        screen_h = max(self.winfo_screenheight(), 700)
        available_w = max(640, screen_w - 540)
        available_h = max(300, screen_h - 220)
        scale = min(available_w / (2 * DISPLAY_WIDTH), available_h / DISPLAY_HEIGHT, 1.0)
        return (
            max(320, int(DISPLAY_WIDTH * scale)),
            max(192, int(DISPLAY_HEIGHT * scale)),
        )

    def _build(self) -> None:
        toolbar = ttk.Frame(self, padding=(8, 8, 8, 4))
        toolbar.pack(fill=tk.X)
        ttk.Label(toolbar, text="Image URL").pack(side=tk.LEFT)
        url_entry = ttk.Entry(toolbar, textvariable=self.url_var)
        url_entry.pack(side=tk.LEFT, fill=tk.X, expand=True, padx=8)
        url_entry.bind("<Return>", lambda _e: self.load_url())
        ttk.Button(toolbar, text="Load", command=self.load_url).pack(side=tk.LEFT, padx=2)
        ttk.Button(toolbar, text="Open file…", command=self.open_file).pack(side=tk.LEFT, padx=2)
        ttk.Button(toolbar, text="Prev", command=self.prev_photo, width=6).pack(side=tk.LEFT, padx=(12, 2))
        ttk.Label(toolbar, textvariable=self.photo_var, width=10).pack(side=tk.LEFT)
        ttk.Button(toolbar, text="Next", command=self.next_photo, width=6).pack(side=tk.LEFT, padx=2)

        body = ttk.Frame(self, padding=(8, 4, 8, 4))
        body.pack(fill=tk.BOTH, expand=True)
        body.columnconfigure(0, weight=1)
        body.columnconfigure(1, weight=1)
        body.columnconfigure(2, minsize=420)
        body.rowconfigure(0, weight=1)

        self.original_frame = self._image_panel(body, "original")
        self.original_frame.grid(row=0, column=0, sticky="nsew", padx=(0, 4))
        self.processed_frame = self._image_panel(body, "as on device")
        self.processed_frame.grid(row=0, column=1, sticky="nsew", padx=(4, 4))

        adjust = ttk.Frame(body, padding=(8, 0, 0, 0))
        adjust.grid(row=0, column=2, sticky="ns")
        self._build_adjust_panel(adjust)

        status = ttk.Frame(self, padding=(8, 2, 8, 8))
        status.pack(fill=tk.X)
        ttk.Label(status, textvariable=self.status_var).pack(side=tk.LEFT)
        ttk.Label(status, textvariable=self.stats_var).pack(side=tk.RIGHT)

    def _image_panel(self, parent: ttk.Frame, title: str) -> ttk.LabelFrame:
        frame = ttk.LabelFrame(parent, text=title, padding=6)
        canvas = tk.Canvas(
            frame,
            width=self._preview_size[0],
            height=self._preview_size[1],
            bg="#2b2b2b",
            highlightthickness=0,
        )
        canvas.pack(fill=tk.BOTH, expand=True)
        canvas.create_text(
            self._preview_size[0] // 2,
            self._preview_size[1] // 2,
            text="no image",
            fill="#888888",
            font=("Segoe UI", 14),
            tags=("placeholder",),
        )
        if title == "original":
            self.original_canvas = canvas
        else:
            self.processed_canvas = canvas
            canvas.bind("<Button-1>", self._on_processed_click)
            canvas.bind("<Enter>", lambda _e: canvas.config(cursor="hand2"))
            canvas.bind("<Leave>", lambda _e: canvas.config(cursor=""))
            ttk.Label(
                frame,
                text="Yliluoma 2 + Blue Noise · GooDisplay · OKLab  ·  click for 1:1",
                foreground="#666666",
            ).pack(anchor="w", pady=(4, 0))
        return frame

    def _build_adjust_panel(self, parent: ttk.Frame) -> None:
        ttk.Label(parent, text="Parameters", font=("Segoe UI", 11, "bold")).pack(anchor="w", pady=(0, 6))
        ttk.Label(
            parent,
            text="Preview matches firmware dithering on the\n"
            "Waveshare PhotoPainter (E6) Spectra 6 panel.",
            foreground="#666666",
        ).pack(anchor="w", pady=(0, 8))
        self._slider(parent, "Brightness", self.brightness_var, self.brightness_label)
        self._slider(parent, "Saturation", self.saturation_var, self.saturation_label)
        self._slider(parent, "Contrast", self.contrast_var, self.contrast_label)

        ttk.Separator(parent).pack(fill=tk.X, pady=10)
        ttk.Label(parent, text="Curves", font=("Segoe UI", 11, "bold")).pack(anchor="w")
        ttk.Label(
            parent,
            text="Click to add · drag to move · right-click to delete",
            foreground="#666666",
        ).pack(anchor="w", pady=(0, 4))

        grid = ttk.Frame(parent)
        grid.pack()
        curve_size = 168 if self.winfo_screenheight() >= 900 else 132
        self.curve_luma = CurveEditor(grid, "luma curve", "#333333", self._schedule_render, curve_size)
        self.curve_red = CurveEditor(grid, "red curve", "#c62828", self._schedule_render, curve_size)
        self.curve_green = CurveEditor(grid, "green curve", "#2e7d32", self._schedule_render, curve_size)
        self.curve_blue = CurveEditor(grid, "blue curve", "#1565c0", self._schedule_render, curve_size)
        self.curve_luma.grid(row=0, column=0, padx=4, pady=4)
        self.curve_red.grid(row=0, column=1, padx=4, pady=4)
        self.curve_green.grid(row=1, column=0, padx=4, pady=4)
        self.curve_blue.grid(row=1, column=1, padx=4, pady=4)

        ttk.Separator(parent).pack(fill=tk.X, pady=10)
        buttons = ttk.Frame(parent)
        buttons.pack(fill=tk.X)
        ttk.Button(buttons, text="Reset all", command=self.reset_all).pack(fill=tk.X, pady=2)
        ttk.Button(buttons, text="Load preset…", command=self.load_preset_file).pack(fill=tk.X, pady=2)
        ttk.Button(buttons, text="Save preset…", command=self.save_preset_file).pack(fill=tk.X, pady=2)
        ttk.Button(
            buttons, text="Install into firmware", command=self.install_firmware_lut
        ).pack(fill=tk.X, pady=2)

    def _slider(
        self,
        parent: ttk.Frame,
        label: str,
        variable: tk.DoubleVar,
        value_label: tk.StringVar,
    ) -> None:
        row = ttk.Frame(parent)
        row.pack(fill=tk.X, pady=3)
        ttk.Label(row, text=label, width=11).pack(side=tk.LEFT)
        ttk.Scale(
            row,
            from_=0,
            to=ADJUSTMENT_MAXIMUM,
            variable=variable,
            command=lambda _v, var=variable, shown=value_label: self._on_scale(var, shown),
        ).pack(side=tk.LEFT, fill=tk.X, expand=True, padx=6)
        ttk.Label(row, textvariable=value_label, width=4).pack(side=tk.LEFT)

    def _bind_traces(self) -> None:
        mapping = (
            (self.brightness_var, self.brightness_label),
            (self.contrast_var, self.contrast_label),
            (self.saturation_var, self.saturation_label),
        )
        for var, shown in mapping:
            var.trace_add("write", lambda *_args, v=var, s=shown: self._on_scale(v, s))

    def _on_scale(self, variable: tk.DoubleVar, shown: tk.StringVar) -> None:
        value = int(round(float(variable.get())))
        shown.set(str(value))
        self._schedule_render()

    def current_preset(self) -> ColorPreset:
        return ColorPreset(
            brightness=int(round(self.brightness_var.get())),
            contrast=int(round(self.contrast_var.get())),
            saturation=int(round(self.saturation_var.get())),
            curves={
                "luma": self.curve_luma.points(),
                "red": self.curve_red.points(),
                "green": self.curve_green.points(),
                "blue": self.curve_blue.points(),
            },
        ).normalized()

    def apply_preset(self, preset: ColorPreset) -> None:
        preset = preset.normalized()
        self.brightness_var.set(float(preset.brightness))
        self.contrast_var.set(float(preset.contrast))
        self.saturation_var.set(float(preset.saturation))
        self.brightness_label.set(str(preset.brightness))
        self.contrast_label.set(str(preset.contrast))
        self.saturation_label.set(str(preset.saturation))
        self.curve_luma.set_points(preset.curves["luma"])
        self.curve_red.set_points(preset.curves["red"])
        self.curve_green.set_points(preset.curves["green"])
        self.curve_blue.set_points(preset.curves["blue"])
        self._schedule_render()

    def reset_all(self) -> None:
        self.apply_preset(ColorPreset())

    def load_url(self) -> None:
        url = self.url_var.get().strip()
        if not url:
            messagebox.showinfo("Load image", "Paste a public Google Photos URL first.")
            return
        self._run_background("Fetching album…", lambda: self._fetch_album(url))

    def open_file(self) -> None:
        path = filedialog.askopenfilename(
            title="Open image",
            filetypes=[
                ("Images", "*.jpg;*.jpeg;*.png;*.webp;*.bmp"),
                ("All files", "*.*"),
            ],
        )
        if path:
            self.load_local_path(path)

    def load_local_path(self, path: str) -> None:
        try:
            image = ImageOps.exif_transpose(Image.open(path))
            rgb = rgb_from_image(image)
        except Exception as exc:
            messagebox.showerror("Open file", str(exc))
            return
        self._session = None
        self._photo_index = 0
        self.photo_var.set("file")
        self._set_original(rgb, f"Loaded {path}")

    def prev_photo(self) -> None:
        if not self._session or self._session.photo_count() <= 1:
            return
        self._photo_index = (self._photo_index - 1) % self._session.photo_count()
        self._load_session_photo()

    def next_photo(self) -> None:
        if not self._session or self._session.photo_count() <= 1:
            return
        self._photo_index = (self._photo_index + 1) % self._session.photo_count()
        self._load_session_photo()

    def load_preset_file(self) -> None:
        path = filedialog.askopenfilename(
            title="Load preset",
            filetypes=[
                ("PhotoPainter preset", "*.json;*.pplut"),
                ("JSON", "*.json"),
                ("Firmware LUT", "*.pplut"),
                ("All files", "*.*"),
            ],
        )
        if not path:
            return
        try:
            preset = load_preset(path)
        except Exception as exc:
            messagebox.showerror("Load preset", str(exc))
            return
        self.apply_preset(preset)
        self.status_var.set(f"Loaded preset {path}")

    def save_preset_file(self) -> None:
        path = filedialog.asksaveasfilename(
            title="Save preset",
            defaultextension=".json",
            filetypes=[
                ("JSON preset (editable)", "*.json"),
                ("Firmware LUT (compact binary)", "*.pplut"),
            ],
        )
        if not path:
            return
        try:
            saved = save_preset(path, self.current_preset())
        except Exception as exc:
            messagebox.showerror("Save preset", str(exc))
            return
        size = saved.stat().st_size
        self.status_var.set(f"Wrote {saved.name} ({size} bytes)")

    def install_firmware_lut(self) -> None:
        try:
            path = embed_preset(self.current_preset(), source="color tuner GUI")
        except Exception as exc:
            messagebox.showerror("Install into firmware", str(exc))
            return
        extra = (
            "Portal brightness/contrast/saturation still apply after this LUT "
            "(100 = no extra change)."
        )
        messagebox.showinfo(
            "Install into firmware",
            f"Wrote {path}\n\nRebuild and flash firmware to apply.\n{extra}",
        )
        self.status_var.set(f"Installed firmware LUT {path}")

    def _fetch_album(self, url: str) -> None:
        session = load_album(url)
        jpeg = download_jpeg(session.jpeg_url(0))
        image, cropped = decode_jpeg_bytes(jpeg)
        rgb = rgb_from_image(image)
        warning = " (resized to 800x480)" if cropped else ""

        def apply() -> None:
            self._session = session
            self._photo_index = 0
            self.photo_var.set(f"1 / {session.photo_count()}")
            self._set_original(
                rgb,
                f"Fetched {len(jpeg)}-byte JPEG{warning} · {session.photo_count()} photo(s)",
            )

        self.after(0, apply)

    def _load_session_photo(self) -> None:
        if self._session is None:
            return
        index = self._photo_index
        session = self._session
        url = session.jpeg_url(index)
        self._run_background(
            f"Downloading photo {index + 1} / {session.photo_count()}…",
            lambda: self._fetch_jpeg(session, index, url),
        )

    def _fetch_jpeg(self, session: AlbumSession, index: int, url: str) -> None:
        jpeg = download_jpeg(url)
        image, cropped = decode_jpeg_bytes(jpeg)
        rgb = rgb_from_image(image)
        warning = " (resized to 800x480)" if cropped else ""

        def apply() -> None:
            self._session = session
            self._photo_index = index
            self.photo_var.set(f"{index + 1} / {session.photo_count()}")
            self._set_original(rgb, f"Fetched {len(jpeg)}-byte JPEG{warning}")

        self.after(0, apply)

    def _run_background(self, status: str, work) -> None:
        if self._busy:
            return
        self._busy = True
        self.status_var.set(status)

        def runner() -> None:
            try:
                work()
            except FetchError as exc:
                self.after(0, lambda: messagebox.showerror("Load image", str(exc)))
                self.after(0, lambda: self.status_var.set(str(exc)))
            except Exception as exc:
                self.after(0, lambda: messagebox.showerror("Load image", str(exc)))
                self.after(0, lambda: self.status_var.set(str(exc)))
            finally:
                self.after(0, self._clear_busy)

        threading.Thread(target=runner, daemon=True).start()

    def _clear_busy(self) -> None:
        self._busy = False

    def _set_original(self, rgb: np.ndarray, status: str) -> None:
        self._original_rgb = rgb
        self._zoom_1to1 = False
        self._zoom_center = (DISPLAY_WIDTH // 2, DISPLAY_HEIGHT // 2)
        self._refresh_processed_title()
        self._show_image(self.original_canvas, rgb, original=True)
        self.curve_luma.set_histogram(luma_histogram(rgb))
        self.curve_red.set_histogram(channel_histogram(rgb, 0))
        self.curve_green.set_histogram(channel_histogram(rgb, 1))
        self.curve_blue.set_histogram(channel_histogram(rgb, 2))
        self.status_var.set(status)
        self._schedule_render(immediate=True)

    def _schedule_render(self, immediate: bool = False) -> None:
        if self._render_job is not None:
            self.after_cancel(self._render_job)
            self._render_job = None
        delay = 1 if immediate else 200
        self._render_job = self.after(delay, self._queue_render)

    def _queue_render(self) -> None:
        self._render_job = None
        if self._original_rgb is None:
            return
        job = (self._original_rgb.copy(), self.current_preset())
        start_thread = False
        with self._render_lock:
            self._pending_render = job
            self._render_token += 1
            if not self._render_thread_running:
                self._render_thread_running = True
                start_thread = True
        self.status_var.set("Dithering Yliluoma 2 + Blue Noise…")
        if start_thread:
            threading.Thread(target=self._render_loop, daemon=True).start()

    def _render_loop(self) -> None:
        while True:
            with self._render_lock:
                job = self._pending_render
                token = self._render_token
                if job is None:
                    self._render_thread_running = False
                    return
                self._pending_render = None
            rgb, preset = job
            try:
                luts = preset.luts()
                result = process_image(
                    rgb,
                    preset.brightness,
                    preset.contrast,
                    preset.saturation,
                    luts["luma"],
                    luts["red"],
                    luts["green"],
                    luts["blue"],
                )
            except Exception as exc:
                self.after(0, lambda e=exc: self.status_var.set(f"Dither failed: {e}"))
                continue
            self.after(0, lambda r=result, t=token: self._apply_render(r, t))

    def _apply_render(self, result, token: int) -> None:
        with self._render_lock:
            if token != self._render_token or self._pending_render is not None:
                return
        self._show_image(self.processed_canvas, result.rgb, original=False)
        total = float(result.indices.size) or 1.0
        parts = [
            f"{name[:3]} {100.0 * result.stats[name] / total:.0f}%"
            for name in PALETTE_NAMES
        ]
        self.stats_var.set("  ".join(parts))
        self.status_var.set("Yliluoma 2 + Blue Noise · GooDisplay · OKLab")
        self._refresh_processed_title()

    def _refresh_processed_title(self) -> None:
        if self._zoom_1to1:
            self.processed_frame.configure(text="as on device · 1:1")
        else:
            self.processed_frame.configure(text="as on device")

    def _on_processed_click(self, event) -> None:
        if self._processed_rgb is None:
            return
        if self._zoom_1to1:
            self._zoom_1to1 = False
        else:
            pw, ph = self._preview_size
            if event.x < 0 or event.y < 0 or event.x >= pw or event.y >= ph:
                return
            self._zoom_1to1 = True
            self._zoom_center = (
                int(event.x * DISPLAY_WIDTH / pw),
                int(event.y * DISPLAY_HEIGHT / ph),
            )
        self._refresh_processed_title()
        self._show_image(self.processed_canvas, self._processed_rgb, original=False)

    def _processed_view_image(self, rgb: np.ndarray) -> Image.Image:
        pw, ph = self._preview_size
        if self._zoom_1to1:
            height, width = rgb.shape[:2]
            cx, cy = self._zoom_center
            x0 = int(np.clip(cx - pw // 2, 0, max(0, width - pw)))
            y0 = int(np.clip(cy - ph // 2, 0, max(0, height - ph)))
            crop = rgb[y0 : min(height, y0 + ph), x0 : min(width, x0 + pw)]
            image = image_from_rgb(crop)
            if image.size != (pw, ph):
                padded = Image.new("RGB", (pw, ph), (43, 43, 43))
                padded.paste(image, (0, 0))
                return padded
            return image
        return image_from_rgb(rgb).resize((pw, ph), Image.Resampling.NEAREST)

    def _show_image(self, canvas: tk.Canvas, rgb: np.ndarray, original: bool) -> None:
        if original:
            image = image_from_rgb(rgb).resize(
                self._preview_size, Image.Resampling.BILINEAR
            )
        else:
            self._processed_rgb = rgb
            image = self._processed_view_image(rgb)
        photo = ImageTk.PhotoImage(image)
        canvas.delete("all")
        canvas.create_image(0, 0, image=photo, anchor="nw")
        if original:
            self._original_photo = photo
        else:
            self._processed_photo = photo


def main() -> None:
    import argparse

    parser = argparse.ArgumentParser(description="PhotoPainter color tuner")
    parser.add_argument("--url", help="Public Google Photos URL to fetch on startup")
    parser.add_argument("--file", dest="image_file", help="Local image to open on startup")
    parser.add_argument("--preset", help="Preset JSON or PPLT file to apply on startup")
    args = parser.parse_args()

    app = ColorTunerApp()
    if args.preset:
        try:
            app.apply_preset(load_preset(args.preset))
        except Exception as exc:
            messagebox.showerror("Load preset", str(exc))
    if args.image_file:
        app.after(50, lambda: app.load_local_path(args.image_file))
    if args.url:
        app.url_var.set(args.url)
        app.after(100, app.load_url)
    app.mainloop()
