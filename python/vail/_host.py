"""Runs scripts for the Vail window, in a process of its own.

The window and this process exchange messages over the standard input and output pipes: four bytes of length, lowest
first, then that much JSON. Anything else that writes to standard output is sent to standard error instead, so it cannot
damage the messages.

From the window                                     To the window
  {"do": "run", "code", "name", "path", "study"}      {"do": "output", "text", "error": bool}
  {"do": "console", "code", "study"}                  {"do": "ask", "id", "what", ...}
  {"do": "stop"}                                      {"do": "done", "status", "revision", "line"}
  {"do": "answer", "id", ...}
"""

from __future__ import annotations

import ast
import builtins
import faulthandler
import io
import json
import linecache
import os
import queue
import signal
import sys
import threading
import traceback
import types
from typing import Any

import vail
from vail import _live
from vail._core import StudyError

_BACKEND = "module://vail._window_backend"
_HERE = os.path.normcase(os.path.abspath(__file__))
_PACKAGE = os.path.normcase(os.path.dirname(os.path.abspath(__file__)) + os.sep)


class _Uninterrupted:
    """Makes Stop wait until the end of a with block, on the script's thread.

    Python raises the stop between any two steps, even while a queue gives its lock back and takes it again. The lock
    would then stay taken, or an error about it would hide the stop.
    """

    def __init__(self) -> None:
        self.running = False  # whether there is a script to stop
        self._depth = 0
        self._stop = False

    def begin(self) -> None:
        self._stop = False
        self.running = True

    def interrupt(self, *_: Any) -> None:
        """Handles the signal, so it is always called on the script's thread."""
        if self._depth:
            self._stop = True
        elif self.running:
            raise KeyboardInterrupt

    def __enter__(self) -> None:
        if threading.current_thread() is threading.main_thread():
            self._depth += 1

    def __exit__(self, *_: object) -> None:
        if threading.current_thread() is threading.main_thread():
            self._depth -= 1
            if self._stop and not self._depth:
                self._stop = False
                if self.running:
                    raise KeyboardInterrupt


_uninterrupted = _Uninterrupted()


class Pipe:
    """Messages to and from the window. Threads do the reading and writing, so stopping a script cannot cut a message short."""

    def __init__(self) -> None:
        self._in = os.fdopen(os.dup(0), "rb")
        self._out = os.fdopen(os.dup(1), "wb")
        nothing = os.open(os.devnull, os.O_RDONLY)
        os.dup2(nothing, 0)
        os.close(nothing)
        os.dup2(2, 1)
        self._sending: queue.Queue[bytes] = queue.Queue(64)  # a script that prints without end waits here
        self.requests: queue.Queue[dict[str, Any]] = queue.Queue()
        self.answers: queue.Queue[dict[str, Any]] = queue.Queue()

    def start(self) -> None:
        threading.Thread(target=self._write, daemon=True).start()
        threading.Thread(target=self._read, daemon=True).start()

    def send(self, message: dict[str, Any]) -> None:
        body = json.dumps(message).encode()
        with _uninterrupted:
            self._sending.put(len(body).to_bytes(4, "little") + body)

    def _write(self) -> None:
        while True:
            try:
                self._out.write(self._sending.get())
                self._out.flush()
            except OSError:
                os._exit(0)

    def _read(self) -> None:
        while True:
            size = self._in.read(4)
            body = self._in.read(int.from_bytes(size, "little")) if len(size) == 4 else b""
            if not body:
                os._exit(0)  # the window is gone, so nothing is left to work for
            message = json.loads(body)
            if message["do"] == "stop":
                if _uninterrupted.running:
                    signal.raise_signal(signal.SIGINT)  # also wakes time.sleep()
            elif message["do"] == "answer":
                self.answers.put(message)
            else:
                self.requests.put(message)


class Output(io.TextIOBase):
    """sys.stdout or sys.stderr. Text goes out in batches, because one message per print is slow."""

    encoding = "utf-8"
    _lock = threading.RLock()
    _parts: list[tuple[str, bool]] = []
    _size = 0
    _pipe: Pipe

    def __init__(self, error: bool) -> None:
        self._error = error

    def writable(self) -> bool:
        return True

    def write(self, text: str) -> int:
        if not isinstance(text, str):
            raise TypeError(f"write() needs text, not {type(text).__name__}")
        with _uninterrupted, Output._lock:
            Output._parts.append((text, self._error))
            Output._size += len(text)
            full = Output._size > 32768
        if full:
            self.send_all()
        return len(text)

    def flush(self) -> None:
        self.send_all()

    @classmethod
    def send_all(cls) -> None:
        with _uninterrupted, cls._lock:
            parts, Output._parts, Output._size = cls._parts, [], 0
            while parts:
                error = parts[0][1]
                n = next((i for i, p in enumerate(parts) if p[1] != error), len(parts))
                cls._pipe.send({"do": "output", "text": "".join(p[0] for p in parts[:n]), "error": error})
                parts = parts[n:]


def _send_regularly() -> None:
    pause = threading.Event()
    while not pause.wait(0.04):
        Output.send_all()


