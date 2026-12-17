"""Writes B-scripting-reference.md from the source code of the vail package.

Run it after the package changes, from any folder:

    python docs/guide/reference.py

It reads python/vail with the ast module, so it needs no build. Descriptions come from the docstrings. With --check, it only
tells whether the file on disk is up to date.
"""

from __future__ import annotations

import ast
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PACKAGE = HERE.parents[1] / "python" / "vail"
TARGET = HERE / "B-scripting-reference.md"
FILES = ("__init__", "_base", "equipment", "_study", "_pairs", "results", "table", "_compare", "_merge", "_history", "_issued", "_live")

# Described once, not again in each class that has them.
COMMON = {"Equipment", "Generic", "object", "NamedTuple", "Collection", "Elements"}
# Where a type name of the code says less than a word.
TYPES = {"equipment.": "", "results.": "", "collections.abc.": "", "str | os.PathLike[str]": "path"}

# Descriptions for members that have none in the code, by class and name, or by name alone.
TEXTS = {
    "kind": "What it is, as a word such as \"line\".", "id": "Its number in the study.", "name": "Its name.", "relay": "The relay it belongs to.",
    "study": "The study it is in.", "Problem.text": "What is wrong, as a sentence.",
    "Problem.equipment": "The equipment that it is about.", "LinePoint.line": "The line.",
    "LinePoint.percent": "Distance from bus_from, percent of the line.", "LinePoint.open_end": "True for the line side of an open breaker.",
    "StudyFlowResult.contingency": "The contingency that was solved.", "StudyFlowResult.loss_mw": "Losses, MW.",
    "StudyFlowResult.lowest_pu": "Lowest voltage of any bus, per unit.", "StudyFlowResult.lowest_bus": "The bus with that voltage.",
    "StudyFlowResult.highest_pu": "Highest voltage of any bus, per unit.", "StudyFlowResult.highest_bus": "The bus with that voltage.",
    "RuledOut.outages": "The equipment that is out together.", "RuledOut.note": "Why it does not count.",
    "Terminal.branch": "The line, transformer, or grounding bank.", "Terminal.end": "The end or neutral of it.", "PairResult.pair": "The pair.",
    "RelayDevice.device": "The relay itself.", "Phasors.zero": "The zero-sequence part.", "Phasors.positive": "The positive-sequence part.",
    "Phasors.negative": "The negative-sequence part.", "Coverage.results": "One result for each element and line.",
    "Coordination.results": "One result for each pair, check, and fault.", "Sweep.points": "The faults, in order. You can also loop over the sweep itself.",
    "Change.what": "What happened to it.", "Change.name": "What it is called in the second study.",
    "Table.columns": "The names of the columns.", "Table.rows": "The rows.",
}
LEFT_OUT = {"graphic", "RelayDevice.move_to"}  # the drawing, and a function that only raises an error

INTRO = """# Scripting reference

This appendix lists the public parts of the `vail` package: every class, property, and method. It is written by a program from the
descriptions in the code, so it has the same words as the hints in the script editor. [Python](16-python.md) explains the ideas
behind the package and has complete scripts.

## How to read the tables {#how-to-read}

Each class has a table of its properties and a table of its methods. The following rules apply to all of them:

- A type such as `float | None` means a number or nothing.
- In the column for methods, a value after `=` is what you get if you leave the argument out. You have to give the names of all
  arguments after a `*`, as in `study.fault(3, "1LG", r_ohm=5)`.
- For equipment, relays, pairs, and the study, you can change a property unless its description ends with *Read only*. Results can't
  be changed.
- Where a method takes equipment, you can pass the object. Most of them also take its number or name.
- Equipment that the diagram shows also has a property `graphic`, with the place and shape of its symbol. The tables leave it out.
- Units are in the names: `_pu`, `_mw`, `_kv`, `_amps`, `_ohm`, `_sec`, `_deg`. Per unit is on the MVA base of the study, unless the
  description says otherwise.

The following figure shows how you get from one object to the next.

![A study leads to collections, to equipment, and to its relays. The study also leads to results and tables.](figures/B-objects.svg "The main objects, and the code that leads from one to the next.")
"""

