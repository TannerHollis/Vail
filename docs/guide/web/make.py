"""Writes the guide as a website, one page per chapter. build.py calls it, and hands over the chapters that it has read."""

from __future__ import annotations

import hashlib
import html
import json
import re
import struct
import time
from pathlib import Path
from urllib.parse import unquote

HERE = Path(__file__).resolve().parent
GUIDE = HERE.parent
TOP = GUIDE.parents[1]
CODE = "https://github.com/TannerHollis/Vail"
ADDRESS = "https://tannerhollis.github.io/Vail/"
ABOUT = "How Vail models a network, solves power flow and faults, and coordinates relays. With the equations, the code, and worked examples."

DARK = {"images/14-issued.png"}  # screenshots in the dark theme already, which the filter in site.css must leave alone

# Runs before the page is drawn, so that it doesn't flash in the wrong colors
THEME = "try{var t=localStorage.getItem('vail-theme');if(t)document.documentElement.dataset.theme=t}catch(e){}"

# The one-line diagram and the time curves of the PDF's cover
ART = '''<svg class="art" viewBox="60 500 730 510" fill="none" aria-hidden="true">
<g stroke="#a8c7fa" stroke-opacity=".75" stroke-width="2.5"><path d="M70 560V700M70 600H230M274 600H420M420 560V700M420 630H560V560H700M700 520V640"/>
<circle cx="244" cy="600" r="16"/><circle cx="262" cy="600" r="16"/></g><path d="M604 556l7-26-10 2 12-28h10l-8 18 10-2z" fill="#f28b82"/>
<path d="M90 1000C230 985 250 820 470 800S700 790 780 788" stroke="#fdd663" stroke-opacity=".8" stroke-width="2.5"/>
<path d="M90 930C200 915 240 760 420 735S690 722 780 720" stroke="#81c995" stroke-opacity=".8" stroke-width="2.5"/></svg>'''

THEME_ICON = '''<svg viewBox="0 0 24 24" width="20" height="20" aria-hidden="true"><path class="moon" d="M20 14.5A8.5 8.5 0 0 1 9.5 4a8.5 8.5 0 1 0 10.5 10.5z"/>
<g class="sun"><circle cx="12" cy="12" r="4"/><path d="M12 2.5V5M12 19v2.5M2.5 12H5M19 12h2.5M5.3 5.3 7 7M17 17l1.7 1.7M18.7 5.3 17 7M7 17l-1.7 1.7"/></g></svg>'''


def plain(text: str) -> str:
    """HTML as text for the search and for descriptions."""
    text = re.sub(r"<svg.*?</svg>", " ", text, flags=re.S)
    text = re.sub(r"</(?:p|li|td|th|tr|div|h\d|pre|math|figcaption)>|<br\s*/?>", " ", text)
    return re.sub(r"\s+", " ", html.unescape(re.sub(r"<[^>]+>", "", text))).strip()


def file_name(key: str) -> str:
    """09-short-circuit becomes short-circuit.html, so that an address stays the same if the number changes."""
    return key.partition("-")[2] + ".html"


def label(chapter) -> str:
    return f"Chapter {chapter.label}" if chapter.label.isdigit() else f"Appendix {chapter.label}"


def by_part(chapters) -> list[tuple[str, list]]:
    parts: list[tuple[str, list]] = []
    for c in chapters:
        name = c.part.partition(": ")[2] or c.part
        if not parts or parts[-1][0] != name:
            parts.append((name, []))
        parts[-1][1].append(c)
    return parts


# --- One chapter -------------------------------------------------------------------------------------------------

def mark_rows(body: str, every: bool) -> str:
    """Gives rows of tables a name, so that the search can lead to one function, field, or term.

    In an appendix, that is every row. In a chapter, it is each row that begins with code, such as a field of the study file.
    The name begins with the section, so that a new row in another section doesn't change it."""
    seen: set[str] = set()
    section = ""

    def words(text: str) -> str:
        return re.sub(r"[^a-z0-9]+", "-", plain(text).lower()).strip("-")[:48].strip("-")

    def name(m: re.Match[str]) -> str:
        nonlocal section
        if m.group(1):
            section = m.group(1)
            return m.group()
        attributes, first, rest = m.group(2), m.group(3), m.group(4)
        if not every and not re.match(r"(?:<span[^>]*>)?<code>", first):
            return m.group()
        base = f"{section}.{words(first) or words(rest) or 'row'}".strip(".")
        unique, n = base, 2
        while unique in seen:
            unique, n = f"{base}-{n}", n + 1
        seen.add(unique)
        return f'<tr id="{unique}"><td{attributes}>{first}</td>{rest}</tr>'

    return re.sub(r'<h[2-6] id="([^"]+)"|<tr><td([^>]*)>(.*?)</td>(.*?)</tr>', name, body, flags=re.S)