class Host:
    def __init__(self, pipe: Pipe) -> None:
        self._pipe = pipe
        self._asked = 0
        self._study: _live.LiveStudy | None = None
        self._main = self._new_main(None)

    # --- Talking to the window ---

    def ask(self, what: str, **values: Any) -> dict[str, Any]:
        Output.send_all()
        self._asked += 1
        self._pipe.send({**values, "do": "ask", "id": self._asked, "what": what})
        while True:
            try:
                with _uninterrupted:
                    answer = self._pipe.answers.get(timeout=0.1)  # Stop gets through in between
            except queue.Empty:
                continue
            if answer["id"] == self._asked:  # not one that a stopped script was waiting for
                break
        if "error" in answer:
            raise StudyError(answer["error"])
        return answer

    def _take_study(self, study: dict[str, Any] | None) -> None:
        if study is None:
            return
        if self._study is None:
            self._study = _live.LiveStudy(self.ask, study["text"], study["path"], study["revision"])
            vail.study = self._study
            _live.view._connect(self.ask, self._study)
        else:
            self._study._take(study["text"], study["revision"])
            self._study.path = study["path"]

    # --- Running code ---

    @staticmethod
    def _new_main(path: str | None) -> types.ModuleType:
        main = types.ModuleType("__main__")
        main.__dict__["__builtins__"] = builtins
        main.__dict__["vail"] = vail
        if path:
            main.__file__ = path
        sys.modules["__main__"] = main
        return main

    def run(self, request: dict[str, Any]) -> None:
        self._take_study(request.get("study"))
        script = request["do"] == "run"
        name = request["name"]
        path = request.get("path")
        if script:
            self._main = self._new_main(path)
            sys.argv = [path or name]
            if path:
                sys.path.insert(0, os.path.dirname(path))
        if self._study:
            self._study._step = f"Run {os.path.basename(name)}" if script else "Console"
        code = request["code"]
        # So that a traceback can quote code that is not in a file.
        linecache.cache[name] = (len(code), None, code.splitlines(keepends=True), name)  # type: ignore[assignment]

        status, line = "ok", 0
        try:
            _uninterrupted.begin()
            try:
                self._execute(code, name, "\n" * (request.get("first_line", 1) - 1), script)
                self._figures(show=True)
            finally:
                # Changes made before an error are kept, as one undo step.
                if self._study:
                    self._study._send_loose()
                _uninterrupted.running = False
        except KeyboardInterrupt:
            status = "stopped"
        except SystemExit as e:
            if e.code not in (None, 0):
                status = "error"
                print(e.code, file=sys.stderr)
        except BaseException as e:
            status = "error"
            line = self._report(e, name)
        _uninterrupted.running = False
        self._figures(show=False)
        for stream in (sys.stdout, sys.stderr):
            try:
                stream.flush()
            except Exception:
                pass  # the script may have replaced or closed them
        Output.send_all()
        self._pipe.send({"do": "done", "status": status, "line": line, "revision": self._study._revision if self._study else -1})

    @staticmethod
    def _figures(show: bool) -> None:
        """Show the figures that plt.show() has not, or drop them after an error so the next script does not show them."""
        plt = sys.modules.get("matplotlib.pyplot")
        if plt and plt.get_fignums() and plt.get_backend() == _BACKEND:
            plt.show() if show else plt.close("all")

    def _execute(self, code: str, name: str, padding: str, script: bool) -> None:
        tree = ast.parse(padding + code, name)
        if script:
            exec(compile(tree, name, "exec"), self._main.__dict__)
            return
        # In the console, a last line that has a value shows it.
        last = tree.body.pop() if tree.body and isinstance(tree.body[-1], ast.Expr) else None
        exec(compile(tree, name, "exec"), self._main.__dict__)
        if last is not None:
            value = eval(compile(ast.Expression(last.value), name, "eval"), self._main.__dict__)
            if value is not None:
                self._main.__dict__["_"] = value
                print(repr(value))

    @staticmethod
    def _report(error: BaseException, name: str) -> int:
        """Print a traceback of the user's code, and return the line of the script to mark."""
        shown = traceback.TracebackException.from_exception(error)
        seen: set[int] = set()
        pending = [shown]
        while pending:
            e = pending.pop()
            if id(e) in seen:
                continue
            seen.add(id(e))
            # vail's own lines only matter when the mistake may be vail's.
            drop = _PACKAGE if isinstance(error, (StudyError, AttributeError)) else _HERE
            e.stack = traceback.StackSummary.from_list([f for f in e.stack if not os.path.normcase(f.filename).startswith(drop)])
            pending += [x for x in (e.__cause__, e.__context__) if x is not None]
        print("".join(shown.format()), end="", file=sys.stderr)
        if isinstance(error, SyntaxError) and error.filename == name:
            return error.lineno or 0
        return next((f.lineno or 0 for f in reversed(shown.stack) if f.filename == name), 0)


def _no_input(prompt: object = "") -> str:
    raise RuntimeError("input() does not work in Vail. Put the value in the script instead.")


def main() -> None:
    pipe = Pipe()
    faulthandler.enable(open(2, "w", closefd=False))
    Output._pipe = pipe
    sys.stdout, sys.stderr = Output(False), Output(True)
    builtins.input = _no_input
    os.environ["MPLBACKEND"] = _BACKEND  # only read if a script uses matplotlib

    signal.signal(signal.SIGINT, _uninterrupted.interrupt)
    pipe.start()
    threading.Thread(target=_send_regularly, daemon=True).start()
    host = Host(pipe)
    while True:
        host.run(pipe.requests.get())


if __name__ == "__main__":
    main()
