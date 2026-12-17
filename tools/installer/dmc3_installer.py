"""Devil May Cry 3 Portable's installer: makes the PSP game from the player's own disc (docs/INSTALLER.md).

    dmc3psp-installer.exe                                   # the window
    dmc3psp-installer.exe --iso game.iso --output D:\\out   # no window: for scripts and tests; exit 0 when done
    python tools/installer/dmc3_installer.py ...            # the same from the repository (build the payload first)

It writes <output>\\PSP\\GAME\\DMC3PSP\\ (the EBOOT and every converted file), a log and a state file beside PSP\\,
and works in <output>\\DMC3PSP-install-work\\ (removed when it's done). A rerun skips what's already made from the
same disc.
"""
from __future__ import annotations

import argparse
import json
import os
import queue
import shutil
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from engine import BASE, CREATE_NO_WINDOW, FROZEN, TOOLS, Cancelled, Install, Step, StepFailed  # noqa: E402

PAYLOAD = BASE / "payload" if FROZEN else BASE / "build" / "installer" / "payload"
NEED_BYTES = 5 * 1024 ** 3     # the game (about 2.1 GB) and the work folder beside it


# --- running a generator inside the frozen installer -------------------------------------------------------------------
def run_script(argv):
    """installer.exe <script.py> args...: how the installer (and the generators' own subprocesses) run a tool."""
    if sys.stdout is None and os.name == "nt":   # a windowed program: use the handles the parent gave
        import ctypes
        import msvcrt
        h = ctypes.windll.kernel32.GetStdHandle(-11)
        if h not in (0, -1, None):
            stream = open(msvcrt.open_osfhandle(h, os.O_WRONLY), "w", encoding="utf-8", errors="replace", buffering=1)
            sys.stdout = sys.stderr = stream
    import runpy
    import subprocess
    if os.name == "nt":   # no console windows for the tools' own children (ffmpeg, prepare_stage)
        original = subprocess.Popen.__init__

        def quiet(self, *a, **kw):
            kw["creationflags"] = kw.get("creationflags", 0) | CREATE_NO_WINDOW
            original(self, *a, **kw)
        subprocess.Popen.__init__ = quiet
    script = Path(argv[1]).resolve()
    sys.argv = [str(script)] + argv[2:]
    sys.path.insert(0, str(script.parent))
    try:
        runpy.run_path(str(script), run_name="__main__")
    except SystemExit as e:
        code = e.code
        if isinstance(code, str):
            print(code, file=sys.stderr)
            return 1
        return code or 0
    return 0


def settle_tool_times():
    """The bundle's tools are written as it starts, so they'd look newer than files made on an earlier run (gen_rooms
    remakes rooms older than its tools). Date them back."""
    old = time.mktime((2020, 1, 1, 0, 0, 0, 0, 0, -1))
    for f in TOOLS.glob("*.py"):
        try:
            os.utime(f, (old, old))
        except OSError:
            pass


# --- the install -------------------------------------------------------------------------------------------------------
def load_manifest():
    path = PAYLOAD / "manifest.json"
    if not path.exists():
        raise SystemExit(f"No {path}: build the installer's payload first (tools/build_installer.ps1).")
    return json.loads(path.read_text(encoding="utf-8"))


def find_ffmpeg():
    for c in (PAYLOAD / "ffmpeg.exe", os.environ.get("DMC3_FFMPEG"), r"C:\ffmpeg\bin\ffmpeg.exe"):
        if c and Path(c).exists():
            return str(c)
    return ""


def desktop():
    if os.name == "nt":
        import ctypes
        buf = ctypes.create_unicode_buffer(260)
        if ctypes.windll.shell32.SHGetFolderPathW(None, 0x10, None, 0, buf) == 0 and buf.value:
            return Path(buf.value)
    return Path.home() / "Desktop"


