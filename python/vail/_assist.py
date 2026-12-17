"""Completion, parameter hints, help and checks for the script editor, in a process of its own.

Jedi reads scripts without running them. This adds what it cannot know: the names in the open study, the values a vail
parameter takes, and which properties vail equipment has. Messages are as in _host.py; every request has an "id", and
only the newest request of each kind is answered.
"""

from __future__ import annotations

import ast
import difflib
import functools
import os
import pickle
import queue
import re
import shutil
import sys
import typing
from typing import Any, Callable, Iterator

import vail
from vail import _base, _core, equipment
from vail._host import Pipe

_MOST = 400  # completions sent at once

_LITERALS = {name: typing.get_args(value) for name, value in vars(equipment).items() if typing.get_origin(value) is typing.Literal}
_KINDS: dict[str, tuple[str, ...]] = {"branches": ("line", "transformer", "transformer3")}
"""What is meant by the name of a class, or of a list of results."""
for _name, _class in vars(equipment).items():
    if isinstance(_class, type) and issubclass(_class, _base.Collection) and _class is not _base.Collection:
        _KINDS[_name] = _KINDS[_class._type.__name__] = (_class._type.kind,)
    if isinstance(_class, type) and issubclass(_class, _base.Elements) and _class is not _base.Elements:
        _KINDS[_name] = (_class._type._where,)
_KINDS["buses"] = ("bus",)
_KINDS["relays"] = ("relay",)
_ELEMENTS = ("oc_elements", "distance_zones", "diff_elements")
_VAIL_NAMES = {*vail.__all__, "study"}


def _open_string(code: str, end: int) -> tuple[int, str] | None:
    """Where the string that contains position `end` starts, and its opening quote. (-1, "#") in a comment."""
    i = 0
    while i < end:
        ch = code[i]
        if ch == "#":
            i = code.find("\n", i)
            if i < 0 or i >= end:
                return -1, "#"
        elif ch in "\"'":
            quote = ch * 3 if code.startswith(ch * 3, i) else ch
            start = i
            i += len(quote)
            while True:
                if i >= end:
                    return start, quote
                if code[i] == "\\":
                    i += 2
                elif code.startswith(quote, i):
                    i += len(quote)
                    break
                elif code[i] == "\n" and len(quote) == 1:
                    break  # never closed; the next line starts afresh
                else:
                    i += 1
            continue
        i += 1
    return None


def _open_brace(text: str) -> int:
    """In the text of an f-string, where the expression that is still open starts, or -1."""
    depth, start, i = 0, -1, 0
    while i < len(text):
        if depth == 0 and text[i:i + 2] in ("{{", "}}"):
            i += 1
        elif text[i] == "{":
            depth += 1
            if depth == 1:
                start = i + 1
        elif text[i] == "}" and depth:
            depth -= 1
        i += 1
    return start if depth else -1


