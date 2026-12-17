"""Tests for the vail Python module. Run by ctest, or with the built package on PYTHONPATH."""

import importlib.util
import base64
import gzip
import json
import math
import subprocess
import sys
import os
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from xml.etree import ElementTree

import vail
from vail import _core

TOOLS = Path(__file__).parents[1] / "tools"


def synchronous_six_bus():
    """The sample as the C++ fault tests use it: no inverter and no capacitor."""
    study = vail.sample("6-bus")
    for item in [*study.inverters, *study.shunts]:
        item.remove()
    return study


def radial(**line):
    """A source bus and a load bus joined by one line, at 138 kV on 100 MVA."""
    study = vail.new()
    source = study.buses.add(138.0, name="SOURCE")
    end = study.buses.add(138.0, name="END")
    study.generators.add(source, xd_sub_pu=0.1, x2_pu=0.1, x0_pu=0.1)
    study.lines.add(source, end, name="TIE", **{"x1_pu": 0.2, "x0_pu": 0.5, **line})
    return study


class Model(unittest.TestCase):
    def test_bolted_fault_next_to_a_relay(self):
        study = vail.sample("6-bus")
        for bus in study.buses:
            self.assertTrue(study.fault(bus, "3LG").inverters_settled)
        fault = study.fault(2, "3LG")
        self.assertNotIn("Z1P", [e.element for e in fault.relays[1].elements if e.time_sec is not None])

    def test_lookup(self):
        study = vail.sample("6-bus")
        bus = study.buses[3]
        self.assertEqual(study.buses[bus.name], bus)
        self.assertEqual(study.buses.find(bus.name.lower()[:-1]), [bus])
        self.assertEqual(study.buses.find("*" + bus.name[-3:].lower()).count(bus), 1)
        self.assertIn(3, study.buses)
        self.assertNotIn(99, study.buses)
        self.assertIsNone(study.buses.get("nowhere"))
        with self.assertRaisesRegex(vail.StudyError, "Did you mean"):
            study.buses[bus.name + "x"]
        self.assertEqual(study.buses.where(base_kv=bus.base_kv), [b for b in study.buses if b.base_kv == bus.base_kv])
        bus = study.lines[1].bus_from
        line = study.lines.where(bus_from=bus)[0]
        self.assertEqual(line.bus_from, bus)
        self.assertIn(line, bus.lines)
        self.assertIn(line.bus_to, bus.neighbors)
        self.assertEqual(study.lines.values("bus_from"), [l.bus_from for l in study.lines])

    def test_every_property_reads_and_writes_back(self):
        for name in ("6-bus", "14-bus"):
            study = vail.sample(name)
            before = study._core.to_text()
            count = 0
            for items in study._collections.values():
                for item in items:
                    for field, value in item.values().items():
                        setattr(item, field, value)
                        count += 1
            for relay in study.relays:
                for part in [relay.pilot, *relay.overcurrent, *relay.zones, *relay.differential]:
                    for field, value in part.values().items():
                        setattr(part, field, value)
                        count += 1
            self.assertGreater(count, 300)
            self.assertEqual(study._core.to_text(), before)

    def test_add_every_kind(self):
        study = vail.new()
        a, b, c = (study.buses.add(kv) for kv in (138.0, 69.0, 13.8))
        d = study.buses.add(138.0)
        place = study.substations.add(name="NORTH")
        a.substation = place
        one, two = study.lines.add(a, d, x1_pu=0.1, r1_pu=0.01), study.lines.add(a, d)
        study.transformers.add(a, b, conn_primary="delta-lagging", controlled_bus=b)
        study.transformers3.add(a, b, c, z1_p_pu=0.01 + 0.1j)
        study.generators.add(b)
        study.inverters.add(c)
        study.loads.add(d, p_mw=10)
        study.shunts.add(d, b_mvar=5)
        study.mutuals.add(one, two, xm0_pu=0.02)
        self.assertEqual([a.type, b.type, c.type, d.type], ["Slack", "PV", "PV", "PQ"])
        self.assertEqual((one.x2_pu, one.r2_pu, one.ckt, two.ckt, two.x1_pu), (0.1, 0.01, "1", "2", 0.0))
        self.assertEqual(study.transformers[1].controlled_bus, b)
        self.assertEqual(len(d.equipment), 4)
        self.assertEqual(vail.from_text(study._core.to_text())._core.to_text(), study._core.to_text())
        place.remove()
        self.assertIsNone(a.substation)
        a.remove()
        self.assertEqual([len(x) for x in (study.lines, study.mutuals, study.transformers, study.transformers3)], [0, 0, 0, 0])

    def test_bad_values_are_refused_and_change_nothing(self):
        study = vail.sample("6-bus")
        before = study._core.to_text()
        line, other = study.lines[1], vail.sample("6-bus")
        bad = [
            lambda: setattr(line, "x1_pu", float("nan")),
            lambda: setattr(line, "x1_pu", "0.1"),
            lambda: setattr(line, "in_service", 1),
            lambda: setattr(line, "bus_to", line.bus_from),
            lambda: setattr(line, "bus_to", 99),
            lambda: setattr(line, "bus_to", other.buses[1]),
            lambda: setattr(line, "bus_to", study.loads[1]),
            lambda: setattr(study.buses[1], "type", "swing"),
            lambda: setattr(study.buses[1], "base_kv", 0.0),
            lambda: setattr(line, "graphic", {"nothing": 1}),
            lambda: study.lines.add(1, 99),
            lambda: study.loads.add(1, id=study.loads.values("id")[0]),
            lambda: study.buses[1].renumber(2),
            lambda: line.update(x1_pu=0.5, r1_pu="x"),
            lambda: setattr(study, "base_mva", 0.0),
        ]
        for i, change in enumerate(bad):
            with self.subTest(i), self.assertRaises(vail.StudyError):
                change()
        with self.assertRaisesRegex(AttributeError, "Did you mean 'x1_pu'"):
            line.x1 = 0.5
        self.assertEqual(study._core.to_text(), before)

    def test_edit_is_all_or_nothing(self):
        study = vail.sample("6-bus")
        before = study._core.to_text()
        with self.assertRaises(ZeroDivisionError), study.edit("Fails"):
            study.buses[3].remove()
            self.assertNotIn(3, study.buses)
            1 / 0
        self.assertEqual(study._core.to_text(), before)
        self.assertIn(3, study.buses)
        trial = study.copy()
        trial.lines[1].remove()
        self.assertIn(1, study.lines)

    def test_negative_sequence_follows_positive(self):
        study = radial()
        line = study.lines["TIE"]
        line.x1_pu = 0.3
        self.assertEqual(line.x2_pu, 0.3)
        line.x2_pu = 0.25
        line.x1_pu = 0.4
        self.assertEqual(line.x2_pu, 0.25)

    def test_renumber_and_base(self):
        study = synchronous_six_bus()
        amps = study.fault(3).amps
        bus = study.buses[3]
        bus.renumber(300)
        study.base_mva = 250.0
        self.assertEqual(bus.id, 300)
        self.assertNotIn(3, study.buses)
        self.assertAlmostEqual(study.fault(bus).amps, amps, 6)

    def test_files(self):
        study = vail.sample("14-bus")
        study.buses[1].name = "Zürich №1"
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "Übung.vail"
            study.save(path)
            again = vail.open(path)
            self.assertEqual(again._core.to_text(), study._core.to_text())
            self.assertEqual(json.loads(gzip.decompress(path.read_bytes()))["buses"][0]["name"], "Zürich №1")
            again.save()
            with self.assertRaises(vail.StudyError):
                vail.open(Path(folder) / "missing.vail")

    def test_save_never_overwrites_what_others_saved(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "north.vail"
            vail.sample().save(path)
            mine, theirs = vail.open(path), vail.open(path)
            theirs.loads[1].p_mw = 11
            theirs.save()
            theirs.loads[1].p_mw = 12
            theirs.save()
            mine.loads[1].p_mw = 13
            for study in (mine, mine.copy()):
                with self.assertRaisesRegex(vail.StudyError, "after you opened it"):
                    study.save(path)
            self.assertEqual(vail.open(path).loads[1].p_mw, 12)
            mine.save(Path(folder) / "mine.vail")
            mine.save()
            self.assertEqual(vail.open(mine.path).loads[1].p_mw, 13)
        with self.assertRaises(vail.StudyError):
            study.copy().save()


class Cases(unittest.TestCase):
    def test_cases_run_like_the_same_request(self):
        study = vail.sample("6-bus")
        line, other = study.lines[1], study.lines[2]
        peak = study.power_flow_cases.add("Peak", load_scale=1.15, outages=[other])
        self.assertEqual(peak.run().losses_mw, study.power_flow(load_scale=1.15, outages=[other]).losses_mw)
        mid = study.fault_cases.add("Mid-line", at=line.point(50), type="1LG", r_ohm=5, outages=other, from_power_flow=True, load_scale=0.5)
        self.assertEqual(mid.type, "1LG-A")
        self.assertEqual(mid.run().amps, study.fault(line.point(50), "1LG", r_ohm=5, outages=other, from_power_flow=True, load_scale=0.5).amps)
        for at in (study.buses[3], line.open_end("from"), line.open_end("to"), line.point(20)):
            mid.at = at
            self.assertEqual(mid.at, at)
            self.assertEqual(mid.run().place, str(at))

    def test_cases_are_part_of_the_study(self):
        study = vail.sample("6-bus")
        line, other = study.lines[1], study.lines[2]
        study.power_flow_cases.add("Peak", outages=[other, study.inverters[1]], method="dc")
        study.fault_cases.add("Mid-line", line.point(50), outages=[other])
        study.fault_cases.add("Bus", 3)
        again = vail.from_text(study._core.to_text())
        self.assertEqual(again._core.to_text(), study._core.to_text())
        self.assertEqual(again.power_flow_cases["Peak"].values()["method"], "dc")
        self.assertEqual(str(again.fault_cases["Mid-line"].at), str(line.point(50)))
        self.assertEqual(len(study.fault_cases.table()), 2)
        self.assertNotIn("Peak", [str(e) for e in study.find("*")])
        study.buses[3].renumber(30)
        self.assertEqual(study.fault_cases["Bus"].at.id, 30)
        other.remove()
        self.assertEqual([e.kind for e in study.power_flow_cases["Peak"].outages], ["inverter"])
        line.remove()
        self.assertEqual([c.name for c in study.fault_cases], ["Bus"])
        study.power_flow_cases["Peak"].remove()
        self.assertEqual(len(study.power_flow_cases), 0)

    def test_bad_cases_are_refused(self):
        study = vail.sample("6-bus")
        study.fault_cases.add("One", 3)
        study.fault_cases.add("Two", 3)
        before = study._core.to_text()
        for i, change in enumerate([
            lambda: study.fault_cases.add("One", 3),
            lambda: study.fault_cases.add("", 3),
            lambda: study.fault_cases.add("Three", 99),
            lambda: study.fault_cases.add("Three", study.lines[1]),
            lambda: study.fault_cases.add("Three", 3, type="4LG"),
            lambda: study.power_flow_cases.add("Three", outages=[study.buses[1]]),
            lambda: study.power_flow_cases.add("Three", outages=["LINE"]),
            lambda: setattr(study.fault_cases["Two"], "name", "One"),
        ]):
            with self.subTest(i), self.assertRaises(vail.StudyError):
                change()
        self.assertEqual(study._core.to_text(), before)


class Studies(unittest.TestCase):
    def setUp(self):
        self.study = vail.sample("6-bus")
        self.line, self.other = self.study.lines[1], self.study.lines[2]

    def test_contingencies_solve_like_the_same_request(self):
        load, machine = self.study.loads[1], self.study.generators[1]
        s = self.study.case_studies.add("Peak", type="power flow", q_limits=False)
        changes = {load: {"p_mw": 55.0, "q_mvar": 5.0}, machine: {"v_set_pu": 1.02}}
        c = s.add("Line out", outages=self.other, changes=changes, load_scale=1.1)
        flow = self.study.power_flow(outages=self.other, changes=changes, load_scale=1.1, q_limits=False)
        self.assertEqual(c.run().losses_mw, flow.losses_mw)
        self.assertEqual(c.changes, changes)
        (row,) = s.results()
        self.assertAlmostEqual(row.loss_mw, flow.losses_mw, 6)
        self.assertEqual((row.contingency, row.changes), (c, ()))
        # The same by hand, in a copy: the base model itself stays as it is.
        copy = self.study.copy()
        copy.lines[2].in_service = False
        for item in copy.loads:
            item.update(p_mw=item.p_mw * 1.1, q_mvar=item.q_mvar * 1.1)
        copy.loads[1].update(p_mw=55.0, q_mvar=5.0)
        copy.generators[1].v_set_pu = 1.02
        self.assertAlmostEqual(copy.power_flow(q_limits=False).losses_mw, flow.losses_mw, 9)
        self.assertTrue(self.other.in_service)
        self.other.in_service = False
        c.update(outages=[], restored=[self.other])
        self.assertEqual(c.restored, [self.other])
        self.assertNotEqual(c.run().losses_mw, flow.losses_mw)

    def test_studies_are_part_of_the_file(self):
        s = self.study.case_studies.add("Peak", type="power flow")
        normal = s.add("Normal")
        made = s.add_outages([self.line, self.other, *self.study.transformers])
        self.assertEqual(len(made), 2 + len(self.study.transformers))
        again = s.duplicate()
        self.assertEqual([c.name for c in again.contingencies], [c.name for c in s.contingencies])
        normal.duplicate()
        s.accept()
        self.assertEqual(s.results().changed, [])
        self.study.loads[1].p_mw *= 1.2
        self.assertTrue(s.results().changed)
        normal.accept()
        self.assertNotIn(normal, [r.contingency for r in s.results().changed])
        text = self.study._core.to_text()
        self.assertEqual(vail.from_text(text)._core.to_text(), text)
        for items in (self.study.case_studies, self.study.contingencies):
            self.assertEqual(len(items.table()), len(items))
            for item in items:
                for field, value in item.values().items():
                    setattr(item, field, value)
        self.assertEqual(self.study._core.to_text(), text)
        again.remove()
        self.assertEqual({c.case_study for c in self.study.contingencies}, {s})
        self.other.remove()
        self.assertNotIn(("line", 2), [e._key for c in s.contingencies for e in c.outages])
        s.remove()
        self.assertEqual(len(self.study.contingencies), 0)

    def test_bad_studies_are_refused(self):
        s = self.study.case_studies.add("Peak", type="power flow")
        flows = self.study.case_studies.add("Flows", type="power flow")
        tie = self.study.case_studies.add("Tie relays", terminals=self.line)
        normal = s.add("Normal")
        flows.add("Normal")  # the same name in another study is fine
        before = self.study._core.to_text()
        for i, change in enumerate([
            lambda: self.study.case_studies.add("Flows"),
            lambda: setattr(s, "type", "coordination"),
            lambda: setattr(s, "terminals", [self.line]),
            lambda: setattr(tie, "terminals", [self.study.buses[1]]),
            lambda: setattr(tie, "terminals", [(self.line, "primary")]),
            lambda: tie.add("X"),
            lambda: s.add("Normal"),
            lambda: s.add("X", outages=[self.study.buses[1]]),
            lambda: s.add("X", outages=[self.other], restored=[self.other]),
            lambda: s.add("X", changes={self.line: {"x1_pu": 0.1}}),
            lambda: s.add("X", changes={self.study.loads[1]: {"p": 1}}),
            lambda: s.add("X", load_scale=-1),
            lambda: s["nothing"],
            lambda: flows.add_outages([self.line], start=normal),
        ]):
            with self.subTest(i), self.assertRaises(vail.StudyError):
                change()
        self.assertEqual(self.study._core.to_text(), before)


class CoordinationPairs(unittest.TestCase):
    def setUp(self):
        self.study = vail.sample("6-bus")
        self.line, self.other = self.study.lines[1], self.study.lines[2]
        self.pair = self.study.pairs[1, 4]

    def test_pairs_are_found_and_changed(self):
        pairs = self.study.pairs
        self.assertEqual(len(pairs), len(pairs.table()))
        self.assertTrue(all(p.found and p.on for p in pairs))
        self.assertEqual((self.pair.primary, self.pair.backup, self.pair.kind), (self.study.relays[1], self.study.relays[4], "time"))
        self.assertEqual({p for p in pairs if self.pair.primary in (p.primary, p.backup)}, set(pairs.of(1)))
        self.assertIsNone(pairs.get(1, 2))
        self.assertIsNone(pairs.get(4, 3, "blocking"))  # only when it is asked for
        self.assertEqual((len(pairs.results()), set(pairs.results().search_again)), (0, set(pairs)))  # nothing to say before a search
        before = self.study._core.to_text()
        self.pair.on = False
        self.pair.notes = "Covered by 87L"
        self.pair.min_margin_sec = 0.4
        self.assertNotIn(self.pair, pairs.results().search_again)
        self.assertEqual((self.pair.on, self.pair.notes, self.pair.min_margin_sec), (False, "Covered by 87L", 0.4))
        self.assertEqual(vail.from_text(self.study._core.to_text()).pairs[1, 4].notes, "Covered by 87L")
        self.pair.remove()  # back to how it was found
        self.assertTrue(self.pair.exists and self.pair.on)
        self.assertEqual(self.study._core.to_text(), before)

    def test_own_pairs_and_the_trip_matrix(self):
        own = self.study.pairs.add(1, 2, matrix=[("Z1P", "Z2P")], notes="Mine")
        self.assertEqual((own.found, own.matrix, own.notes), (False, {("Z1P", "Z2P")}, "Mine"))
        own.remove()
        self.assertFalse(own.exists)
        primary, backup = self.pair.elements
        self.assertEqual([c.name for c in self.pair.checks],
                         ["Whole relay", "Zone 1 / Zone 2, phase", "Zone 2 / Zone 2, phase", "Zone 1 / Zone 2, ground", "Zone 2 / Zone 2, ground",
                          "Phase overcurrent", "Ground overcurrent", "Backup sees the fault"])
        self.assertEqual({(c.primary, c.backup) for c in self.pair.checks}, self.pair.matrix)
        self.assertTrue(self.pair.matrix - {("*", "*"), ("", "*")} <= {(p, b) for p in primary for b in backup})
        near = self.pair.add_case("Close in", self.line.point(1), "LL", check=("Z1P", "Z2P"))
        self.pair.matrix = [("Z1P", "Z2P"), ("Z1G", "Z2P")]
        self.pair.find_worst()
        now = next(r for r in self.pair.results() if r.case == near)
        self.assertEqual((now.primary_element, now.backup_element), ("Z1P", "Z2P"))
        self.assertEqual({r.check for r in self.pair.results()}, {("Z1P", "Z2P"), ("Z1G", "Z2P")})
        self.pair.tick("Z1P", "67P")
        self.pair.tick("Z1G", "Z2P", False)
        self.pair.tick("*", "67N")
        self.assertEqual(self.pair.matrix, {("Z1P", "67P"), ("Z1P", "Z2P"), ("*", "67N")})
        self.assertIn("Own check, any element / 67N", [c.name for c in self.pair.checks])

    def test_worst_cases(self):
        found = self.pair.find_worst()
        self.assertEqual(set(self.pair.worst), self.pair.matrix)
        self.assertEqual(set(self.pair.worst["*", "*"]), {"3LG", "LL", "2LG", "1LG"})
        self.assertLessEqual(set(self.pair.worst["Z1P", "Z2P"]), {"3LG", "LL", "2LG"})
        self.assertTrue(all(len(r.outages) <= 1 for r in found))
        results = {r.case: r for r in self.pair.results()}
        self.assertEqual(set(results), {c for by_type in self.pair.worst.values() for c in by_type.values()})  # one for each type of fault
        for check, by_type in self.pair.worst.items():
            for type, case in by_type.items():
                first = next(r for r in found if r.check == check and r.type == case.type)
                self.assertEqual((case.outages, case.at), (list(first.outages), first.at))  # the worst come first
                now = results[case]
                self.assertEqual((now.margin_sec, now.sensitivity, now.result), (first.margin_sec, first.sensitivity, first.result))
                if check == ("*", "*"):
                    fault = now.fault()
                    self.assertEqual((fault.relays[self.pair.primary].time_sec, type), (now.primary_sec, fault.type.split("-")[0]))
        zones = [r for r in found if r.check == ("Z1P", "Z2P")]
        self.assertTrue(all(75 < r.primary_reach <= 99 for r in zones))
        self.assertTrue(any(r.backup_reach for r in zones))
        self.assertGreater(len(self.pair.find_worst(two_out=True)), len(found))
        self.assertTrue(self.study.pairs.two_out)
        self.study.pairs.two_out = False

        self.pair.find_worst()
        check = ("67N", "67N")
        worst = self.pair.worst[check]["1LG"]
        out = worst.outages
        self.assertTrue(out)
        self.pair.rule_out(out, "Bus tie closes")
        self.assertEqual(self.pair.ruled_out, [(tuple(out), "Bus tie closes")])
        self.assertTrue(all(c.outages != out for c in self.pair.cases))
        self.pair.bring_back(out)
        self.assertEqual((self.pair.worst[check]["1LG"].outages, self.pair.ruled_out), (out, []))

        # A change of the network means that another outage may be the worst now.
        self.assertEqual(self.pair.results().search_again, [])
        self.study.generators[1].x2_pu *= 1.5
        self.assertEqual(self.pair.results().search_again, [self.pair])

    def test_worst_cases_from_the_power_flow(self):
        self.pair.find_worst(fault_types=["3LG"])
        self.assertFalse(self.study.pairs.from_power_flow)
        found = self.pair.find_worst(buses_out=2, from_power_flow=True)
        self.assertTrue(self.study.pairs.from_power_flow)
        out = (self.study.transformers[1],)  # the only way to the swing bus
        self.assertIn(out, found.unsolved[self.pair])
        self.assertEqual(self.pair.unsolved, len(found.unsolved[self.pair]))
        self.assertTrue(all(r.outages != out and r.from_power_flow for r in found))
        first = found[0]
        self.assertTrue(first.fault().relays)
        relay = self.pair.primary
        self.assertIn(out, relay.find_coverage().unsolved[relay])

    def test_choosing_the_worst_case(self):
        self.pair.find_worst()
        check = ("67N", "67N")
        found = self.pair.worst[check]["1LG"]
        self.assertFalse(found.fixed)
        place, out = found.at, found.outages
        mine = self.pair.choose_worst(check, self.line.point(35), "1LG", outages=self.other, r_ohm=3, notes="Agreed with operations")
        self.assertEqual((mine.fixed, mine.custom, mine.check, mine.outages, mine.r_ohm, mine.notes), (True, False, check, [self.other], 3, "Agreed with operations"))
        self.pair.find_worst()
        self.assertEqual(self.pair.worst[check]["1LG"], mine)
        self.assertEqual(vail.from_text(self.study._core.to_text()).pairs[1, 4].worst[check]["1LG"].at.percent, 35)
        self.assertIn(mine, [r.case for r in self.pair.results()])
        mine.remove()  # back to what was found
        self.assertEqual((self.pair.worst[check]["1LG"].at, self.pair.worst[check]["1LG"].outages), (place, out))
        self.assertEqual(self.pair.results().search_again, [])
        with self.assertRaises(vail.StudyError):
            self.pair.choose_worst(check, self.line.point(35), "3LG")  # says nothing about ground elements

        found = self.pair.find_worst(ground_r_ohm=40, far_end_open=False)
        self.assertEqual((self.study.pairs.ground_r_ohm, self.study.pairs.far_end_open), (40, False))
        self.assertIn(40, {r.r_ohm for r in found})
        for r in [r for r in found if r.r_ohm][:3]:
            self.assertGreater(r.fault().amps, 0)

    def test_types_of_fault_can_be_left_out(self):
        pairs = self.study.pairs
        self.assertEqual(pairs.fault_types, ("3LG", "LL", "2LG", "1LG"))
        found = self.pair.find_worst(fault_types=["1LG", "3LG"])
        self.assertEqual(pairs.fault_types, ("3LG", "1LG"))
        self.assertEqual({r.type.split("-")[0] for r in found}, {"3LG", "1LG"})
        self.assertEqual({r.type.split("-")[0] for r in self.pair.results()}, {"3LG", "1LG"})
        with self.assertRaises(vail.StudyError):
            self.pair.choose_worst(("67P", "67P"), self.line.point(35), "LL")
        self.assertEqual(vail.from_text(self.study._core.to_text()).pairs.fault_types, ("3LG", "1LG"))

        # Types that have not been searched say so. Those that have are only hidden, and come back as they were.
        pairs.fault_types = ["3LG", "2LG", "1LG"]
        self.assertEqual(self.pair.results().search_again, [self.pair])
        self.pair.find_worst()
        self.assertEqual(self.pair.results().search_again, [])
        count = len(self.pair.results())
        pairs.fault_types = "3LG"
        self.assertLess(len(self.pair.results()), count)
        self.pair.find_worst()
        pairs.fault_types = ["3LG", "2LG", "1LG"]
        self.assertEqual((len(self.pair.results()), self.pair.results().search_again), (count, []))
        for wrong in ([], ["3LG", "LLL"], "2"):
            with self.subTest(wrong), self.assertRaises(vail.StudyError):
                pairs.fault_types = wrong

    def test_how_far_a_relay_sees(self):
        relay = self.pair.primary
        self.assertEqual((relay.coverage().search_again, len(relay.coverage())), ([relay], 0))
        tried = relay.find_coverage()
        now = relay.coverage()
        self.assertEqual(now.search_again, [])
        self.assertGreater(len(tried), len(now))
        rows = {(r.element, r.line): r for r in now}
        zone1, zone2 = rows["Z1P", self.line], rows["Z2P", self.line]
        self.assertTrue(zone1.own and zone1.good)
        self.assertAlmostEqual(zone1.percent, 80, delta=1)
        self.assertEqual((zone2.good, zone2.result), (False, "does not cover its line"))
        self.assertIn(zone2, now.problems)
        # The worst is the least of the protected line, and the farthest into the next ones.
        for key, row in rows.items():
            every = [r.percent for r in tried if (r.element, r.line) == key]
            self.assertAlmostEqual(row.percent, (min if row.own else max)(every), delta=0.6)
        # Just before the end of its reach it operates, and just after it does not.
        self.assertTrue(self.study.fault(self.line.point(zone1.percent - 1), zone1.type, outages=zone1.outages).relays[relay]["Z1P"].operates)
        self.assertFalse(self.study.fault(self.line.point(zone1.percent + 1), zone1.type, outages=zone1.outages).relays[relay]["Z1P"].operates)
        self.assertGreater(zone1.fault().amps, 0)

        relay.rule_out(zone2.outages, "Never")
        self.assertEqual([(r.outages, r.note) for r in relay.ruled_out], [(zone2.outages, "Never")])
        after = next(r for r in relay.coverage() if (r.element, r.line) == ("Z2P", self.line))
        self.assertNotEqual(after.outages, zone2.outages)
        self.assertEqual(len(vail.from_text(self.study._core.to_text()).relays[relay.id].ruled_out), 1)
        relay.bring_back(zone2.outages)
        self.assertEqual(relay.ruled_out, [])
        with self.assertRaises(vail.StudyError):
            relay.bring_back(zone2.outages)
        relay.zones["Z2P"].reach_ohms *= 1.1
        self.assertEqual(relay.coverage().search_again, [relay])
        self.assertIn("percent", relay.coverage().table().columns)
        self.assertEqual(len(self.study.coverage().search_again) + len(self.study.coverage().unchecked), len(self.study.relays))

    def test_elements_let_load_through(self):
        relay = self.pair.primary
        self.assertEqual(relay.coverage().load, [])
        self.line.max_load_mva = 3 ** 0.5 * 138 * 1.0  # 1000 A; 67P picks up at 800
        load = {r.element: r for r in relay.coverage().load}
        self.assertEqual(set(load), {"Z1P", "Z2P", "67P"})
        self.assertAlmostEqual(load["67P"].max_load_amps, 1000, delta=1)
        self.assertAlmostEqual(load["67P"].percent, 80, delta=0.5)
        self.assertFalse(load["67P"].good)
        self.assertIn(load["67P"], relay.coverage().problems)
        self.assertTrue(load["Z2P"].good and load["Z2P"].percent < load["Z1P"].percent)
        self.line.max_load_v_pu = 0.5  # the same current at less voltage is closer to the zones
        self.assertLess(next(r for r in relay.coverage().load if r.element == "Z2P").percent, load["Z2P"].percent)
        self.assertEqual(len(relay.coverage().load_table()), 3)
        self.study.pairs.check_load = False
        self.assertEqual(relay.coverage().load, [])

    def test_a_zone_needs_enough_current(self):
        # With its transformer out, the relay at SUBA has 10 A for a fault at the far end: far too little to measure with.
        conditions = {"outages": self.study.transformers["GSU_T1"]}
        weak = self.study.fault(self.line.point(99), "3LG", **conditions).relays[1]
        self.assertFalse(weak["Z1P"].operates or weak["Z2P"].operates)
        self.pair.primary.zones["Z2P"].min_current_pct = 0
        self.assertTrue(self.study.fault(self.line.point(99), "3LG", **conditions).relays[1]["Z2P"].operates)

    def test_own_cases(self):
        self.pair.find_worst()
        count = len(self.pair.cases)
        case = self.pair.add_case("Weak source", self.line.point(20), "1LG", r_ohm=5, outages=self.other, notes="From the relay engineer")
        self.assertEqual((self.pair["Weak source"], case.pair, case.custom), (case, self.pair, True))
        self.assertEqual(case.run().amps, self.study.fault(self.line.point(20), "1LG", r_ohm=5, outages=self.other).amps)
        self.assertEqual([c.custom for c in self.pair.cases], [False] * count + [True])
        case.check = ("67N", "67N")
        self.pair.accept()
        self.assertEqual(self.pair.results().changed, [])
        for zone in self.pair.backup.zones:
            zone.delay_sec += 0.1
        self.assertTrue(self.pair.results().changed)
        text = self.study._core.to_text()
        self.assertEqual(vail.from_text(text)._core.to_text(), text)
        self.assertEqual(len(self.study.pair_cases.table()), count + 1)
        for field, value in case.values().items():
            if field != "pair":
                setattr(case, field, value)
        self.assertEqual(self.study._core.to_text(), text)
        case.remove()
        self.assertEqual(len(self.pair.cases), count)
        self.pair.backup.remove()
        self.assertEqual((len(self.study.pair_cases), self.pair.exists), (0, False))

    def test_a_study_shows_the_pairs_of_its_terminals(self):
        s = self.study.case_studies.add("Line 1 upgrade", terminals=self.line)
        self.assertEqual([(t.branch, t.end) for t in s.terminals], [(self.line, "from"), (self.line, "to")])
        mine = {r for r in self.study.relays if r.branch == self.line}
        self.assertEqual(set(s.pairs), {p for p in self.study.pairs if p.primary in mine or p.backup in mine})
        self.pair.on = False
        self.assertNotIn(self.pair, s.pairs)
        self.study.pairs.find_worst()
        self.assertEqual({r.pair for r in s.results()}, set(s.pairs))
        s.terminals = [self.study.relays[3], (self.other, "to")]
        self.assertEqual([(t.branch, t.end) for t in s.terminals], [(self.other, "from"), (self.other, "to")])
        self.other.remove()
        self.assertEqual(s.terminals, [])

    def test_check_coordination(self):
        self.study.pairs.find_worst()
        check = self.study.check_coordination()
        self.assertEqual(len(check), len(check.table()))
        self.assertEqual({r.pair for r in check} | set(check.unchecked), set(self.study.pairs))
        self.assertEqual(check.unchecked, {})
        blocking = self.study.pairs.add(4, 3, "blocking")
        self.assertEqual(set(self.study.check_coordination().unchecked), {blocking})  # the sample has no elements that look in reverse
        for r in check:
            fault = r.fault()
            self.assertEqual(fault.type, r.type)
            if r.margin_sec is not None:
                self.assertAlmostEqual(r.margin_sec, r.backup_sec - r.primary_sec)
        self.study.pairs.min_margin_sec = 100
        self.assertGreater(sum(r.result == "too short" for r in self.study.check_coordination()), 0)

    def test_bad_pairs_are_refused(self):
        self.pair.find_worst()
        worst = self.pair.worst["*", "*"]["3LG"]
        self.pair.add_case("Mine", 3)
        pairs = self.study.pairs
        before = self.study._core.to_text()
        for i, change in enumerate([
            lambda: pairs[1, 2],
            lambda: pairs[1],
            lambda: pairs.add(1, 1),
            lambda: pairs.add(1, 4),
            lambda: pairs.add(1, 99),
            lambda: pairs.add(1, 2, matrix=[("Z1P", "nothing")]),
            lambda: pairs.add(1, 2, "sometimes"),
            lambda: setattr(self.pair, "min_margin_sec", -1),
            lambda: setattr(pairs, "min_margin_sec", 0),
            lambda: self.pair.tick("nothing", "Z2P"),
            lambda: self.pair.tick("nothing", "Z2P", False),
            lambda: self.pair.add_case("Mine", 3),
            lambda: self.pair.add_case("X", 99),
            lambda: self.pair.add_case("X", 3, check=("Z1P", "nothing")),
            lambda: self.pair.choose_worst(("Z1P", "67N"), 3),
            lambda: setattr(pairs, "ground_r_ohm", -1),
            lambda: pairs[4, 1].add_case("X", 99),
            lambda: self.study.pair_cases.add(1, "X", 3),
            lambda: self.pair.bring_back(self.other),
            lambda: self.pair.rule_out([]),
            lambda: setattr(worst, "load_scale", 2),
            lambda: worst.remove(),
            lambda: self.pair["nothing"],
            lambda: self.study.copy().pairs.results([self.pair]),
        ]):
            with self.subTest(i), self.assertRaises(vail.StudyError):
                change()
        self.assertEqual(self.study._core.to_text(), before)


class Relays(unittest.TestCase):
    def setUp(self):
        self.study = vail.sample("6-bus")
        self.relay = self.study.relays["RG1_SUBA_L1"]
        self.line = self.study.lines[1]

    def test_add_change_and_remove(self):
        study, relay = self.study, self.relay
        self.assertEqual((relay.branch, relay.end, relay.bus), (self.line, "from", self.line.bus_from))
        self.assertEqual(self.line.relays, [relay, study.relays["RG2_SUBB_L1"]])
        self.assertEqual(relay.pilot.remote_relay, study.relays[2])
        new = study.relays.add("AUTO_T2", "secondary", name="T2", breaker_interrupt_time_sec=0.03)
        self.assertEqual(new.bus, study.transformers["AUTO_T2"].bus_secondary)
        curve = new.overcurrent.add("51P", curve="U3", pickup_sec_amps=5, time_dial=3, ct_primary_amps=1200, vt_secondary_v_ll=120)
        self.assertEqual(curve.vt_primary_kv_ll, new.bus.base_kv)
        new.differential.add("87", remote_relay=relay, pickup_diff_sec_amps=1)
        zone = relay.zones.add("Z3P", reach_ohms=40, delay_sec=1)
        self.assertAlmostEqual(zone.line_angle_deg, math.degrees(math.atan2(self.line.x1_pu, self.line.r1_pu)))
        curve.name = "51"
        curve.update(time_dial=2, direction="forward")
        self.assertEqual((curve, curve.time_dial, curve.exists), (new.overcurrent["51"], 2, True))
        again = vail.from_text(study._core.to_text())
        self.assertEqual(again._core.to_text(), study._core.to_text())
        self.assertEqual(again.relays["T2"].overcurrent["51"].values(), curve.values())
        new.end = "primary"
        self.assertEqual(new.bus, study.transformers["AUTO_T2"].bus_primary)
        new.branch = study.lines[4]
        self.assertEqual((new.end, new.bus), ("from", study.lines[4].bus_from))
        relay.remove()
        self.assertIsNone(new.differential["87"].remote_relay)
        self.assertFalse(zone.exists)
        self.assertIn("deleted", repr(zone))
        curve.remove()
        with self.assertRaisesRegex(vail.StudyError, "any more"):
            curve.time_dial = 1
        study.lines[4].remove()
        self.assertFalse(new.exists)

    def test_bad_settings_are_refused_and_change_nothing(self):
        study, relay = self.study, self.relay
        before, curve, zone = study._core.to_text(), relay.overcurrent["67P"], relay.zones["Z1P"]
        bad = [
            lambda: study.relays.add(study.buses[1], "from"),
            lambda: study.relays.add("nothing", "from"),
            lambda: study.relays.add(self.line, "left"),
            lambda: relay.overcurrent.add("50", ct_secondary_amps=0),
            lambda: relay.overcurrent.add("Z1P"),
            lambda: relay.overcurrent.add(""),
            lambda: relay.overcurrent.add("50", curve="very steep"),
            lambda: setattr(curve, "name", "67N"),
            lambda: setattr(curve, "pickup_sec_amps", -1),
            lambda: setattr(curve, "tabular_points", [(2, 1), (1.5, 2)]),
            lambda: setattr(curve, "tabular_points", [2, 1]),
            lambda: curve.update(time_dial=9, quantity="V0"),
            lambda: setattr(zone, "parallel_line", 99),
            lambda: setattr(relay.pilot, "remote_relay", relay),
            lambda: relay.overcurrent["51"],
            lambda: zone.convert_ohms("per unit"),
        ]
        for i, change in enumerate(bad):
            with self.subTest(i), self.assertRaises(vail.StudyError):
                change()
        with self.assertRaisesRegex(AttributeError, "Did you mean 'time_dial'"):
            curve.time_dail = 2
        self.assertEqual(study._core.to_text(), before)

    def test_curves_match_hand_calculation(self):
        curve = self.relay.overcurrent.add("51P", curve="U3", pickup_sec_amps=5, time_dial=3, ct_primary_amps=1200)
        ratio = curve.ct_primary_amps / curve.ct_secondary_amps
        self.assertEqual(ratio, 240)
        self.assertEqual(curve.pickup_amps, 5 * ratio)
        expected = 3 * (3.88 / (4 ** 2 - 1) + 0.0963)  # the published equation, at four times pickup
        self.assertAlmostEqual(curve.time_at(20 * ratio), expected)
        self.assertIsNone(curve.time_at(4.9 * ratio))
        curve.time_dial = curve.dial_for(20 * ratio, 0.5)
        self.assertAlmostEqual(curve.time_at(20 * ratio), 0.5)
        for amps, seconds in curve.curve_points(20_000)[1:]:
            self.assertAlmostEqual(curve.time_at(amps), seconds, 6)
        new = self.study.relays.add(self.line, "to").overcurrent.add("51")
        for ask in (lambda: new.time_at(100), lambda: new.dial_for(100, 1), lambda: new.curve_points()):
            with self.assertRaisesRegex(vail.StudyError, "CT ratio"):
                ask()

    def test_elements_enable_each_other(self):
        study, relay = self.study, self.relay
        zone, curve = relay.zones["Z2P"], relay.overcurrent["67P"]
        fault = lambda: study.fault(self.line.point(50), "3LG").relays[relay]  # noqa: E731
        before = fault()["Z2P"].time_sec
        detector = relay.overcurrent.add("50P", pickup_sec_amps=0.1, trips=False, ct_primary_amps=800)
        zone.enabled_by = detector
        self.assertEqual((zone.enabled_by, curve.enabled_by), ("50P", ""))
        seen = fault()
        self.assertEqual((seen["50P"].operates, seen["50P"].picks_up, seen["50P"].time_sec), (False, True, None))
        self.assertEqual((seen["Z2P"].time_sec, seen["Z2P"].held_by), (before, ""))
        detector.pickup_sec_amps = 900
        seen = fault()["Z2P"]
        self.assertEqual((seen.operates, seen.picks_up, seen.held_by), (False, False, "50P"))
        self.assertIn("held back by 50P", repr(seen))
        text = study._core.to_text()
        other = study.relays[2].overcurrent["67P"]
        for bad in (lambda: setattr(detector, "enabled_by", zone), lambda: setattr(zone, "enabled_by", zone), lambda: setattr(zone, "enabled_by", "51X"),
                    lambda: setattr(zone, "enabled_by", other), lambda: setattr(detector, "name", "Z1P"), lambda: setattr(detector, "name", ""),
                    lambda: relay.overcurrent.add("51", enabled_by="51X")):
            with self.assertRaises(vail.StudyError):
                bad()
        self.assertEqual(study._core.to_text(), text)
        detector.name = "FD"
        self.assertEqual((zone.enabled_by, detector.exists, vail.from_text(study._core.to_text()).relays[1].zones["Z2P"].enabled_by), ("FD", True, "FD"))
        curve.enabled_by = zone
        curve.enabled_by = None
        self.assertEqual(curve.enabled_by, "")
        detector.remove()
        self.assertEqual((zone.enabled_by, fault()["Z2P"].time_sec), ("", before))

    def test_damage_curves(self):
        study, line, x = self.study, self.line, self.study.transformers["GSU_T1"]
        for item in (line, x):
            with self.assertRaisesRegex(vail.StudyError, "no damage curve yet"):
                item.damage_points()
        line.update(conductor_metal="copper", conductor_kcmil=500, conductor_start_c=90, conductor_limit_c=250)
        self.assertAlmostEqual(line.damage_time(500_000 * math.sqrt(0.0297 * math.log10(484 / 324))), 1)
        line.conductors_per_phase = 2
        self.assertAlmostEqual(line.damage_time(1_000_000 * math.sqrt(0.0297 * math.log10(484 / 324))), 1)
        x.self_cooled_mva = 4  # up to 5 MVA, only the transformer limits the current
        self.assertAlmostEqual(x.damage_points()[-1][0], 100_000 / math.sqrt(3) / x.bus_primary.base_kv / abs(complex(x.r1_pu, x.x1_pu)))
        x.self_cooled_mva = 100
        simple = radial()  # source 0.1 and transformer 0.1 per unit: five times the base current, by hand
        unit = simple.transformers.add("SOURCE", simple.buses.add(13.8), r1_pu=0.0, x1_pu=0.1, x0_pu=0.1, self_cooled_mva=50)
        most, seconds = unit.damage_points()[-1]
        self.assertAlmostEqual(most, 5 * 100_000 / math.sqrt(3) / 138, 3)
        self.assertEqual(seconds, 2)
        self.assertAlmostEqual(unit.damage_time(most / 2), 8)
        self.assertIsNone(x.damage_time(1))
        again = vail.from_text(study._core.to_text())
        self.assertEqual(again.lines[1].damage_points(), line.damage_points())
        for bad in (lambda: setattr(x, "self_cooled_mva", -1), lambda: setattr(line, "conductors_per_phase", 0), lambda: setattr(line, "conductor_metal", "gold")):
            with self.assertRaises(vail.StudyError):
                bad()

    def test_zones_keep_their_shape_in_other_units(self):
        zone = self.relay.zones["Z1P"]
        outline, reach = zone.outline(), zone.reach_ohms
        self.assertAlmostEqual(max(abs(p) for p in outline), reach, 2)  # the sample is in primary ohms
        zone.convert_ohms("secondary")
        factor = (zone.ct_primary_amps / zone.ct_secondary_amps) / (zone.vt_primary_kv_ll * 1000 / zone.vt_secondary_v_ll)
        self.assertAlmostEqual(zone.reach_ohms, reach * factor)
        self.assertLess(max(abs(a - b) for a, b in zip(zone.outline(), outline)), 1e-9)

    def test_blinders_keep_load_out(self):
        zone = self.relay.zones["Z2P"]
        before = max(p.real for p in zone.outline())
        zone.update(load_encroachment_enabled=True, load_blocking="blinders", blinder_right_ohms=2, blinder_left_ohms=2, blinder_angle_deg=90)
        self.assertAlmostEqual(max(p.real for p in zone.outline()), 2)
        self.assertGreater(before, 2)
        self.assertAlmostEqual(max(p.real for p in zone.outline(whole=True)), before)
        self.assertEqual([round(line[0].real, 6) for line in zone.load_limits()], [2, -2])
        self.assertEqual(self.relay.zones["Z1P"].load_limits(), [])
        fault = self.study.fault(self.line.point(95))  # 2.2 ohms along R: past the blinder
        self.assertFalse(fault.relays[self.relay]["Z2P"].operates)
        zone.blinder_angle_deg = 0  # along the reach they leave the line itself alone
        self.assertTrue(self.study.fault(self.line.point(95)).relays[self.relay]["Z2P"].operates)
        self.assertEqual(vail.from_text(self.study._core.to_text()).relays[self.relay.id].zones["Z2P"].load_blocking, "blinders")
        for wrong in ({"blinder_right_ohms": -1}, {"blinder_angle_deg": 180}, {"load_blocking": "lens"}):
            with self.subTest(wrong), self.assertRaises(vail.StudyError):
                zone.update(**wrong)

    def test_trajectory(self):
        zone = self.relay.zones["Z1P"]
        for type, r_ohm in (("3LG", 0), ("LL", 0), ("LL", 2)):
            path = dict(zone.trajectory(self.study.fault(self.line.point(50), type, r_ohm=r_ohm)))
            self.assertEqual((min(path), max(path)), (1, 99))
            for percent in (10, 80):  # the same as faults solved one by one
                seen = self.study.fault(self.line.point(percent), type, r_ohm=r_ohm).relays[self.relay]["Z1P"]
                self.assertAlmostEqual(path[percent], seen.ohms, 6)
        ground = self.study.fault(self.line.point(50), "1LG")
        self.assertAlmostEqual(dict(self.relay.zones["Z1G"].trajectory(ground))[50], ground.relays[self.relay]["Z1G"].ohms, 6)
        with self.assertRaises(vail.StudyError):
            zone.trajectory(self.study.fault(self.relay.bus))
        # It stops where the relay has less current than the zone needs.
        amps = self.study.fault(self.line.point(62)).relays[self.relay].current.highest
        zone.min_current_pct = 100 * amps / zone.ct_primary_amps
        self.assertEqual(max(zone.trajectory(self.study.fault(self.line.point(50))))[0], 60)

    def test_trip_times(self):
        fault = self.study.fault(self.line.point(50))
        z1, z2 = self.relay.zones["Z1P"], self.relay.zones["Z2P"]
        table = self.study.trip_times([self.relay, z1, z2], fault)
        self.assertEqual(table.columns, ["line", "percent", str(self.relay), str(z1), str(z2)])
        self.assertEqual((table["percent"][0], table["percent"][-1]), (1, 99))
        for row in table.rows[::4]:  # the same as faults solved one by one
            seen = self.study.fault(self.line.point(row[1])).relays[self.relay]
            self.assertEqual(row[2:], (seen.time_sec, seen["Z1P"].time_sec, seen["Z2P"].time_sec))
        # The end of zone 1 is found closely.
        last = max(r["percent"] for r in table if r[str(z1)] is not None)
        self.assertLessEqual(min(r["percent"] for r in table if r[str(z1)] is None) - last, 0.2)
        for bad in (lambda: self.study.trip_times([], fault), lambda: self.study.trip_times(self.line, fault),
                    lambda: self.study.trip_times(z1, self.study.fault(self.relay.bus)), lambda: self.study.trip_times(z1, fault, lines=[self.line, self.line.id, 99])):
            with self.assertRaises(vail.StudyError):
                bad()
        self.assertEqual(len(self.study.trip_times(z1, self.study.fault(self.relay.bus), lines=self.line)), len(self.study.trip_times(z1, fault)))

    def test_relays_at_a_breaker(self):
        """Several relays in one group: the first takes the elements, and each can be switched out."""
        zones = [z.name for z in self.relay.zones]
        self.assertEqual((len(self.relay.devices), self.relay.zones["Z1P"].device), (0, None))
        a = self.relay.devices.add("A", role="Primary", model="SEL-421", serial_number="1234")
        self.assertEqual([z.name for z in self.relay.zones], ["A." + n for n in zones])
        self.assertEqual((a.model, self.relay.devices["A"].serial_number, self.relay.zones["A.Z1P"].device), ("SEL-421", "1234", a))
        b = self.relay.devices.add("B", role="Backup")
        self.assertEqual(b.elements, [])
        zone = self.relay.zones.add("B.Z1P", reach_ohms=self.relay.zones["A.Z1P"].reach_ohms, delay_sec=0.1,
                                    line_angle_deg=self.relay.zones["A.Z1P"].line_angle_deg, ct_primary_amps=800)
        self.assertEqual((b.elements, zone.device), ([zone], b))
        with self.assertRaises(vail.StudyError):
            zone.enabled_by = "A.Z1P"
        for bad in ("A", "", "SEL 421", "a.b"):
            with self.assertRaises(vail.StudyError):
                self.relay.devices.add(bad)
        a.name = "Main"
        self.assertEqual((a.name, self.relay.zones["Main.Z1P"].device), ("Main", a))
        zone.move_to(a)
        self.assertEqual((zone.name, b.elements), ("Main.Z1P_2", []))
        zone.move_to("B")
        zone.name = "B.Z1P"
        self.study.fault(self.line.point(20))
        a.in_service = False
        self.assertEqual(self.study.fault(self.line.point(20)).relays[self.relay].fastest, "B.Z1P")
        back = vail.from_text(self.study.to_text()) if hasattr(self.study, "to_text") else None
        if back is not None:
            self.assertFalse(back.relays[self.relay.id].devices["Main"].in_service)
        a.remove()
        self.assertEqual(([d.name for d in self.relay.devices], [z.name for z in self.relay.zones], len(self.relay.overcurrent)), (["B"], ["B.Z1P"], 0))

    def test_what_relays_see(self):
        """A bolted three-phase fault on a line: the relay sees the line's own impedance up to it."""
        self.line.b1_pu = 0  # charging current would change it a little
        fault = self.study.fault(self.line.point(20))
        seen = fault.relays[self.relay]
        self.assertAlmostEqual(abs(seen.voltage.a), abs(fault.buses[self.relay.bus].voltage.a) * 138 / math.sqrt(3), 9)
        self.assertAlmostEqual(abs(seen.current.a), abs(fault.branches[self.line].start.a), 6)
        self.assertAlmostEqual(seen["67P"].amps, abs(fault.branches[self.line].start.a), 6)
        ohms = complex(self.line.r1_pu, self.line.x1_pu) * 138 ** 2 / 100 * 0.2
        self.assertAlmostEqual(seen["Z1P"].ohms, ohms, 6)
        self.assertEqual((seen.fastest, seen.time_sec, seen.operates), ("Z1P", 0, True))
        self.assertAlmostEqual(seen["67P"].time_sec, self.relay.overcurrent["67P"].time_at(seen["67P"].amps))
        times = fault.relay_table()["time_sec"]
        self.assertEqual(times, sorted(times))
        self.relay.zones["Z1P"].convert_ohms("secondary")
        self.assertAlmostEqual(self.study.fault(self.line.point(20)).relays[self.relay]["Z1P"].ohms, ohms, 6)
        time = seen["67P"].time_sec
        self.relay.overcurrent["67P"].ct_primary_amps *= 2  # its own, so nothing else changes
        seen = self.study.fault(self.line.point(20)).relays[self.relay]
        self.assertGreater(seen["67P"].time_sec, time)
        self.assertEqual((seen.fastest, seen.time_sec), ("Z1P", 0))
        self.relay.set_ratios(ct_primary_amps=0)
        self.assertEqual({e.ct_primary_amps for e in (*self.relay.overcurrent, *self.relay.zones)}, {0})
        silent = self.study.fault(self.line.point(20)).relays[self.relay]
        self.assertEqual((silent.silent, silent.operates, silent.elements), ("no CT ratio", False, ()))
        sweep = self.study.sweep(self.line.points([20, 80]), ["3LG", "1LG"], relays=True)
        self.assertEqual(len(set(sweep.relay_table()["percent"])), 2)
        with self.assertRaisesRegex(vail.StudyError, "relays=True"):
            self.study.sweep(3).relay_table()


class Window:
    """Stands in for the Vail window at the other end of the pipes."""

    def __init__(self, study):
        self.text, self.revision = study._core.to_text(), 1
        self.steps, self.asked, self.selection = [], [], []
        self.on_ask = None
        root = str(Path(vail.__file__).parents[1])
        self.process = subprocess.Popen([sys.executable, "-X", "utf8", "-c", START, root], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.process.stdin.close()
        self.process.stdout.close()
        self.process.wait(10)

    def send(self, **message):
        body = json.dumps(message).encode()
        self.process.stdin.write(len(body).to_bytes(4, "little") + body)
        self.process.stdin.flush()

    def receive(self):
        return json.loads(self.process.stdout.read(int.from_bytes(self.process.stdout.read(4), "little")))

    def run(self, code, do="run", study=True, while_running=None):
        """(status, output, errors, line)"""
        study = {"text": self.text, "path": None, "revision": self.revision} if study else None
        self.send(do=do, code=code, name="test.py", study=study)
        if while_running:
            while_running()
        text = {False: "", True: ""}
        while True:
            m = self.receive()
            if m["do"] == "output":
                text[m["error"]] += m["text"]
            elif m["do"] == "done":
                return m["status"], text[False], text[True], m["line"]
            else:
                self.send(do="answer", id=m["id"], **self.answer(m))

    def answer(self, m):
        self.asked.append(m)
        if self.on_ask:
            self.on_ask(m)
        if m["what"] == "commit":
            if m["base"] != self.revision:
                return {"refused": True, "study": self.text, "revision": self.revision}
            self.text = m["study"]
            self.revision += 1
            self.steps.append(m["name"])
            return {"revision": self.revision}
        if m.get("base", self.revision) != self.revision:
            return {"error": "The study was changed in the window."}
        if m["what"] == "save":
            return {"path": m["path"] or "renamed.vail"}
        return {"refs": self.selection} if m["what"] == "selected" else {}


START = "import sys; sys.path[0] = sys.argv.pop(1); from vail._host import main; main()"


class Scripts(unittest.TestCase):
    """Scripts run by the window."""

    def setUp(self):
        self.window = Window(vail.sample("6-bus"))
        self.addCleanup(self.window.__exit__)

    def run_ok(self, code, **options):
        status, output, errors, _ = self.window.run(code, **options)
        self.assertEqual((status, errors), ("ok", ""))
        return output

    def test_stop_at_any_moment(self):
        """Stops a script at every line it runs while it talks to the window. A lock left taken would hang the next step."""
        code = """if True:
            import signal, sys
            from vail._host import Output
            Output._pipe._sending.maxsize = 1  # so that it often has to wait for the window
            left = {}
            def trace(frame, event, arg):
                global left
                if not frame.f_code.co_filename.endswith(("threading.py", "queue.py", "_host.py")):
                    return None
                left -= event == "line"
                if left == 0:
                    sys.settrace(None)
                    signal.raise_signal(signal.SIGINT)
                return trace
            sys.settrace(trace)
            while True: {}
        """
        watchdog = threading.Timer(60, self.window.process.kill)
        watchdog.start()
        self.addCleanup(watchdog.cancel)
        for step in ("print('x' * 40000)", "vail.view.selected"):
            for line in range(1, 120):
                status, _, errors, _ = self.window.run(code.format(line, step))
                self.assertEqual((status, errors), ("stopped", ""), (step, line))

    def test_output_and_errors(self):
        self.assertEqual(self.run_ok("print('déjà', 1)\nprint(__name__)"), "déjà 1\n__main__\n")
        status, output, errors, line = self.window.run("print(1)\ndef f():\n    vail.study.buses[99]\nf()")
        self.assertEqual((status, output, line), ("error", "1\n", 3))
        self.assertIn("f()", errors)
        self.assertIn("StudyError", errors)
        self.assertNotIn("_host.py", errors)
        self.assertNotIn("_base.py", errors)
        self.assertEqual(self.window.run("x = (\n")[0], "error")
        self.assertEqual(self.window.run("import sys; sys.exit()")[0], "ok")
        # Writing straight to the standard output does not break the messages.
        self.assertEqual(self.run_ok("import os; os.write(1, b'raw'); print(2)"), "2\n")

    def test_edits_become_undo_steps(self):
        self.run_ok("""
with vail.study.edit("Uprate"):
    vail.study.lines[1].x1_pu = 0.5
    with vail.study.edit("Inner"):
        vail.study.lines[1].r1_pu = 0.1
vail.study.loads[1].p_mw = 1
vail.study.loads[1].q_mvar = 2
""")
        self.assertEqual(self.window.steps, ["Uprate", "Run test.py"])
        study = vail.from_text(self.window.text)
        self.assertEqual((study.lines[1].x1_pu, study.lines[1].r1_pu, study.loads[1].q_mvar), (0.5, 0.1, 2))
        # A failed block leaves nothing; what came before it stays.
        status, *_ = self.window.run("""
vail.study.loads[1].p_mw = 7
with vail.study.edit("Bad"):
    vail.study.loads[1].p_mw = 8
    1 / 0
""")
        self.assertEqual(status, "error")
        self.assertEqual(self.window.steps[2:], ["Run test.py"])
        self.assertEqual(vail.from_text(self.window.text).loads[1].p_mw, 7)
        self.run_ok("vail.study.buses.add(138)")
        self.assertTrue(vail.from_text(self.window.text).buses[7]._get("has_pos"))

    def test_a_change_by_hand_wins(self):
        by_hand = vail.sample("6-bus")
        by_hand.loads[1].p_mw = 55

        def change(m):
            if m["what"] == "selected":
                self.window.text, self.window.revision = by_hand._core.to_text(), 9
        self.window.on_ask = change
        output = self.run_ok("""
vail.view.selected
try:
    with vail.study.edit("Clash"):
        vail.study.loads[1].p_mw = 1
except vail.StudyError as e:
    print("refused" if "changed in the window" in str(e) else e)
print(vail.study.loads[1].p_mw)
vail.study.loads[1].p_mw += 1
""")
        self.assertEqual(output, "refused\n55.0\n")
        self.assertEqual(vail.from_text(self.window.text).loads[1].p_mw, 56)

    def test_console_keeps_variables(self):
        self.run_ok("x = 20")
        self.assertEqual(self.run_ok("x += 1\nx * 2", do="console", study=False), "42\n")
        self.assertEqual(self.run_ok("_", do="console", study=False), "42\n")
        self.assertEqual(self.run_ok("x = None\nx", do="console", study=False), "")

    def test_stop(self):
        for code in ("while True: pass", "import time; time.sleep(60)", "while True: print('x' * 50)"):
            with self.subTest(code):
                stop = threading.Timer(0.5, lambda: self.window.send(do="stop"))
                status, *_ = self.window.run(code, while_running=stop.start)
                self.assertEqual(status, "stopped")
        self.assertEqual(self.run_ok("print(1)"), "1\n")

    def test_view(self):
        self.window.selection = [[1, 2], [0, 3]]
        output = self.run_ok("""
s, v = vail.study, vail.view
print(v.selected)
v.zoom_to(s.lines[1].point(20), [s.buses[2]])
f = s.fault(s.lines[1].point(20), "1LG", r_ohm=5, outages=[s.lines[2]])
v.show(f)
v.show(s.power_flow(load_scale=0.9))
v.show(s.sweep(s.buses, outages=[s.lines[2]]).highest)
v.show(s.fault_cases.add("Bus 3", at=s.buses[3], type="3LG"))
s.loads[1].p_mw = 3
for bad in (lambda: v.show(f), lambda: v.select(s.mutuals[1]), lambda: v.select(vail.sample().buses[1])):
    try: bad()
    except vail.StudyError: print("refused")
""")
        self.assertEqual(output.count("refused"), 3)
        self.assertIn("<Line 2", output)
        zoom, fault, flow = self.window.asked[1:4]
        self.assertEqual(zoom["refs"], [[1, 1], [0, 2]])
        case = fault["case"]["fault_cases"][0]
        self.assertEqual((case["where"], case["type"], case["percent"], case["r_ohm"], case["outages"]), (1, 2, 20, 5, [{"kind": 1, "id": 2}]))
        self.assertEqual(flow["case"]["power_flow_cases"][0]["load_scale"], 0.9)
        saved = next(m for m in self.window.asked if m["what"] == "show case")
        self.assertEqual((saved["kind"], saved["case"]), ("fault_case", 1))

    def test_relays_in_the_window(self):
        output = self.run_ok("""
s, v = vail.study, vail.view
r = s.relays[1]
r.overcurrent["67P"].time_dial = 2
v.show(r)
v.show(r.zones["Z1P"])
v.show_curves(r, s.relays[2].overcurrent["67P"])
s.transformers[1].self_cooled_mva = 50
v.show_curves(s.transformers[1])
v.select(r, r.overcurrent["67P"])
gone = r.zones["Z2P"]
gone.remove()
for bad in (lambda: v.show(gone), lambda: v.show_curves(r.zones["Z1P"]), lambda: v.show_curves(s.lines[1]), lambda: v.show(vail.sample().relays[1]), lambda: v.show_curves(vail.sample().relays[1])):
    try: bad()
    except vail.StudyError as e: print("refused")
""")
        self.assertEqual(output.count("refused"), 5)
        asked = [{k: v for k, v in m.items() if k not in ("id", "do", "base")} for m in self.window.asked if m["what"] != "commit"]
        self.assertEqual(asked, [{"what": "show relay", "relay": 1, "part": "", "element": ""},
                                 {"what": "show relay", "relay": 1, "part": "distance_zones", "element": "Z1P"},
                                 {"what": "show curves", "curves": [[1, "67P"], [1, "67N"], [2, "67P"]], "refs": []},
                                 {"what": "show curves", "curves": [], "refs": [[2, 1]]},
                                 {"what": "select", "refs": [[1, 1], [1, 1]]}])

    def test_tables_go_to_the_window(self):
        self.run_ok("vail.view.show(vail.Table(('a', 'b'), [(1, None), (float('nan'), 2**60)]), 'Mine')\nvail.view.show(vail.study.buses.table())")
        mine, buses = self.window.asked
        self.assertEqual((mine["name"], mine["columns"], mine["rows"]), ("Mine", ["a", "b"], [[1, None], ["nan", str(2**60)]]))
        self.assertEqual(len(buses["rows"]), 6)

    @unittest.skipUnless(importlib.util.find_spec("matplotlib"), "needs matplotlib")
    def test_figures_go_to_the_window(self):
        def sent():
            names = [m["name"] for m in self.window.asked if m["what"] == "plot"]
            self.window.asked.clear()
            return names

        self.run_ok("""
import matplotlib.pyplot as plt
plt.plot([1, 2]); plt.title("First"); plt.show()
fig, ax = plt.subplots(); ax.plot([2, 1])
vail.view.show(fig, "Second")
plt.close(fig)
vail.study.power_flow().plot()
""")
        picture = next(m for m in self.window.asked if m["what"] == "plot")
        self.assertTrue(base64.b64decode(picture["png"]).startswith(b"\x89PNG"))
        self.assertIn(b"<svg", base64.b64decode(picture["svg"]))
        names = sent()
        self.assertEqual(names[:2], ["First", "Second"])
        self.assertTrue(names[2] == "Voltages" and len(names) == 3, names)
        # A figure left by a script that failed does not turn up in the next one.
        self.assertEqual(self.window.run("import matplotlib.pyplot as plt\nplt.plot([1])\n1/0")[0], "error")
        self.run_ok("import matplotlib.pyplot as plt\nplt.plot([1, 2]); plt.title('Next')")
        self.assertEqual(sent(), ["Next"])

    def test_save_leaves_the_file_name_to_the_window(self):
        self.assertEqual(self.run_ok("vail.study.loads[1].p_mw = 5\nvail.study.save()\nprint(vail.study.path)"), "renamed.vail\n")
        self.assertEqual([m["what"] for m in self.window.asked], ["commit", "save"])
        self.assertEqual((self.window.asked[1]["path"], self.window.asked[1]["base"]), (None, 2))

    def test_without_the_window(self):
        with self.assertRaisesRegex(AttributeError, "vail.open"):
            vail.study
        with self.assertRaises(vail.StudyError):
            vail.view.zoom_to()


LIBRARIES = Path(vail.__file__).parents[1] / "_libraries"


@unittest.skipUnless(LIBRARIES.exists(), "Jedi was not unpacked")
class Assist(unittest.TestCase):
    """Completion, hints, help and checks. The mark | is the cursor."""

    @classmethod
    def setUpClass(cls):
        sys.path.append(str(LIBRARIES))
        import jedi
        from vail import _assist
        cls.cache = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        cls.addClassCleanup(cls.cache.cleanup)
        jedi.settings.cache_directory = cls.cache.name
        cls.assist = _assist.Assistant(jedi, str(LIBRARIES), lambda: False)
        cls.assist.set_study(vail.sample("6-bus")._core.to_text())

    def place(self, code):
        code = "import vail\nstudy = vail.study\n" + code
        at = code.index("|")
        return code[:at] + code[at + 1:], code.count("\n", 0, at) + 1, at - (code.rfind("\n", 0, at) + 1), None

    def offered(self, code, **options):
        return [i["text"] for i in self.assist.complete(*self.place(code), **options)["items"]]

    def test_a_damaged_cache_is_replaced(self):
        from parso.cache import parser_cache
        code = "import textwrap\ntextwrap.ded"
        request = {"code": code, "line": 2, "column": 12, "path": None}
        self.assist.answer("complete", request)
        files = list(Path(self.cache.name).rglob("*.pkl"))
        self.assertTrue(files)
        for file in files:
            file.write_bytes(file.read_bytes()[:20])
        parser_cache.clear()
        self.assertEqual([i["text"] for i in self.assist.answer("complete", request)["items"]], ["dedent"])

    def test_members(self):
        self.assertEqual(self.offered("study.lines[1].x1|"), ["x1_pu"])
        self.assertEqual(self.offered("for b in study.buses:\n    b.base|"), ["base_kv"])
        self.assertEqual(self.offered("study.fault_cases['x'].run().am|"), ["amps"])
        self.assertEqual(self.offered("print(f'{study.lines[1].x1|}')"), ["x1_pu"])
        self.assertEqual(self.offered("x = [b for b in study.buses if b.base|]"), ["base_kv"])
        self.assertEqual(self.offered("x = [b.base| for b in study.buses.where(area=1) if b.area]"), ["base_kv"])
        self.assertNotIn("_core", self.offered("study.|"))
        self.assertIn("_core", self.offered("study._|"))
        self.assertNotIn("os", self.offered("vail.|"))
        self.assertIn("view", self.offered("vail.|"))

    def test_names_and_values(self):
        self.assertEqual(self.offered('study.lines["ckt|"]'), ["LINE_2_3_CKT1", "LINE_2_3_CKT2"])
        self.assertEqual(self.offered('study.fault("solar|")'), ["SOLAR_138"])
        self.assertEqual(self.offered('study.lines.add(bus_from="solar|")'), ["SOLAR_138"])
        self.assertEqual(self.offered('study.loads[1].bus = "solar|"'), ["SOLAR_138"])
        self.assertIn("AUTO_T2", self.offered('study.power_flow().branches["|"]'))
        self.assertEqual(self.offered('study.fault(1, type="3|"'), ["3LG", "3L"])
        self.assertEqual(self.offered('study.buses[1].type = "|"'), ["PQ", "PV", "Slack", "Isolated"])
        self.assertEqual(self.offered('vail.view.split("|")'), ["beside", "below"])
        self.assertEqual(self.offered('print("stu|")'), [])
        self.assertEqual(self.offered('study.relays["rg1|"]'), ["RG1_SUBA_L1"])
        self.assertEqual(self.offered('study.fault(1).relays["rg1|"]'), ["RG1_SUBA_L1"])
        self.assertEqual(self.offered('study.relays[1].overcurrent["|"]'), ["67N", "67P"])
        self.assertEqual(self.offered('r = study.relays[1]\nr.zones["z1|"]'), ["Z1G", "Z1P"])
        self.assertEqual(self.offered('study.relays[1].overcurrent["67P"].curve = "u|"')[:5], ["U1", "U2", "U3", "U4", "U5"])
        self.assertEqual(self.offered('study.relays[1].zones.add("Z3", loop_type="|"'), ["phase", "ground"])
        self.assertEqual(self.offered('study.relays.add("ckt1|"'), ["LINE_2_3_CKT1"])
        self.assertEqual(self.offered("# study.|"), [])
        self.assertEqual(self.offered("x = 1|"), [])

    def test_arguments(self):
        self.assertEqual(self.offered("study.fault(1, r_|"), ["r_ohm="])
        self.assertEqual(self.offered("x = |"), [])
        self.assertIn("study", self.offered("x = |", forced=True))
        hint = self.assist.hint(*self.place("study.fault(1, |)"))
        self.assertEqual((hint["name"], hint["index"], hint["result"]), ("fault", 1, "Fault"))
        self.assertEqual(hint["parameters"][1], 'type: FaultType = "3LG"')
        self.assertEqual(self.assist.hint(*self.place("x = 1|")), {})

    def test_relay_members(self):
        self.assertEqual(self.offered("study.relays[1].overcurrent['x'].time_d|"), ["time_dial"])
        self.assertEqual(self.offered("for z in study.relays[1].zones:\n    z.reach|"), ["reach_ohms"])
        self.assertEqual(self.offered("study.check_coordination()[0].margin|"), ["margin_sec"])
        self.assertEqual(self.offered("study.fault(1).relays[1].fast|"), ["fastest"])

    def test_help(self):
        self.assertEqual(self.assist.help(*self.place("study.buses[1].base_|kv")),
                         {"title": "base_kv: float", "doc": "Nominal line-to-line voltage, kV."})
        self.assertEqual(self.assist.help(*self.place("study.power_flow().losses|_mw"))["doc"], "Total real power losses, MW.")
        self.offered("study.power_f|")
        self.assertIn("Solve the power flow", self.assist.describe(0)["doc"])
        self.assertEqual(self.assist.definition(*self.place("def g(): pass\ng|()")), {"line": 3})
        self.assertTrue(self.assist.definition(*self.place("study.fau|lt(1)"))["library"])

    def test_checks(self):
        def found(code):
            return [(p["line"], p["column"], p["length"], p["error"]) for p in self.assist.check("import vail\ns = vail.study\n" + code, None)["problems"]]
        self.assertEqual(found("x = ("), [(3, 4, 1, True)])
        self.assertEqual(found("é = s.buses[1].nam"), [(3, 15, 3, False)])
        self.assertEqual(found("s.buses[1].base_kvv = 3"), [(3, 11, 8, False)])
        self.assertEqual(found("import math\nmath.foo\ns.path.foo\ns.lines[1].x1_pu *= 2\nprint(s.buses[1].name.upper(), s.lines[1].bus_from.name)\n"
                               "for p in s.sweep(s.buses):\n    print(p.amps, p.at, p.current.a)\nvail.view.show(s.fault(1))\nunknown.thing"), [])
        self.assertIn("'base_kv'", self.assist.check("import vail\nvail.study.buses[1].base_kvv", None)["problems"][0]["text"])


class Solving(unittest.TestCase):
    def test_power_flow_balances(self):
        for name in ("6-bus", "14-bus"):
            study = vail.sample(name)
            before = study._core.to_text()
            flow = study.power_flow()
            self.assertTrue(flow.converged)
            self.assertEqual(study._core.to_text(), before)
            self.assertAlmostEqual(sum(b.losses_mw for b in flow.branches), flow.losses_mw, 9)
            for bus in study.buses:
                if any(e.kind in ("shunt", "inverter") for e in bus.equipment):
                    continue
                into = sum(flow.branches[e].ends_mva[i] for e in bus.equipment if e in flow.branches
                           for i, field in enumerate(("bus_from", "bus_to") if e.kind == "line" else ("bus_primary", "bus_secondary"))
                           if getattr(e, field) == bus)
                b = flow.buses[bus]
                supplied = complex(b.generation_mw - b.load_mw, b.generation_mvar - b.load_mvar)
                self.assertLess(abs(supplied - into), 0.01, (name, bus))

    def test_power_flow_conditions(self):
        study = vail.sample("14-bus")
        normal = study.power_flow()
        heavy = study.power_flow(load_scale=1.2)
        self.assertAlmostEqual(heavy.load_mw, 1.2 * normal.load_mw, 6)
        line = study.lines[1]
        out = study.power_flow(outages=[line])
        self.assertNotIn(line, out.branches)
        with self.assertRaisesRegex(vail.StudyError, "out of service"):
            out.branches[line]
        line.in_service = False
        self.assertAlmostEqual(out.losses_mw, study.power_flow().losses_mw, 6)
        self.assertEqual(normal.buses[3].name, study.buses[3].name)

    def test_three_winding_flow(self):
        study = vail.new()
        a, b, c = study.buses.add(138.0), study.buses.add(69.0), study.buses.add(13.8)
        study.generators.add(a, xd_sub_pu=0.1, x2_pu=0.1, x0_pu=0.1)
        unit = study.transformers3.add(a, b, c, z1_p_pu=0.01 + 0.1j, z1_s_pu=0.01 + 0.1j, z1_t_pu=0.01 + 0.1j,
                                       z0_p_pu=0.1j, z0_s_pu=0.1j, z0_t_pu=0.1j)
        study.loads.add(b, p_mw=40, q_mvar=10)
        study.loads.add(c, p_mw=15, q_mvar=5)
        flow = study.power_flow()
        self.assertTrue(flow.converged)
        ends = flow.branches[unit].ends_mva
        self.assertAlmostEqual(ends[1], -(40 + 10j), 3)
        self.assertAlmostEqual(ends[2], -(15 + 5j), 3)
        self.assertAlmostEqual(flow.generation_mw, 55 + flow.losses_mw, 3)
        self.assertGreater(flow.losses_mw, 0.1)

    def test_faults_match_the_cpp_tests(self):
        study = synchronous_six_bus()
        self.assertAlmostEqual(study.fault(3, "3LG").amps, 3823.0, 1)
        self.assertAlmostEqual(study.fault(3, "1LG").amps, 4291.3, 1)

    def test_fault_against_hand_calculation(self):
        study = radial()
        base = 100e3 / (math.sqrt(3) * 138.0)
        line = study.lines["TIE"]
        for at, z1, z0 in ((study.buses["SOURCE"], 0.1, 0.1), (line.point(50), 0.2, 0.35), (study.buses["END"], 0.3, 0.6),
                           (line.open_end("to"), 0.3, 0.6)):
            with self.subTest(str(at)):
                self.assertAlmostEqual(study.fault(at, "3LG").amps, base / z1, 3)
                self.assertAlmostEqual(study.fault(at, "1LG-B").ground_amps, 3 * base / (2 * z1 + z0), 3)
                self.assertAlmostEqual(study.fault(at, "LL").amps, math.sqrt(3) * base / (2 * z1), 3)
        ohms = 138.0**2 / 100.0
        self.assertAlmostEqual(study.fault(line.point(50), "3LG", r_ohm=0.2 * ohms).amps, base / abs(0.2 + 0.2j), 3)
        fault = study.fault(line.point(50), "1LG")
        self.assertAlmostEqual(abs(fault.branches[line].start.a), fault.amps, 3)
        self.assertLess(fault.branches[line].end.highest, 0.01)
        self.assertEqual(len(fault.buses), 2)
        self.assertEqual(len(fault.branches), 1)

    def test_currents_add_up_at_the_fault(self):
        study = synchronous_six_bus()
        bus = study.buses[3]
        for type in ("3LG", "2LG", "1LG", "LL-CA"):
            fault = study.fault(bus, type)
            total = vail.Phasors(0, 0, 0)
            for item in bus.equipment:
                if item in fault.sources:
                    total += fault.sources[item].current
                elif item in fault.branches:
                    total += -(fault.branches[item].start if item.values().get("bus_from", item.values().get("bus_primary")) == bus
                               else fault.branches[item].end)
            for phase in "abc":
                self.assertLess(abs(getattr(total, phase) - getattr(fault.current, phase)), 0.5, (type, phase))

    def test_sweep_matches_single_faults(self):
        study = vail.sample("6-bus")
        line, out = study.lines[1], study.lines[2]
        sweep = study.sweep([*study.buses, *line.points([25, 75])], ["3LG", "1LG"], outages=[None, out, line])
        self.assertEqual(len(sweep), (6 + 2) * 2 * 2 + 6 * 2)
        for p in sweep:
            outages = [o for o in (line, out) if o.name == p.outage]
            self.assertAlmostEqual(p.amps, study.fault(p.at, p.type, outages=outages).amps, 6)
        self.assertEqual(sweep.highest.amps, max(sweep.table()["amps"]))

    def test_problems_are_explained(self):
        study = radial(x1_pu=0.0)
        with self.assertRaisesRegex(vail.StudyError, "cannot be solved yet"):
            study.fault("END")
        self.assertTrue(any(p.blocks for p in study.check("faults")))
        study = radial()
        line = study.lines["TIE"]
        for at, type in ((line, "3LG"), (99, "3LG"), (1, "4LG"), ("NOPE", "3LG")):
            with self.assertRaises(vail.StudyError):
                study.fault(at, type)
        with self.assertRaises(vail.StudyError):
            line.point(0)
        with self.assertRaisesRegex(vail.StudyError, "out of service"):
            study.fault(line.point(50), outages=[line])

    def test_fault_from_power_flow(self):
        study = vail.sample("14-bus")
        flow = study.power_flow()
        fault = study.fault(4, "3LG", from_power_flow=True)
        self.assertNotAlmostEqual(fault.amps, study.fault(4, "3LG").amps, 0)
        self.assertLess(fault.buses[4].voltage.highest, 1e-6)
        self.assertTrue(flow.converged)

    def test_open_conductors(self):
        study = vail.sample()
        fault = study.fault(study.lines[1].point(30), "1OPEN-B")
        self.assertLess(abs(fault.current.b), 1e-6)
        self.assertGreater(abs(fault.current.a), 100)
        two = study.fault(study.lines[1].point(30), "2OPEN")  # phases B and C
        self.assertLess(max(abs(two.current.b), abs(two.current.c)), 1e-6)
        swept = study.sweep(study.lines[1].point(30), ["1OPEN-B", "3LG"], from_power_flow=True)
        self.assertAlmostEqual(swept[0].amps, fault.amps, 6)
        with self.assertRaisesRegex(vail.StudyError, "from_power_flow"):
            study.sweep(study.lines, ["1OPEN"])
        for place in (study.buses[2], study.lines[1].open_end("from")):
            with self.assertRaisesRegex(vail.StudyError, "point on a line"):
                study.fault(place, "1OPEN")

        # A case keeps it, and turns what else it needs on.
        case = study.fault_cases.add("Broken jumper", study.lines[1].point(30), type="1OPEN-B")
        self.assertTrue(case.from_power_flow)
        self.assertEqual(case.at, study.lines[1].point(30))
        self.assertAlmostEqual(case.run().amps, fault.amps, 6)
        with self.assertRaises(vail.StudyError):
            case.at = study.buses[2]
        case.type = "1LG"
        self.assertEqual((case.type, case.at), ("1LG-A", study.lines[1].point(30)))
        self.assertGreater(case.run().amps, 1000)

    def test_breakers_of_a_transformer(self):
        study = vail.sample()
        study.transformers[2].breaker_secondary_closed = False
        self.assertTrue([p for p in study.check() if p.blocks])  # the 230 kV part has no swing bus
        study.transformers[2].breaker_secondary_closed = True
        study.transformers[1].breaker_secondary_closed = False
        self.assertLess(study.fault(study.buses[2]).amps, vail.sample().fault(2).amps)

    def test_inverter_at_low_voltage(self):
        study = vail.sample()
        inverter = study.inverters[1]
        self.assertEqual(inverter.low_voltage_mode, "hold angle")
        before = study.fault(6).sources[inverter].current.positive
        inverter.low_voltage_mode = "cease"
        self.assertGreater(abs(before), 300)
        self.assertLess(abs(study.fault(6).sources[inverter].current.positive), 1e-6)

    def test_nothing_changes_without_fault_current(self):
        study = vail.sample("6-bus")
        study.inverters[1].p_mw = 60
        flow = study.power_flow()
        fault = study.fault(3, "3LG", r_ohm=1e7, from_power_flow=True)
        for bus in study.buses:
            self.assertAlmostEqual(abs(fault.buses[bus].voltage.positive), flow.buses[bus].v_pu, 3)

    def test_inverter_cut_off_from_the_grid_stops(self):
        study = vail.sample("6-bus")
        inverter = study.inverters[1]
        tie = inverter.bus.lines[0]
        for from_flow in (False, True):
            for end in ("from", "to"):
                fault = study.fault(tie.open_end(end), "1LG", from_power_flow=from_flow)
                self.assertLess(max(b.voltage.highest for b in fault.buses), 5.0)

    def test_coupled_lines_match_hand_calculation(self):
        study = radial()
        source, end = study.buses
        tie = study.lines["TIE"]
        twin = study.lines.add(source, end, name="TWIN", x1_pu=0.2, x0_pu=0.5)
        spare = study.lines.add(source, study.buses.add(138.0), x1_pu=0.1, x0_pu=0.3)
        study.mutuals.add(tie, twin, xm0_pu=0.2)
        base = 100e3 / (math.sqrt(3) * 138.0)
        fault = study.fault(end, "1LG")  # Z1 = 0.1 + 0.2/2, Z0 = 0.1 + (0.5 + 0.2)/2
        self.assertAlmostEqual(fault.amps, 3 * base / (0.2 + 0.2 + 0.45), 3)
        self.assertAlmostEqual(abs(fault.branches[twin].start.zero), fault.amps / 6, 3)
        self.assertLess(fault.branches[spare].start.highest, 1e-3)

    def test_large_network(self):
        study, side = vail.new(), 40
        for _ in range(side * side):
            study.buses.add(138.0)
        for i in range(side * side):
            for j in ([i + 1] if (i + 1) % side else []) + ([i + side] if i + side < side * side else []):
                study.lines.add(i + 1, j + 1, r1_pu=0.002, x1_pu=0.02, r0_pu=0.006, x0_pu=0.06)
        for i in range(1, side * side, 10):
            study.generators.add(i, xd_sub_pu=0.2, x2_pu=0.2, x0_pu=0.1)
        fault = study.fault(side * side // 2, "1LG")
        into = sum((b.ends[0].a if study.lines[b.id].bus_from.id == side * side // 2 else b.ends[1].a)
                   for b in fault.branches if study.buses[side * side // 2] in (study.lines[b.id].bus_from, study.lines[b.id].bus_to))
        self.assertAlmostEqual(abs(into), fault.amps, 2)

    def test_other_python_threads_run_while_solving(self):
        study = vail.sample("14-bus")
        ticks, done = [0], threading.Event()

        def tick():
            while not done.wait(0.0005):
                ticks[0] += 1

        thread = threading.Thread(target=tick)
        thread.start()
        study.sweep(list(study.buses) * 200, ["3LG", "1LG"])
        done.set()
        thread.join()
        self.assertGreater(ticks[0], 3)


class Grounding(unittest.TestCase):
    def setUp(self):
        self.study = study = vail.new()
        a, b, c, d = (study.buses.add(kv, name=n) for kv, n in ((230, "HV"), (69, "LV"), (13.8, "TERT"), (69, "END")))
        study.generators.add(a, xd_sub_pu=0.05, x2_pu=0.05, x0_pu=0.04)
        self.auto = study.transformers3.add(a, b, c, name="T3", z1_p_pu=0.05j, z1_s_pu=0.03j, z1_t_pu=0.15j, z0_p_pu=0.05j, z0_s_pu=0.03j,
                                            z0_t_pu=0.15j, conn_primary="auto", conn_secondary="auto", conn_tertiary="delta-lagging")
        self.line = study.lines.add(b, d, name="L1", x1_pu=0.1, x0_pu=0.3)

    def test_grounding_bank(self):
        study, end = self.study, self.study.buses["END"]
        before = study.fault(end, "1LG").amps
        bank = study.grounding_banks.add("END", 0.2, rn_pu=0.01)
        self.assertEqual((bank.name, bank.bus, bank.kind), ("ZZ1", end, "grounding_bank"))
        self.assertIn(bank, end.equipment)
        fault = study.fault(end, "1LG")
        self.assertGreater(fault.amps, before)
        neutral, = (n for n in fault.neutrals if n.kind == "grounding_bank")
        self.assertEqual((neutral.name, neutral.end), ("ZZ1", "neutral"))
        # What comes up by the neutrals is what goes down at the fault, and the bus takes what the line does not bring.
        line = fault.branches[self.line].end
        self.assertAlmostEqual(abs(neutral.current - line.zero * 3), fault.amps, places=3)
        self.assertEqual(len(fault.neutral_table()), len(fault.neutrals))
        self.assertAlmostEqual(study.fault(end, "1LG", outages=bank).amps, before, places=6)
        self.assertEqual(vail.from_text(study._core.to_text()).grounding_banks[1].values().keys(), bank.values().keys())
        relay = study.relays.add(bank, "neutral")
        bank.remove()
        self.assertFalse(relay.exists)

    def test_warnings(self):
        study = vail.sample("6-bus")
        swing = next(b for b in study.buses if b.type == "Slack")
        source = next(g for g in study.generators if g.bus == swing)
        source.q_min_mvar, source.q_max_mvar = -9999, 9999
        flow = study.power_flow()
        self.assertFalse([w for w in flow.warnings if "swing" in w])
        source.q_max_mvar = flow.buses[swing].generation_mvar - 5
        source.q_min_mvar = source.q_max_mvar - 50
        flow = study.power_flow()
        self.assertTrue(flow.converged)
        self.assertRegex(flow.warnings[-1], "swing bus needs .* more than the limit of")
        self.assertFalse([w for w in study.power_flow(q_limits=False).warnings if "swing" in w])

    def test_differential_says_why(self):
        study = vail.sample("6-bus")
        near, far = study.relays[1], study.relays[2]
        d = near.differential.add("87L", pickup_diff_sec_amps=1, ct_primary_amps=800)

        def seen():
            return next(e for e in study.fault(study.lines[1].point(50), "3LG").relays[near].elements if e.element == "87L")

        self.assertEqual((seen().silent, seen().operates), ("it has no relay at the other end", False))
        self.assertIn("silent", repr(seen()))
        d.remote_relay = far
        self.assertEqual((seen().silent, seen().operates), ("", True))
        d.second_remote_relay = study.relays[3]
        self.assertIn("more relays", seen().silent)

    def test_relays_on_windings_and_neutrals(self):
        study, auto = self.study, self.auto
        self.assertEqual([study.relays.add(auto, e).bus.name for e in ("primary", "secondary", "tertiary")], ["HV", "LV", "TERT"])
        ground = study.relays.add("T3", "neutral", name="T3N")
        self.assertEqual((ground.branch, ground.end, ground.bus.name), (auto, "neutral", "HV"))
        curve = ground.overcurrent.add("51N", curve="definite time", pickup_sec_amps=0.5, time_dial=0.6, min_definite_time_sec=0.6, ct_primary_amps=600)
        self.assertEqual(curve.quantity, "3I0")
        fault = study.fault("END", "1LG")
        neutral, = (n for n in fault.neutrals if n.id == auto.id)
        element, = (e for r in fault.relays for e in r.elements if e.relay == "T3N")
        self.assertAlmostEqual(element.amps, neutral.amps, places=3)
        self.assertEqual(element.time_sec, 0.6)
        self.assertEqual(study.relays.add(self.line, "from").end, "from")
        before = study._core.to_text()
        for i, bad in enumerate([
            lambda: study.relays.add(auto, "primary neutral"),  # it has only one
            lambda: study.relays.add(auto, "from"),
            lambda: study.relays.add(self.line, "neutral"),
            lambda: ground.zones.add("Z1"),
            lambda: setattr(curve, "quantity", "phase"),
            lambda: setattr(ground, "branch", self.line),
            lambda: study.case_studies.add("X", terminals=[(auto, "left")]),
        ]):
            with self.subTest(i), self.assertRaises(vail.StudyError):
                bad()
            self.assertEqual(study._core.to_text(), before)
        ends = [t.end for t in study.case_studies.add("All", terminals=auto).terminals]
        self.assertEqual(ends, ["primary", "secondary", "tertiary", "neutral"])


class Output(unittest.TestCase):
    def test_table(self):
        table = vail.Table(("name", "amps"), [("A, 1", 2.5), ("B", None), ("Ü", 9.0)])
        self.assertEqual(table.sort("amps", descending=True)["name"], ["Ü", "A, 1", "B"])
        self.assertEqual(len(table.where(lambda r: r["amps"] == 9.0)), 1)
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "out.csv"
            table.to_csv(path)
            self.assertEqual(path.read_text(encoding="utf-8-sig").splitlines(), ["name,amps", '"A, 1",2.5', "B,", "Ü,9.0"])

    def test_result_tables(self):
        study = vail.sample("6-bus")
        flow, fault = study.power_flow(), study.fault(3, "1LG")
        for table in (flow.bus_table(), flow.branch_table(), fault.bus_table(), fault.branch_table(), study.sweep(study.buses).table(),
                      study.buses.table(), study.lines.table("name", "x1_pu")):
            self.assertGreater(len(table), 0)
            self.assertIn(table.columns[0], str(table))
        self.assertIn("converged", repr(flow))
        self.assertIn("1LG", repr(fault))


    def test_excel(self):
        table = vail.Table(("name", "amps", "ok"), [("A & <b>\x01", 2.5, True), (None, float("inf"), 7)])
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "out.xlsx"
            vail.to_excel(path, {"One": table, "Two & three": table})
            with zipfile.ZipFile(path) as book:
                self.assertIsNone(book.testzip())
                for name in book.namelist():
                    ElementTree.fromstring(book.read(name))
                sheet = ElementTree.fromstring(book.read("xl/worksheets/sheet2.xml"))
                cells = {c.get("r"): "".join(c.itertext()) for c in sheet.iter() if c.tag.endswith("}c")}
                self.assertIn("Two & three", [s.get("name") for s in ElementTree.fromstring(book.read("xl/workbook.xml")).iter()])
            self.assertEqual(cells, {"A1": "name", "B1": "amps", "C1": "ok", "A2": "A & <b>", "B2": "2.5", "C2": "1", "B3": "inf", "C3": "7"})
            for bad in ({}, {"a/b": table}, {"x" * 32: table}, {"One": table, "one": table}):
                with self.assertRaises(vail.StudyError):
                    vail.to_excel(path, bad)


@unittest.skipUnless(importlib.util.find_spec("matplotlib"), "needs matplotlib")
class Plots(unittest.TestCase):
    def setUp(self):
        import matplotlib

        matplotlib.use("agg")
        self.study = vail.sample("6-bus")

    def tearDown(self):
        import matplotlib.pyplot as plt

        plt.close("all")

    def test_voltages_use_the_limits_of_each_bus(self):
        self.study.buses[3].v_max_pu = 0.5
        flow = self.study.power_flow()
        outside = sum(not b.v_min_pu <= b.v_pu <= b.v_max_pu for b in self.study.power_flow().buses)
        self.assertGreater(outside, 0)
        self.assertIn(f"{outside} of 6 outside", flow.plot().get_title("left"))

    def test_loading_shows_the_highest_first(self):
        flow = self.study.power_flow()
        loading = [b.loading_pct for b in flow.branches if b.loading_pct is not None]
        bars = [p.get_width() for p in flow.plot("loading").patches]
        self.assertEqual(bars, sorted(loading, reverse=True))

    def test_sweeps(self):
        line = self.study.lines[1]
        along = self.study.sweep(line.points(range(10, 100, 10)), ["3LG", "1LG"])
        ax = along.plot()
        self.assertEqual([t.get_text() for t in ax.get_legend().get_texts()], ["3LG", "1LG"])
        self.assertEqual(list(ax.lines[0].get_ydata()), [p.amps for p in along if p.type == "3LG"])
        ax = self.study.sweep(self.study.buses, outages=[None, *self.study.lines]).plot(y="i0")
        self.assertEqual(len(ax.get_yticks()), 6)
        many = self.study.sweep(line.points([20, 80]), ["3LG", "1LG", "2LG", "LL"], outages=[None, *self.study.lines]).plot()
        self.assertTrue(any("others" in t.get_text() for t in many.get_legend().get_texts()))
        for bad in (lambda: along.plot(y="volts"), lambda: self.study.sweep(3).plot(x="percent"), lambda: vail.Sweep([]).plot(),
                    lambda: self.study.power_flow().plot("x")):
            with self.assertRaises(vail.StudyError):
                bad()


    def test_curves_and_reach(self):
        study, relay = self.study, self.study.relays[1]
        fault = study.fault(study.lines[1].point(20))
        ax = study.plot_curves([relay, study.relays[2].overcurrent["67P"]], fault)
        texts = [t.get_text() for t in ax.get_legend().get_texts()]
        self.assertEqual(len(texts), 3)
        self.assertIn(f"{fault.relays[relay]['67P'].time_sec:.3f} s", texts[0])
        self.assertIn("does not operate", texts[1])
        doubled = study.plot_curves(relay, base_kv=69)
        self.assertAlmostEqual(doubled.lines[0].get_xdata()[0], 2 * ax.lines[0].get_xdata()[0])
        study.transformers[1].self_cooled_mva = 60
        study.lines[1].update(conductor_kcmil=100, conductor_start_c=75, conductor_limit_c=200)
        ax = study.plot_curves([relay, study.transformers[1], study.lines[1]], fault)
        texts = [t.get_text() for t in ax.get_legend().get_texts()]
        amps = abs(fault.branches[study.lines[1]].start.a)
        self.assertTrue(any(f"damage  {study.lines[1].damage_time(amps):.3f} s" in t for t in texts), texts)
        self.assertEqual(len(study.plot_curves(study.lines[1]).get_legend().get_texts()), 1)
        reach = relay.plot_reach(fault)
        self.assertEqual(len(reach.get_legend().get_texts()), 5)
        relay.zones["Z2P"].update(load_encroachment_enabled=True, load_blocking="blinders", blinder_right_ohms=3)
        whole = relay.plot_reach(fault, blinders=True)
        self.assertEqual(whole.get_xlim(), reach.get_xlim())  # blinders go on without end and leave the axes alone
        self.assertEqual(len(whole.lines), len(reach.lines) + 1)
        path = relay.plot_reach(fault, trajectory=True)
        self.assertTrue({f"{p}%" for p in range(10, 100, 10)} <= {t.get_text() for t in path.texts})
        times = study.plot_times([relay, relay.zones["Z2P"]], fault)
        self.assertEqual([t.get_text() for t in times.get_legend().get_texts()], [str(relay), str(relay.zones["Z2P"])])
        two = study.plot_times(relay, fault, lines=[study.lines[1], study.lines[2]])  # there and back, side by side
        self.assertEqual(two.get_xlabel(), f"{study.lines[1]}, then {study.lines[2]}")
        with self.assertRaises(vail.StudyError):
            study.plot_times(relay, fault, lines=[study.lines[1], study.lines[3]])
        self.assertIn("out of reach", relay.plot_reach(study.fault(study.lines[4].point(90), outages=[study.lines[1]])).get_title("left"))
        new = study.relays.add(study.lines[4], "from")
        new.overcurrent.add("51", ct_primary_amps=600)
        for bad in (lambda: study.plot_curves(relay.zones["Z1P"]), lambda: study.plot_curves([]), lambda: study.plot_curves(new),
                    lambda: new.plot_reach()):
            with self.assertRaises(vail.StudyError):
                bad()


class Compare(unittest.TestCase):
    def test_what_changed(self):
        before = vail.sample("6-bus")
        self.assertEqual(len(vail.compare(before, before.copy())), 0)
        after = before.copy()
        line = after.lines[1]
        line.x1_pu *= 2
        after.lines.add(2, 3, name="NEW", x1_pu=0.1)
        after.loads[1].remove()
        after.buses[6].renumber(60)
        after.relays[1].overcurrent["67P"].pickup_sec_amps = 9
        found = vail.compare(before, after)
        rows = {(r["kind"], r["what"], r["field"]): r for r in found.table()}
        self.assertEqual(rows["Line", "changed", "X1"]["after"], f"{line.x1_pu:.5g} pu")
        self.assertEqual(rows["Bus", "changed", "Number"]["after"], "60")
        self.assertEqual(rows["Overcurrent element", "changed", "Pickup"]["within"], after.relays[1].name)
        self.assertIn(("Line", "added", ""), rows)
        self.assertIn(("Load", "deleted", ""), rows)
        self.assertEqual({c.what for c in found if c.kind == "Line"}, {"added", "changed"})
        self.assertIn("X1: ", str(found))
        self.assertFalse(found.about("drawing"))

    def test_identity(self):
        study = vail.sample("6-bus")
        bus = study.buses[2]
        uid = bus.uid
        with self.assertRaisesRegex(vail.StudyError, "cannot be changed"):
            bus.uid = "other"
        with self.assertRaisesRegex(vail.StudyError, "never changes"):
            study._core.set("bus", 2, {"uid": "other"})
        bus.renumber(20)
        self.assertEqual(bus.uid, uid)
        self.assertEqual(study.buses[20].name, bus.name)
        last = study.lines[4]
        old = last.uid
        last.remove()
        new = study.lines.add(20, 3, x1_pu=0.1)
        self.assertEqual(new.id, 4)
        self.assertNotEqual(new.uid, old)
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "a.vail"
            study.save(path)
            self.assertEqual(vail.open(path).lines[4].uid, new.uid)
            self.assertFalse(vail.compare(path, study))

    def test_file_from_before_identities(self):
        """Made with the last version that had none, after searches for three pairs and all relays."""
        path = Path(__file__).parent / "data" / "version_5.json"
        study = vail.open(path)
        self.assertEqual(vail.open(path).lines[1].uid, study.lines[1].uid)
        searched = [p for p in study.pairs if p.searched]
        self.assertEqual(len(searched), 3)
        stored = [r["searched"] for part in ("pairs", "coverage") for r in json.loads(path.read_text(encoding="utf-8"))[part]]
        self.assertEqual(len(stored), 7)
        # A search of today stores the same fingerprint, so none of them looks out of date.
        for pair in searched:
            pair.find_worst()
        study.find_coverage()
        now = json.loads(study._core.to_text())
        self.assertEqual([r["searched"] for part in ("pairs", "coverage") for r in now[part]], stored)
        found = vail.compare(path, study)
        self.assertEqual([str(c) for c in found], [])
        # The sample calculates the k0 of the parallel line, and compilers round its last digit differently.
        number = lambda text: complex(text.replace(" + j", "+").replace(" - j", "-") + "j")
        fields = [f for c in vail.compare(path, vail.sample("6-bus")).about("model") for f in c.fields]
        other = [f.field for f in fields if f.field != "k0 of the parallel line" or abs(number(f.before) - number(f.after)) > 1e-12]
        self.assertEqual(other, ["Name"])


class Merge(unittest.TestCase):
    def versions(self):
        base = vail.sample("6-bus")
        mine, theirs = base.copy(), base.copy()
        mine.lines[1].x1_pu = 0.09
        mine.lines.add(2, 3, name="MINE", x1_pu=0.1)
        mine.buses[4].name = "A"
        theirs.lines[1].x1_pu = 0.07
        theirs.lines.add(2, 3, name="THEIRS", x1_pu=0.2)
        theirs.buses[5].name = "B"
        return base, mine, theirs

    def test_both_changes(self):
        base, mine, theirs = self.versions()
        result = vail.merge(base, mine, theirs)
        self.assertIsNone(result.study)
        self.assertEqual(len(result.conflicts), 1)
        conflict = result.conflicts[0]
        self.assertEqual((conflict.kind, conflict.label, conflict.mine, conflict.theirs), ("Line", "Impedances", "changed", "changed"))
        self.assertEqual((conflict.values[0].base, conflict.values[0].mine, conflict.values[0].theirs), ("0.08 pu", "0.09 pu", "0.07 pu"))
        self.assertIn("0.09 pu", str(result))
        for choose, x in (("mine", 0.09), ("theirs", 0.07), (lambda c: "mine" if c.kind == "Line" else "theirs", 0.09)):
            result = vail.merge(base, mine, theirs, choose)
            study = result.study
            self.assertEqual(result.conflicts, ())
            self.assertEqual(study.lines[1].x1_pu, x)
            self.assertEqual((study.buses[4].name, study.buses[5].name), ("A", "B"))
            self.assertEqual({"MINE", "THEIRS"} - {line.name for line in study.lines}, set())
            self.assertEqual(study.check(), base.check())
        self.assertEqual(len(vail.merge(base, mine, theirs, lambda c: None).conflicts), 1)
        self.assertEqual(len(vail.merge(base, base, base)), 0)
        for bad in ("ours", lambda c: "both"):
            with self.assertRaisesRegex(vail.StudyError, "mine"):
                vail.merge(base, mine, theirs, bad)

    def test_files(self):
        base, mine, theirs = self.versions()
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "a.vail"
            base.save(path)
            mine = vail.open(path)
            base = mine.copy()
            mine.buses[4].name = "A"
            other = vail.open(path)
            other.buses[5].name = "B"
            other.save(path)
            with self.assertRaisesRegex(vail.StudyError, "vail.merge"):
                mine.save(path)
            result = vail.merge(base, mine, path).study
            other.buses[5].name = "C"
            other.save(path)
            with self.assertRaises(vail.StudyError):  # the file changed again in the meantime
                result.save(path)
            vail.merge(base, mine, path).study.save(path)
            self.assertEqual([vail.open(path).buses[n].name for n in (4, 5)], ["A", "C"])

    def test_history(self):
        with tempfile.TemporaryDirectory() as folder:
            path, copy, sent = (os.path.join(folder, f) for f in ("north.vail", "copy.vail", "sent.vail"))
            study = vail.sample("6-bus")
            first = study.buses[1].name
            self.assertEqual(study.history(), ())
            study.save(path)
            study.buses[1].name = "ONE"
            study.save(name="As sent out")
            study.save()
            versions = study.history()
            self.assertEqual([v.name for v in versions], ["As sent out", ""])
            self.assertIn("ONE", versions[0].what)
            self.assertIn("As sent out", str(versions[0]))
            self.assertIsNotNone(versions[0].at.tzinfo)
            self.assertEqual(versions[1].study().buses[1].name, first)
            self.assertEqual(len(vail.compare(versions[0].study(), study)), 0)

            # A copy goes its own way, and comes back.
            study.save(copy)
            study.buses[2].name = "COPY"
            study.save()
            mine = vail.open(path)
            mine.buses[3].name = "MINE"
            mine.save()
            both = vail.bring_in(mine, copy).study
            self.assertEqual([both.buses[n].name for n in (1, 2, 3)], ["ONE", "COPY", "MINE"])
            both.save()
            self.assertEqual(both.history()[0].brought, ("copy.vail",))
            self.assertEqual(len(both.history()), 4)
            with self.assertRaisesRegex(vail.StudyError, "in common"):
                vail.bring_in(mine, vail.sample("14-bus"))

            # Export the saved version, and only that.
            both.buses[1].name = "LATER"
            with self.assertRaisesRegex(vail.StudyError, "Save"):
                both.export(sent)
            both.save()
            with self.assertRaisesRegex(vail.StudyError, "itself"):
                both.export(path)
            both.export(sent)
            out = vail.open(sent)
            self.assertEqual((out.buses[1].name, len(out.history())), ("LATER", 1))
            out.buses[1].name = "AGAIN"
            with self.assertRaisesRegex(vail.StudyError, "exported"):
                out.save()

            both.clear_history()
            self.assertEqual(len(both.history()), 5)
            both.save()
            left = vail.open(path).history()
            self.assertEqual([v.cleared for v in left], [0, 5])
            with gzip.open(path, "rt", encoding="utf-8") as file:
                self.assertNotIn("As sent out", file.read())

    def test_compressed_files(self):
        """A .vail file is gzip, so this compares with another program that has it."""
        import random
        with tempfile.TemporaryDirectory() as folder:
            path, plain = Path(folder) / "nörth.vail", Path(folder) / "north.json"
            study = vail.sample("6-bus")
            study.save(path)
            study.loads[1].p_mw = 91
            study.save()
            study.save(plain)
            text = gzip.decompress(path.read_bytes())
            self.assertEqual(json.loads(text)["loads"][0]["p_mw"], 91)
            self.assertTrue(plain.read_bytes().startswith(b"{"))
            self.assertLess(path.stat().st_size * 4, len(text))
            for level in range(10):
                path.write_bytes(gzip.compress(text, level))
                self.assertEqual(vail.open(path).loads[1].p_mw, 91)
                self.assertEqual(len(vail.open(path).history()), 2)
            # Names with all kinds of letters, through the one and back through the other.
            chance = random.Random(4)
            for _ in range(60):
                for bus in study.buses:
                    bus.name = "".join(chr(chance.choice((chance.randrange(32, 127), chance.randrange(0xA1, 0xD800)))) for _ in range(chance.randrange(1, 60)))
                study.save(path)
                names = [b["name"] for b in json.loads(gzip.decompress(path.read_bytes()))["buses"]]
                self.assertEqual(names, [b.name for b in study.buses])

    def test_issued(self):
        with tempfile.TemporaryDirectory() as folder:
            path, sent = (os.path.join(folder, f) for f in ("north.vail", "north - issued.vail"))
            study = vail.sample("6-bus")
            study.pairs.find_worst()
            with self.assertRaisesRegex(vail.StudyError, "Save"):
                study.issue(sent)
            study.save(path)
            self.assertIsNone(study.issued)
            with self.assertRaisesRegex(vail.StudyError, "not an issued"):
                study.check_issued()
            self.assertIn("Nobody accepted", " ".join(study.issue(sent)))
            with self.assertRaisesRegex(vail.StudyError, "another name"):
                study.issue(sent)

            out = vail.open(sent)
            self.assertTrue(out.issued.intact and out.issued.vail and out.issued.at.tzinfo)
            self.assertEqual(len(out.issued.table()), len(out.issued.results))
            check = out.check_issued()
            self.assertTrue(check.same and not check.searched and len(check) == len(out.issued.results))
            self.assertEqual(str(check), "All results are the same.")
            with self.assertRaisesRegex(vail.StudyError, "exported"):
                out.buses[1].name = "OTHER"
                out.save()

            for g in study.generators:
                g.xd_sub_pu *= 2
            study.save()
            for model in (study, path):
                check = out.check_issued(model)
                self.assertTrue(check.search_again and check.changed() and not check.same)
            self.assertTrue(all(r.issued and r.now and r.issued != r.now for r in check.changed() if r.state == "changed"))
            self.assertTrue(out.check_issued(study, search=True).searched)


class Generated(unittest.TestCase):
    def test_equipment_classes_are_up_to_date(self):
        spec = importlib.util.spec_from_file_location("generate_equipment", TOOLS / "generate_equipment.py")
        tool = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(tool)
        self.assertEqual(tool.generate(_core.schema()), tool.TARGET.read_text(encoding="utf-8"),
                         "Run python/tools/generate_equipment.py")


if __name__ == "__main__":
    unittest.main()