def screenshot(m: re.Match[str]) -> str:
    """A screenshot with its size, so that the text doesn't jump while it loads, and a link to the full size."""
    source, alt = m.group(1), m.group(2)
    width, height = struct.unpack(">II", (GUIDE / source).read_bytes()[16:24])
    kind = "shot dark" if source in DARK else "shot"
    return f'<a class="{kind}" href="{source}"><img src="{source}" alt="{alt}" width="{width}" height="{height}" loading="lazy"></a>'


def web_body(chapter, chapters) -> str:
    """The body of a chapter, changed from one long document to a page of its own."""
    files = {c.key: file_name(c.key) for c in chapters}
    body = chapter.body.replace(f'id="{chapter.key}--', 'id="')

    def link(m: re.Match[str]) -> str:
        key, _, anchor = m.group(1).partition("--")
        if key not in files:
            return m.group()
        page = "" if key == chapter.key and anchor else files[key]
        return f'href="{page}{"#" + anchor if anchor else ""}"'

    body = re.sub(r'href="#([^"]+)"', link, body)
    body = mark_rows(body, not chapter.label.isdigit())
    body = re.sub(r'(<h([2-6]) id="([^"]+)">.*?)(</h\2>)', r'\1<a class="here" href="#\3" aria-label="Link to this section">#</a>\4', body, flags=re.S)
    # A long formula in a sentence can't break, so on a phone it scrolls on its own
    body = re.sub(r'<math display="inline">.*?</math>', lambda m: f'<span class="long">{m.group()}</span>' if len(plain(m.group())) > 20 else m.group(), body, flags=re.S)
    body = re.sub(r"(<table class=.*?</table>)", r'<div class="wide">\1</div>', body, flags=re.S)
    body = re.sub(r"<svg\b.*?</svg>", r'<div class="picture">\g<0></div>', body, flags=re.S)
    return re.sub(r'<img src="([^"]+)" alt="([^"]*)">', screenshot, body)


def search_entries(chapter, body: str) -> list[list[str]]:
    """What the search knows: [title, place, address, text], for each heading and for each row that has a name."""
    page, place = file_name(chapter.key), f"{label(chapter)}, {plain(chapter.title)}"
    entries, title, anchor = [], plain(chapter.title), ""
    pieces = re.split(r'<h([2-6]) id="([^"]+)">(.*?)</h\1>', body, flags=re.S)
    for n in range(0, len(pieces), 4):
        if n:
            anchor = pieces[n - 2]
            title = plain(re.sub(r'<span class="num">.*?</span>|<a class="here".*?</a>', "", pieces[n - 1]))
        text = pieces[n]
        for row, cells in re.findall(r'<tr id="([^"]+)">(.*?)</tr>', text, flags=re.S):
            shown = [t for t in map(plain, re.findall(r"<td[^>]*>(.*?)</td>", cells, flags=re.S)) if t]
            if shown:
                entries.append([shown[0], f"{place}: {title}" if anchor else place, f"{page}#{row}", " · ".join(shown[1:])])
        text = re.sub(r"<tr id=.*?</tr>", " ", text, flags=re.S)
        entries.append([title, place, f"{page}#{anchor}" if anchor else page, plain(text)])
    return entries


# --- Pages -------------------------------------------------------------------------------------------------------