class Assistant:
    def __init__(self, jedi: Any, libraries: str, waiting: Callable[[], bool]) -> None:
        self._jedi = jedi
        self._waiting = waiting
        self._environment = jedi.InterpreterEnvironment()
        self._path = [p for p in sys.path if p and os.path.normcase(p) != os.path.normcase(libraries)]
        self._projects: dict[str, Any] = {}
        self._study_text: str | None = None
        self._study: Any = None
        self._shown: list[Any] = []  # what the last list was made from

    def set_study(self, text: str) -> None:
        self._study_text, self._study = text, None

    def _script(self, code: str, path: str | None) -> Any:
        folder = os.path.dirname(path) if path else ""
        if folder not in self._projects:
            # Nothing is imported from the script's own folder, only read.
            self._projects[folder] = self._jedi.Project(folder or os.path.dirname(vail.__file__), smart_sys_path=False,
                                                        sys_path=([folder] if folder else []) + self._path)
        return self._jedi.Script(code, path=path, environment=self._environment, project=self._projects[folder])

    def answer(self, what: str, values: dict[str, Any]) -> dict[str, Any] | None:
        """Carry out a request: the name of a method below and its arguments."""
        try:
            return getattr(self, what)(**values)
        except (EOFError, pickle.UnpicklingError):
            # Ending this process can leave a half-written file in Jedi's cache, which would fail every time from then on.
            shutil.rmtree(self._jedi.settings.cache_directory, ignore_errors=True)
            return getattr(self, what)(**values)

    # --- Completion ---

    def complete(self, code: str, line: int, column: int, path: str | None, forced: bool = False) -> dict[str, Any]:
        lines = code.split("\n")
        before = lines[line - 1][:column]
        at = sum(len(text) + 1 for text in lines[:line - 1]) + column
        self._shown = []
        inside = _open_string(code, at)
        if inside is not None:
            start, quote = inside
            if quote == "#":
                return {"items": []}
            first = code.rfind("\n", 0, start) + 1
            prefix = re.search(r"\w*$", code[first:start]).group().lower()  # type: ignore[union-attr]
            text = code[start + len(quote):at]
            if prefix in ("f", "rf", "fr") and "\n" not in text:
                brace = _open_brace(text)
                if brace < 0:
                    return {"items": []}
                # Read the expression as if it stood on the line by itself.
                expression = text[brace:]
                indent = before[:len(before) - len(before.lstrip())]
                alone = "\n".join([*lines[:line - 1], indent + expression])
                found = self.complete(alone, line, len(indent + expression), path, forced)
                found["start"] = found.get("start", 0) + column - len(indent + expression)
                return found
            if "\n" in text:
                return {"items": []}
            items = self._in_string(code, start - len(prefix), quote, text, path)
            self._shown = [None] * len(items)
            return {"items": items, "start": column - len(text), "anywhere": True}

        word = re.search(r"\w*$", before).group()  # type: ignore[union-attr]
        if word[:1].isdigit():
            return {"items": []}
        left = before[:len(before) - len(word)].rstrip()
        member = left.endswith(".")
        importing = re.match(r"\s*(from|import)\b", before) is not None
        of_vail = re.search(r"(^|[^\w.])vail\s*\.$", left) is not None
        chosen = []
        found = self._script(code, path).complete(line, column)
        if member and not found:
            found = self._in_comprehension(lines, line, left, word, path)
        for c in found:
            name = c.name
            if name.startswith("_") and not word.startswith("_"):
                continue
            if of_vail and name not in _VAIL_NAMES and not word.startswith("_"):
                continue
            argument = name.endswith("=")
            if not word and not member and not importing and not forced and not argument:
                continue
            chosen.append((not argument, name.startswith("_"), name.lower(), name, argument, c))
        chosen.sort(key=lambda c: c[:4])
        self._shown = [c[5] for c in chosen[:_MOST]]
        return {"start": column - len(word),
                "items": [{"text": name, "kind": "argument" if argument else "method" if member and c.type == "function" else c.type}
                          for *_, name, argument, c in chosen[:_MOST]]}

    def _in_comprehension(self, lines: list[str], line: int, left: str, word: str, path: str | None) -> list[Any]:
        """Jedi does not know what b is in [x for b in study.buses if b.], so write it as a loop."""
        used = re.search(r"(\w+)(?:\s*\.\s*\w+)*\s*\.$", left)
        text = lines[line - 1]
        loop = used and re.search(rf"\bfor\s+{used.group(1)}\s+in\s+", text)
        if not used or not loop:
            return []
        depth, end = 0, loop.end()
        while end < len(text):
            if text[end] in "([{":
                depth += 1
            elif text[end] in ")]}":
                depth -= 1
            if depth < 0 or (depth == 0 and re.match(r"\s(if|for)\b", text[end:])):
                break
            end += 1
        indent = text[:len(text) - len(text.lstrip())]
        last = f"{indent}    {used.group()}{word}"
        rewritten = [*lines[:line - 1], f"{indent}for {used.group(1)} in {text[loop.end():end]}:", last]
        return self._script("\n".join(rewritten), path).complete(line + 1, len(last))

    def _in_string(self, code: str, start: int, quote: str, text: str, path: str | None) -> list[dict[str, str]]:
        """What could stand in a string, judging by what is before it."""
        before = code[:start]
        kinds: tuple[str, ...] = ()
        values: list[str] = []
        of = re.search(r"(\w+)\s*(?:\[|\.\s*(?:get|find)\s*\()\s*$", before)
        if of:
            line = before.count("\n", 0, of.start(1)) + 1
            column = of.start(1) - (before.rfind("\n", 0, of.start(1)) + 1)
            for d in self._script(before, path).infer(line, column):
                if (d.module_name or "").startswith("vail."):
                    kinds = _KINDS.get(of.group(1) if d.name == "Results" else d.name, ())
        # bus.type = "..."  or  bus.type == "..."
        given = re.search(r"\.(\w+)\s*(=|==|!=)\s*$", before)
        if given:
            line = before.count("\n", 0, given.end(1)) + 1
            column = given.end(1) - (before.rfind("\n", 0, given.end(1)) + 1)
            for c in self._script(before[:given.end(1)], path).complete(line, column):
                if c.name == given.group(1) and (c.module_name or "").startswith("vail."):
                    for word in re.findall(r"\w+", _annotation(c)):
                        values += _LITERALS.get(word, ())
                        kinds += _KINDS.get(word, ()) if given.group(2) == "=" else ()
        if not kinds and not given:
            for signature in self._signatures(before, before.count("\n") + 1, len(before) - (before.rfind("\n") + 1), path):
                if signature.index is None or not (signature.module_name or "").startswith("vail"):
                    continue
                annotation = signature.params[signature.index].to_string()
                for word in re.findall(r"\w+", annotation.split("=")[0]):
                    kinds += _KINDS.get(word, ())
                    values += _LITERALS.get(word, ())
                for group in re.findall(r"Literal\[(.*?)\]", annotation):
                    values += ast.literal_eval(f"[{group}]")
        wanted = text.lower()
        items = [{"text": v, "kind": "value"} for v in values if wanted in v.lower()]
        for kind in dict.fromkeys(kinds):
            for name, detail in self._names(kind):
                if wanted in name.lower():
                    items.append({"text": name.replace("\\", "\\\\").replace(quote[0], "\\" + quote[0]), "kind": "equipment", "detail": detail})
        items.sort(key=lambda i: (i["kind"] != "value", not i["text"].lower().startswith(wanted)))
        return items[:_MOST]

    def _names(self, kind: str) -> Iterator[tuple[str, str]]:
        """Names that stand for one item of a kind, and what each is."""
        if self._study is None:
            if self._study_text is None:
                return
            self._study = _core.Study("text", self._study_text)
        if kind == "mutual":
            return
        if kind in _ELEMENTS:  # of any relay, as it takes running the script to know which one is meant
            owners: dict[str, int] = {}
            for elements in self._study.column("relay", kind):
                for element in elements:
                    owners[element["id"]] = owners.get(element["id"], 0) + 1
            for name, n in sorted(owners.items(), key=lambda row: row[0].lower()):
                yield name, f"In {n} relay{'s' if n > 1 else ''}"
            return
        names = self._study.column(kind, "name")
        volts = self._study.column(kind, "base_kv") if kind == "bus" else [None] * len(names)
        count: dict[str, int] = {}
        for name in names:
            count[name] = count.get(name, 0) + 1
        what = kind.replace("_", " ").capitalize()
        for id, name, kv in sorted(zip(self._study.ids(kind), names, volts), key=lambda row: row[1].lower()):
            if name and count[name] == 1:
                yield name, f"{what} {id}" + (f", {kv:g} kV" if kv else "")

    def describe(self, index: int) -> dict[str, Any]:
        """More about one item of the last list. Doing this for all of them at once would be slow."""
        c = self._shown[index] if 0 <= index < len(self._shown) else None
        if c is None:
            return {}
        return {"detail": self._type_of(c), "doc": self._doc(c)}

    @staticmethod
    def _doc(d: Any) -> str:
        text = d.docstring(raw=True)
        if not text and (d.module_name or "").startswith("vail."):
            text = _written_docs(d.module_name).get(d.line, "")
            if not text and d.type == "statement":  # such as study.buses: say what a list of buses is
                text = next((t.docstring(raw=True) for t in d.infer() if (t.module_name or "").startswith("vail.")), "")
        paragraph = text.strip().split("\n\n")[0]
        return " ".join(paragraph.split())[:400]

    @staticmethod
    def _type_of(d: Any) -> str:
        if d.type in ("function", "class"):
            signatures = d.get_signatures()
            return _tidy(signatures[0].to_string()) if signatures else ""
        return "" if d.type in ("module", "keyword") else _tidy(_annotation(d) or d.get_type_hint() or "")

    # --- Hints and help ---

    def _signatures(self, code: str, line: int, column: int, path: str | None) -> list[Any]:
        return self._script(code, path).get_signatures(line, column)

    def hint(self, code: str, line: int, column: int, path: str | None) -> dict[str, Any]:
        """The call around the cursor, and which argument is being written."""
        found = self._signatures(code, line, column, path)
        if not found:
            return {}
        s = next((s for s in found if s.index is not None), found[0])
        text = _tidy(s.to_string())
        result = text.rpartition(") -> ")[2] if ") -> " in text else ""
        return {"name": s.name, "parameters": [_tidy(p.to_string()) for p in s.params], "index": -1 if s.index is None else s.index,
                "result": result, "doc": self._doc(s)}

    def help(self, code: str, line: int, column: int, path: str | None) -> dict[str, Any]:
        at = sum(len(text) + 1 for text in code.split("\n")[:line - 1]) + column
        if _open_string(code, at) is not None:
            return {}
        for d in self._script(code, path).help(line, column):
            if d.type == "keyword":
                continue
            kind = self._type_of(d)
            title = kind if d.type in ("function", "class") and kind else f"{d.name}: {kind}" if kind else f"{d.type} {d.name}"
            return {"title": title, "doc": self._doc(d)}
        return {}

    def definition(self, code: str, line: int, column: int, path: str | None) -> dict[str, Any]:
        for d in self._script(code, path).goto(line, column, follow_imports=True):
            if d.line is None or (d.module_path is None and d.in_builtin_module()):
                continue
            file = str(d.module_path) if d.module_path else None
            if file is None or (path and os.path.normcase(file) == os.path.normcase(path)):
                return {"line": d.line}
            own = path is not None and os.path.normcase(file).startswith(os.path.normcase(os.path.dirname(path) + os.sep))
            return {"line": d.line, "file": file, "library": not own}
        return {}

    # --- Checks ---

    def check(self, code: str, path: str | None) -> dict[str, Any] | None:
        """Mistakes in a script: the first one that stops Python reading it, or else properties that vail does not have.
        None if something more urgent came in."""
        try:
            tree = ast.parse(code)
        except SyntaxError as e:
            line = e.lineno or 1
            column = max((e.offset or 1) - 1, 0)
            length = (e.end_offset or 0) - (e.offset or 0) if e.end_lineno == e.lineno else 1
            return {"problems": [{"line": line, "column": column, "length": max(length, 1), "text": _sentence(e.msg), "error": True}]}
        except (ValueError, RecursionError, MemoryError):
            return {"problems": []}
        if "vail" not in code:
            return {"problems": []}
        lines = code.split("\n")
        script = self._script(code, path)
        problems = []
        for node in ast.walk(tree):
            if not isinstance(node, ast.Attribute) or node.end_lineno is None or node.end_col_offset is None:
                continue
            if self._waiting():
                return None
            # ast counts bytes, everything else counts characters
            end = len(lines[node.end_lineno - 1].encode()[:node.end_col_offset].decode(errors="ignore"))
            column = end - len(node.attr)
            if lines[node.end_lineno - 1][column:end] != node.attr:
                continue
            try:
                if isinstance(node.ctx, ast.Load) and script.goto(node.end_lineno, column):
                    continue
                members = script.complete(node.end_lineno, column)
            except Exception:
                continue  # Jedi is lost here, so there is nothing to say
            names = {m.name for m in members}
            owners = {m.parent().name for m in members if not m.name.startswith("_") and (m.module_name or "").startswith("vail")}
            public = [m for m in members if not m.name.startswith("_")]
            if not owners or node.attr in names or not all((m.module_name or "").startswith("vail") for m in public):
                continue
            close = difflib.get_close_matches(node.attr, [m.name for m in public], 1, 0.5)
            problems.append({"line": node.end_lineno, "column": column, "length": len(node.attr), "error": False,
                             "text": f"There is no {node.attr!r} here." + (f" Did you mean {close[0]!r}?" if close else "")})
        return {"problems": problems}