class Installer:
    """The steps from start to finish, for the window and the command line alike. say(text) reports a phase."""

    def __init__(self, picks: dict, output: Path, jobs=0, keep_work=False, say=print):
        from sources import SOURCES
        self.sources = [s for s in SOURCES if s.id in picks]
        self.picks = {k: Path(v) for k, v in picks.items()}
        self.output = Path(output)
        self.jobs, self.keep_work, self.say = jobs, keep_work, say
        self.manifest = load_manifest()
        folder = self.manifest["game_folder"]
        self.game = self.output / "PSP" / "GAME" / folder
        self.work = self.output / f"{folder}-install-work"
        self.log_path = self.output / f"{folder}-install.log"
        self.state_path = self.output / f"{folder}-install-state.json"
        self.install = None
        self.seconds = 0.0

    def log(self, text):
        with self.log_path.open("a", encoding="utf-8") as f:
            f.write(text.rstrip("\n") + "\n")

    def checks(self):
        """Every source's check: [(source, Check)]."""
        return [(s, s.check(self.picks[s.id])) for s in self.sources]

    def run(self, progress=None, phase=None):
        t0 = time.time()
        phase = phase or (lambda text, frac=None: None)
        self.output.mkdir(parents=True, exist_ok=True)
        free = shutil.disk_usage(self.output).free
        if free < NEED_BYTES:
            raise RuntimeError(f"Not enough free space in {self.output}: {free / 1024 ** 3:.1f} GB free, "
                               f"about {NEED_BYTES / 1024 ** 3:.0f} GB needed.")
        self.log(f"===== {time.strftime('%Y-%m-%d %H:%M:%S')} Devil May Cry 3 Portable installer {self.manifest['version'][:12]}")
        self.log(f"output {self.game}")
        missing = [s.title for s in self.sources if s.required and s.id not in self.picks]
        if missing:
            raise RuntimeError("Pick " + ", ".join(missing))
        keys = [self.manifest["version"]]
        for source, check in self.checks():
            self.log(f"{source.title}: {check.message}")
            for d in check.details:
                self.log("  " + d)
            if not check.ok:
                raise RuntimeError(check.message)
            phase(f"Checking {source.title}", 0.0)
            fp = source.fingerprint(self.picks[source.id], lambda f: phase(f"Checking {source.title}", f))
            known = getattr(source, "verified_dump", lambda _: True)(fp)
            self.log(f"  fingerprint {fp}" + ("" if known else " (not the dump the port was made with; going on, as "
                                                                   "its executable matches)"))
            keys.append(f"{source.id}:{fp}")
        steps = []
        for source in self.sources:
            steps += source.steps(self.picks[source.id], self.manifest)
        steps.append(Step(id="eboot", name="The EBOOT", weight=2, after=("xmb",), group="final", call=self._eboot))
        inputs = {"iso": str(self.picks.get("dmc3_iso", ""))}
        self.install = Install(steps, inputs, self.game, self.work, self.log_path, self.state_path, "|".join(keys),
                               jobs=self.jobs, ffmpeg=find_ffmpeg())
        phase("Converting", 0.0)
        self.install.run(progress)
        self._verify()
        if not self.keep_work:
            shutil.rmtree(self.work, ignore_errors=True)
        self.seconds = time.time() - t0
        size = sum(f.stat().st_size for f in self.game.rglob("*") if f.is_file())
        count = sum(1 for f in self.game.rglob("*") if f.is_file())
        self.log(f"===== done in {self.seconds:.0f} s: {count} files, {size:,} bytes in {self.game}")
        return count, size

    def _eboot(self, install):
        import pbp
        xmb = self.game
        sizes = pbp.with_pictures(PAYLOAD / "EBOOT.PBP", self.game / "EBOOT.PBP", xmb / "ICON0.PNG", xmb / "PIC1.PNG")
        for n in ("ICON0.PNG", "PIC1.PNG"):
            (xmb / n).unlink(missing_ok=True)
        install.log(f"EBOOT.PBP: {sizes}")
        return ["EBOOT.PBP"]

    def _verify(self):
        from sources import pack_file
        need = ["EBOOT.PBP"] + [pack_file(p) for p in self.manifest["data_packs"]]
        missing = [n for n in need if not (self.game / n).exists()]
        if missing:
            raise RuntimeError(f"Finished, but {len(missing)} files are missing: {', '.join(missing[:6])}")


