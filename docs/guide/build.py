"""Build the Vail guide: the Markdown files in this folder become a PDF and a website.

    python docs/guide/build.py            # writes Vail-Guide.html, Vail-Guide.pdf, and the website in build/site
    python docs/guide/build.py --web      # only the website, which needs nothing but Python 3.12
    python docs/guide/build.py --html     # only the HTML
    python docs/guide/build.py --check 05 # parse one chapter and report problems, without writing anything

Needs Microsoft Edge or Google Chrome for the PDF, and pypdfium2 for the page numbers in the contents.
README.md describes the Markdown that it understands.
"""

from __future__ import annotations

import html
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from web import make

HERE = Path(__file__).resolve().parent
NAME = "Vail-Guide"
SITE = HERE.parents[1] / "build" / "site"
problems: list[str] = []


def problem(where: str, text: str) -> None:
    problems.append(f"{where}: {text}")


# --- Formulas: a part of LaTeX to MathML -------------------------------------------------------------------------

GREEK = dict(zip("alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi pi rho sigma tau phi chi psi omega".split(),
                 "αβγδεζηθικλμνξπρστφχψω"))
GREEK |= {"Delta": "Δ", "Sigma": "Σ", "Omega": "Ω", "Phi": "Φ", "Theta": "Θ", "Lambda": "Λ", "Gamma": "Γ", "varepsilon": "ε", "varphi": "φ", "ell": "ℓ"}
OPERATORS = {"cdot": "·", "times": "×", "approx": "≈", "le": "≤", "leq": "≤", "ge": "≥", "geq": "≥", "ne": "≠", "neq": "≠", "pm": "±", "mp": "∓",
             "to": "→", "rightarrow": "→", "leftarrow": "←", "Rightarrow": "⇒", "parallel": "∥", "in": "∈", "notin": "∉", "ldots": "…",
             "cdots": "⋯", "vdots": "⋮", "ddots": "⋱", "circ": "∘", "degree": "°", "infty": "∞", "partial": "∂", "nabla": "∇", "equiv": "≡",
             "sim": "∼", "propto": "∝", "ll": "≪", "gg": "≫", "div": "÷", "mid": "|", "setminus": "∖", "cup": "∪", "cap": "∩", "subset": "⊂",
             "forall": "∀", "%": "%", "{": "{", "}": "}", "_": "_", "#": "#", "&": "&", "|": "‖"}
BIG = {"sum": "∑", "prod": "∏", "int": "∫", "max": "max", "min": "min", "lim": "lim"}
FUNCTIONS = "sin cos tan sinh cosh tanh arctan arcsin arccos log ln exp arg det sign sgn".split()
SPACES = {",": "0.17em", ";": "0.28em", ":": "0.22em", "!": "-0.17em", "quad": "1em", "qquad": "2em", " ": "0.25em"}
ACCENTS = {"hat": "^", "bar": "¯", "tilde": "~", "dot": "˙", "vec": "→", "overline": "¯"}
DELIMITERS = {"langle": "⟨", "rangle": "⟩", "lvert": "|", "rvert": "|", "{": "{", "}": "}", "|": "‖",
              "lfloor": "⌊", "rfloor": "⌋", "lceil": "⌈", "rceil": "⌉"}


def fence(mark: str) -> str:
    return f'<mo fence="true" stretchy="true">{html.escape(mark)}</mo>' if mark.strip() else ""


