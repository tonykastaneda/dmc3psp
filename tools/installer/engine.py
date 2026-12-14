"""The installer's engine: runs the sources' steps side by side, resumably, with a log (docs/INSTALLER.md).

Each step runs one of the build's generators (tools/*.py) in its own process, writing into its own staging folder:
{out} for files beside the EBOOT, {gen} for generated headers. When it succeeds, its files move into the game folder
and its headers into the work folder's generated/, and the state file records them. A rerun with the same input
(fingerprint) and installer skips a step whose files are all there; a step that made only headers is rerun only if a
pack still has to be made from them.
"""
from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import threading
import time
from concurrent.futures import FIRST_COMPLETED, ThreadPoolExecutor, wait
from dataclasses import dataclass, field
from pathlib import Path

FROZEN = getattr(sys, "frozen", False)
BASE = Path(getattr(sys, "_MEIPASS", Path(__file__).resolve().parents[2]))   # the bundle, or the repository
TOOLS = BASE / "tools"
CREATE_NO_WINDOW = 0x08000000 if os.name == "nt" else 0


@dataclass
class Step:
    id: str
    name: str                      # what the window shows
    script: str | None = None      # tools/<script>
    args: list = field(default_factory=list)   # {iso} {out} {gen} {game} {work} {src} {art} filled in at run time
    weight: float = 4.0            # rough seconds, for the progress bar
    after: tuple = ()              # step ids, or "group:<name>", that must finish first
    group: str = "gen"
    tools_cwd: bool = False        # run from tools/ (as the build does for a few)
    call: object = None            # instead of a script: call(ctx) -> list of game-relative files it made


class StepFailed(Exception):
    def __init__(self, step, message, log_tail=""):
        super().__init__(f"{step.name}: {message}")
        self.step, self.message, self.log_tail = step, message, log_tail


class Cancelled(Exception):
    pass