# --- the command line --------------------------------------------------------------------------------------------------
def attach_console():
    if FROZEN and os.name == "nt" and sys.stdout is None:
        import ctypes
        if ctypes.windll.kernel32.AttachConsole(-1):
            sys.stdout = open("CONOUT$", "w", encoding="utf-8", errors="replace", buffering=1)
            sys.stderr = sys.stdout


def cli(args):
    attach_console()
    out = sys.stdout or open(os.devnull, "w")

    def say(*a):   # the console it attached to can be gone (its shell closed): the install goes on, the log has it all
        nonlocal out
        try:
            print(*a, file=out, flush=True)
        except (OSError, ValueError):
            out = open(os.devnull, "w")
    inst = Installer({"dmc3_iso": args.iso}, args.output or desktop(), jobs=args.jobs, keep_work=args.keep_work)
    last = [0.0]

    def progress(frac, running, done, total):
        if time.time() - last[0] > 5 or done == total:
            last[0] = time.time()
            say(f"[{frac * 100:5.1f}%] {done}/{total} steps; now: {', '.join(running[:4])}")
    try:
        count, size = inst.run(progress, lambda text, f=None: None)
    except StepFailed as e:
        say(f"FAILED at step \"{e.step.name}\": {e.message}\n{e.log_tail}\nThe log: {inst.log_path}")
        return 1
    except Cancelled:
        say("Cancelled.")
        return 3
    except Exception as e:   # noqa: BLE001
        say(f"FAILED: {e}\nThe log: {inst.log_path}")
        return 2
    say(f"Done in {inst.seconds:.0f} s: {count} files, {size / 1024 ** 3:.2f} GB in {inst.game}")
    say(f"Copy the PSP folder in {inst.output} to the root of your memory stick (or into PPSSPP's memstick folder).")
    return 0