# Heading, anchor, introduction, and classes. A class can have a sentence of its own for how to get one.
GROUPS = [
    ("Studies", "studies", "A study holds the network, its relays, and its cases.", [("Study", ""), ("Problem", "From `study.check()`.")]),
    ("What all equipment has in common", "common",
     "Each item of equipment has the members of `Equipment`, and each collection, such as `study.lines`, has those of `Collection`.",
     [("Equipment", ""), ("Collection", "")]),
    ("Network", "network",
     "The following classes are the equipment of the network. Each section starts with the call that adds one. All other properties "
     "can follow as named arguments, such as `rate_a_mva=250`.",
     [("Bus", ""), ("Line", ""), ("LinePoint", "From `line.point(50)` or `line.open_end(\"from\")`."), ("Transformer", ""), ("Transformer3", ""),
      ("Generator", ""), ("Inverter", ""), ("Load", ""), ("Shunt", ""), ("GroundingBank", ""), ("MutualCoupling", ""), ("Substation", "")]),
    ("Relays", "relays",
     "A `Relay` is the protection at one end of a branch. Its elements are in lists by name, such as `relay.overcurrent[\"67N\"]`.",
     [("Relay", ""), ("Elements", "The lists `relay.overcurrent`, `relay.zones`, and so on are of this kind."),
      ("OvercurrentElement", "From `relay.overcurrent`."), ("DistanceZone", "From `relay.zones`."),
      ("DifferentialElement", "From `relay.differential`."), ("PilotScheme", "From `relay.pilot`."), ("RelayDevice", "From `relay.devices`.")]),
    ("Cases and power flow studies", "cases",
     "Cases are conditions with a name, saved with the study. [Cases and studies](13-cases-and-studies.md) explains them.",
     [("PowerFlowCase", ""), ("FaultCase", ""), ("CaseStudy", ""), ("Contingency", ""), ("StudyResults", "From `case_study.results()`."),
      ("StudyFlowResult", "One row of `StudyResults`.")]),
    ("Coordination", "checking-relays",
     "These classes check relays against each other and against the lines that they protect. [Coordination](12-coordination.md) "
     "explains the method.",
     [("Pairs", "This is `study.pairs`."), ("Pair", "From `study.pairs[primary, backup]`."), ("PairCase", "From `pair.cases`."),
      ("Check", "From `pair.checks`."), ("RuledOut", "From `pair.ruled_out`."), ("Terminal", "One of the places in a coordination study."),
      ("Coordination", "From `pair.results()` or `study.check_coordination()`."), ("PairResult", "One item of `Coordination`."),
      ("Coverage", "From `study.coverage()` or `relay.coverage()`."), ("CoverageResult", "One item of `coverage.results`."),
      ("LoadResult", "One item of `coverage.load`.")]),
    ("Results", "results", "Results keep their numbers when the study changes. Look a result up by its equipment, as in `fault.buses[bus]`.",
     [("Phasors", "Any three-phase voltage or current."), ("PowerFlow", "From `study.power_flow()`."), ("BusFlow", "From `flow.buses`."),
      ("BranchFlow", "From `flow.branches`."), ("Fault", "From `study.fault(...)`."), ("BusFault", "From `fault.buses`."),
      ("BranchFault", "From `fault.branches`."), ("SourceFault", "From `fault.sources`."), ("NeutralFault", "From `fault.neutrals`."),
      ("RelayFault", "From `fault.relays`."), ("ElementFault", "From `relay_fault.elements`."), ("Sweep", "From `study.sweep(...)`."),
      ("FaultPoint", "One fault of a `Sweep`. A `Fault` has these members too.")]),
    ("Comparing", "comparing",
     "`vail.compare(a, b)` lists what differs between two studies. [Study files](14-study-files.md#compare) explains how items are matched.",
     [("Comparison", "From `vail.compare(before, after)`. It is a tuple of `Change`."), ("Change", "One item of a `Comparison`."),
      ("FieldChange", "From `change.fields`.")]),
    ("Merging", "merging",
     "`vail.merge(base, mine, theirs)` brings the changes of two studies together. [Scripting with Python](16-python.md#merge) has an example.",
     [("Merged", "From `vail.merge(base, mine, theirs)`. It is a tuple of `MergedChange`."), ("MergedChange", "One item of a `Merged`."),
      ("MergedValue", "From `change.values`.")]),
    ("Versions", "versions",
     "Every `study.save()` adds a version to the file. [Scripting with Python](16-python.md#history) has an example.",
     [("Version", "From `study.history()`.")]),
    ("Issued studies", "issued-studies",
     "`study.issue(path)` writes a study with its results. [Scripting with Python](16-python.md#issued) has an example.",
     [("Issued", "From `study.issued`."), ("IssuedCheck", "From `study.check_issued()`."), ("IssuedResult", "One result of either.")]),
    ("Tables and the window", "tables", "Tables hold rows for printing and export. The object `vail.view` exists in scripts that run in the window.",
     [("Table", "From the `table` methods, or `vail.Table(columns, rows)`."), ("View", "This is `vail.view`.")]),
]


