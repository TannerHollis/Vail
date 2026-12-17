from kit import AMBER, BLUE, GREEN, INK, LINE, RED, SOFT, VIOLET, Figure

f = Figure(660, 175)
f.line((60, 55), (600, 55))
f.impedance((210, 55), (450, 55), "Series impedance R + jX", BLUE, body=70)
f.bus(60, 55, 60, "From bus")
f.bus(600, 55, 60, "To bus")
for x in (170, 490):
    f.dot(x, 55)
    f.impedance((x, 55), (x, 145), "jB/2", VIOLET)
    f.ground(x, 145)
f.arrow((80, 43), (130, 43), color=SOFT)
f.text(105, 31, "I_{from}", 11.5, SOFT)
f.arrow((580, 43), (530, 43), color=SOFT)
f.text(555, 31, "I_{to}", 11.5, SOFT)
f.save("06-pi")

# Where the stamp of a line lands
f = Figure(660, 245)
f.text(170, 14, "One line between buses 2 and 3", 12, bold=True)
f.bus(70, 90, 70, "2")
f.bus(270, 90, 70, "3")
f.impedance((70, 90), (270, 90), "y", BLUE)
f.text(170, 112, "and jB/2 to ground at each end", 10.5, SOFT)
f.text(495, 14, "touches four places in the matrix", 12, bold=True)
size, left, top = 32, 400, 44
touched = {(1, 1): "y+jB/2", (2, 2): "y+jB/2", (1, 2): "−y", (2, 1): "−y"}
for r in range(6):
    f.text(left - 14, top + size * (r + 0.5), str(r + 1), 11, SOFT)
    f.text(left + size * (r + 0.5), top - 10, str(r + 1), 11, SOFT)
    for c in range(6):
        hit = touched.get((r, c))
        f.add(f'<rect x="{left + c * size}" y="{top + r * size}" width="{size}" height="{size}" fill="{"#e8f0fe" if hit else "#fff"}" stroke="{LINE}"/>')
        if hit:
            f.text(left + (c + 0.5) * size, top + (r + 0.5) * size, hit, 8.6 if len(hit) > 2 else 11, BLUE, bold=True)
f.arrow((305, 90), (372, 90))
f.text(170, 168, "The matrix starts empty. Each piece of\nequipment adds its own numbers,\nin any order.", 11, SOFT)
f.save("06-stamp")

# Pattern of the sample matrix
f = Figure(660, 235)
pattern = {(1, 2), (2, 3), (3, 4), (4, 5), (3, 6)}
size, left, top = 30, 70, 34
for r in range(1, 7):
    f.text(left - 14, top + size * (r - 0.5), str(r), 11, SOFT)
    f.text(left + size * (r - 0.5), top - 10, str(r), 11, SOFT)
    for c in range(1, 7):
        on = r == c or (min(r, c), max(r, c)) in pattern
        shade = ("#a8c7fa" if r == c else "#d2e3fc") if on else "#fff"
        f.add(f'<rect x="{left + (c - 1) * size}" y="{top + (r - 1) * size}" width="{size}" height="{size}" fill="{shade}" stroke="{LINE}"/>')
places = {1: (320, 125), 2: (395, 125), 3: (480, 125), 4: (560, 125), 5: (630, 125), 6: (480, 195)}
for a, b in pattern:
    f.line(places[a], places[b], color=SOFT)
for k, (x, y) in places.items():
    f.circle(x, y, 13, BLUE, 1.5, "#e8f0fe")
    f.text(x, y, str(k), 11.5, bold=True)
f.text(160, 227, "16 of 36 places are in use", 11, SOFT)
f.text(475, 55, "Each link in the network is a pair of\nplaces beside the diagonal", 11, SOFT)
f.save("06-pattern")

# Zero-sequence circuits of two-winding transformers
f = Figure(660, 385)
rows = (("Grounded wye, grounded wye", "through"), ("Grounded wye, delta", "left"), ("Grounded wye, ungrounded wye", "open"),
        ("Grounded wye, grounded wye, buried delta", "tee"))
for k, (title, kind) in enumerate(rows):
    x, y = 15 + 340 * (k % 2), 22 + 185 * (k // 2)
    f.text(x + 145, y - 10, title, 12, bold=True)
    f.bus(x + 20, y + 60, 46, "P")
    f.bus(x + 270, y + 60, 46, "S")
    if kind == "through":
        f.impedance((x + 20, y + 60), (x + 270, y + 60), "Z_0 + 3Z_{gp} + 3Z_{gs}", BLUE)
    elif kind == "left":
        f.impedance((x + 20, y + 60), (x + 170, y + 60), "Z_0 + 3Z_{gp}", BLUE)
        f.line((x + 170, y + 60), (x + 170, y + 110))
        f.ground(x + 170, y + 110)
        f.line((x + 222, y + 60), (x + 270, y + 60))
        f.circle(x + 218, y + 60, 4)
    elif kind == "open":
        f.line((x + 20, y + 60), (x + 110, y + 60))
        f.circle(x + 114, y + 60, 4)
        f.circle(x + 176, y + 60, 4)
        f.line((x + 180, y + 60), (x + 270, y + 60))
        f.text(x + 145, y + 92, "no path, so nothing is added", 11, SOFT)
    else:
        f.impedance((x + 20, y + 60), (x + 145, y + 60), "Z_0/2", BLUE)
        f.impedance((x + 145, y + 60), (x + 270, y + 60), "Z_0/2", BLUE)
        f.dot(x + 145, y + 60)
        f.impedance((x + 145, y + 60), (x + 145, y + 140), "Z_t", GREEN)
        f.ground(x + 145, y + 140)
f.save("06-zero-sequence")

# Star to mesh
f = Figure(660, 220)
f.text(160, 14, "Star with a point of its own", 12, bold=True)
f.text(500, 14, "Three admittances between the buses", 12, bold=True)
star = (160, 100)
f.impedance((40, 100), star, "Z_p", BLUE)
f.impedance(star, (280, 100), "Z_s", AMBER)
f.impedance(star, (160, 190), "Z_t", GREEN)
f.bus(40, 100, 40, "P")
f.bus(280, 100, 40, "S")
f.bus(160, 192, 44, flat=True)
f.text(194, 192, "T", 11)
f.dot(*star, color=RED, r=4)
f.arrow((315, 100), (370, 100), label="eliminate")
f.impedance((400, 70), (600, 70))
f.line((400, 110), (440, 110), (440, 190))
f.line((600, 110), (560, 110), (560, 190))
for x in (440, 560):
    f.add(f'<rect x="{x - 6}" y="132" width="12" height="34" fill="#fff" stroke="{INK}" stroke-width="1.5"/>')
f.bus(400, 90, 66, "P")
f.bus(600, 90, 66, "S")
f.bus(500, 192, 150, flat=True)
f.text(588, 192, "T", 11)
f.save("06-star")

f = Figure(660, 190)
for y, name in ((50, "Line 1"), (140, "Line 2")):
    f.line((60, y), (600, y))
    f.impedance((200, y), (460, y), "", BLUE, body=80)
    f.text(330, y - 19 if y < 90 else y + 21, f"{name}: Z_0 = 0.036 + j0.24", 11.5, BLUE)
    f.arrow((90, y - 12), (150, y - 12))
    f.text(120, y - 24, "I_{1}" if y < 90 else "I_{2}", 11, SOFT)
f.bus(60, 95, 130)
f.bus(600, 95, 130)
f.arrow((330, 60), (330, 130), color=RED, both=True)
f.text(342, 95, "Z_{m0} = 0.018 + j0.14", 11.5, RED, "start")
f.save("06-mutual")
