# Study files and exchange formats

A study is one `.vail` file. It holds the network, the one-line diagram, the relays, the cases, and the coordination work. Inside is
compressed text, which you can also save uncompressed and read in a text editor. This chapter explains each part of the file, how Vail reads and writes it, what protects your work
while it does, and what the other file formats in the program keep and lose.

> **In this chapter:** You learn how to do the following:
>
> - Read a study file, and follow a line to its buses and its relays.
> - Explain how one list of fields serves the file, the window, and Python.
> - Predict what Vail does with a key that is missing, misspelled, or wrong.
> - Say what happens to a file from an earlier version.
> - Find, compare, and restore the versions that a file keeps, and bring the changes of a copy back.
> - Choose a format for an exchange with another program, and know what gets lost.

## What a study file is

The text in a study file uses JavaScript Object Notation (JSON), a text format with only six kinds of value: an object in braces, a list in
brackets, text in quotation marks, a number, `true` or `false`, and `null`. An *object* is a set of keys with a value each. The
following sample is the start of the file for the 6-bus study. Long records are shortened with `...`, which a real file doesn't have.

```json six-bus.json
{
  "format": "vail-study",
  "version": 7,
  "base_mva": 100,
  "frequency_hz": 60,
  "substations": [
    {"id": 1, "uid": "substation-1", "name": "VAIL_GEN_STA", "latitude": 37.55, "longitude": -122.3},
    ...
  ],
  "buses": [
    {"id": 1, "uid": "bus-1", "name": "GEN1_13.8", "base_kv": 13.8, "type": 2, ...},
    {"id": 2, "uid": "bus-2", "name": "SUBA_138", "base_kv": 138, "type": 0, ...},
```

Each record is one line of text. That choice matters when you keep studies under version control: a change of one time dial shows up
as one changed line, not as a wall of differences.

### Compressed or plain {#compressed}

The name of a file decides how Vail writes it:

| Ending | Contents | Use it to |
|---|---|---|
| `.vail` | Compressed text | Work. This is what Vail suggests |
| `.json` | The same text, not compressed | Read a study in a text editor, or give it to another program |

To change from one to the other, click **File > Save As** and choose the type. The history goes along. Vail opens both, also the `.json` files
from before there was a `.vail`. **Save** leaves the type of the file as it is.

A `.vail` file has about a tenth of the size. This matters most on a slow server. The following numbers are for a model with 3,000 buses, 3,000
lines, and 3,000 loads:

| | `.json` | `.vail` |
|---|---|---|
| Size | 4.3 MB | 0.43 MB |
| Size after 1,000 saves with small changes | 4.5 MB | 0.61 MB |
| Save on this computer | 0.05 s | 0.11 s |
| Open | 0.05 s | 0.06 s |

The compression is *gzip*, which nearly every programming language and packing program can read. To unpack a study without Vail, open it in a
program such as 7-Zip, or run the following script:

```python
import gzip
import json
import tempfile
from pathlib import Path

import vail

path = Path(tempfile.mkdtemp()) / "north.vail"
vail.sample("6-bus").save(path)

with gzip.open(path, "rt", encoding="utf-8") as file:
    study = json.load(file)
print(study["buses"][1]["name"])
```

The output is as follows:

```output
SUBA_138
```

On Windows, Vail makes itself the program for `.vail` files the first time it starts, so you can open a study with a double-click. If you choose another
program for them in Windows, Vail leaves that alone. On macOS and Linux, choose the program for these files in the system yourself.

### Why text

A binary format with its own layout can be a little faster to read, but only the program that wrote it can open it. Text, also when it is
compressed, gives you four things that a study needs over its long life:

- You can read it in 20 years without Vail.
- You can compare two versions with any comparison tool.
- You can check what a script or another program wrote.
- You can repair a wrong record by hand.

The cost is size, and the compression takes most of that away. The 6-bus study takes about 26,600 characters, and most of them are the settings of four relays.

### Numbers that survive the trip

Text holds decimal digits, but the processor calculates with binary fractions of 53 significant bits. A value such as 0.08 has no
exact binary form, so the program holds the nearest one. If a file rounded that value again, then each save could shift it a little.

Vail avoids this by writing the *shortest* decimal number that reads back as the same binary value. The relative spacing of the
binary values sets how close the nearest one is:

$$ \frac{|\Delta x|}{|x|} \le 2^{-53} \approx 1.1 \times 10^{-16} \tag{1} $$

At most 17 significant digits are ever needed for that. For a reactance that you typed as 0.08, the shortest text that reads back
exactly is `0.08`, so the file shows what you typed. For a calculated number, such as a loss of 5.161776254210103 MW in an accepted
result, the file shows every digit that matters. This is the part of the writer that does it:

```cpp src/io/json.cpp
} else if (const auto* d = std::get_if<double>(&value.data)) {
    if (!std::isfinite(*d)) throw std::runtime_error("A value in the study is not a finite number.");
    char buf[40];
    const auto res = std::to_chars(buf, buf + sizeof buf, *d);
    out.append(buf, res.ptr);
}
```

The function `std::to_chars` without a precision is the one that finds the shortest text. The test before it refuses infinity and
"not a number", which JSON can't hold. A save with such a value fails with a message, and the earlier file stays as it was.

> **Key idea:** Opening a study and saving it again gives the same text, character for character, apart from the line that says who
> saved it. Any other difference between two files
> that Vail saved is always a difference between two studies.

## The parts of a file

The file starts with four single values, and then has one list for each kind of record. Vail always writes the parts in the order of
the following table, and it accepts them in any order.