class Member:
    def __init__(self, name: str, type: str, text: str, *, fixed: bool = False, call: str = "") -> None:
        self.name, self.type, self.text, self.fixed, self.call = name, type, text, fixed, call


classes: dict[str, ast.ClassDef] = {}
functions: dict[str, ast.FunctionDef] = {}
choices: list[tuple[str, ast.expr]] = []


def read() -> None:
    for file in FILES:
        for node in ast.parse((PACKAGE / f"{file}.py").read_text(encoding="utf-8")).body:
            if isinstance(node, ast.ClassDef):
                classes[node.name] = node
            elif isinstance(node, ast.FunctionDef) and not node.name.startswith("_") and file in ("__init__", "results", "_compare", "_merge"):
                functions.setdefault(node.name, node)
            elif isinstance(node, ast.Assign) and isinstance(node.value, ast.Subscript) and ast.unparse(node.value.value) == "Literal":
                choices.append((ast.unparse(node.targets[0]), node.value.slice))


def words(node: ast.expr | None) -> str:
    """A type as text."""
    if node is None:
        return ""
    text = ast.unparse(node).replace("'", '"')
    if isinstance(node, ast.Constant) and isinstance(node.value, str):
        text = node.value
    text = re.sub(r"\bT\b", "item", re.sub(r"\bE\b", "element", text))
    for old, new in TYPES.items():
        text = text.replace(old, new)
    return text


def join(text: str) -> str:
    """A docstring as one paragraph, with a full stop at the end of each line that is a sentence."""
    text = " ".join(line.strip() for line in text.strip().splitlines() if line.strip())
    return text if not text or text[-1] in ".!?" else text.removesuffix(":") + "."


def string(node: ast.stmt) -> str | None:
    if isinstance(node, ast.Expr) and isinstance(node.value, ast.Constant) and isinstance(node.value.value, str):
        return node.value.value
    return None


def call(node: ast.FunctionDef) -> str:
    """Name and arguments without types."""
    a = node.args
    plain = [x.arg for x in a.posonlyargs + a.args]
    defaults: list[ast.expr | None] = [None] * (len(plain) - len(a.defaults)) + list(a.defaults)
    parts = [n if d is None else f"{n}={ast.unparse(d)}" for n, d in zip(plain, defaults) if n not in ("self", "cls")]
    if a.vararg:
        parts.append("*" + a.vararg.arg)
    elif a.kwonlyargs:
        parts.append("*")
    parts += [n.arg if d is None else f"{n.arg}={ast.unparse(d)}" for n, d in zip(a.kwonlyargs, a.kw_defaults)]
    if a.kwarg:
        parts.append("**" + a.kwarg.arg)
    return f"{node.name}({', '.join(parts)})".replace("'", '"')