# --- the window --------------------------------------------------------------------------------------------------------
def gui(args):
    import tkinter as tk
    from tkinter import filedialog, ttk
    from sources import SOURCES

    root = tk.Tk()
    root.title("Devil May Cry 3 Portable: installer")
    root.geometry("660x470")
    root.minsize(600, 440)
    style = ttk.Style(root)
    if "vista" in style.theme_names():
        style.theme_use("vista")
    pages = {}
    events = queue.Queue()
    game_folder = load_manifest()["game_folder"]

    def page(name):
        for p in pages.values():
            p.pack_forget()
        pages[name].pack(fill="both", expand=True, padx=16, pady=12)

    # 1. sources and output
    p1 = ttk.Frame(root)
    pages["pick"] = p1
    ttk.Label(p1, text="Devil May Cry 3 Portable", font=("Segoe UI", 15, "bold")).pack(anchor="w")
    ttk.Label(p1, wraplength=620, text="This makes the PSP game from your own copy of the PS2 game. "
              "Nothing of the game comes with this installer: everything is converted from your disc.").pack(anchor="w", pady=(2, 10))
    pick_vars, status_labels, checks = {}, {}, {}

    def recheck(source):
        path = pick_vars[source.id].get().strip()
        if not path:
            checks[source.id] = None
            status_labels[source.id].config(text=source.hint, foreground="gray25")
        else:
            status_labels[source.id].config(text="Checking...", foreground="gray25")
            root.update_idletasks()
            c = source.check(Path(path))
            checks[source.id] = c
            status_labels[source.id].config(text=("\u2714 " if c.ok else "\u2716 ") + c.message,
                                            foreground="dark green" if c.ok else "firebrick")
        refresh()

    for source in SOURCES:
        box = ttk.LabelFrame(p1, text=source.title + ("" if source.required else " (optional)"))
        box.pack(fill="x", pady=4)
        v = tk.StringVar(value=getattr(args, "iso", "") or "")
        pick_vars[source.id] = v
        row = ttk.Frame(box)
        row.pack(fill="x", padx=8, pady=(6, 2))
        entry = ttk.Entry(row, textvariable=v)
        entry.pack(side="left", fill="x", expand=True)
        entry.bind("<FocusOut>", lambda _e, s=source: recheck(s))
        entry.bind("<Return>", lambda _e, s=source: recheck(s))

        def browse(s=source):
            if s.kind == "folder":
                got = filedialog.askdirectory(title=s.title)
            else:
                got = filedialog.askopenfilename(title=s.title, filetypes=list(s.filetypes))
            if got:
                pick_vars[s.id].set(str(Path(got)))
                recheck(s)
        ttk.Button(row, text="Browse...", command=browse).pack(side="left", padx=(6, 0))
        lab = ttk.Label(box, text=source.hint, wraplength=600, foreground="gray25")
        lab.pack(anchor="w", padx=8, pady=(0, 6))
        status_labels[source.id] = lab
        v.trace_add("write", lambda *_, s=source: (checks.__setitem__(s.id, None), refresh()))
    outbox = ttk.LabelFrame(p1, text="Where to put the game")
    outbox.pack(fill="x", pady=4)
    out_var = tk.StringVar(value=str(args.output or desktop()))
    orow = ttk.Frame(outbox)
    orow.pack(fill="x", padx=8, pady=(6, 2))
    ttk.Entry(orow, textvariable=out_var).pack(side="left", fill="x", expand=True)
    ttk.Button(orow, text="Browse...", command=lambda: out_var.set(
        str(Path(filedialog.askdirectory(title="Where to put the game") or out_var.get())))).pack(side="left", padx=(6, 0))
    out_note = ttk.Label(outbox, wraplength=600, foreground="gray25")
    out_note.pack(anchor="w", padx=8, pady=(0, 6))
    go = ttk.Button(p1, text="Install", command=lambda: start())
    go.pack(anchor="e", pady=(10, 0))

    def refresh(*_):
        folder = Path(out_var.get() or ".") / "PSP" / "GAME" / game_folder
        out_note.config(text=f"The game goes in {folder} (about 2.1 GB).")
        ready = all(checks.get(s.id) is not None and checks[s.id].ok for s in SOURCES if s.required)
        go.state(["!disabled"] if ready else ["disabled"])
    out_var.trace_add("write", refresh)
    for s in SOURCES:
        root.after(10, lambda s=s: recheck(s) if pick_vars[s.id].get().strip() else None)

    # 2. progress
    p2 = ttk.Frame(root)
    pages["run"] = p2
    ttk.Label(p2, text="Converting your disc", font=("Segoe UI", 15, "bold")).pack(anchor="w")
    phase_lab = ttk.Label(p2, text="", wraplength=620)
    phase_lab.pack(anchor="w", pady=(10, 4))
    bar = ttk.Progressbar(p2, maximum=1000)
    bar.pack(fill="x")
    count_lab = ttk.Label(p2, text="", foreground="gray25")
    count_lab.pack(anchor="w", pady=4)
    now_lab = ttk.Label(p2, text="", wraplength=620, foreground="gray25", justify="left")
    now_lab.pack(anchor="w", pady=4)
    ttk.Label(p2, wraplength=620, foreground="gray25", text="The cutscenes and movies take the longest. You can "
              "close this and run it again later: it carries on where it stopped.").pack(anchor="w", pady=(16, 0))
    cancel_btn = ttk.Button(p2, text="Cancel", command=lambda: cancel())
    cancel_btn.pack(anchor="e", side="bottom")

    # 3. the end
    p3 = ttk.Frame(root)
    pages["end"] = p3
    end_title = ttk.Label(p3, text="", font=("Segoe UI", 15, "bold"))
    end_title.pack(anchor="w")
    end_text = tk.Text(p3, wrap="word", height=14, relief="flat", background=root.cget("background"),
                       font=("Segoe UI", 10))
    end_text.pack(fill="both", expand=True, pady=10)
    end_buttons = ttk.Frame(p3)
    end_buttons.pack(fill="x")
    ttk.Button(end_buttons, text="Close", command=root.destroy).pack(side="right")
    open_btn = ttk.Button(end_buttons, text="Open the folder")
    open_btn.pack(side="right", padx=6)
    back_btn = ttk.Button(end_buttons, text="Back", command=lambda: page("pick"))

    state = {"inst": None, "t0": 0}

    def start():
        inst = Installer({s.id: pick_vars[s.id].get().strip() for s in SOURCES if pick_vars[s.id].get().strip()},
                         Path(out_var.get()), jobs=args.jobs, keep_work=args.keep_work)
        state["inst"], state["t0"] = inst, time.time()
        page("run")
        phase_lab.config(text="Starting...")

        def work():
            try:
                result = inst.run(lambda *a: events.put(("progress", a)), lambda *a: events.put(("phase", a)))
                events.put(("done", result))
            except Exception as e:   # noqa: BLE001: shown in the window
                events.put(("error", e))
        threading.Thread(target=work, daemon=True).start()
        root.after(200, pump)

    def cancel():
        inst = state["inst"]
        cancel_btn.state(["disabled"])
        phase_lab.config(text="Stopping...")
        if inst and inst.install:
            inst.install.cancel()

    def finish(title, text, ok):
        page("end")
        end_title.config(text=title, foreground="dark green" if ok else "firebrick")
        end_text.config(state="normal")
        end_text.delete("1.0", "end")
        end_text.insert("1.0", text)
        end_text.config(state="disabled")
        inst = state["inst"]
        open_btn.config(command=lambda: os.startfile(str(inst.output if ok else inst.log_path)))
        open_btn.config(text="Open the folder" if ok else "Open the log")
        if not ok:
            back_btn.pack(side="left")

    def pump():
        try:
            while True:
                kind, payload = events.get_nowait()
                if kind == "phase":
                    text, frac = (payload + (None,))[:2]
                    phase_lab.config(text=text + ("" if frac is None else f" ({frac * 100:.0f}%)"))
                    if frac is not None:
                        bar.config(value=frac * 1000)
                elif kind == "progress":
                    frac, running, done, total = payload
                    phase_lab.config(text="Converting: " + (running[0] if running else "..."))
                    bar.config(value=frac * 1000)
                    count_lab.config(text=f"{done} of {total} steps, {(time.time() - state['t0']) / 60:.0f} min so far")
                    now_lab.config(text="Also running: " + ", ".join(running[1:7]) if len(running) > 1 else "")
                elif kind == "done":
                    count, size = payload
                    inst = state["inst"]
                    finish("Done", f"The game is ready ({count} files, {size / 1024 ** 3:.2f} GB, "
                           f"{inst.seconds / 60:.0f} minutes):\n\n    {inst.game}\n\n"
                           f"To play on a PSP: copy the PSP folder in {inst.output} to the root of the memory stick "
                           f"(it merges with the PSP folder there), then find Devil May Cry 3 Portable under Game > "
                           f"Memory Stick.\n\nTo play in PPSSPP: copy it into PPSSPP's memstick folder the same way "
                           f"(memstick\\PSP\\GAME\\DMC3PSP), or open the EBOOT.PBP there with File > Load.\n\n"
                           f"The log: {inst.log_path}", True)
                    return
                elif kind == "error":
                    inst = state["inst"]
                    if isinstance(payload, Cancelled):
                        finish("Stopped", "Cancelled. Run the installer again with the same disc and folder to "
                               "carry on where it stopped.", False)
                    elif isinstance(payload, StepFailed):
                        finish("Something went wrong", f"The step \"{payload.step.name}\" failed: {payload.message}."
                               f"\n\n{payload.log_tail}\n\nThe full log: {inst.log_path}", False)
                    else:
                        finish("Something went wrong", f"{payload}\n\nThe log: {inst.log_path}", False)
                    return
        except queue.Empty:
            pass
        root.after(200, pump)

    page("pick")
    refresh()
    root.mainloop()
    return 0


def main(argv=None):
    argv = list(sys.argv if argv is None else argv)
    if len(argv) > 1 and argv[1].lower().endswith(".py"):
        return run_script(argv)
    if FROZEN:
        settle_tool_times()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--iso", help="the Devil May Cry 3: Special Edition (USA) .iso; with it, no window")
    ap.add_argument("--output", type=Path, help="the folder for PSP\\GAME\\DMC3PSP (default: the Desktop)")
    ap.add_argument("--jobs", type=int, default=0, help="steps at a time (default: cores - 1, at most 8)")
    ap.add_argument("--keep-work", action="store_true", help="keep the work folder (headers, logs) when done")
    ap.add_argument("--window", action="store_true", help="the window even with --iso (filled in)")
    args = ap.parse_args(argv[1:])
    if args.iso and not args.window:
        return cli(args)
    return gui(args)


if __name__ == "__main__":
    sys.exit(main())