| Part | Holds | How others name a record |
|---|---|---|
| `format`, `version` | `"vail-study"` and 7 | |
| `saved` | Who saved this version, and when. See [When someone else saved the file](#newer-version). | |
| `base_mva`, `frequency_hz` | The base for every per-unit value, and the system frequency | |
| `substations` | Name and coordinates | `substation_id` in a bus |
| `buses` | Voltage level, type, voltage, limits, and place in the diagram | `bus_from`, `bus_id`, and similar keys, or kind 0 |
| `lines` | Impedances, ratings, conductor, breaker poles, and route in the diagram | Kind 1, or `line_id` |
| `mutuals` | Zero-sequence coupling between two lines | |
| `transformers_2w`, `transformers_3w` | Windings, grounding, taps, and ratings | Kinds 2 and 3 |
| `generators`, `ibrs` | Machines, and inverter-based resources | Kinds 4 and 5 |
| `loads`, `shunts`, `grounding_banks` | Equipment at one bus | Kinds 6, 7, and 8 |
| `relay_groups` | A relay at one end of a branch, with its elements and devices | `primary_id`, `backup_id`, `relay_id` |
| `power_flow_cases`, `fault_cases` | Cases that stand on their own | |
| `studies`, `contingencies` | Power flow and coordination studies, and the conditions of a power flow study | `study_id` |
| `coordination` | One object: the margin, and what a search tries | |
| `pairs`, `pair_cases` | What is stored about a coordination pair, and its cases | `pair_id` |
| `coverage` | The worst cases for how far each relay sees | |

### Equipment

The following sample shows records of several kinds of equipment, with some of their keys. All impedances are per unit on `base_mva`,
also those of a generator. The `mva_base` of a generator is its nameplate rating. The end of most keys says the unit.

```json Equipment in six-bus.json, shortened
"lines": [
  {"id": 1, "name": "LINE_2_3_CKT1", "ckt": "1", "bus_from": 2, "bus_to": 3,
   "r1_pu": 0.012, "x1_pu": 0.08, "b1_pu": 0.02, ..., "r0_pu": 0.036, "x0_pu": 0.24, "b0_pu": 0.012,
   "length_miles": 25, ..., "rate_a_mva": 150, ..., "breaker_from_closed": [true, true, true], ...,
   "in_service": true, "graphic": {"from_offset": 0, "to_offset": 0, "bends": [], "placed": false}}
],
"mutuals": [
  {"id": 1, "line1_id": 1, "line2_id": 2, "from_pct_1": 0, "to_pct_1": 100, ...,
   "rm0_pu": 0.018, "xm0_pu": 0.14}
],
"transformers_2w": [
  {"id": 1, "name": "GSU_T1", ..., "bus_primary": 2, "bus_secondary": 1, ..., "x1_pu": 0.065, ...,
   "conn_primary": 0, "conn_secondary": 2, ..., "tap_primary_pu": 1, ..., "rate_a_mva": 180, ...}
],
"generators": [
  {"id": 1, "name": "UNIT_1", "bus_id": 1, "p_mw": 120, ..., "v_set_pu": 1.02, "mva_base": 150, ...,
   "xd_sub_pu": 0.12, ...}
],
"shunts": [
  {"id": 1, "name": "CAP_SUBB_138", "bus_id": 3, "g_mw": 0, "b_mvar": 25, "grounded_wye": true, ...}
]
```

Three conventions repeat in these records:

- The `id` is a whole number that is unique within its kind, so line 1 and transformer 1 can both exist.
- A list of three flags holds phases A, B, and C.
- The `graphic` object holds how the equipment is drawn, and no calculation reads it.

Choices from a list are stored as their number, counted from zero in the order of the C++ code. The next table lists those that you
meet most often.

| Key | Values |
|---|---|
| `type` of a bus | 0 PQ, 1 PV, 2 slack, 3 isolated |
| `conn_primary`, `conn_secondary`, `conn_tertiary` | 0 grounded wye, 1 ungrounded wye, 2 lagging delta, 3 leading delta, 4 autotransformer |
| `kind` in a reference | 0 bus, 1 line, 2 two-winding transformer, 3 three-winding transformer, 4 generator, 5 inverter, 6 load, 7 shunt, 8 grounding bank |
| `end` of a relay | 0, 1, and 2 for the first, second, and third terminal; 3, 4, and 5 for their neutrals |
| `type` of a fault | 0 three-phase to ground, 1 three-phase, 2 to 4 one line to ground, 5 to 7 line to line, 8 to 10 two lines to ground |

### Relays

A relay record holds its place, its elements in four groups, and the devices that carry them out. Each element has its own ratios for
the current transformer (CT) and the voltage transformer (VT), because a ground element can use another CT than a phase element.

```json A relay in six-bus.json, shortened
{"id": 1, "name": "RG1_SUBA_L1", "branch": {"kind": 1, "id": 1}, "end": 0,
 "breaker_interrupt_time_sec": 0.05,
 "oc_elements": [
   {"id": "67P", "ct_primary_amps": 800, "ct_secondary_amps": 5, ..., "quantity": 0, "curve": 2,
    "pickup_sec_amps": 5, "time_dial": 1.5, ..., "direction": 1, ..., "trips": true}, ...],
 "distance_zones": [
   {"id": "Z1P", ..., "zone_number": 1, "loop_type": 0, "shape": 0, "direction": 1,
    "reach_ohms": 12.324, ..., "line_angle_deg": 81.47, ..., "delay_sec": 0, "in_primary_ohms": true,
    ..., "k0_factor": [0.667, 0], ...}, ...],
 "diff_elements": [],
 "pilot_scheme": {"scheme_type": 0, "remote_relay_group_id": 2, ...},
 "devices": [], "in_service": true}
```

The `k0_factor` is a complex number, and the file writes every complex number as a list of its real and imaginary parts.

### Cases, studies, and coordination

A case stores conditions, not results. The base model stays as it is, and the case lists what differs: equipment that is out, scaling,
and changed values. The following records come from a study with a few of each.

```json Cases and studies, shortened
"power_flow_cases": [
  {"id": 1, "name": "Summer peak", "load_scale": 1.15, "generation_scale": 1,
   "outages": [{"kind": 1, "id": 2}], "restored": [], "settings": [], "method": 0, ...}],
"fault_cases": [
  {"id": 1, "name": "Mid-line", ..., "where": 1, "bus_id": 0, "line_id": 1, "percent": 50,
   "type": 2, "r_ohm": 5, "x_ohm": 0, "from_power_flow": false, "inverters": true}],
"studies": [
  {"id": 1, "name": "Summer 2027", "type": 1, "terminals": [], "notes": "", "method": 0, ...},
  {"id": 2, "name": "Line 1", "type": 0,
   "terminals": [{"branch": {"kind": 1, "id": 1}, "end": 0}], ...}],
"contingencies": [
  {"study_id": 1, "id": 1, "name": "Peak, line 2 out", "load_scale": 1.2, ...,
   "outages": [{"kind": 1, "id": 2}], ...,
   "accepted": {"converged": true, "loss_mw": 5.161776254210103, "lowest_pu": 0.9704671862393537,
    ...}}],
"pairs": [
  {"id": 1, "primary_id": 1, "backup_id": 4, "kind": 0, "added": false, "off": false, "matrix": [],
   "ruled_out": [], "searched": "a5e63f1f387eb475", "searched_types": [true, true, true, true], ...}],
"pair_cases": [
  {"pair_id": 1, "check_primary": "*", "check_backup": "*", "custom": false, "fixed": false,
   "id": 1, "name": "GSU_T1 out", ..., "line_id": 1, "percent": 99, "type": 0, ...,
   "accepted": {"verdict": 1, "primary_element": "", "backup_element": ""}}]
```

Two keys deserve an explanation. The `accepted` object holds the few numbers that you accepted, so that a later change can be compared
with them. It is the only place where results enter a file. The text in `searched` is a fingerprint of the network and the relays at
the time of a search for worst cases. When the fingerprint of the present model differs, Vail tells you to search again.

The fingerprint comes from the study text itself. Vail makes a copy of the network, clears the names and the drawing, writes the copy
as JSON, and reduces that text to 16 hexadecimal digits. So you can rename a bus or move it in the diagram without a new search, but
not change a reactance. [Cases and studies](13-cases-and-studies.md) and [Coordination](12-coordination.md) explain how both are used.

The list of `pairs` is short on purpose. Vail finds pairs from the network each time, and stores only those that you changed or
searched. An empty list doesn't mean that the study has no pairs.

### How records refer to each other

A record never contains another piece of equipment. It names it: by number where the kind is clear, and by kind and number where it
isn't. The following figure shows how a few records of the sample hang together.

![Boxes for relay, line, bus, mutual coupling, pair, and pair case records, with arrows from each number to the record that it names.](figures/14-references.svg "References between records. A relay names its branch by kind and number, because a transformer can have number 1 too.")

### Identities {#identities}

A number is not enough to recognize an item in another version of a study. You can change it, and after you delete line 5, the next new
line gets the number 5 again. Each record therefore also has an *identity* under the key `uid`. It never changes and is never used
again.

- A new item gets a random identity, such as `k3v8x0q2m7d1t5p9r4wz`. So does a copy that you paste.
- A name or number that you change leaves the identity as it is.
- In a file from before version 6, Vail works the identities out from the kinds and numbers, such as `line-5`. The same file always
  gets the same ones. The samples and imported files get theirs in a similar way.
- A coordination pair has none, because its two relays already say which one it is.

Records still refer to each other by number. Identities serve the comparison of two versions, which [the next section](#compare)
explains. A script reads them with `line.uid`.

### What a file does not hold

The following things are not in a study file:

- **Results.** Voltages and currents of a power flow, fault currents, and relay times are calculated again when you ask for them. Only
  accepted numbers are stored, and everything in an [issued study](#issue). The voltage in a bus record is the one that a power flow starts from.
- **The undo history.** It ends when you open another study or close the window.
- **The window.** The places of panels, the theme, and the list of recent files belong to your computer, not to the study.
- **Scripts and their plots.** A script is a `.py` file of its own.

## Follow a line through the file

This section is a tutorial. You open a study in a text editor, follow line 1 to its bus and its relay, and work out two settings by
hand. Any text editor works, including Notepad.

### Worked example: from a line to its relay settings

**Step 1: make a file.** In Vail, click **File > Open Sample > 6-Bus Protection System**. Then press <kbd>Ctrl</kbd>+<kbd>S</kbd>, and
save the study in a temporary folder with the type **Text that other programs can read (\*.json)**. Open the file in the text editor, and turn off line wrapping.

**Step 2: find the line.** Search for `LINE_2_3_CKT1`. The record says `"bus_from": 2`, `"bus_to": 3`, `"r1_pu": 0.012`, and
`"x1_pu": 0.08`.

**Step 3: find the base voltage.** The line has no voltage of its own. In the part `buses`, find the record with `"id": 2`. It is
`SUBA_138` with `"base_kv": 138`. With `"base_mva": 100` from the top of the file, the base impedance is as follows:

$$ Z_{base} = \frac{V_{base}^2}{S_{base}} = \frac{138^2}{100} = 190.44\ \Omega \tag{2} $$

The impedance of the line is its per-unit magnitude times the base:

$$ |Z_1| = 190.44 \sqrt{0.012^2 + 0.08^2} = 190.44 \times 0.080895 = 15.406\ \Omega \tag{3} $$

**Step 4: find the relay.** Search for `"branch": {"kind": 1, "id": 1}`. Two relays have it. The one with `"end": 0` is at the first
end, which is `bus_from`, so it stands at `SUBA_138`. It is `RG1_SUBA_L1`.

**Step 5: check zone 1.** The zone `Z1P` has `"reach_ohms": 12.324` and `"in_primary_ohms": true`. Its share of the line is as
follows:

$$ \frac{12.324}{15.406} = 0.80 \tag{4} $$

That is the usual 80% for a zone that must not reach past the far end. [Distance and pilot protection](11-distance-and-pilot.md)
explains why.

**Step 6: check the pickup.** The element `67P` has `"pickup_sec_amps": 5`, with a CT of 800 to 5. The pickup in primary amperes is
as follows:

$$ I_{pickup} = 5 \times \frac{800}{5} = 800\ \text{A} \tag{5} $$

### Check the numbers yourself {#ch14-check}

The following script does the same with the JSON reader of Python, which knows nothing about Vail, and then asks Vail. To run it, see
[Run the examples](01-about-this-guide.md#run-the-examples).

```shell
python docs/guide/examples/ch14_follow_line.py
```

The output is as follows:

<!-- output: ch14_follow_line.py -->
```output
28,893 characters, 67 lines, version 7

Line 1, LINE_2_3_CKT1: bus 2 to bus 3, 25 miles
Bus 2, SUBA_138: 138 kV, so 1 pu is 190.44 ohm
Z1 by hand: 15.4056 ohm at 81.47 degrees

Relay 1, RG1_SUBA_L1: Z1P reaches 12.324 ohm primary
  share of the line by hand: 80.0%
  67P: 5 A x 160 = 800 A primary by hand
  67P: 800 A primary from Vail

Opened and saved again: the same text
```

The last line confirms the key idea of this chapter: the round trip through Vail changed nothing.

## Compare two versions {#compare}

Two versions of a study can differ in hundreds of places, and a text tool shows all of them, including the bus that you moved by one
grid step. Vail compares the equipment instead. Choose one of the following commands:

- **File > Compare with Saved Version** lists what you changed since the last save.
- **File > Compare with File** lists what is different in the open study from another file.

![The main window with the Changes panel. A line has a red halo because it was deleted, a generator a green one because it is new, and other items a yellow one.](images/14-changes.png "The **Changes** panel, and its marks on the diagram. What was deleted is drawn where it was.")

The list follows every change that you make while the panel is open. It works as follows:

- **Items are matched by their identity.** A line with another name and number is one changed line, not a deleted and a new one.
- **Values have the units of the dialogs.** The reactance of a generator is on its own base, and a grounding bank has ohms.
- **Moves and results are apart.** They appear only if you turn on **Drawing** or **Results**. Results are accepted numbers, and what
  searches for worst cases found.
- **Another base is one difference.** If the two studies have different system bases, then Vail converts the other values before it
  compares them.
- **A click on a row** shows the item on the diagram.

**Save as Table** writes the list to a file for Excel. To end the comparison, click **Stop Comparing** or close the panel.

> **Limitation:** Two files from before version 6 have no identities, so their items are matched by number. If both were changed since
> they were copied, then line 12 can be a different line in each. The panel shows a message when this is possible.

From Python, `vail.compare("north-may.vail", "north.vail")` returns the same list. [Python](16-python.md#compare) shows an example.

## One list of fields for everything

A program that stores more than 40 types of records needs code that writes each field, code that reads each field, and code that shows
each field to Python. If these were written separately, then sooner or later somebody would add a field to one and forget another.
The setting would then disappear at the next save, without a message.

Vail lists the fields of each type once. The list is a C++ function template named `fields`. This is the one for a relay:

```cpp src/io/study_fields.hpp
template <class V> void fields(V& v, protection::RelayGroup& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name);
    v("branch", o.branch); v("end", o.end, End::ThirdNeutral);
    v("breaker_interrupt_time_sec", o.breaker_interrupt_time_sec);
    v("oc_elements", o.oc_elements); v("distance_zones", o.distance_zones);
    v("diff_elements", o.diff_elements);
    v("pilot_scheme", o.pilot_scheme); v("devices", o.devices); v("in_service", o.in_service);
}
```

The parameter `v` is a *visitor*: an object that is called once for each field, with the key and the member itself. What happens
depends on the visitor. A choice also passes its last allowed value, such as `End::ThirdNeutral`, so that a reader can refuse a number
that is too high. The following figure shows the visitors.

![The list of fields at the top, with arrows to the writer, the reader, the getter and setter, and the describer, and what each one serves.](figures/14-fields.svg "One list, and everything that walks it. A field in the list is stored, read, and visible in Python.")

### The writer

The writer adds one key to an object for each call. The compiler chooses the matching function from the type of the member, so a
number, a list, and a nested record each get their own treatment.

The writer stores every field, also when it has its default. The file gets longer, but it doesn't depend on the defaults of the
program. If the default time dial in the code changes one day, then your stored relays keep the one that you saw. The only exception
is a value that can be absent, such as `accepted`, an identity, or the margin of a pair, which is left out when there is none.

In the following excerpt, look for a test for default values. There is none:

```cpp src/io/study_json.cpp
struct Writer {
    Object out;

    void operator()(const char* key, double& v) { out.emplace_back(key, Value{v}); }
    void operator()(const char* key, Complex& v) { out.emplace_back(key, pair(v.real(), v.imag())); }
    // ...
    template <class E>
    void operator()(const char* key, E& v, E /*last*/) {
        static_assert(std::is_enum_v<E>);
        out.emplace_back(key, Value{static_cast<double>(v)});
    }
    // ...
    template <class T>
    void operator()(const char* key, std::optional<T>& v) {
        if (v) (*this)(key, *v);
    }
    // ...
};
```

### The reader

The reader gets the same calls, and looks up each key. The functions for a number and for a choice show the pattern:

```cpp src/io/study_json.cpp
/// Missing keys keep the struct's default, so files from older versions still open.
struct Reader {
    const Object& in;
    std::string where;
    // ...
    void operator()(const char* key, double& v) {
        if (const auto* f = json::find(in, key)) v = number(*f, key);
    }
    // ...
    template <class E>
    void operator()(const char* key, E& v, E last) {
        const auto* f = json::find(in, key);
        if (!f) return;
        const int i = integer(*f, key);
        if (i < 0 || i > static_cast<int>(last)) fail(key, "has an unknown value");
        v = static_cast<E>(i);
    }
    // ...
};
```

A key that isn't in the file leaves the member alone, and the member already has its default from the C++ structure. That is why most
fields that were added over time need no conversion of old files. The member `where` collects the path to the record, so that a message
can say `relay_groups entry 2, oc_elements entry 1: "time_dial" should be a number`.

> **Caution:** The reader ignores keys that it doesn't know, without a message. If you type `"lenght_miles": 25` by hand, then the
> line keeps the default length, and the misspelled key is gone after the next save. The same happens to keys that you add for your
> own use. Keep such data in the `notes` of a study, a pair, or a relay device, which are stored.

## What happens when you open a file

Opening runs in five steps, and the study that is open stays untouched until all five succeed. The following figure shows them with
the kind of message that each can end in.

![Five boxes in a row: parse, format and version, read fields, convert, and check references, each with an example of its message.](figures/14-opening.svg "The steps of opening a study.")

### The parser

Vail has its own JSON parser and writer, in one file of about 240 lines. It needs no outside library. The parser works by *recursive
descent*: one function for each kind of value, which looks at one character to decide what comes next, and calls the others for what
is inside. The parser is strict: it refuses comments, a comma after the last item, and text after the end. Each of its messages
starts with the line number in the file.

The following function handles any value. The depth limit of 64 matters because each level uses a piece of the program's stack.
Without it, a file with a million opening brackets would end the program instead of giving a message.

```cpp src/io/json.cpp
Value value(int depth) {
    if (depth > kMaxDepth) fail("nested too deeply");
    switch (peek()) {
        case '{': return object(depth);
        case '[': return array(depth);
        case '"': return Value{string()};
        case 't': literal("true"); return Value{true};
        case 'f': literal("false"); return Value{false};
        case 'n': literal("null"); return Value{nullptr};
        default: return number();
    }
}
```

### The checks after reading

A file can be correct JSON and still describe something impossible, such as a line to a bus that doesn't exist. The function
`check_references` looks at every number that names another record before anything else can use it. This excerpt handles lines:

```cpp src/io/study_json.cpp
const auto need = [&net](int bus, const std::string& what, int id) {
    if (!net.bus_index(bus)) {
        throw std::runtime_error(what + " " + std::to_string(id) + " is connected to bus " +
                                 std::to_string(bus) + ", which is not in the file.");
    }
};
// ...
const auto line_ids = unique_ids(net.lines(), "line");
// ...
for (const auto& l : net.lines()) {
    need(l.bus_from, "Line", l.id);
    need(l.bus_to, "Line", l.id);
}
```

The rest of the program can then rely on every reference. The function doesn't judge engineering data, though. A line with no
impedance opens, and the model check (**Study > Check Model**) is the place that reports it.

### Try the reader

The following script makes a small study from text, breaks it in seven ways, and prints what Vail says.

```shell
python docs/guide/examples/ch14_reader.py
```

The output is as follows:

<!-- output: ch14_reader.py -->
```output
Base 100 MVA, bus B 138 kV, line 1 miles, 100 MVA
The key "owner" is still there after saving: False

A bus that does not exist:
  Line 7 is connected to bus 9, which is not in the file.
Text in place of a number:
  lines entry 1: "x1_pu" should be a number
A missing comma:
  Line 2: expected '}'
The same number twice:
  Two entries share bus number 1.
A bus type that does not exist:
  buses entry 1: "type" has an unknown value
Saved by a later version:
  This file was saved by a newer version of Vail.
Another kind of file:
  This is not a Vail study file.

Version 2 relay: line 7, to end, CT 51P 1200:5, 51N 1200:5
```

The first line shows defaults at work: the file gives no base power, voltage, length, or rating. The second shows the fate of an
unknown key. Each message after that says what is wrong and where, so you can find the place in a text editor.

> **Try it:** Copy a study file to a temporary folder, change one `bus_to` to a number that doesn't exist, and open the copy in the
> window. Vail shows the message, and the study that was open is still there.

## Files from earlier versions

The `version` says which parts a file can have. Vail opens versions 1 to 7, and always saves version 7. The following table lists what
each version brought and what Vail converts.

| Version | What a file holds | What Vail does when it opens one |
|---|---|---|
| 1 | Only buses, lines, transformers, and generators, with no negative-sequence data for lines | Copies `r1_pu`, `x1_pu`, and `b1_pu` of each line to the negative sequence, skips the relays, and shows a warning that lists what such files didn't store |
| 2 | Everything in the model, with relays | Reads it, with the conversions that follow |
| 3 | Also power flow and fault cases | Reads it, with the same conversions |
| 4 | Also studies, contingencies, pairs, and coverage | Sets the role of each element in a pilot scheme from its name, as earlier versions of Vail did. Versions 2 and 3 get the same. |
| 5 | Also roles in pilot schemes, breakers of transformers, and what an inverter does at low voltage | Works out an [identity](#identities) for each record. Versions 1 to 4 get the same. |
| 6 | Also identities | Reads it as it is |
| 7 | Also the [history](#history) | Reads it as it is |

Two more conversions don't depend on the version, but on the keys that are there:

- **Ratios of a relay.** Older files keep one `transformers` object with the CT and VT ratios for a whole relay. The reader copies it
  into every element.
- **Place of a relay.** Older files write `branch_id`, `is_transformer`, and `at_from_terminal` instead of `branch` and `end`. The
  reader turns them into a reference and an end.

The second conversion shows how little code this takes:

```cpp src/io/study_json.cpp
/// Older files only know the two ends of lines and two-winding transformers.
void old_place(Ref& branch, End& end) const {
    if (const auto* id = json::find(in, "branch_id")) branch.id = integer(*id, "branch_id");
    if (const auto* transformer = json::find(in, "is_transformer");
        transformer && flag(*transformer, "is_transformer")) branch.kind = Kind::Transformer2W;
    for (const char* key : {"at_from_terminal", "at_from"}) {
        if (const auto* first = json::find(in, key); first && !flag(*first, key)) end = End::Second;
    }
}
```

The last line of the output in the previous section is a version 2 relay after both conversions. It is on line 7, at the second end,
and both elements got the CT of 1200 to 5.

A file can also have the format name `vale-study`, an older spelling, which opens the same way. A file without a `format` opens if it
has `buses`. A file with a version above 7 is refused, because this version can't know what its fields mean.

> **Important:** Opening an old file doesn't change it. Saving does: the file becomes version 7, and an earlier version of Vail can't
> open it any more. Use **File > Save As** if you need both.

## How saving protects your work

The dangerous moment for any file is the save. A program that opens your file for writing empties it first. If the disk is full or the
computer loses power in the next instant, then both the old and the new version are lost.

Vail writes the new text to a second file, and renames it over the old one only when it is complete. Renaming is one step for the file
system, so the name leads to a whole file before and after it. The following figure shows the sequence.

![The study in memory is written to a temporary file, which is then renamed to the study file. A failure deletes the temporary file.](figures/14-saving.svg "Saving. A failure on the way leaves the earlier file as it was.")

The first step is to make all the text, before any file is touched. A value that can't be written therefore stops the save before it
starts. After a successful save, the window marks that point in the undo history, so undoing back to it shows the study as saved again.

### When someone else saved the file {#newer-version}

Vail doesn't keep a file open, so several people can open the same study from a server or a shared folder. Without a check, the last one to
save would win, and the work of the others would be gone without a message. Vail therefore remembers what the file was when you opened it.
Before it replaces the file, it looks whether that is still so.

If someone else saved the file in the meantime, the status bar shows who and when. You can click that message at any time, or go on
working. If you save, Vail writes nothing and asks:

- **Review Changes** puts both versions into one, as [the next section](#review) explains.
- **Save As** keeps your work in another file, so that neither version is lost.
- **Cancel** goes back to your work, which is still unsaved.

If you have no unsaved changes, the message offers **Open Newer Version** instead.

To recognize a version, Vail gives each save a line of its own near the top of the file:

```json six-bus.json
  "version": 7,
  "saved": {"id": "x2v6nd0k3mqa81hfrt5c", "by": "ana", "at": "2026-12-17T08:32:10Z", ...},
```

A compressed file has the same data in front, uncompressed. This way, Vail can tell from the first 4 KB whether a file on a server is newer.

The `id` is random, so no two saves share one. `by` is the user name on the computer, `at` is the time in UTC, and `file` is the name that the file had. The line isn't part of
the study, so it doesn't count as a difference. `save_model()` compares this line, the size, and the time of the file. If all of them are the
same, so is the file. If one differs, then the contents decide, because a sync program can change the time of a file without changing
anything in it:

```cpp src/project/model_file.cpp
if (!thorough && looks_same(before, glance(path))) return std::nullopt;
auto now = read_model(path).state;
if (now.sha256 == before.sha256) return std::nullopt;
return now;
```

`sha256` is a fingerprint of all the bytes. Two people could still save within the same instant, between the check and the rename. While it
saves, Vail therefore puts a hidden file beside the study, whose name starts with `~$`. Another Vail waits until it's gone.

In a script, `study.save()` follows the same rule. It raises a `StudyError` if someone else saved the file since the script opened it.

> **Limitation:** OneDrive and similar programs copy files between computers with a delay. If two people save within that delay, Vail can't
> see the other save. The sync program then keeps one of the two files under another name. Vail looks for such files beside the study every
> five minutes. If one has changes that the study doesn't have, a message in the status bar offers to [bring them in](#bring-in).

### Review the changes of both {#review}

The review compares three versions: yours, the newer one in the file, and the one that you both started from. The third one tells a line
that you deleted from a line that someone else added.

![The main window with the Review panel. One row at the top has two empty check boxes. Below it are the changes by Ana and your own, each with one ticked check box.](images/14-review.png "The **Review** panel. You and Ana both changed the impedance of a line, so you choose one. The rest fits together.")

Each row is one change, and the tick shows whose version goes into the file. The following table shows how the ticks start.

| You | The other person | Result |
|---|---|---|
| Changed it | Didn't | Yours |
| Didn't | Changed it | Theirs |
| Made a change | Made the same one | That change, without a row |
| Changed a value | Changed it differently | You choose |
| Deleted an item | Changed it | You choose |
| Deleted an item | Added something that needs it, such as a relay on a deleted line | You choose: keep both, or delete both |

To finish a review, do the following:

1. Choose a version for each row under **Choose one**.
2. Look through the other rows. To leave out a change, tick the other version.
3. Select a row to find its item on the diagram. Green marks show what will arrive, red ones what will go, and yellow ones what will change.
4. Click **Save Both**.

You can edit the study during the review, and the list follows. Nothing is saved until you click **Save Both**, and **Cancel** leaves your
work as it was. After **Save Both**, you can't undo the steps from before it, because that would take out the changes of the other person.

These rules keep the result a model that works:

- **Values that belong together stay together.** If you change R1 of a line and Ana changes X1, then you choose one of the two sets of
  impedances. Otherwise the line would have data that nobody entered. The ratings, the connection, and the settings of a relay element
  are also sets.
- **An item brings what it needs.** If you keep a relay, its line stays too. Such a row says what it goes with.
- **A number is used once.** If you both added a bus 70, yours gets the next free number, and a message below the list says so. Everything that
  refers to it follows.
- **Places on the diagram are never a question.** If you both moved a bus, theirs counts. To change that, open **Drawing and results**.
- **The model is checked.** If both versions together have a problem that neither has alone, such as two swing buses, Vail shows it before it
  saves.

If the file is saved yet again while you review, **Save Both** loads the newest version into the list and keeps your choices.

> **Caution:** Vail can't know what two changes mean together. If you raise a pickup and Ana adds a line that feeds the same fault, both
> changes fit into the file, but the relays might not coordinate anymore. Run your studies again after you save both.

In the C++ code, `Merge` makes two lists with the comparison from [Compare two versions](#compare): what you changed, and what the other
person changed. It puts them together into one list, and then applies that to the version that you both started from.

### Copies on your computer {#local-copies}

Vail keeps two kinds of copies on your own computer, in the folder `Vail/Vail` of your application data. That is in
`%LOCALAPPDATA%` on Windows, `~/Library/Application Support` on macOS, and `~/.local/share` on Linux. It has two parts:

- **`models`** holds the last 30 studies that you opened or saved, so that a large study on a slow server opens quickly. When you open one
  again, Vail reads only the first 4 KB of the file. If they show the same version as the copy, Vail opens the copy. It then compares
  the whole file in the background, and tells you if it differs after all.
- **`unsaved`** holds your work while it has unsaved changes. Vail writes it within five seconds of a change, and deletes it when you save
  or close the study. If Vail or the computer stops before that, Vail offers your work the next time it starts. It opens as unsaved, so
  the file itself only changes when you save.

Both are only helpers. If a copy is damaged, Vail reads the file itself. You can delete the folder when Vail is closed, but you lose any
work in `unsaved`.

> **Important:** The copies contain whole studies. If your company doesn't allow its models on your computer, then delete the folder
> `models` when you're done.

## The history of a study {#history}

Every save adds a version to the study, and the earlier ones stay in the file. A save without changes adds nothing. To see the versions,
click **File > Version History**.

![The main window with the Version History panel at the bottom. Four versions are listed with the time, the user, a name, and what changed.](images/14-history.png "The **Version History** panel. The first row is the version in the file.")

Vail writes the descriptions itself, from [the comparison](#compare) with the version before. Select a version, and then click one of these:

- **Compare** lists what is different in the open study, and marks it on the diagram.
- **Open** puts the version into the window. You can undo this step. The file only changes when you save, which makes the version the newest
  one. The versions between stay in the list.
- **Export...** writes the version to another file, without the history.
- **Name...** gives the version a name, such as "As sent to the utility". The name gets into the file with the next save. **Only Named** hides
  all other versions.

> **Important:** A file with its history contains everything that was ever saved in it, also what you deleted. To send a study to someone
> outside your company, export it.

### Export a study

**File > Export Study...** writes the saved version to a new file that has no history. The file knows when it was exported, and the title bar
shows that when you open it. Vail doesn't save over such a file, so it stays as you sent it. **Save** asks for another name instead.

To send the results along with the study, [issue it](#issue) instead.

### Bring the changes of a copy back {#bring-in}

To try something without touching the study, use **File > Save As**. The new file has the same history up to that point. When the work is
done, do the following:

1. Open the study that the changes go into.
2. Click **File > Bring In Changes...** and choose the copy.
3. In the **Review** panel, leave out what was only a trial. The panel works as in the [review](#review) of two versions.
4. Click **Bring In**, and look at the result. You can undo it.
5. Save the study.

Vail finds the last version that both files have in common, and takes what changed in the copy since then. This still works if you renamed or
moved a file, or got it by mail. The history shows from which file the changes came. If you go on with the copy and bring it in again, only
what is new since then counts. What you left out isn't offered again.

Here the open study comes first: if both have a new bus 70, then the bus from the copy gets another number.

Two files without a version in common can only be compared. This is the case for an export from before the copy was made, for files that were
made separately, and after someone cleared the history.

### Clear the history {#clear-history}

**Clear History...** in the **Version History** panel removes all earlier versions from the file. Use it if the file has become too large, or if
nobody may see the earlier data. Vail says first how many versions you lose. Nothing changes until you save, and until then you can undo it.

The next save leaves one line in the list, such as *History cleared: 214 versions since 5/3/2026 9:12 AM*, with the user and the time. The line
stays, also when someone clears the history again.

> **Caution:** After the save, nobody can get the versions back from this file. Copies of the file from before still have them.

### How the versions are stored

The study of today stays at the start of the text. The last key, `history`, has one line for each version:

```json six-bus.json
  "history": [
    {"id": "x2v6nd0k3mqa81hfrt5c", "by": "ana", "what": "Bus 4 SUBB changed", ...},
    ...
  ]
```

A version is stored as the difference between its text and the text of the next newer one. To restore it, Vail starts from the study of today
and goes back step by step. When the differences add up to an eighth of the study, Vail stores a whole version, so that the way back
stays short. The `sha256` of each version proves that the restored text is exactly the one that was saved.

In a `.vail` file, the study and the history are compressed separately, each with a checksum. If a part of the history is damaged, the study of
today still opens, and the panel says how many versions are lost. If the study itself is damaged, Vail doesn't open the file, because the numbers in it
could be wrong.

The history adds little: [Compressed or plain](#compressed) has the numbers for 1,000 saves.

> **Limitation:** The history is a record, not proof. Anyone can change a file, and the name is the user name on the computer.

## Issue a study {#issue}

An export is only a model. The results that you see after opening it come from the version of Vail that you use at that time. An **issued
study** also holds its results, so it shows years later what you sent out. It can also tell whether the study still holds in a newer model.

To issue a study, do the following:

1. Save the study.
2. Click **File > Issue Study...** Vail solves every power flow study, every coordination study, and every other pair that has cases. If something isn't
   ready, such as a pair without worst cases or a result that nobody accepted, Vail lists it. You can cancel, or issue the study anyway.
3. Choose a name. Vail suggests one with the date.

The file then holds the model, the results, the search settings, the version of Vail, your user name, and the time. Vail never writes over an
issued study. To correct one, change the study that it came from, and issue that under another name. Both files remain.

> **Limitation:** Only studies, coordination pairs, and the reach of relays have stored results. Single power flow and fault cases outside a study
> don't.

### Open an issued study

The **Issued Results** panel opens with the file. The column **As Issued** has the stored results. In the background, Vail solves the study again
and says below the list whether the results are the same. If a later version of Vail gets something else, then the column beside it shows that,
and the panel names both versions.

**Save Report...** writes the results as a PDF. Results in bold need a look.

If someone changed the model or the results in the file after it was issued, the panel says so. If the results are damaged, the study still opens.

### Check it against a newer model {#check-issued}

A setting can be right on the day when you issue it, and wrong two years later, because a source became stronger or a line was added. To check,
do the following:

1. Open the issued study.
2. In the **Issued Results** panel, click **Check Against a Model...** and choose the model of today.
3. Read the column that has the name of the model. **Only Differences** hides all results that are still the same.
4. Click **Search Again**.

![The main window with the Issued Results panel at the bottom. For each pair of relays it lists the checks with the issued result, the result in north.vail, and the conditions.](images/14-issued.png "An issued study beside the model of today. Seven results of the first pair are different.")

Steps 3 and 4 answer two questions:

| What Vail does | What it tells |
|---|---|
| It solves the issued cases in the other model | Whether the conditions that were the worst ones then still come out well |
| **Search Again** looks for the worst cases in the other model | Whether another outage is the worst one now |

> **Important:** The first answer alone can look better than it is. A fault that was the worst one can become harmless because another outage
> took its place. The panel says which of the two was done.

The equipment and the relay settings are those of the newer model. The cases, the required margins, and the search settings are those of the
issued study. Vail recognizes equipment by its [identity](#identities), so new numbers and names don't matter. If something is no longer in the
model, the panel names it. A pair that the issued study didn't have is listed as new.

**Show Differences** lists what changed in the model itself.

### How the results are stored

An issued file has the key `issued` where other files have `history`. It holds who issued the study, when, with which version of Vail, and the results.
The `sha256` covers the study and the results together. That is how Vail notices a later change.

> **Limitation:** This finds mistakes, and not fraud. Someone who changes a file on purpose can also write a new fingerprint.

## The same text inside the program

The study text does more than fill files. The program uses it wherever a study or a part of it has to leave its place in memory:

- **Copy and paste.** The clipboard holds the copied equipment as a small study, so you can paste from one window into another.
- **Scripts.** The window sends the study to the Python process as text, and gets the changed study back as text. The text passes the
  same checks as a file. [Python](16-python.md) describes the exchange.
- **Comparison.** The window compares the text before and after a dialog to find out whether you changed anything.
- **Fingerprints.** The test for outdated worst cases uses it, as described earlier in this chapter. It leaves out the
  identities, so that searches from before version 6 still count.

Because all of these use the one list of fields, a field that is stored in a file also survives copy and paste and a trip through a
script.

## Exchange formats

The core library can exchange data with other programs. These formats hold much less than the native one.

> **Limitation:** The window and the `vail` package have no command to import or export these formats. Use the C++ functions in
> `model_io.hpp`. The C interface and the Python package `pyvail` offer the PSS/E import and the equipment text. The tests read these
> files with Vail itself and with examples written by hand, not with the programs that the formats come from.

The following table compares what each one carries.

| Format | Direction | Keeps | Loses |
|---|---|---|---|
| PSS/E raw data | Both | Buses, loads, shunts, generators, lines, and transformers, with ratings, taps, and status | Inverters, grounding banks, relays, and cases |
| PSS/E sequence data | Both | Sequence impedances of generators, lines, and two-winding transformers, and mutual couplings | Buried deltas, and the windings of three-winding transformers |
| Equipment text | Both | Buses, lines, mutuals, two-winding transformers, machines, and the name and place of relays | Everything else, such as loads, taps, and relay settings |
| COMTRADE | Export | Voltages and currents at one end of a line or transformer during a fault, as samples | It is a recording, not a model |

> **Note:** Vail can't read or write the files of ASPEN OneLiner.

### PSS/E raw and sequence data

The raw data file (`.raw`) has what a power flow needs. The sequence data file (`.seq`) adds what ground faults need. Vail reads the
versions 29 to 35 and writes version 33. The following script imports both through the C interface and prints what Vail couldn't take
over:

```python
from pyvail import VailSession

study = VailSession()
if study.import_psse_raw("area.raw", "area.seq"):
    study.save_json("area.json")
print("\n".join(study.import_messages))
```

If a file has text where a number belongs, or names a bus that doesn't exist, the import fails and the message names the line. The
study then stays as it was. If it works, read the messages before you use the study. Each one names something that changed on the way,
and how often.

#### Units

PSS/E lets each transformer choose the units of its record. Vail converts them all to per unit on the base power of the system. A
machine impedance, or the impedance of a transformer on its own base, changes with the ratio of the powers:

$$ Z = Z_\text{own} \, \frac{S_\text{base}}{S_\text{own}} \tag{6} $$

For a machine of 50 MVA with a reactance of 0.2 per unit, on a system base of 100 MVA, that gives $0.2 \times 100 / 50 = 0.4$ per unit.

The following table lists the choices for a transformer.

| Code in the file | Value | Meaning |
|---|---|---|
| `CW`, for ratios | 1, 2, 3 | Per unit of the bus voltage, kilovolts, or per unit of the winding's nominal voltage |
| `CZ`, for impedances | 1, 2, 3 | Per unit on the system base, per unit on the winding base, or load loss in watts with the size of the impedance |
| `CM`, for magnetizing | 1, 2 | Per unit on the system base, or no-load loss in watts with the exciting current |

#### What changes in an import

The following table lists the differences between the two models that matter most.

| In PSS/E | In Vail after the import |
|---|---|
| A switched shunt | A fixed shunt with its present Mvar |
| A generator that holds the voltage of another bus | It holds that of its own bus |
| A transformer that controls a flow of MW or Mvar | Its angle and tap stay where they are |
| Constant power, current, and impedance in one load | Up to three loads, one for each part |
| A shunt at the end of a line | A shunt at the bus, which stays when the line goes out |
| Direct current lines, FACTS devices, induction machines, and switches between buses | Left out |

#### Zero sequence

Raw data has no zero-sequence impedances. Without a sequence file, Vail uses a rule of thumb for lines: three times the
positive-sequence impedance. [Symmetrical components](05-symmetrical-components.md) explains where the factor comes from. All windings
of two-winding transformers count as grounded wye, which is wrong for most of them.

> **Caution:** Don't use ground faults from a study without sequence data. One message of the import says so, too.

With a sequence file, Vail takes the zero-sequence impedances and the winding connections from it. A delta winding turns the voltage by
30 degrees. If the raw file has those 30 degrees in the angle of the transformer, Vail moves them into the connection, because the power
flow in Vail leaves them out. The voltages at the buses behind the transformer turn with it.

> **Limitation:** The layout of the transformer records in sequence data wasn't checked against a PSS/E manual. Compare the winding
> connections and zero-sequence impedances of a few transformers after each import. The neutral impedances of generators and transformers
> in the file are left out, and so are three-winding records. Messages tell you if that concerns your file.

### Equipment text

The equipment text is a plain list for reading and for small conversions. The layout is Vail's own. This is part of the export of the
sample:

```text
VAIL EQUIPMENT TEXT 1
SYSTEM, 100, 60

[LINE DATA]
1, 2, 3, '1', 'LINE_2_3_CKT1', 0.012, 0.08, 0.02, 0.036, 0.24, 0.012, 25
...
[END LINE DATA]

[RELAY GROUP DATA]
1, 'RG1_SUBA_L1', LINE, 1, 1
2, 'RG2_SUBB_L1', LINE, 1, 2
[END RELAY GROUP DATA]
```

The last number of a relay is its end of the line or transformer. The file doesn't hold relay settings, so a study file is the better
choice for everything except reading.

### COMTRADE waveforms

COMTRADE, the common format for transient data exchange, holds recordings of relays and fault recorders. Vail doesn't record anything.
It makes a recording from a solved fault, so that you can look at the fault in a viewer for such files or play it into a relay test set.
You choose the fault, and the end of a line or transformer where the recorder would be:

```cpp include/vail/io/model_io.hpp
[[nodiscard]] static std::pair<std::string, std::string> generate_comtrade_strings(
    const NetworkModel& net,
    const shortcircuit::FaultSpec& fault,
    const shortcircuit::ShortCircuitOptions& solver_options,
    Ref branch,
    End end,
    const WaveformOptions& opts = WaveformOptions{});
```

The function solves the network twice: with the fault, and with a fault impedance so large that nothing flows through it. The second
solution is the state before the fault. With a power flow profile, it holds the load current.

The current in an inductance can't jump. At the moment of the fault, the steady current of the fault and the current before it differ,
and a direct current fills the gap and then decays:

$$ i(t) = i_\text{f}(t) + \left[ i_\text{pre}(0) - i_\text{f}(0) \right] e^{-t/\tau} \tag{7} $$

Here $i_\text{f}(t)$ and $i_\text{pre}(t)$ are the steady sine waves during and before the fault. The time constant comes from the
X/R ratio at the fault:

$$ \tau = \frac{X/R}{\omega} \tag{8} $$

Set $t = 0$ in equation (14.7): the fault current cancels, and what remains is the current before the fault. With an $X/R$ ratio of 10 at
60 Hz, the time constant is $10 / 377 = 0.0265$ s, so the direct current falls to 37% in 1.6 cycles.

By default, the recording has 50 ms before the fault, 150 ms of fault, and 50 ms after it, at 4,800 samples a second. That makes
$0.25 \times 4800 = 1200$ samples of three voltages in kilovolts, three currents in amperes, and one digital channel named `FAULT`.
The fault starts when the voltage of phase A rises through zero. At that angle, the direct current in phase A is close to its largest.

> **Limitation:** All currents use the time constant of the fault, also in branches with another X/R ratio. After the fault, the
> currents are zero and the voltages are those from before it, as if the breaker at this end opened at once and the rest of the network
> recovered.

## Where to find it in the code

The following table lists the files behind this chapter.

| File | What it holds |
|---|---|
| `src/io/study_fields.hpp` | The list of fields of every stored type |
| `src/io/study_json.cpp` | Writer, reader, conversions, and reference checks |
| `src/io/gzip.cpp`, `include/vail/io/gzip.hpp` | Compression in the gzip format |
| `src/app/file_type.cpp` | On Windows, opens `.vail` files with Vail |
| `src/io/json.cpp`, `include/vail/io/json.hpp` | The JSON parser and the text writer |
| `include/vail/io/model_io.hpp` | The functions that the rest of the program calls |
| `src/io/psse.cpp` | PSS/E raw and sequence data |
| `src/io/model_io.cpp` | Equipment text and COMTRADE |
| `include/vail/core/identity.hpp`, `src/edit/records.cpp` | Identities, and the list of every reference from one record to another |
| `src/project/model_file.cpp` | Saving, the check for newer versions, and the copies of studies |
| `src/app/local_copies.cpp` | Unsaved work, and the look at the file while you work |
| `src/project/compare.cpp` | The comparison of two versions |
| `src/project/field_names.cpp` | What each field is called in that list, and its unit |
| `src/app/compare_panel.cpp` | The **Changes** panel |
| `src/project/merge.cpp` | Bringing the changes of two people together |
| `src/app/review_panel.cpp` | The **Review** panel |
| `src/project/history.cpp`, `src/project/delta.cpp` | The versions in a file, and the differences between texts |
| `src/app/history_panel.cpp` | The **Version History** panel |
| `src/project/issued.cpp` | Issued studies: their results in a file, and the check in another model |
| `src/app/issued_panel.cpp` | The **Issued Results** panel and its report |
| `src/study/search_common.cpp` | The fingerprint of the network and the relays |
| `src/app/document.cpp` | Opening and saving in the window, and the undo history |
| `tests/test_study_file.cpp` | Round trips, old versions, and damaged files |
| `tests/test_gzip.cpp` | Compressed files, 3,000 random damages to their bytes, and 600 to whole studies |
| `tests/test_model_file.cpp` | Newer versions, copies, and four programs that save one file at once |
| `tests/test_compare.cpp` | Identities, and 300 random pairs of studies that are compared and then made equal |
| `tests/test_merge.cpp` | Each row of the table of results, and 600 random rounds of edits on two sides |
| `tests/test_history.cpp` | Every version after 150 random saves, damage at random places, and copies that find their common version |
| `tests/test_issued.cpp` | Issued files, later changes to them, and checks against models with other numbers, missing equipment, and 40 random sets of edits |
| `tests/test_exchange.cpp` | PSS/E data by hand and in round trips, equipment text, and waveforms |

## What to remember

- A study is one `.vail` file. It holds compressed JSON text with one record in each line, and a `.json` file holds the same text as it is.
- Records name each other by number, or by kind and number.
- An identity stays with an item through every version, so Vail can list what differs between two of them.
- One list of fields drives the file, copy and paste, and Python, so a field can't be stored in one and missing in another.
- Every field is written, also when it has its default. A missing key takes the default, and an unknown key is lost at the next save.
- A file opens completely or not at all. Every reference is checked before the study replaces the one that is open.
- A save writes a second file and renames it, so the earlier version survives a failure.
- A save never replaces a version that you haven't seen. If someone else saved the file, you review the changes of both.
- Unsaved work is kept on your computer, so it survives a crash.
- Every save stays in the file as a version. Export a study to send it out without them.
- An issued study holds its results too. Check it against the model of today, and search again for the worst cases.
- The exchange formats are partial. Read the messages of an import before you rely on it.

The next chapter, [The desktop app](15-desktop-app.md), shows how the window is built around this study.
