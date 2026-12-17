# Study files and exchange formats

A study is one text file. It holds the network, the one-line diagram, the relays, the cases, and the coordination work, and you can
read all of it in a text editor. This chapter explains each part of the file, how Vail reads and writes it, what protects your work
while it does, and what the other file formats in the program keep and lose.

> **In this chapter:** You learn how to do the following:
>
> - Read a study file, and follow a line to its buses and its relays.
> - Explain how one list of fields serves the file, the window, and Python.
> - Predict what Vail does with a key that is missing, misspelled, or wrong.
> - Say what happens to a file from an earlier version.
> - Choose a format for an exchange with another program, and know what gets lost.

## What a study file is

A study file uses JavaScript Object Notation (JSON), a text format with only six kinds of value: an object in braces, a list in
brackets, text in quotation marks, a number, `true` or `false`, and `null`. An *object* is a set of keys with a value each. The
following sample is the start of the file for the 6-bus study. Long records are shortened with `...`, which a real file doesn't have.

```json six-bus.json
{
  "format": "vail-study",
  "version": 5,
  "base_mva": 100,
  "frequency_hz": 60,
  "substations": [
    {"id": 1, "name": "VAIL_GEN_STA", "latitude": 37.55, "longitude": -122.3},
    ...
  ],
  "buses": [
    {"id": 1, "name": "GEN1_13.8", "base_kv": 13.8, "type": 2, "area": 1, "zone": 1, ...},
    {"id": 2, "name": "SUBA_138", "base_kv": 138, "type": 0, "area": 1, "zone": 1, ...},
```

Each record is one line of text. That choice matters when you keep studies under version control: a change of one time dial shows up
as one changed line, not as a wall of differences.

### Why text

A binary file is smaller and faster to read, but only the program that wrote it can open it. A text file gives you four things that a
study needs over its long life:

- You can read it in 20 years without Vail.
- You can compare two versions with any comparison tool.
- You can check what a script or another program wrote.
- You can repair a damaged file by hand.

The cost is size, and it is small. The 6-bus study takes about 26,600 characters, and most of them are the settings of four relays.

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

> **Key idea:** Opening a study and saving it again gives the same text, character for character. A difference between two files
> that Vail saved is always a difference between two studies.

## The parts of a file

The file starts with four single values, and then has one list for each kind of record. Vail always writes the parts in the order of
the following table, and it accepts them in any order.

| Part | Holds | How others name a record |
|---|---|---|
| `format`, `version` | `"vail-study"` and 5 | |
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

### What a file does not hold

The following things are not in a study file:

- **Results.** Voltages and currents of a power flow, fault currents, and relay times are calculated again when you ask for them. Only
  accepted numbers are stored. The voltage in a bus record is the one that a power flow starts from.
- **The undo history.** It ends when you open another study or close the window.
- **The window.** The places of panels, the theme, and the list of recent files belong to your computer, not to the study.
- **Scripts and their plots.** A script is a `.py` file of its own.

## Follow a line through the file

This section is a tutorial. You open a study in a text editor, follow line 1 to its bus and its relay, and work out two settings by
hand. Any text editor works, including Notepad.

### Worked example: from a line to its relay settings

**Step 1: make a file.** In Vail, click **File > Open Sample > 6-Bus Protection System**. Then press <kbd>Ctrl</kbd>+<kbd>S</kbd>, and
save the study in a temporary folder. Open the file in the text editor, and turn off line wrapping.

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

```powershell
python docs/guide/examples/ch14_follow_line.py
```

The output is as follows:

