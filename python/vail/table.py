"""A small table of results that prints, sorts and saves."""

from __future__ import annotations

import csv
import os
from typing import Any, Callable, Iterable, Iterator, Sequence


class Table:
    """Rows of values under named columns."""

    def __init__(self, columns: Iterable[str], rows: Iterable[Iterable[Any]]) -> None:
        self.columns: list[str] = list(columns)
        self.rows: list[tuple[Any, ...]] = [tuple(row) for row in rows]

    def __len__(self) -> int:
        return len(self.rows)

    def __iter__(self) -> Iterator[dict[str, Any]]:
        """Each row as a dictionary."""
        return (dict(zip(self.columns, row)) for row in self.rows)

    def _at(self, column: str) -> int:
        if column not in self.columns:
            raise KeyError(f"No column {column!r}. The columns are {', '.join(self.columns)}.")
        return self.columns.index(column)

    def __getitem__(self, column: str) -> list[Any]:
        """One column, as a list."""
        at = self._at(column)
        return [row[at] for row in self.rows]

    def select(self, *columns: str) -> Table:
        """Only these columns."""
        at = [self._at(c) for c in columns]
        return Table(columns, ([row[i] for i in at] for row in self.rows))

    def where(self, keep: Callable[[dict[str, Any]], bool]) -> Table:
        """Only the rows for which keep(row) is true, such as table.where(lambda r: r["v_pu"] < 0.95)."""
        return Table(self.columns, (row for row in self.rows if keep(dict(zip(self.columns, row)))))

    def sort(self, column: str, descending: bool = False) -> Table:
        """The rows in order of one column. Empty values go last."""
        at = self._at(column)
        filled = [row for row in self.rows if row[at] is not None]
        empty = [row for row in self.rows if row[at] is None]
        return Table(self.columns, sorted(filled, key=lambda row: row[at], reverse=descending) + empty)

    def to_csv(self, path: str | os.PathLike[str]) -> None:
        """Save as a CSV file that Excel opens correctly."""
        with open(path, "w", newline="", encoding="utf-8-sig") as file:
            writer = csv.writer(file)
            writer.writerow(self.columns)
            writer.writerows(self.rows)

    def to_excel(self, path: str | os.PathLike[str], sheet: str = "Sheet1") -> None:
        """Save as an Excel workbook with one sheet. Use vail.to_excel() for several."""
        from . import _xlsx

        _xlsx.save(path, {sheet: self})

    def to_pandas(self) -> Any:
        """A pandas DataFrame. Needs pandas installed."""
        import pandas

        return pandas.DataFrame(self.rows, columns=self.columns)

    def to_text(self, rows: int | None = None) -> str:
        """The table as aligned text, optionally only the first rows."""
        shown = self.rows if rows is None else self.rows[:rows]
        cells = [[_text(value) for value in row] for row in shown]
        widths = [max([len(name), *(len(row[i]) for row in cells)]) for i, name in enumerate(self.columns)]
        numeric = [all(isinstance(row[i], (int, float, type(None))) for row in shown) for i in range(len(self.columns))]

        def line(values: Sequence[str]) -> str:
            return "  ".join(v.rjust(w) if n else v.ljust(w) for v, w, n in zip(values, widths, numeric)).rstrip()

        out = [line(self.columns), "  ".join("-" * w for w in widths), *map(line, cells)]
        if len(shown) < len(self.rows):
            out.append(f"... {len(self.rows) - len(shown)} more rows")
        return "\n".join(out)

    def __str__(self) -> str:
        return self.to_text()

    def __repr__(self) -> str:
        return self.to_text(20)


def _text(value: Any) -> str:
    if value is None:
        return ""
    if isinstance(value, float):
        return f"{value:.5g}" if abs(value) < 1000 else f"{value:.1f}"
    return str(value)