def _annotation(d: Any) -> str:
    """The type of a property as vail declares it, which says more than Jedi does: BusType instead of nothing."""
    if d.type != "property" or not (d.module_name or "").startswith("vail."):
        return ""
    owner = getattr(sys.modules.get(d.module_name), d.parent().name, None)
    getter = getattr(getattr(owner, d.name, None), "fget", None)
    return str(getattr(getter, "__annotations__", {}).get("return", ""))


@functools.lru_cache(None)
def _written_docs(module: str) -> dict[int, str]:
    """Descriptions of the properties and attributes in a vail module, by line. Jedi leaves these out."""
    found: dict[int, str] = {}
    source = sys.modules.get(module)
    if source is None or not source.__file__ or not source.__file__.endswith(".py"):
        return found
    with open(source.__file__, encoding="utf-8") as file:
        tree = ast.parse(file.read())
    for node in ast.walk(tree):
        if isinstance(node, ast.ClassDef):
            named: dict[str, str] = {}
            for item in node.body:  # Jedi points at the setter, but the getter before it has the description
                if isinstance(item, ast.FunctionDef):
                    found[item.lineno] = named.setdefault(item.name, ast.get_docstring(item) or "")
        body = getattr(node, "body", None)
        for item, after in zip(body, body[1:]) if isinstance(body, list) else ():
            if isinstance(item, (ast.Assign, ast.AnnAssign)) and isinstance(after, ast.Expr) and isinstance(after.value, ast.Constant):
                found[item.lineno] = str(after.value.value)
    return found