def own_members(node: ast.ClassDef) -> list[Member]:
    found: dict[str, Member] = {}
    body = list(node.body)
    init = next((f for f in body if isinstance(f, ast.FunctionDef) and f.name == "__init__"), None)
    if init:  # what the constructor stores under the name of an argument
        arguments = {a.arg: a.annotation for a in init.args.args}
        for i, item in enumerate(init.body):
            target = item.target if isinstance(item, ast.AnnAssign) else item.targets[0] if isinstance(item, ast.Assign) else None
            if not isinstance(target, ast.Attribute) or target.attr.startswith("_"):
                continue
            annotation = item.annotation if isinstance(item, ast.AnnAssign) else arguments.get(target.attr)
            if annotation is not None:
                about = string(init.body[i + 1]) if i + 1 < len(init.body) else None
                found[target.attr] = Member(target.attr, words(annotation), join(about or ""))
    for i, item in enumerate(body):
        following = string(body[i + 1]) if i + 1 < len(body) else None
        if isinstance(item, ast.AnnAssign) and isinstance(item.target, ast.Name):
            name = item.target.id
            if not name.startswith("_") and not words(item.annotation).startswith(("ClassVar", "InitVar")):
                found[name] = Member(name, words(item.annotation), join(following or ""))
        elif isinstance(item, ast.FunctionDef) and not item.name.startswith("_"):
            decorators = [ast.unparse(d) for d in item.decorator_list]
            if f"{item.name}.setter" in decorators:
                found[item.name].fixed = False
            elif {"property", "cached_property"} & set(decorators):
                found[item.name] = Member(item.name, words(item.returns), join(ast.get_docstring(item) or ""), fixed=True)
            elif "overload" not in decorators:
                returns = words(item.returns)
                if "contextmanager" in decorators:
                    returns = "with block"
                found[item.name] = Member(item.name, returns, join(ast.get_docstring(item) or ""), call=call(item))
    return list(found.values())


def members(name: str) -> list[Member]:
    """The members of a class, with those of the bases that have no section of their own."""
    node = classes[name]
    found = {m.name: m for m in own_members(node)}
    for base in node.bases:
        base_name = ast.unparse(base).split("[")[0].split(".")[-1]
        if base_name in classes and base_name not in COMMON:
            for m in members(base_name):
                found.setdefault(m.name, m)
    for m in found.values():
        m.text = m.text or TEXTS.get(f"{name}.{m.name}") or TEXTS.get(m.name, "")
    return [m for m in found.values() if not {m.name, f"{name}.{m.name}"} & LEFT_OUT]


def description(name: str) -> str:
    node = classes[name]
    return join((ast.get_docstring(node) or "").split("\n\n")[0])


def cell(text: str) -> str:
    return text.replace("|", "\\|")


def code(text: str, most: int = 99) -> str:
    """Code that breaks between words only, in lines of at most this many characters where the words allow it."""
    lines: list[str] = []
    for word in text.split():
        if lines and len(lines[-1]) + len(word) < most:
            lines[-1] += " " + word
        else:
            lines.append(word)
    return "<br>".join(f'<span style="white-space:nowrap">`{cell(line)}`</span>' for line in lines)


def prose(text: str) -> str:
    return cell(text).replace("*", "`*`")


def article(name: str) -> str:
    return ("an " if name[0] in "AEIOU" else "a ") + f"`{name}`"


def property_table(rows: list[Member], mark_fixed: bool) -> list[str]:
    out = ["| Property | Type | Description |", "|---|---|---|"]
    for m in rows:
        note = " *Read only.*" if mark_fixed and m.fixed else ""
        if m.type.startswith("Literal["):  # a few words, in full
            m.text, m.type = f"{m.text} One of {m.type[8:-1]}.", "str"
        out.append(f"| {code(m.name)} | {code(m.type, 18)} | {prose(m.text)}{note} |")
    return out


def method_table(rows: list[Member]) -> list[str]:
    out = ["| Method | Returns | Description |", "|---|---|---|"]
    for m in rows:
        out.append(f"| {code(m.call, 28)} | {code(m.type, 18) if m.type != 'None' else ''} | {prose(m.text)} |")
    return out


def collection_of(name: str) -> tuple[str, ast.FunctionDef] | None:
    """The name in the study, and the function that adds one."""
    for node in classes.values():
        bases = [ast.unparse(b) for b in node.bases]
        if f"Collection[{name}]" in bases:
            for item in classes["Study"].body:
                if isinstance(item, ast.FunctionDef) and item.name == "__init__":
                    for line in ast.walk(item):
                        if isinstance(line, ast.Assign) and ast.unparse(line.value) == f"equipment.{node.name}(self)":
                            add = next((f for f in node.body if isinstance(f, ast.FunctionDef) and f.name == "add"), None)
                            if add:
                                return line.targets[0].attr, add  # type: ignore[attr-defined]
    return None