class Math:
    def __init__(self, source: str, where: str) -> None:
        self.source, self.where, self.at = source, where, 0
        self.tokens = re.findall(r"\\[A-Za-z]+|\\.|\d+(?:[.,]\d+)*|\s+|.", source, re.S)

    def fail(self, text: str) -> None:
        problem(self.where, f"formula: {text} in {self.source!r}")

    def peek(self) -> str:
        while self.at < len(self.tokens) and self.tokens[self.at].isspace():
            self.at += 1
        return self.tokens[self.at] if self.at < len(self.tokens) else ""

    def next(self) -> str:
        t = self.peek()
        self.at += 1
        return t

    def raw_group(self) -> str:
        """The text in braces, as it stands."""
        if self.next() != "{":
            self.fail("expected {")
            return ""
        depth, out = 1, []
        while self.at < len(self.tokens):
            t = self.tokens[self.at]
            self.at += 1
            depth += (t == "{") - (t == "}")
            if depth == 0:
                return "".join(out)
            out.append(t)
        self.fail("missing }")
        return "".join(out)

    def group(self) -> str:
        if self.peek() == "{":
            self.next()
            body = self.row("}")
            if self.next() != "}":
                self.fail("missing }")
            return body
        return self.atom()

    def row(self, *stop: str) -> str:
        out = []
        while (t := self.peek()) and t not in stop and t not in ("&", r"\\", r"\end", r"\right"):
            out.append(self.scripted())
        return f"<mrow>{''.join(out)}</mrow>"

    def scripted(self) -> str:
        big = self.peek().startswith("\\") and self.peek()[1:] in BIG
        base, sub, sup = self.atom(), None, None
        while (t := self.peek()) in ("^", "_", "'"):
            self.next()
            if t == "'":
                sup = (sup or "") + "<mo>′</mo>"
            elif t == "_":
                sub = self.group()
            else:
                sup = (sup or "") + self.group()
        if sup is not None:
            sup = f"<mrow>{sup}</mrow>"
        under, over, both = ("munder", "mover", "munderover") if big else ("msub", "msup", "msubsup")
        if sub is None and sup is None:
            return base
        if sup is None:
            return f"<{under}>{base}{sub}</{under}>"
        if sub is None:
            return f"<{over}>{base}{sup}</{over}>"
        return f"<{both}>{base}{sub}{sup}</{both}>"

    def delimiter(self) -> str:
        t = self.next()
        if t == ".":
            return ""
        return DELIMITERS.get(t[1:], t) if t.startswith("\\") else t

    def atom(self) -> str:
        t = self.next()
        if not t:
            self.fail("something is missing at the end")
            return "<mrow></mrow>"
        if t == "{":
            self.at -= 1
            return self.group()
        if t[0].isdigit():
            return f"<mn>{t}</mn>"
        if t.isalpha():
            return f"<mi>{t}</mi>"
        if t == "-":
            before = next((b for b in reversed(self.tokens[:self.at - 1]) if not b.isspace()), "")
            sign = before in ("", "(", "[", "{", "=", "&", ",", "|", "^", r"\\", r"\angle", r"\cdot", r"\approx", r"\le", r"\ge", r"\to", r"\left")
            return '<mo form="prefix" lspace="0" rspace="0">−</mo>' if sign else "<mo>−</mo>"
        if t == "*":
            return "<mo>∗</mo>"
        if not t.startswith("\\"):
            if t in "()[]|":
                return f'<mo stretchy="false">{t}</mo>'
            if t in "}&^_":
                self.fail(f"unexpected {t}")
                return ""
            return f"<mo>{html.escape(t)}</mo>"
        name = t[1:]
        if name in GREEK:
            upright = ' mathvariant="normal"' if name[0].isupper() else ""
            return f"<mi{upright}>{GREEK[name]}</mi>"
        if name in BIG:
            return f'<mo movablelimits="false">{BIG[name]}</mo>' if len(BIG[name]) == 1 else f"<mi>{BIG[name]}</mi>"
        if name in FUNCTIONS:
            gap = "" if self.peek() in ("^", "_") else '<mspace width="0.1em"></mspace>'
            return f"<mrow><mi>{name}</mi>{gap}</mrow>"
        if name in SPACES:
            return f'<mspace width="{SPACES[name]}"></mspace>'
        if name == "angle":
            return '<mo lspace="0.15em" rspace="0.05em">∠</mo>'
        if name in ("degree", "circ", "%", "infty"):
            return f'<mo lspace="0" rspace="0">{OPERATORS[name]}</mo>'
        if name in OPERATORS:
            return f"<mo>{html.escape(OPERATORS[name])}</mo>"
        if name in ("frac", "dfrac", "tfrac"):
            top = self.group()
            shown = f"<mfrac>{top}{self.group()}</mfrac>"
            return f'<mstyle displaystyle="true">{shown}</mstyle>' if name == "dfrac" else shown
        if name == "sqrt":
            return f"<msqrt>{self.group()}</msqrt>"
        if name in ("text", "textrm", "operatorname"):
            return f"<mtext>{html.escape(self.raw_group()).replace(' ', chr(160))}</mtext>"
        if name in ("mathbf", "boldsymbol"):
            bold = "".join(chr(0x1D400 + ord(c) - 65) if "A" <= c <= "Z" else chr(0x1D41A + ord(c) - 97) if "a" <= c <= "z" else c for c in self.raw_group())
            return f"<mi>{html.escape(bold)}</mi>"
        if name == "mathrm":
            return f'<mi mathvariant="normal">{html.escape(self.raw_group())}</mi>'
        if name in ("Re", "Im"):
            return f"<mi>{name}</mi>"
        if name in ACCENTS:
            return f'<mover accent="true">{self.group()}<mo>{ACCENTS[name]}</mo></mover>'
        if name == "left":
            left, body = self.delimiter(), self.row()
            if self.next() != r"\right":
                self.fail(r"\left without \right")
            return f"<mrow>{fence(left)}{body}{fence(self.delimiter())}</mrow>"
        if name == "begin":
            return self.table(self.raw_group())
        self.fail(f"{t} is not supported")
        return ""

    def table(self, kind: str) -> str:
        if kind == "array":
            self.raw_group()
        rows: list[list[str]] = []
        row: list[str] = []
        while True:
            row.append(self.row())
            t = self.next()
            if t == "&":
                continue
            rows.append(row)
            row = []
            if t == r"\\" and self.peek() == r"\end":
                t = self.next()
            if t == r"\\":
                continue
            if t != r"\end":
                self.fail(f"the {kind} does not end")
            break
        self.raw_group()
        body = "".join("<mtr>" + "".join(f"<mtd>{c}</mtd>" for c in r) + "</mtr>" for r in rows)
        left, right = {"bmatrix": "[]", "pmatrix": "()", "vmatrix": "||", "cases": "{ "}.get(kind, "  ")
        return f'<mrow>{fence(left)}<mtable class="{kind}"{' displaystyle="true"' if kind in ("aligned", "cases") else ""}>{body}</mtable>{fence(right)}</mrow>'

    def convert(self, block: bool) -> str:
        body = self.row()
        if self.peek():
            self.fail(f"unexpected {self.peek()}")
        return f'<math display="{"block" if block else "inline"}">{body}</math>'


