"""Display 128 x 60 UART text and forward keyboard input to the NPC."""

import argparse
from collections import deque
import os
import queue
import subprocess
import threading
import time
import tkinter as tk
from pathlib import Path
from tkinter import font, messagebox, ttk

from frames import HEIGHT, WIDTH, iter_frames

ROOT = Path(__file__).resolve().parents[1]
KEYS = {"up": "w", "down": "s", "left": "a", "right": "d", "return": "i", "space": "j"}
WIN_KEYS = {13: "return", 27: "escape", 32: "space", 37: "left", 38: "up", 39: "right", 40: "down"}
WIN_KEYS.update({ord(c.upper()): c for c in "wsaduijkq"})
KEY_LABELS = {"w": "上", "s": "下", "a": "左", "d": "右", "u": "选择", "i": "开始 / 暂停",
              "j": "跳跃", "k": "加速"}
BACKGROUND = "#151515"
SCREEN = "#000000"
TEXT = "#ffffff"
NOTE = "#cecece"
FOCUS = "#585858"


class Viewer:
    def __init__(self, window, rom, *, stats_path=None, checkpoint=None,
                 course=False, fast=False):
        if not rom.is_file():
            raise FileNotFoundError("请自行提供有权使用的兼容 iNES 文件，可将文件路径作为启动参数传入。")
        self.window = window
        self.course = course
        self.title_state = ROOT / "bin/minirv-frame17.npcs"
        self.can_resume = (course and rom == ROOT / "bin/mario.nes" and
                           self.title_state.is_file() and self.title_state.with_suffix(".txt").is_file())
        self.restored_title = False
        self.last_status = None
        self.layout = None
        self.began = time.monotonic()
        self.checkpoint = checkpoint
        self.held = {}
        self.closing = False
        self.frame_number = 0
        self.last_frame = None

        binary = "npc-mini" if course else "npc-fast" if fast else "npc"
        exe = ROOT / "bin" / (binary + (".exe" if os.name == "nt" else ""))
        image = ROOT / "bin" / ("litenes-minirv.bin" if course else "fceux-rv32im.bin")
        for file in (exe, image, rom, checkpoint):
            if file is not None and not file.is_file():
                raise FileNotFoundError(f"找不到 {file}")
        command = [exe, "--image", image, "--rom", rom, "--pipe-input", "--cycles", "0"]
        if checkpoint:
            command += ["--resume", checkpoint]
        if stats_path:
            command += ["--stats", stats_path]
        self.cold_command = command
        self.process = subprocess.Popen(
            command, cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
        )

        if course:
            mode = "MiniRV 逐周期仿真"
        elif fast:
            mode = "RV32IM 快速运行"
        else:
            mode = "RV32IM 逐周期仿真"
        window.title(f"超级玛丽  |  串口字符版  ·  {mode}")
        window.configure(bg=BACKGROUND)
        available = min(1080, window.winfo_screenheight() - 155, window.winfo_screenwidth() - 110)
        window.geometry(f"{available + 34}x{available + 90}")
        window.minsize(540, 485)
        self.game = tk.Canvas(window, bg=SCREEN, borderwidth=0, highlightthickness=1,
                              highlightbackground=SCREEN, highlightcolor=FOCUS, takefocus=True)
        self.game.pack(fill="both", expand=True, padx=10, pady=(10, 0))
        self.face = font.Font(family="Consolas", size=-12)
        loading = "正在进入第一关…" if checkpoint else "正在从复位启动 CPU，等待串口输出…"
        self.message = self.game.create_text(0, 0, text=loading, fill=TEXT, justify="left")
        self.window.bind("<F11>", self.fullscreen)

        controls = tk.Frame(window, bg=BACKGROUND)
        controls.pack(fill="x", padx=12, pady=(8, 0))
        self.start = ttk.Button(controls, text="暂停 / 继续" if checkpoint else "开始 / 暂停", command=self.press_start, state="disabled")
        self.start.pack(side="left")
        if self.can_resume:
            self.skip = ttk.Button(controls, text="载入标题快照", command=self.resume_title)
            self.skip.pack(side="left", padx=(8, 0))
        guide = ("MiniRV 逐周期仿真    F11 全屏    Esc 退出" if course else
                 "方向键 / WASD 移动   空格 / J 跳跃   K 加速   F11 全屏   Esc 退出")
        tk.Label(controls, text=guide,
                 bg=BACKGROUND, fg=TEXT, anchor="w").pack(side="left", padx=(12, 0))
        self.status = tk.Label(window, text="等待首帧", bg=BACKGROUND, fg=NOTE, anchor="w")
        self.status.pack(fill="x", padx=12, pady=(3, 6))

        self.game.bind("<Configure>", self.draw)
        self.game.bind("<Button-1>", self.focus_game)
        window.bind("<KeyPress>", self.key_down)
        window.bind("<KeyRelease>", self.key_up)
        window.bind("<FocusIn>", self.focus_changed)
        window.bind("<FocusOut>", self.focus_changed)
        window.bind("<Map>", self.window_shown)
        window.protocol("WM_DELETE_WINDOW", self.close)
        window.after_idle(self.focus_game)
        self.start_reader()
        window.after(8, self.update_view)

    def window_shown(self, event):
        if event.widget == self.window:
            self.window.after_idle(self.focus_game)

    def focus_game(self, _event=None):
        self.game.focus_set()

    def focus_changed(self, _event=None):
        self.window.after_idle(self.sync_focus)

    def sync_focus(self):
        if self.closing or self.process.poll() is not None:
            return
        active = self.window.focus_displayof() is not None
        if not active:
            self.release_inputs()
        if self.frame_number and not self.course:
            enter = "暂停 / 继续" if self.checkpoint else "开始 / 暂停"
            self.status.configure(text=f"键盘已就绪 · Enter {enter}" if active else "点一下画面即可使用键盘")

    def fullscreen(self, _event=None):
        self.window.attributes("-fullscreen", not self.window.attributes("-fullscreen"))
        self.focus_game()
        return "break"

    def draw(self, _event=None):
        width, height = self.game.winfo_width(), self.game.winfo_height()
        self.game.coords(self.message, width // 2, height // 2)
        if self.last_frame is None:
            return
        if self.layout != (width, height):
            # Measure only on window resize. Keep one monospaced cell per UART byte.
            self.layout = width, height
            for size in range(min(42, height // HEIGHT + 1), 3, -1):
                self.face.configure(size=-size)
                if (self.face.measure("0" * WIDTH) <= width - 8 and
                        self.face.metrics("linespace") * HEIGHT <= height - 6):
                    break
            self.game.itemconfigure(self.message, font=self.face)
        self.game.itemconfigure(self.message, text=self.last_frame.decode("ascii"))

    def start_reader(self, base=0):
        # Bind each producer to its own mailbox so a retired process cannot overwrite a new one.
        self.frames, self.results = deque(maxlen=1), queue.SimpleQueue()
        threading.Thread(target=self.read_frames,
                         args=(self.process, self.frames, self.results, base), daemon=True).start()

    @staticmethod
    def read_frames(process, frames, results, base):
        error = ""
        try:
            for number, frame in enumerate(iter_frames(process.stdout), base + 1):
                frames.append((number, frame))
        except (OSError, ValueError) as exc:
            error = str(exc)
        summary = process.stderr.read().decode("utf-8", errors="replace").strip()
        results.put((process.wait(), error or summary))

    def resume_title(self):
        if not self.can_resume or self.closing or self.frame_number >= 17:
            return
        # Restore the actual MiniRV registers, RAM and devices, not a faster execution engine.
        try:
            saved_text = self.title_state.with_suffix(".txt").read_bytes()
            if len(saved_text.splitlines()) != HEIGHT or any(len(row) != WIDTH for row in saved_text.splitlines()):
                raise ValueError("快照的串口帧不完整")
            process = subprocess.Popen(
                [*self.cold_command, "--resume", self.title_state], cwd=ROOT,
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
            )
        except (OSError, ValueError) as exc:
            messagebox.showerror("无法载入标题快照", str(exc), parent=self.window)
            return
        self.release_inputs()
        old = self.process
        self.process = process
        if old.poll() is None:
            old.terminate()
        self.restored_title = True
        self.began = time.monotonic()
        self.frame_number, self.last_frame = 17, saved_text
        self.skip.configure(state="disabled")
        self.start.configure(state="normal")
        self.start_reader(17)
        self.draw()
        self.focus_game()
        self.update_course_status()

    def update_course_status(self):
        seconds = int(time.monotonic() - self.began)
        n = self.frame_number
        status = (seconds, n, self.restored_title)
        if status == self.last_status:
            return
        self.last_status = status
        if n < 17:
            hint = "等待首帧" if n == 0 else "正在输出单字符背景"
            msg = f"从复位启动  ·  {seconds} 秒  ·  第 {n} 帧  ·  {hint}  ·  约第 17 帧出现标题"
            if n == 0:
                self.game.itemconfigure(self.message, text=(
                    f"MiniRV 正在从复位启动    {seconds} 秒\n\n"
                    "前 16 帧为单字符背景，第 17 帧才出现游戏标题。\n"
                    "完整启动约需 1 分半。"))
        elif self.restored_title and n == 17:
            msg = f"已载入第 17 帧快照  ·  MiniRV 正在计算第 18 帧  ·  {seconds} 秒"
        else:
            mode = "从快照继续" if self.restored_title else "从复位启动"
            msg = f"{mode}  ·  串口第 {n} 帧  ·  {seconds} 秒  ·  MiniRV 逐周期执行，更新较慢"
        self.status.configure(text=msg)

    def update_view(self):
        if self.frames:
            first = self.frame_number == 0
            self.frame_number, self.last_frame = self.frames.pop()
            self.draw()
            if self.course and self.frame_number >= 17 and self.can_resume:
                self.skip.configure(state="disabled")
            if first:
                self.start.configure(state="normal")
                self.sync_focus()
        if self.course:
            self.update_course_status()
        if not self.results.empty():
            code, summary = self.results.get_nowait()
            self.start.configure(state="disabled")
            self.status.configure(text="仿真已结束" if code == 0 else summary or f"仿真退出码 {code}")
            return
        if not self.closing:
            self.window.after(80 if self.course else 8, self.update_view)

    def send_key(self, key, down):
        try:
            self.process.stdin.write((key if down else key.upper()).encode("ascii"))
            self.process.stdin.flush()
            if down and key in KEY_LABELS:
                self.status.configure(text=f"已发送按键 · {KEY_LABELS[key]}")
        except (OSError, ValueError):
            pass  # The simulator may already have exited.

    def press(self, source, key):
        if source in self.held:
            return
        if key not in self.held.values():
            self.send_key(key, True)
        self.held[source] = key

    def release(self, source):
        key = self.held.pop(source, None)
        if key and key not in self.held.values():
            self.send_key(key, False)

    def press_start(self):
        self.focus_game()
        self.press("start_button", "i")
        self.window.after(180, self.release, "start_button")

    @staticmethod
    def event_key(event):
        if os.name == "nt" and event.keycode in WIN_KEYS:
            return WIN_KEYS[event.keycode]
        return event.keysym.lower()

    def key_down(self, event):
        physical = self.event_key(event)
        if physical in {"escape", "q"}:
            self.close()
            return "break"
        key = KEYS.get(physical, physical)
        if len(key) == 1 and key in KEY_LABELS and not self.closing:
            self.press(physical, key)
            return "break"

    def key_up(self, event):
        physical = self.event_key(event)
        if physical in self.held:
            self.release(physical)
            return "break"

    def release_inputs(self):
        for source in list(self.held):
            self.release(source)

    def close(self):
        if self.closing:
            return
        self.closing = True
        self.send_key("q", True)
        self.close_deadline = time.monotonic() + 1.5
        self.window.withdraw()
        self.window.after(25, self.finish_close)

    def finish_close(self):
        if self.process.poll() is None:
            if time.monotonic() < self.close_deadline:
                self.window.after(25, self.finish_close)
                return
            self.process.terminate()
        self.window.destroy()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mario = ROOT / "bin/mario.nes"
    parser.add_argument("rom", type=Path, nargs="?", default=mario)
    parser.add_argument("--text", action="store_true", help="Compatibility flag. UART text is the default.")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--course", action="store_true", help="Cold boot the single-cycle MiniRV and LiteNES")
    modes.add_argument("--rtl", action="store_true", help="Run the RV32IM UART guest in Verilator")
    parser.add_argument("--from-title", action="store_true", help="Cold boot to the title instead of continuing in World 1-1")
    parser.add_argument("--stats", type=Path, help="Write simulator counters on exit")
    args = parser.parse_args()
    window = tk.Tk()
    rom = args.rom.resolve()
    quick_start = ROOT / "bin/world-1-1-uart.npcs"
    checkpoint = (quick_start if not args.course and not args.from_title
                  and rom == mario and quick_start.is_file() else None)
    try:
        Viewer(window, rom, checkpoint=checkpoint, course=args.course,
               fast=not args.course and not args.rtl,
               stats_path=args.stats.resolve() if args.stats else None)
    except OSError as error:
        window.withdraw()
        messagebox.showerror("NPC 启动失败", str(error), parent=window)
        window.destroy()
        return
    window.mainloop()


if __name__ == "__main__":
    main()