<!-- output: ch14_follow_line.py -->
```output
27,513 characters, 63 lines, version 5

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

## One list of fields for everything

A program that stores more than 40 types of records needs code that writes each field, code that reads each field, and code that shows
each field to Python. If these were written separately, then sooner or later somebody would add a field to one and forget another.
The setting would then disappear at the next save, without a message.

Vail lists the fields of each type once. The list is a C++ function template named `fields`. This is the one for a relay:

```cpp src/io/study_fields.hpp
template <class V> void fields(V& v, protection::RelayGroup& o) {
    v("id", o.id); v("name", o.name); v("branch", o.branch); v("end", o.end, End::ThirdNeutral);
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
is a value that can be absent, such as `accepted` or the margin of a pair, which is left out when there is none.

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

```powershell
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

The `version` says which parts a file can have. Vail opens versions 1 to 5, and always saves version 5. The following table lists what
each version brought and what Vail converts.

| Version | What a file holds | What Vail does when it opens one |
|---|---|---|
| 1 | Only buses, lines, transformers, and generators, with no negative-sequence data for lines | Copies `r1_pu`, `x1_pu`, and `b1_pu` of each line to the negative sequence, skips the relays, and shows a warning that lists what such files didn't store |
| 2 | Everything in the model, with relays | Reads it, with the conversions that follow |
| 3 | Also power flow and fault cases | Reads it, with the same conversions |
| 4 | Also studies, contingencies, pairs, and coverage | Sets the role of each element in a pilot scheme from its name, as earlier versions of Vail did. Versions 2 and 3 get the same. |
| 5 | Also roles in pilot schemes, breakers of transformers, and what an inverter does at low voltage | Reads it as it is |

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
has `buses`. A file with a version above 5 is refused, because this version can't know what its fields mean.

> **Important:** Opening an old file doesn't change it. Saving does: the file becomes version 5, and an earlier version of Vail can't
> open it any more. Use **File > Save As** if you need both.

## How saving protects your work

The dangerous moment for any file is the save. A program that opens your file for writing empties it first. If the disk is full or the
computer loses power in the next instant, then both the old and the new version are lost.

Vail writes the new text to a second file, and renames it over the old one only when it is complete. Renaming is one step for the file
system, so the name leads to a whole file before and after it. The following figure shows the sequence.

![The study in memory is written to a temporary file, which is then renamed to the study file. A failure deletes the temporary file.](figures/14-saving.svg "Saving. A failure on the way leaves the earlier file as it was.")

The code of the core library, which Python and the C interface use, is as follows:

```cpp src/io/study_json.cpp
// Write beside the target and swap, so a failed save never destroys the previous file.
const std::string text = to_json_string(net, relays, cases);
const auto target = utf8_path(filepath);
auto temp = target;
temp += ".tmp";
std::error_code ec;
{
    std::ofstream ofs(temp, std::ios::binary | std::ios::trunc);
    ofs << text;
    ofs.close();
    if (!ofs) {
        std::filesystem::remove(temp, ec);
        return false;
    }
}
std::filesystem::rename(temp, target, ec);
```

The first line matters as much as the rename: all the text exists before any file is touched. A value that can't be written therefore
stops the save before it starts. The window does the same with `QSaveFile` from the Qt library. After a successful save, it marks
that point in the undo history, so undoing back to it shows the study as saved again.

> **Limitation:** Vail has no automatic saving and keeps no backup copies. The protection covers a failed save, not a save that you
> regret. For a history of versions, keep study files in a version control system such as Git, which suits text with one record in a
> line.

## The same text inside the program

The study text does more than fill files. The program uses it wherever a study or a part of it has to leave its place in memory:

- **Copy and paste.** The clipboard holds the copied equipment as a small study, so you can paste from one window into another.
- **Scripts.** The window sends the study to the Python process as text, and gets the changed study back as text. The text passes the
  same checks as a file. [Python](16-python.md) describes the exchange.
- **Comparison.** The window compares the text before and after a dialog to find out whether you changed anything.
- **Fingerprints.** The test for outdated worst cases uses it, as described earlier in this chapter.

Because all of these use the one list of fields, a field that is stored in a file also survives copy and paste and a trip through a
script.

## Exchange formats

The core library has code for four formats of other programs. They are much smaller than the native format.

> **Limitation:** The window has no command to import or export these formats. From outside C++, you can reach only the export to DXT
> text and the import of PSS/E raw data, through the C interface and the Python package `pyvail`. The tests read these formats back
> only with Vail itself, not with the programs that they are named after. Treat each as a starting point for a conversion, not as a
> finished one.

The following table compares what each one carries.

| Format | Direction | Keeps | Loses |
|---|---|---|---|
| DXT text | Both | Buses, lines, mutuals, two-winding transformers, machines, and the name and place of relays | Loads, shunts, inverters, three-winding transformers, grounding banks, taps, ratings, relay settings, cases, and the diagram |
| PSS/E raw data | Both | Buses, loads, generators, and lines | Transformers, shunts, inverters, mutuals, relays, and all sequence data |
| PSS/E sequence data | Export | Sequence impedances of generators, and zero-sequence data of lines | Everything else |
| COMTRADE | Export | Voltages and currents at one end of one branch during a fault, as samples | It is a recording, not a model |

### DXT text

The DXT text has sections with headings in the style of the ASPEN OneLiner text format. The columns are Vail's own. This is part of
the export of the sample:

```text
$ASPEN_ONELINER_DXT_V15
SYSTEM, MVA=100.00000, FREQ=60.00000

[LINE DATA]
1, 2, 3, '1', 'LINE_2_3_CKT1', 0.01200, 0.08000, 0.02000, 0.03600, 0.24000, 0.01200, 25.00000
...
[END LINE DATA]

[RELAY GROUP DATA]
1, 'RG1_SUBA_L1', 1, 1, 800.00000, 138.00000
2, 'RG2_SUBB_L1', 1, 0, 800.00000, 138.00000
```

Every number has five decimals. Compare that with equation (14.1). The largest rounding error is half of the last digit:

$$ |\Delta x| \le 0.000005\ \text{pu} \tag{6} $$

For the line of 0.08 per unit, that is at most 0.006% and harmless. A short bus tie of 0.000424 per unit becomes 0.00042, an error of
0.9%. The smaller the impedance, the larger the share that goes missing, and anything below 0.000005 per unit becomes zero.

> **Caution:** The reader of this format skips the `SYSTEM` line and always uses 100 MVA and 60 Hz. If your study has another base,
> then every impedance comes back on the wrong one. The reader also drops the relay ratios that the writer stored, treats every relay
> as a relay of a line, and can't read a name with a comma in it.

### PSS/E raw and sequence data

The raw data export writes version number 33 in the header and the section endings of that format. The columns are a shortened set, so
check each section before you open the file elsewhere. Transformers are not written, so the two sides of each transformer come apart.

The reader looks for the texts `END OF BUS DATA`, `END OF LOAD DATA`, and so on to know where it is. Raw data holds no zero-sequence
impedances, which fault calculations need, so the reader assumes a rule of thumb:

```cpp src/io/model_io.cpp
l.r1_pu = std::stod(toks[3]);
l.x1_pu = std::stod(toks[4]);
l.b1_pu = std::stod(toks[5]);
l.r2_pu = l.r1_pu; l.x2_pu = l.x1_pu; l.b2_pu = l.b1_pu;
l.r0_pu = 3.0 * l.r1_pu; l.x0_pu = 3.0 * l.x1_pu;
```

Three times the positive-sequence impedance is a common guess for an overhead line.
[Symmetrical components](05-symmetrical-components.md) explains where the factor comes from. The guess is good enough for a first look
at ground faults, and not for relay settings.

If you pass a sequence data file, the import takes the zero-sequence impedances of the lines from it.

> **Caution:** The import ignores the ratings of the lines, the machine base, and the machine impedances in the sequence data file. After an
> import, enter the generator reactances before you trust any fault current. A file with text where a number belongs isn't imported, and the
> study stays as it was.

### COMTRADE waveforms

COMTRADE, the common format for transient data exchange, holds recordings of relays and fault recorders. Vail doesn't record anything.
It makes a recording from a solved fault, so that you can look at the fault in a viewer for such files. The solved phasors give the
steady part. The formula for each phase current adds the decaying direct current that a real fault has:

$$ i(t) = \sqrt{2}\, I \left[ \sin(\omega t + \theta + \varphi) - \sin(\theta + \varphi)\, e^{-t/\tau} \right] \tag{7} $$

Here $I$ and $\theta$ are the magnitude and angle of the solved current, $\varphi$ is the angle of the voltage wave at the instant of
the fault, and $\tau$ is the time constant of the circuit:

$$ \tau = \max\left(0.015\ \text{s},\ \frac{X/R}{\omega}\right) \tag{8} $$

Set $t = 0$ in equation (14.7): the two sines cancel, and the current starts at zero, as it has to in a circuit with inductance. With
an $X/R$ ratio of 10 at 60 Hz, the time constant is $10 / 377 = 0.0265$ s, so the offset falls to 37% in 1.6 cycles.

By default, the recording has 50 ms before the fault, 150 ms of fault, and 50 ms after it, at 4,800 samples a second. That makes
$0.25 \times 4800 = 1200$ samples of three voltages in kilovolts, three currents in amperes, and one digital channel named
`FAULT_TRIP`.

> **Limitation:** The current before the fault is zero, also when the fault was solved from a power flow. The voltage before and after
> the fault is a balanced 1.0 per unit. The function records lines, not transformers. The date in the file is fixed.

## Where to find it in the code

The following table lists the files behind this chapter.

| File | What it holds |
|---|---|
| `src/io/study_fields.hpp` | The list of fields of every stored type |
| `src/io/study_json.cpp` | Writer, reader, conversions, reference checks, and saving |
| `src/io/json.cpp`, `include/vail/io/json.hpp` | The JSON parser and the text writer |
| `include/vail/io/model_io.hpp` | The functions that the rest of the program calls |
| `src/io/model_io.cpp` | DXT text, PSS/E raw and sequence data, and COMTRADE |
| `src/study/search_common.cpp` | The fingerprint of the network and the relays |
| `src/app/document.cpp` | Opening and saving in the window, and the undo history |
| `tests/test_study_file.cpp` | Round trips, old versions, and damaged files |

## What to remember

- A study is one JSON file with one record in each line. Records name each other by number, or by kind and number.
- One list of fields drives the file, copy and paste, and Python, so a field can't be stored in one and missing in another.
- Every field is written, also when it has its default. A missing key takes the default, and an unknown key is lost at the next save.
- A file opens completely or not at all. Every reference is checked before the study replaces the one that is open.
- A save writes a second file and renames it, so the earlier version survives a failure.
- The exchange formats are partial. Check what they lose before you rely on them.

The next chapter, [The desktop app](15-desktop-app.md), shows how the window is built around this study.