# --- Code --------------------------------------------------------------------------------------------------------

CPP_WORDS = set("""alignas auto bool break case catch char class const consteval constexpr continue default delete do double
 else enum explicit false final float for friend if inline int long mutable namespace new noexcept nullptr operator override private
 protected public requires return short signed sizeof static static_cast struct switch template this throw true try typename union
 unsigned using virtual void while""".split())
PY_WORDS = set("""and as assert async await break class continue def del elif else except finally for from global if import in is
 lambda None nonlocal not or pass raise return True False try while with yield""".split())
PY_STRING = r'(?:[rbfRBF]{0,2})(?:"""(?:.*?)"""|\'\'\'(?:.*?)\'\'\'|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\')'
LEXERS = {
    "cpp": (r"//[^\n]*|/\*.*?\*/", r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])\'', CPP_WORDS),
    "python": (r"#[^\n]*", PY_STRING, PY_WORDS),
    "json": (r"(?!)", r'"(?:\\.|[^"\\\n])*"', {"true", "false", "null"}),
    "powershell": (r"#[^\n]*", r'"[^"\n]*"|\'[^\'\n]*\'', set("if else foreach function param return".split())),
    "shell": (r"#[^\n]*", r'"[^"\n]*"|\'[^\'\n]*\'', {"export"}),
    "cmake": (r"#[^\n]*", r'"(?:\\.|[^"\\\n])*"', set("if else endif function set option".split())),
}