class Site:
    def __init__(self, chapters, pdf: str, versions: dict[str, str]) -> None:
        self.chapters, self.pdf, self.versions = chapters, pdf, versions

    def asset(self, name: str) -> str:
        """A new version gets a new address, so that a browser never mixes an old style with a new page."""
        return f"{name}?v={self.versions[name]}"

    def rows(self, inside, current=None) -> str:
        out = []
        for c in inside:
            here = ' aria-current="page"' if c is current else ""
            out.append(f'<li><a href="{file_name(c.key)}"{here}><span class="num">{c.label}</span><span>{c.title}</span></a></li>')
        return "".join(out)

    def frame(self, title: str, about: str, address: str, content: str, current=None, kind: str = "", head: str = "") -> str:
        menu = "".join(f'<div class="part">{part}</div><ul>{self.rows(inside, current)}</ul>' for part, inside in by_part(self.chapters))
        return f'''<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">{head}
<title>{html.escape(title)}</title><meta name="description" content="{html.escape(about)}">
<meta property="og:title" content="{html.escape(title)}"><meta property="og:description" content="{html.escape(about)}">
<link rel="canonical" href="{ADDRESS}{address}"><link rel="icon" type="image/svg+xml" href="vail.svg">
<script>{THEME}</script><link rel="stylesheet" href="{self.asset("site.css")}">
<script src="{self.asset("site.js")}" data-search="{self.asset("search.js")}" defer></script></head>
<body class="{kind}"><a class="skip" href="#page-content">Skip to the content</a>
<header class="bar">
<button class="open-menu" aria-expanded="false" aria-controls="site-menu">Menu</button>
<a class="name" href="index.html" aria-label="The Vail Guide, start page"><img src="vail.svg" alt="" width="28" height="28"><span>The Vail Guide</span></a>
<button class="open-search"><span>Search</span><kbd>/</kbd></button>
<nav aria-label="Tools"><a href="{self.pdf}" download>Download PDF</a><a class="code-link" href="{CODE}">GitHub</a><button class="theme">{THEME_ICON}</button></nav>
</header>
<nav id="site-menu" aria-label="Chapters">{menu}</nav>
<main id="page-content">{content}</main>
<dialog class="search" aria-label="Search the guide"><div class="ask"><input type="search" placeholder="Search, such as pickup or bus_table" aria-label="Search the guide"
 autocomplete="off" spellcheck="false"><button class="close">Close</button></div><div class="count" role="status"></div><ol class="results"></ol></dialog>
</body></html>
'''

    def chapter_page(self, n: int, body: str) -> str:
        c = self.chapters[n]
        sections = "".join(f'<li class="level-{level}"><a href="#{anchor.partition("--")[2]}">{re.sub(r"</?a[^>]*>", "", shown)}</a></li>'
                           for level, _, shown, anchor in c.headings if level <= 3)
        turn = []
        for step, word in ((-1, "Previous"), (1, "Next")):
            if 0 <= n + step < len(self.chapters):
                other = self.chapters[n + step]
                turn.append(f'<a class="{word.lower()}" href="{file_name(other.key)}" rel="{word[:4].lower()}"><small>{word}</small>{other.title}</a>')
        content = (f'<article><header><div class="kicker">{label(c)}</div><h1>{c.title}</h1></header>'
                   f'<details class="sections-short"><summary>On this page</summary><ul>{sections}</ul></details>{body}'
                   f'<nav class="turn" aria-label="Previous and next chapter">{"".join(turn)}</nav></article>'
                   f'<nav class="sections" aria-label="On this page"><div class="title">On this page</div><ul>{sections}</ul></nav>')
        first = re.search(r"<p>(.*?)</p>", re.sub(r"<aside.*?</aside>", "", body, flags=re.S), re.S)
        about = plain(first.group(1)) if first else ABOUT
        about = about if len(about) <= 200 else about[:200].rsplit(" ", 1)[0] + " ..."
        return self.frame(f"{plain(c.title)} | The Vail Guide", about, file_name(c.key), content, c, "chapter")

    def start_page(self) -> str:
        contents = "".join(f"<section><h3>{part}</h3><ol>{self.rows(inside)}</ol></section>" for part, inside in by_part(self.chapters))
        content = f'''<div class="cover"><div><div class="kicker">Power system studies</div><h1>The Vail Guide</h1><p>{ABOUT}</p></div>{ART}</div>
<div class="ways">
<section><h2><a href="guided-tour.html">Take the guided tour</a></h2>
<p>Open the sample network, solve it, place a fault, and see which relay trips first.</p></section>
<section><h2><a href="short-circuit.html">See how the results are made</a></h2>
<p>Follow the equations and the code of the <a href="power-flow.html">power flow</a> and the <a href="short-circuit.html">fault solver</a>.</p></section>
<section><h2><a href="scripting-reference.html">Look something up</a></h2>
<p>Find a <a href="scripting-reference.html">Python function</a>, a <a href="formulas.html">formula</a>, a <a href="shortcuts.html">shortcut</a>, or a <a href="glossary.html">term</a>.</p></section>
</div>
<h2 class="contents">Contents</h2><div class="all">{contents}</div>'''
        return self.frame("The Vail Guide", ABOUT, "", content, None, "start")

    def lost_page(self) -> str:
        """GitHub shows this page at any wrong address, so it can't use relative links."""
        content = ('<article><header><h1>Page not found</h1></header><p>The address may be old. Choose a chapter from the menu, or press <kbd>/</kbd> '
                   'to search the guide.</p></article>')
        return self.frame("Page not found | The Vail Guide", ABOUT, "404.html", content, None, "chapter", f'<base href="{ADDRESS}">')