def _tidy(text: str) -> str:
    """Types as a reader wants them, without the modules they come from."""
    text = re.sub(r"\b(equipment|typing|builtins)\.", "", text)
    return re.sub(r"(?<=[\w\]\"'])=(?=[\w\"'(\[{-])", " = ", text) if ":" in text else text


def _sentence(text: str) -> str:
    return text[:1].upper() + text[1:] + ("" if text.endswith((".", "?")) else ".")


def main() -> None:
    libraries, cache = sys.argv[1:3]
    sys.path.append(libraries)
    import jedi

    jedi.settings.cache_directory = cache
    pipe = Pipe()
    pipe.start()
    assistant = Assistant(jedi, libraries, lambda: not pipe.requests.empty())
    waiting: dict[str, dict[str, Any]] = {}
    while True:
        # Take everything that has come in. An older request of the same kind is out of date.
        while not waiting or not pipe.requests.empty():
            try:
                message = pipe.requests.get(timeout=3600)
            except queue.Empty:
                continue
            if "study" in message:
                assistant.set_study(message.pop("study"))
            waiting.pop(message["do"], None)
            waiting[message["do"]] = message
        what = next((w for w in waiting if w != "check"), "check")  # the check is the least urgent
        request = waiting.pop(what)
        values = {k: v for k, v in request.items() if k not in ("do", "id")}
        answer: dict[str, Any] | None
        try:
            answer = assistant.answer(what, values)
        except Exception as e:  # Jedi can fail on unfinished code; having nothing to offer is fine
            answer = {"failed": f"{type(e).__name__}: {e}"}
        if answer is None:
            waiting[what] = request
            continue
        pipe.send({**answer, "id": request["id"]})


if __name__ == "__main__":
    main()