def highlight(code: str, language: str, where: str) -> str:
    if language in ("", "text", "console", "output"):
        return html.escape(code)
    if language not in LEXERS:
        problem(where, f"no highlighting for {language!r}")
        return html.escape(code)
    comment, string, words = LEXERS[language]
    directive = r"^[ \t]*#\w+" if language == "cpp" else r"(?!)"
    pattern = re.compile(rf"(?P<c>{comment})|(?P<s>{string})|(?P<d>{directive})|(?P<n>\b\d[\w.]*)|(?P<w>[A-Za-z_]\w*)", re.S | re.M)
    out, at = [], 0
    for m in pattern.finditer(code):
        out.append(html.escape(code[at:m.start()]))
        at, text, kind = m.end(), html.escape(m.group()), m.lastgroup
        if kind == "w":
            called = code[m.end():m.end() + 1] == "("
            kind = "k" if m.group() in words else "t" if m.group()[0].isupper() and language == "cpp" else "f" if called else None
        out.append(f'<i class="{kind}">{text}</i>' if kind else text)
    out.append(html.escape(code[at:]))
    return "".join(out)


# --- Markdown ----------------------------------------------------------------------------------------------------

NOTES = {"Note": "note", "Tip": "tip", "Important": "important", "Caution": "caution", "Try it": "try", "Key idea": "key",
         "In this chapter": "goals", "Limitation": "limit"}
ITEM = r"(\s*)([-*]|\d+\.)(\s+)"


def slug(text: str) -> str:
    text = re.sub(r"[`*$\\]", "", text).lower()
    return re.sub(r"[^\w\- ]", "", text).strip().replace(" ", "-")


