"""Sends matplotlib figures to the Vail window instead of opening windows of their own.

Figures are sent by plt.show(). _host.py sends any that are left when the script ends.
"""

from __future__ import annotations

import base64
import io
from typing import Any

from matplotlib._pylab_helpers import Gcf
from matplotlib.backend_bases import FigureManagerBase
from matplotlib.backends.backend_agg import FigureCanvasAgg

from ._live import view

_WIDEST = 4000  # pixels


def send(figure: Any, name: str | None = None) -> None:
    """Show one figure in the window."""
    if not name:
        titles = [figure.get_label(), figure.get_suptitle() if hasattr(figure, "get_suptitle") else "", *(a.get_title() or a.get_title("left") for a in figure.axes)]
        manager = figure.canvas.manager
        name = next((t for t in titles if t), None) or (manager.get_window_title() if manager else "") or "Figure"
    dpi = min(300.0, _WIDEST / max(*figure.get_size_inches(), 0.1))
    picture, drawing = io.BytesIO(), io.BytesIO()
    figure.savefig(picture, format="png", dpi=dpi)
    figure.savefig(drawing, format="svg")
    view._ask_window("plot", name=" ".join(str(name).split()), png=base64.b64encode(picture.getvalue()).decode(),
                     svg=base64.b64encode(drawing.getvalue()).decode())


class FigureManager(FigureManagerBase):
    def show(self) -> None:
        send(self.canvas.figure)

    @classmethod
    def pyplot_show(cls, *, block: bool | None = None) -> None:
        for manager in Gcf.get_all_fig_managers():
            manager.show()
            Gcf.destroy(manager)  # sent once; a later show() is for later figures


class FigureCanvas(FigureCanvasAgg):
    manager_class = FigureManager  # type: ignore[assignment]