class Install:
    """One run: steps into game_dir, with work_dir beside it for headers, staging and logs."""

    def __init__(self, steps, inputs, game_dir: Path, work_dir: Path, log_path: Path, state_path: Path, key: str,
                 jobs: int = 0, ffmpeg: str = "", say=print):
        self.steps = {s.id: s for s in steps}
        self.order = [s.id for s in steps]
        self.inputs = inputs                     # {"iso": path, ...}
        self.game, self.work = Path(game_dir), Path(work_dir)
        self.log_path, self.state_path, self.key = Path(log_path), Path(state_path), key
        self.jobs = jobs or max(1, min(8, (os.cpu_count() or 2) - 1))
        self.ffmpeg = ffmpeg
        self.say = say
        self.cancelled = threading.Event()
        self.lock = threading.Lock()
        self.procs = {}
        self.running = []                        # names, for the window
        self.done_weight = 0.0
        self.total_weight = 1.0
        self.finished = 0
        self.scheduled = []
        self.state = self._load_state()

    # --- state -----------------------------------------------------------------------------------------------------
    def _load_state(self):
        try:
            state = json.loads(self.state_path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            state = {}
        if state.get("key") != self.key:
            state = {"key": self.key, "steps": {}}
        state.setdefault("steps", {})
        return state

    def _save_state(self):
        tmp = self.state_path.with_suffix(".tmp")
        tmp.write_text(json.dumps(self.state, indent=1), encoding="utf-8")
        os.replace(tmp, self.state_path)

    def log(self, text):
        with self.lock, self.log_path.open("a", encoding="utf-8") as f:
            f.write(text if text.endswith("\n") else text + "\n")

    # --- what to run -----------------------------------------------------------------------------------------------
    def _files_ok(self, sid):
        rec = self.state["steps"].get(sid)
        return rec is not None and all((self.game / f).exists() for f in rec["files"])

    def _headers_ok(self, sid):
        rec = self.state["steps"].get(sid)
        return rec is not None and all((self.work / "generated" / h).exists() for h in rec["headers"])

    def plan(self):
        packs = [i for i in self.order if self.steps[i].group == "packs"]
        packs_needed = [i for i in packs if not self._files_ok(i)]
        run = []
        for i in self.order:
            s = self.steps[i]
            if s.call is not None:
                run.append(i)                     # cheap, always (the EBOOT)
            elif not self._files_ok(i):
                run.append(i)
            elif packs_needed and s.group != "packs" and self.state["steps"][i]["headers"] and not self._headers_ok(i):
                run.append(i)
        return run

    def _deps(self, sid, run_set):
        out = set()
        for a in self.steps[sid].after:
            if a.startswith("group:"):
                g = a[6:]
                out |= {i for i in run_set if self.steps[i].group == g and i != sid}
            elif a in run_set:
                out.add(a)
        return out

    # --- running ---------------------------------------------------------------------------------------------------
    def run(self, progress=None):
        """progress(fraction, running_names, finished, total) is called as steps start and end."""
        self.game.mkdir(parents=True, exist_ok=True)
        for d in ("generated", "stub", "stage", "logs", "demo"):
            (self.work / d).mkdir(parents=True, exist_ok=True)
        run = self.plan()
        skipped = len(self.order) - len(run)
        self.scheduled = run
        self.total_weight = sum(self.steps[i].weight for i in run) or 1.0
        self.log(f"[{time.strftime('%H:%M:%S')}] {len(run)} steps to run, {skipped} already done from this disc; "
                 f"{self.jobs} at a time")
        run_set = set(run)
        deps = {i: self._deps(i, run_set) for i in run}
        pending = sorted(run, key=lambda i: -self.steps[i].weight)   # the long ones first
        finished = set()
        futures = {}

        def report():
            if progress:
                progress(self.done_weight / self.total_weight, list(self.running), self.finished, len(run))

        with ThreadPoolExecutor(self.jobs) as pool:
            failure = None
            while pending or futures:
                if self.cancelled.is_set() or failure:
                    pending = []
                while pending and len(futures) < self.jobs:
                    ready = next((i for i in pending if deps[i] <= finished), None)
                    if ready is None:
                        break
                    pending.remove(ready)
                    with self.lock:
                        self.running.append(self.steps[ready].name)
                    futures[pool.submit(self._run_step, self.steps[ready])] = ready
                    report()
                if not futures:
                    if pending:   # nothing runnable and nothing running: a dependency failed or a cycle
                        raise RuntimeError(f"steps can't start: {pending[:5]}")
                    break
                done, _ = wait(list(futures), timeout=0.5, return_when=FIRST_COMPLETED)
                for fut in done:
                    sid = futures.pop(fut)
                    with self.lock:
                        self.running.remove(self.steps[sid].name)
                    try:
                        fut.result()
                    except (StepFailed, Cancelled) as e:
                        failure = failure or e
                        self._kill_all()
                    except Exception as e:   # noqa: BLE001: report any crash as the step's failure
                        failure = failure or StepFailed(self.steps[sid], f"{type(e).__name__}: {e}")
                        self._kill_all()
                    else:
                        finished.add(sid)
                        self.finished += 1
                        self.done_weight += self.steps[sid].weight
                    report()
            if failure:
                raise failure
            if self.cancelled.is_set():
                raise Cancelled()
        return run

    def cancel(self):
        self.cancelled.set()
        self._kill_all()

    def _kill_all(self):
        with self.lock:
            procs = list(self.procs.values())
        for p in procs:
            if p.poll() is None:
                try:
                    subprocess.run(["taskkill", "/F", "/T", "/PID", str(p.pid)], capture_output=True,
                                   creationflags=CREATE_NO_WINDOW) if os.name == "nt" else p.kill()
                except OSError:
                    pass

    def _fill(self, arg, stage):
        values = {"out": stage / "out", "gen": stage / "gen", "game": self.game, "work": self.work,
                  "src": BASE / "psp" / "testroom", "art": BASE / ".tools", **self.inputs}
        for k, v in values.items():
            arg = arg.replace("{" + k + "}", str(v))
        return arg

    def _run_step(self, step: Step):
        if self.cancelled.is_set():
            raise Cancelled()
        t0 = time.time()
        if step.call is not None:
            files = step.call(self)
            self._record(step, files, [])
            self.log(f"[{time.strftime('%H:%M:%S')}] done  {step.name} ({time.time() - t0:.1f} s)")
            return
        stage = self.work / "stage" / step.id
        shutil.rmtree(stage, ignore_errors=True)
        (stage / "out").mkdir(parents=True)
        (stage / "gen").mkdir(parents=True)
        args = [self._fill(a, stage) for a in step.args]
        script = TOOLS / step.script
        cmd = [sys.executable, str(script), *args] if FROZEN else [sys.executable, "-X", "utf8", str(script), *args]
        env = dict(os.environ, PYTHONIOENCODING="utf-8", PYTHONUTF8="1", DMC3_DEMO_WORK=str(self.work / "demo"),
                   PYTHONDONTWRITEBYTECODE="1")
        if self.ffmpeg:
            env["DMC3_FFMPEG"] = self.ffmpeg
        step_log = self.work / "logs" / f"{step.id}.txt"
        with step_log.open("w", encoding="utf-8", errors="replace") as out:
            out.write("$ " + " ".join(f'"{c}"' if " " in c else c for c in [step.script, *args]) + "\n")
            out.flush()
            p = subprocess.Popen(cmd, cwd=str(TOOLS if step.tools_cwd else self.work), env=env, stdout=out,
                                 stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, creationflags=CREATE_NO_WINDOW)
            with self.lock:
                self.procs[step.id] = p
            code = p.wait()
            with self.lock:
                self.procs.pop(step.id, None)
        text = step_log.read_text(encoding="utf-8", errors="replace")
        self.log(f"[{time.strftime('%H:%M:%S')}] ----- {step.name} ({step.id}), exit {code}, "
                 f"{time.time() - t0:.1f} s\n{text.rstrip()}\n")
        if self.cancelled.is_set():
            raise Cancelled()
        if code != 0:
            tail = "\n".join(text.rstrip().splitlines()[-12:])
            raise StepFailed(step, f"stopped with exit code {code}", tail)
        files = self._move(stage / "out", self.game)
        headers = self._move(stage / "gen", self.work / "generated")
        if not files and not headers and step.group not in ("rooms",):
            raise StepFailed(step, "made no files", "\n".join(text.rstrip().splitlines()[-12:]))
        self._record(step, files, headers)
        shutil.rmtree(stage, ignore_errors=True)

    @staticmethod
    def _move(src: Path, dst: Path):
        made = []
        for f in sorted(src.rglob("*")):
            if f.is_file():
                rel = f.relative_to(src)
                target = dst / rel
                target.parent.mkdir(parents=True, exist_ok=True)
                os.replace(f, target)
                made.append(rel.as_posix())
        return made

    def _record(self, step, files, headers):
        with self.lock:
            self.state["steps"][step.id] = {"files": files, "headers": headers}
            self._save_state()