class Chapter:
    def __init__(self, path: Path, label: str, part: str | None) -> None:
        self.path, self.label, self.part, self.key = path, label, part, path.stem
        self.headings: list[tuple[int, str, str, str]] = []  # level, number, HTML, anchor
        self.count = dict.fromkeys(range(1, 7), 0)
        self.figures = 0
        self.anchors: set[str] = set()
        self.links: list[tuple[str, str]] = []
        self.title = ""
        self.body = self.blocks(path.read_text(encoding="utf-8").replace("\r\n", "\n").split("\n"))
        if not self.title:
            problem(self.where(), "the first line is not a title")

    def where(self, text: str = "") -> str:
        return self.path.name + (f" ({text[:50]})" if text else "")

    def inline(self, text: str) -> str:
        kept: list[str] = []

        def keep(value: str) -> str:
            kept.append(value)
            return f"\x00{len(kept) - 1}\x00"

        text = re.sub(r"(`+)(.+?)\1", lambda m: keep(f"<code>{html.escape(m.group(2).strip())}</code>"), text)
        text = re.sub(r"(?<![\\$])\$(?!\s)([^$\n]+?)(?<!\s)\$", lambda m: keep(Math(m.group(1), self.where()).convert(False)), text)
        text = text.replace(r"\$", "$")
        text = re.sub(r"</?(?:br|sub|sup|kbd|span|b|i|small)(?:\s[^<>]*)?/?>", lambda m: keep(m.group()), text)
        text = html.escape(text, quote=False)
        text = re.sub(r"\[([^\]]+)\]\(([^)\s]+)\)", lambda m: keep(f'<a href="{self.target(m.group(2))}">') + m.group(1) + keep("</a>"), text)
        text = re.sub(r"&lt;(https?://[^\s&]+)&gt;", lambda m: keep(f'<a href="{m.group(1)}">{m.group(1)}</a>'), text)
        text = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", text)
        text = re.sub(r"(?<![\w*])\*(?!\s)(.+?)(?<!\s)\*(?![\w*])", r"<em>\1</em>", text)
        for _ in range(3):
            text = re.sub("\x00(\\d+)\x00", lambda m: kept[int(m.group(1))], text)
        return text

    def target(self, link: str) -> str:
        if re.match(r"https?:|mailto:", link):
            return link
        file, _, anchor = link.partition("#")
        key = Path(file).stem if file else self.key
        to = f"{key}--{anchor}" if anchor else key
        self.links.append((to, link))
        return "#" + to

    def heading(self, level: int, text: str) -> str:
        given = re.search(r"\s*\{#([\w-]+)\}\s*$", text)
        if given:
            text = text[:given.start()]
        shown = self.inline(text)
        if level == 1:
            self.title = shown
            return ""
        anchor = given.group(1) if given else slug(text)
        if anchor in self.anchors:
            problem(self.where(), f"two headings have the anchor #{anchor}")
        self.anchors.add(anchor)
        self.count[level] += 1
        for deeper in range(level + 1, 7):
            self.count[deeper] = 0
        number = ".".join([self.label, *(str(self.count[i]) for i in range(2, level + 1))]) if level <= 3 else ""
        self.headings.append((level, number, shown, f"{self.key}--{anchor}"))
        shown_number = f'<span class="num">{number}</span> ' if number else ""
        return f'<h{level} id="{self.key}--{anchor}">{shown_number}{shown}</h{level}>'

    def blocks(self, lines: list[str]) -> str:
        out: list[str] = []
        i, example = 0, 0  # example: level of the heading of the worked example that is open
        while i < len(lines):
            line = lines[i]
            if not line.strip() or line.strip().startswith("<!--"):
                i += 1
            elif m := re.match(r"(`{3,})(\w*)(?:\s+(.*))?$", line):
                j = i + 1
                while j < len(lines) and not lines[j].startswith(m.group(1)):
                    j += 1
                out.append(self.code("\n".join(lines[i + 1:j]), m.group(2), (m.group(3) or "").strip()))
                i = j + 1
            elif line.strip().startswith("$$"):
                body = line.strip()[2:]
                while not body.rstrip().endswith("$$"):
                    i += 1
                    if i >= len(lines):
                        problem(self.where(body), "a formula does not end")
                        break
                    body += "\n" + lines[i]
                body, _, tag = body.rstrip()[:-2].partition(r"\tag{")
                label = f'<span class="tag">({self.label}.{tag.strip().rstrip("}")})</span>' if tag else ""
                out.append(f'<div class="equation">{Math(body, self.where()).convert(True)}{label}</div>')
                i += 1
            elif m := re.match(r"(#{1,6})\s+(.*)$", line):
                level = len(m.group(1))
                if example and level <= example:
                    out.append("</section>")
                    example = 0
                if level > 2 and m.group(2).startswith("Worked example"):
                    out.append('<section class="example">')
                    example = level
                out.append(self.heading(level, m.group(2)))
                i += 1
            elif re.match(r"\s*(?:---|\*\*\*)\s*$", line):
                out.append("<hr>")
                i += 1
            elif line.startswith(">"):
                j = i
                while j < len(lines) and lines[j].startswith(">"):
                    j += 1
                out.append(self.notice([re.sub(r"^> ?", "", l) for l in lines[i:j]]))
                i = j
            elif line.startswith("|") and i + 1 < len(lines) and re.match(r"\|[\s:|-]+\|\s*$", lines[i + 1]):
                j = i
                while j < len(lines) and lines[j].startswith("|"):
                    j += 1
                out.append(self.table(lines[i:j]))
                i = j
            elif m := re.match(r"!\[([^\]]*)\]\(([^)\s]+)(?:\s+\"(.*)\")?\)\s*(?:\{([\w ]+)\})?\s*$", line):
                out.append(self.figure(*m.groups()))
                i += 1
            elif re.match(ITEM, line):
                i = self.list(lines, i, out)
            elif m := re.match(r"<(div|figure|table|p)\b", line):
                j, depth = i, 0
                while j < len(lines):
                    depth += len(re.findall(rf"<{m.group(1)}\b", lines[j])) - lines[j].count(f"</{m.group(1)}>")
                    j += 1
                    if depth <= 0:
                        break
                out.append("\n".join(lines[i:j]))
                i = j
            else:
                j = i + 1
                while j < len(lines) and lines[j].strip() and not re.match(r"`{3}|#{1,6}\s|>|\||\s*\$\$|!\[|" + ITEM, lines[j]):
                    j += 1
                out.append(f"<p>{self.inline(' '.join(l.strip() for l in lines[i:j]))}</p>")
                i = j
        if example:
            out.append("</section>")
        return "\n".join(out)

    def code(self, code: str, language: str, title: str) -> str:
        for long in (l for l in code.split("\n") if len(l) > 104):
            problem(self.where(), f"a code line has {len(long)} characters, more than 104: {long.strip()[:60]}")
        kind = "output" if language in ("output", "console") else "diagram" if language == "text" else "code"
        head = f'<div class="code-title">{self.inline(title)}</div>' if title else ""
        keep = " keep" if code.count("\n") < 18 else ""
        return f'<div class="code {kind}{keep}">{head}<pre><code>{highlight(code, language, self.where(code))}</code></pre></div>'

    def notice(self, inner: list[str]) -> str:
        m = re.match(r"\*\*([^*:]+):\*\*\s*(.*)$", inner[0])
        if m and m.group(1) in NOTES:
            body = self.blocks([m.group(2), *inner[1:]])
            return f'<aside class="{NOTES[m.group(1)]}"><div class="name">{m.group(1)}</div><div>{body}</div></aside>'
        if m:
            problem(self.where(inner[0]), f"{m.group(1)!r} is not one of {', '.join(NOTES)}")
        return f"<blockquote>{self.blocks(inner)}</blockquote>"

    def list(self, lines: list[str], i: int, out: list[str]) -> int:
        first = re.match(ITEM, lines[i])
        assert first
        indent, ordered, loose = len(first.group(1)), first.group(2)[0].isdigit(), False
        items: list[list[str]] = []

        def starts(text: str) -> re.Match[str] | None:
            m = re.match(ITEM, text)
            return m if m and len(m.group(1)) == indent and m.group(2)[0].isdigit() == ordered else None

        while i < len(lines):
            m = starts(lines[i])
            if not m:
                if not lines[i].strip() and i + 1 < len(lines) and starts(lines[i + 1]):
                    i += 1
                    continue
                break
            width = m.end()
            item = [lines[i][width:]]
            i += 1
            while i < len(lines):
                if not lines[i].strip():
                    k = i
                    while k < len(lines) and not lines[k].strip():
                        k += 1
                    if k == len(lines) or len(lines[k]) - len(lines[k].lstrip()) <= indent:
                        break
                    loose = True
                    item.append("")
                    i += 1
                    continue
                here = len(lines[i]) - len(lines[i].lstrip())
                if here <= indent and re.match(r"`{3}|#{1,6}\s|>|\||\$\$|!\[|" + ITEM, lines[i]):
                    break
                item.append(lines[i][min(here, width):])
                i += 1
            items.append(item)
        shown = []
        for item in items:
            body = self.blocks(item)
            if not loose:
                body = re.sub(r"^<p>(.*?)</p>", r"\1", body, count=1, flags=re.S)
            shown.append(f"<li>{body}</li>")
        tag = "ol" if ordered else "ul"
        out.append(f"<{tag}>{''.join(shown)}</{tag}>")
        return i

    def table(self, lines: list[str]) -> str:
        def cells(line: str) -> list[str]:
            held: list[str] = []

            def hold(m: re.Match[str]) -> str:
                held.append(m.group().replace(r"\|", "|") if m.group().startswith("`") else m.group())
                return f"\x01{len(held) - 1}\x01"

            line = re.sub(r"`[^`]*`|\$[^$]+\$", hold, line.strip()).removeprefix("|").removesuffix("|").replace(r"\|", "\x02")
            return [re.sub("\x01(\\d+)\x01", lambda m: held[int(m.group(1))], c.strip()).replace("\x02", "|") for c in line.split("|")]

        head, rule, *rows = (cells(l) for l in lines)
        align = [" class=r" if r.endswith(":") and not r.startswith(":") else " class=c" if r.startswith(":") and r.endswith(":") else "" for r in rule]

        def make(tag: str, row: list[str]) -> str:
            return "".join(f"<{tag}{align[n] if n < len(align) else ''}>{self.inline(c)}</{tag}>" for n, c in enumerate(row))

        for row in rows:
            if len(row) != len(head):
                problem(self.where(row[0]), f"a table row has {len(row)} cells, the heading has {len(head)}")
        body = "".join(f"<tr>{make('td', r)}</tr>" for r in rows)
        return f'<table class="data{" keep" if len(rows) < 14 else ""}"><thead><tr>{make("th", head)}</tr></thead><tbody>{body}</tbody></table>'

    def figure(self, alt: str, source: str, caption: str | None, options: str | None) -> str:
        path = HERE / source
        if not path.exists():
            problem(self.where(), f"there is no {source}")
            return ""
        if not alt:
            problem(self.where(), f"{source} has no alternative text")
        if path.suffix == ".svg":
            text = re.sub(r"<\?xml.*?\?>|<!DOCTYPE.*?>", "", path.read_text(encoding="utf-8"), flags=re.S)
            own = slug(path.stem)  # all pictures are in one page, so their names must differ
            text = re.sub(r'\bid="([^"]+)"', rf'id="{own}-\1"', text)
            text = re.sub(r"url\(#([^)]+)\)", rf"url(#{own}-\1)", text)
            text = re.sub(r'href="#([^"]+)"', rf'href="#{own}-\1"', text)
            if "<style" in text:
                problem(source, "use attributes instead of <style>, which would apply to every picture")
            inner = text.replace("<svg", f'<svg role="img" aria-label="{html.escape(alt)}"', 1)
        else:
            inner = f'<img src="{source}" alt="{html.escape(alt)}">'
        label = ""
        if caption:
            self.figures += 1
            label = f"<figcaption><b>Figure {self.label}-{self.figures}.</b> {self.inline(caption)}</figcaption>"
        return f'<figure class="{options or ""}">{inner}{label}</figure>'


