"""Writes simple Excel workbooks with nothing but the standard library."""

from __future__ import annotations

import math
import os
import re
import zipfile
from typing import TYPE_CHECKING, Any, Mapping
from xml.sax.saxutils import escape, quoteattr

from ._core import StudyError

if TYPE_CHECKING:
    from .table import Table

_MOST_ROWS = 1_048_575  # below the heading
_HEAD = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
_MAIN = "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
_LINKS = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
_PACKAGE = "http://schemas.openxmlformats.org/package/2006"
_TYPE = "application/vnd.openxmlformats-officedocument.spreadsheetml"


def _column(i: int) -> str:
    name = ""
    i += 1
    while i:
        i, letter = divmod(i - 1, 26)
        name = chr(65 + letter) + name
    return name


def _cell(at: str, value: Any, style: str = "") -> str:
    if hasattr(value, "item"):  # a numpy number
        value = value.item()
    if value is None:
        return ""
    if isinstance(value, bool):
        return f'<c r="{at}" t="b"><v>{int(value)}</v></c>'
    if isinstance(value, (int, float)) and math.isfinite(value) and abs(value) < 1e300:
        return f'<c r="{at}"{style}><v>{value!r}</v></c>'
    text = re.sub("[\x00-\x08\x0b\x0c\x0e-\x1f]", "", str(value))[:32767]
    return f'<c r="{at}"{style} t="inlineStr"><is><t xml:space="preserve">{escape(text)}</t></is></c>'


def _sheet(table: Table) -> str:
    widths = [min(max([len(name), *(len(str(row[i])) if not isinstance(row[i], float) else 10 for row in table.rows[:200])]) + 2, 60)
              for i, name in enumerate(table.columns)]
    parts = [_HEAD, f'<worksheet xmlns="{_MAIN}"><sheetViews><sheetView workbookViewId="0"><pane ySplit="1" topLeftCell="A2" '
                    'activePane="bottomLeft" state="frozen"/></sheetView></sheetViews>']
    if widths:
        parts += ["<cols>", *(f'<col min="{i}" max="{i}" width="{w}" customWidth="1"/>' for i, w in enumerate(widths, 1)), "</cols>"]
    parts.append("<sheetData>")
    for n, row in enumerate([tuple(table.columns), *table.rows], 1):
        style = ' s="1"' if n == 1 else ""
        parts += [f'<row r="{n}">', *(_cell(f"{_column(i)}{n}", value, style) for i, value in enumerate(row)), "</row>"]
    parts.append("</sheetData></worksheet>")
    return "".join(parts)


def save(path: str | os.PathLike[str], sheets: Mapping[str, Table]) -> None:
    if not sheets:
        raise StudyError("A workbook needs at least one table.")
    seen: set[str] = set()
    for name, table in sheets.items():
        if not name or len(name) > 31 or re.search(r"[\[\]:*?/\\]", name) or name[0] == "'" or name[-1] == "'":
            raise StudyError(f"{name!r} cannot be the name of a sheet. Use up to 31 characters, without [ ] : * ? / \\.")
        if name.lower() in seen:
            raise StudyError(f"Two sheets are named {name!r}.")
        seen.add(name.lower())
        if len(table) > _MOST_ROWS:
            raise StudyError(f"{name!r} has {len(table)} rows, and a sheet holds {_MOST_ROWS}. Use to_csv().")
    numbered = list(enumerate(sheets, 1))
    files = {
        "[Content_Types].xml": f'<Types xmlns="{_PACKAGE}/content-types"><Default Extension="rels" '
        'ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/>'
        f'<Override PartName="/xl/workbook.xml" ContentType="{_TYPE}.sheet.main+xml"/>'
        f'<Override PartName="/xl/styles.xml" ContentType="{_TYPE}.styles+xml"/>'
        + "".join(f'<Override PartName="/xl/worksheets/sheet{i}.xml" ContentType="{_TYPE}.worksheet+xml"/>' for i, _ in numbered) + "</Types>",
        "_rels/.rels": f'<Relationships xmlns="{_PACKAGE}/relationships"><Relationship Id="rId1" Type="{_LINKS}/officeDocument" '
        'Target="xl/workbook.xml"/></Relationships>',
        "xl/workbook.xml": f'<workbook xmlns="{_MAIN}" xmlns:r="{_LINKS}"><sheets>'
        + "".join(f'<sheet name={quoteattr(name)} sheetId="{i}" r:id="rId{i}"/>' for i, name in numbered) + "</sheets></workbook>",
        "xl/_rels/workbook.xml.rels": f'<Relationships xmlns="{_PACKAGE}/relationships">'
        + "".join(f'<Relationship Id="rId{i}" Type="{_LINKS}/worksheet" Target="worksheets/sheet{i}.xml"/>' for i, _ in numbered)
        + f'<Relationship Id="rId{len(numbered) + 1}" Type="{_LINKS}/styles" Target="styles.xml"/></Relationships>',
        "xl/styles.xml": f'<styleSheet xmlns="{_MAIN}"><fonts count="2"><font><sz val="11"/><name val="Calibri"/></font>'
        '<font><b/><sz val="11"/><name val="Calibri"/></font></fonts><fills count="2"><fill><patternFill patternType="none"/></fill>'
        '<fill><patternFill patternType="gray125"/></fill></fills><borders count="1"><border><left/><right/><top/><bottom/><diagonal/></border>'
        '</borders><cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs><cellXfs count="2">'
        '<xf numFmtId="0" fontId="0" fillId="0" borderId="0" xfId="0"/><xf numFmtId="0" fontId="1" fillId="0" borderId="0" xfId="0" '
        'applyFont="1"/></cellXfs></styleSheet>',
    }
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as out:
        for name, text in files.items():
            out.writestr(name, _HEAD + text)
        for i, name in numbered:
            out.writestr(f"xl/worksheets/sheet{i}.xml", _sheet(sheets[name]))
