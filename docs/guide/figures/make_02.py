from kit import AMBER, BLUE, GREEN, RED, SOFT, TEAL, VIOLET, Figure

# Layers
f = Figure(660, 400)
for x, title, detail, color in ((15, "vail_studio", "desktop application", BLUE), (180, "vail module", "Python scripts", GREEN),
                                (345, "vail_cli", "command line", TEAL), (510, "vail_c_api", "other programs", TEAL)):
    f.box(x, 12, 135, 52, title, detail, color)
    f.arrow((x + 67, 64), (x + 67, 100))
f.group(10, 102, 640, 286, "vail_core: one C++ library, without windows or Python")
f.box(30, 130, 600, 46, "Studies", "cases, contingencies, worst cases, coverage, trip times, accepted results", VIOLET)
for x, title, detail in ((30, "Power flow", "voltages and flows"), (235, "Short circuit", "fault currents"), (440, "Protection", "relay response")):
    f.box(x, 200, 190, 50, title, detail, BLUE)
    f.arrow((x + 95, 176), (x + 95, 198))
f.box(30, 274, 395, 40, "Sparse solver", "factorize once, solve many times", TEAL)
for x in (125, 330):
    f.arrow((x, 250), (x, 272))
f.arrow((440, 225), (427, 225))
f.box(440, 274, 190, 40, "Editing and files", "JSON, import, undoable changes", AMBER)
f.box(30, 336, 600, 40, "Network model", "buses, lines, transformers, sources, loads, and relays, as plain data", GREEN)
f.arrow((227, 314), (227, 334))
f.arrow((535, 314), (535, 334))
f.save("02-layers")

# What happens when you click a line with the fault tool
f = Figure(660, 330)
steps = (("1. Click", "The diagram finds the line\nand the place along it", BLUE), ("2. Signal", "The window hears: fault\nrequested, line 1, 30%", BLUE),
         ("3. Conditions", "Outages and changes of the\nopen case are applied to a copy", VIOLET), ("4. Network", "The line is split, and three\nmatrices are built", GREEN),
         ("5. Solve", "Three networks, joined\nat the fault", TEAL), ("6. Results", "Currents and voltages in\nevery branch and bus", TEAL),
         ("7. Relays", "Each relay gets its currents\nand voltages, and decides", RED), ("8. Show", "Diagram, Fault panel, relay\nlist, and plots update", BLUE))
for i, (title, detail, color) in enumerate(steps):
    row, column = divmod(i, 3)
    if row % 2:
        column = 2 - column
    x, y = 15 + 220 * column, 15 + 105 * row
    f.box(x, y, 190, 72, title, detail, color)
    if i + 1 < len(steps):
        following_row = (i + 1) // 3
        if following_row != row:
            f.arrow((x + 95, y + 72), (x + 95, y + 103))
        elif row % 2:
            f.arrow((x, y + 36), (x - 28, y + 36))
        else:
            f.arrow((x + 190, y + 36), (x + 218, y + 36))
f.save("02-click")

# Folders
f = Figure(660, 300)
f.box(15, 125, 105, 50, "Vale/", "the repository", SOFT)
rows = (("include/vail/", "declarations of the core: what each part offers", BLUE), ("src/", "the core, the app, the Python module, and tools", BLUE),
        ("python/", "the vail package, its tests, and older bindings", GREEN), ("tests/", "checks of the solvers and of the window", VIOLET),
        ("docs/", "design notes, and this guide", AMBER), ("third_party/", "libraries for completion in the script editor", SOFT),
        ("build/", "what the compiler makes; not part of the source", SOFT))
for i, (name, detail, color) in enumerate(rows):
    y = 8 + 41 * i
    f.line((120, 150), (150, 150), (150, y + 16), (175, y + 16), color=SOFT, width=1.2)
    f.box(175, y, 120, 32, name, color=color, mono=True, size=11.5)
    f.text(310, y + 16, detail, 11.5, SOFT, "start")
f.save("02-folders")