# --- The whole guide ---------------------------------------------------------------------------------------------

def read_order() -> list[tuple[str, list[str]]]:
    """Parts and their chapters, from order.txt."""
    parts: list[tuple[str, list[str]]] = []
    for line in (HERE / "order.txt").read_text(encoding="utf-8").splitlines():
        if line.startswith("# "):
            parts.append((line[2:].strip(), []))
        elif line.strip():
            parts[-1][1].append(line.strip())
    return parts


# One formula that is too wide would make the browser shrink every page, so shrink the formula instead.
FIT = """
document.fonts.ready.then(() => {
  document.body.style.cssText = 'width:176mm;max-width:none;padding:0;margin:0';
  for (const e of document.querySelectorAll('.equation')) {
    const math = e.querySelector('math'), tag = e.querySelector('.tag'), room = e.clientWidth - (tag ? 76 : 8);
    math.style.display = 'inline-block';
    const width = math.getBoundingClientRect().width;
    math.style.display = '';
    e.style.padding = '2pt ' + (tag ? '28pt' : '0');
    if (width > room) math.style.fontSize = (1.12 * room / width) + 'em';
  }
  document.body.style.cssText = '';
});
"""


def check_links(chapters: list[Chapter]) -> None:
    known = {c.key for c in chapters} | {a for c in chapters for *_, a in c.headings}
    for c in chapters:
        for to, link in c.links:
            if to not in known:
                problem(c.where(), f"the link {link} goes nowhere")