def section(name: str, source: str, mark_fixed: bool) -> list[str]:
    out = [f"### {name} {{#{name.lower()}}}", ""]
    intro = description(name)
    if source:
        intro += " " + source
    found = collection_of(name)
    if found:
        where, add = found
        required = [a.arg for a in add.args.args if a.arg != "self"]
        plain = ", ".join(required + (["name=..."] if any(a.arg == "name" for a in add.args.kwonlyargs) else []))
        intro += f" Look one up in `study.{where}`, or add one with `study.{where}.add({plain})`."
    all_members = members(name)
    properties = [m for m in all_members if not m.call]
    methods = [m for m in all_members if m.call]
    out += [intro, ""]
    if properties:
        out += [f"The following table lists the properties of {article(name)}.", "", *property_table(properties, mark_fixed), ""]
    if methods:
        out += [f"The following table lists the methods of {article(name)}.", "", *method_table(methods), ""]
    return out


def function_table() -> list[str]:
    out = ["| Function | Returns | Description |", "|---|---|---|"]
    for name in ("open", "new", "sample", "from_text", "to_excel", "angle", "polar"):
        f = functions[name]
        out.append(f"| {code('vail.' + call(f), 30)} | {code(words(f.returns)) if words(f.returns) != 'None' else ''} | "
                   f"{prose(join(ast.get_docstring(f) or ''))} |")
    return out


def collection_table() -> list[str]:
    """The collections of a study, from the constructor of Study."""
    out = ["| Collection | Holds |", "|---|---|"]
    init = next(f for f in classes["Study"].body if isinstance(f, ast.FunctionDef) and f.name == "__init__")
    for item in init.body:
        if isinstance(item, ast.Assign) and isinstance(item.value, ast.Call):
            made = ast.unparse(item.value.func)
            if made.startswith("equipment."):
                node = classes[made.split(".")[1]]
                held = next(re.search(r"\[(\w+)\]", ast.unparse(b)).group(1) for b in node.bases)  # type: ignore[union-attr]
                out.append(f"| `study.{item.targets[0].attr}` | [`{held}`](#{held.lower()}) |")  # type: ignore[attr-defined]
            elif made == "Pairs":
                out.append("| `study.pairs` | [`Pair`](#pair), by its two relays |")
    return out


def text() -> str:
    read()
    out = [INTRO]
    out += ["## Functions of the package {#functions}", "", "The following table lists the functions that you call on `vail` itself.", "",
            *function_table(), "", "Two more names belong to the package. `vail.study` is the study in the window, and exists only in scripts that run there. "
            "`vail.StudyError` is the error for everything that is wrong with the data, and a subclass of `ValueError`.", ""]
    for title, anchor, intro, names in GROUPS:
        out += [f"## {title} {{#{anchor}}}", "", intro, ""]
        if anchor == "studies":
            out += ["The following table lists the collections of a study.", "", *collection_table(), ""]
        for name, source in names:
            out += section(name, source, anchor not in ("results", "tables"))
    out += ["## Words for choices {#choices}", "",
            "Some properties take one of a few words. The following table lists them under the name of the type in the tables above.", "",
            "| Type | Words |", "|---|---|"]
    for name, node in choices:
        items = node.elts if isinstance(node, ast.Tuple) else [node]
        out.append(f"| {code(name)} | " + ", ".join(f'`"{i.value}"`' for i in items) + " |")  # type: ignore[attr-defined]
    out += ["", "## What to remember", "", "- Start from `vail.study` in the window, and from `vail.open` or `vail.sample` outside it.",
            "- Equipment is in collections of the study. Look it up by number or name.",
            "- Properties have their units in their names.", "- Results and tables don't change after they are made.", "",
            "The next appendix, [Source map](C-source-map.md), lists the files of the program."]
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    new = text()
    if "--check" in sys.argv:
        same = TARGET.exists() and TARGET.read_text(encoding="utf-8") == new
        print("up to date" if same else "out of date: run docs/guide/reference.py")
        sys.exit(0 if same else 1)
    TARGET.write_text(new, encoding="utf-8", newline="\n")
    print(f"{TARGET.name}: {sum(len(g[3]) for g in GROUPS)} classes, {len(new.split())} words")