# --- Files -------------------------------------------------------------------------------------------------------

def check(files: dict[str, bytes], entries: list[list[str]], problem) -> None:
    """Every link on every page leads somewhere, and no page has the same id twice."""
    pages = {name: data.decode() for name, data in files.items() if name.endswith(".html")}
    ids = {name: re.findall(r'\sid="([^"]*)"', text) for name, text in pages.items()}
    for name, found in ids.items():
        for twice in sorted({i for i in found if found.count(i) > 1}):
            problem(name, f"two elements have the id {twice}")
    links = [(name, link) for name, text in pages.items() for link in re.findall(r'\s(?:href|src)="([^"]*)"', text)]
    for name, link in links + [("search.js", entry[2]) for entry in entries]:
        if re.match(r"https?:|mailto:", link):
            continue
        file, _, anchor = html.unescape(link).partition("#")
        file = unquote(file.partition("?")[0]) or name
        if file not in files:
            problem(name, f"the link {link} goes to a file that doesn't exist")
        elif anchor and file in ids and unquote(anchor) not in ids[file]:
            problem(name, f"the link {link} goes to a place that doesn't exist")


def save(folder: Path, files: dict[str, bytes], problem) -> int:
    """Writes what changed, and then removes what is left over, so that the site stays complete while a browser shows it."""
    changed = 0
    for name, data in files.items():
        path = folder / name
        if path.exists() and path.read_bytes() == data:
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        for wait in (0.2, 0.5, 1, 0):  # a browser or a server can hold a file for a moment
            try:
                path.write_bytes(data)
                changed += 1
                break
            except PermissionError:
                if not wait:
                    problem(name, "is in use by another program, so the site still has the earlier version")
                time.sleep(wait)
    for old in folder.rglob("*"):
        if old.is_file() and old.relative_to(folder).as_posix() not in files:
            try:
                old.unlink()
            except PermissionError:
                problem(old.name, "is left over, but another program is using it")
    return changed


def write(chapters, folder: Path, pdf: Path, problem) -> None:
    names = [file_name(c.key) for c in chapters]
    if len(set(names)) != len(names) or {"index.html", "404.html"} & set(names):
        problem("order.txt", "two chapters would have the same page")
    bodies = [web_body(c, chapters) for c in chapters]
    entries = [entry for c, body in zip(chapters, bodies) for entry in search_entries(c, body)]
    files = {name: (HERE / name).read_bytes().replace(b"\r\n", b"\n") for name in ("site.css", "site.js")}
    files["search.js"] = f"window.searchIndex={json.dumps(entries, ensure_ascii=False, separators=(',', ':'))};\n".encode()
    site = Site(chapters, pdf.name, {name: hashlib.sha256(data).hexdigest()[:10] for name, data in files.items()})
    files["vail.svg"] = (TOP / "src/app/resources/icons/vail.svg").read_bytes()
    for source in re.findall(r'<img src="([^"]+)"', "".join(bodies)):
        files[source] = (GUIDE / source).read_bytes()
    if pdf.exists():
        files[pdf.name] = pdf.read_bytes()
    for n, name in enumerate(names):
        files[name] = site.chapter_page(n, bodies[n]).encode()
    files["index.html"], files["404.html"] = site.start_page().encode(), site.lost_page().encode()
    check(files, entries, problem)
    changed = save(folder, files, problem)
    print(f"{folder}: {len(names) + 2} pages, {len(entries)} entries in the search, {changed} files changed")