def assemble(chapters: list[Chapter], pages: dict[str, int]) -> str:
    def page(anchor: str) -> str:
        return f'<span class="dots"></span><span class="page">{pages.get(anchor, "")}</span>'

    toc, body, rules, part, part_number = [], [], [], "", 0
    for c in chapters:
        if c.part and c.part != part:
            part, part_number = c.part, part_number + 1
            anchor = f"part-{part_number}"
            toc.append(f'<div class="toc-part"><a href="#{anchor}">{part}</a></div>')
            name, _, about = part.partition(": ")
            inside = "".join(f'<li><a href="#{d.key}"><span class="num">{d.label}</span> {d.title}</a></li>' for d in chapters if d.part == part)
            kicker = f'<div class="kicker">{name}</div>' if about else ""
            body.append(f'<section class="part">{kicker}<h1 id="{anchor}">{about or name}</h1><ul>{inside}</ul></section>')
        name = f"Chapter {c.label}" if c.label.isdigit() else f"Appendix {c.label}"
        toc.append(f'<div class="toc-1"><a href="#{c.key}"><span class="num">{c.label}</span> {c.title}{page(c.key)}</a></div>')
        toc += [f'<div class="toc-2"><a href="#{a}"><span class="num">{n}</span> {t}{page(a)}</a></div>' for level, n, t, a in c.headings if level == 2]
        plain = html.unescape(re.sub(r"<[^>]+>", "", c.title)).replace('"', "'")
        css = "p" + re.sub(r"\W", "", c.key)
        rules.append(f'@page {css} {{ @top-left {{ content: "{name}"; }} @top-right {{ content: "{plain}"; }} }}\n.{css} {{ page: {css}; }}')
        body.append(f'<article class="{css}"><header><div class="kicker">{name}</div><h1 id="{c.key}">{c.title}</h1></header>{c.body}</article>')
    style = (HERE / "style.css").read_text(encoding="utf-8")
    cover = (HERE / "cover.html").read_text(encoding="utf-8")
    return (f'<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><title>The Vail Guide</title><style>{style}\n{chr(10).join(rules)}</style>'
            f'</head><body>{cover}<nav class="toc"><h1 id="contents">Contents</h1>{"".join(toc)}</nav>{"".join(body)}<script>{FIT}</script></body></html>')


def browser() -> str:
    for base in filter(None, map(os.environ.get, ("ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA"))):
        for name in ("Microsoft/Edge/Application/msedge.exe", "Google/Chrome/Application/chrome.exe"):
            if (Path(base) / name).exists():
                return str(Path(base) / name)
    found = next(filter(None, map(shutil.which, ("google-chrome", "chromium", "chromium-browser", "msedge"))), None)
    if not found:
        raise SystemExit("Install Microsoft Edge or Google Chrome to make the PDF.")
    return found


def print_pdf(page: Path, pdf: Path) -> None:
    pdf.unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as profile:  # its own, so that it works while the browser is open
        subprocess.run([browser(), "--headless=new", "--disable-gpu", f"--user-data-dir={profile}", "--no-pdf-header-footer",
                        "--generate-pdf-document-outline", "--no-first-run", "--disable-extensions", f"--print-to-pdf={pdf}", page.as_uri()],
                       check=True, capture_output=True, timeout=900)
    if not pdf.exists():
        raise SystemExit("The browser did not write the PDF.")


def page_numbers(pdf: Path, anchors: list[str]) -> dict[str, int]:
    """The page of each heading. The bookmarks of the PDF are the headings, in the order of the document."""
    import pypdfium2

    document = pypdfium2.PdfDocument(pdf)
    pages = [item.page_index + 1 for item in document.get_toc(max_depth=8)]
    document.close()
    if len(pages) != len(anchors):
        raise SystemExit(f"The PDF has {len(pages)} bookmarks, but there are {len(anchors)} headings.")
    return dict(zip(anchors, pages))


def main() -> None:
    sys.stdout.reconfigure(encoding="utf-8")  # type: ignore[union-attr]
    options = sys.argv[1:]
    if options[:1] == ["--check"]:
        for path in sorted(HERE.glob(f"{options[1]}*.md")):
            c = Chapter(path, "0", None)
            print(f"{path.name}: {c.title}, {len(c.headings)} headings, {c.figures} figures, {len(path.read_text(encoding='utf-8').split())} words")
        print("\n".join(problems) or "no problems")
        return
    chapters, number, letter = [], 0, 0
    for part, files in read_order():
        for name in files:
            if not (HERE / name).exists():
                problem("order.txt", f"there is no {name}")
                continue
            if part.startswith("Append"):
                label, letter = chr(ord("A") + letter), letter + 1
            else:
                number = int(name[:2])
                label = str(number)
            chapters.append(Chapter(HERE / name, label, part))
    check_links(chapters)
    page, pdf = HERE / f"{NAME}.html", HERE / f"{NAME}.pdf"
    if "--web" in options:
        make.write(chapters, SITE, pdf, problem)
        print("\n".join(dict.fromkeys(problems)) or "no problems")
        raise SystemExit(1 if problems else 0)
    page.write_text(assemble(chapters, {}), encoding="utf-8")
    if "--html" not in options:
        anchors = re.findall(r'<h[1-6] id="([^"]+)"', page.read_text(encoding="utf-8"))
        pages: dict[str, int] = {}
        for _ in range(3):  # filling in the numbers can move what follows them
            page.write_text(assemble(chapters, pages), encoding="utf-8")
            print_pdf(page, pdf)
            found = page_numbers(pdf, anchors)
            if found == pages:
                break
            pages = found
        print(f"{pdf.name}: {pdf.stat().st_size / 1e6:.1f} MB, {len(anchors)} bookmarks, last heading on page {max(pages.values())}")
        make.write(chapters, SITE, pdf, problem)
    print("\n".join(dict.fromkeys(problems)) or "no problems")


if __name__ == "__main__":
    main()
