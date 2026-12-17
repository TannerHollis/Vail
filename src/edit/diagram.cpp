#include <vail/core/schematic_layout.hpp>
#include <vail/edit/diagram.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>

namespace vail::diagram {

namespace {

constexpr Real kStub = 20.0;       // shortest run straight out of a bar
constexpr Real kLanePitch = 10.0;  // spacing of parallel branches
constexpr Real kLoopReach = 70.0;  // how far a branch between stacked buses swings out; fits a flow label
constexpr int kMaxLane = 12;
constexpr Real kBranchPitch = 20.0;
constexpr Real kEquipmentPitch = 50.0;

DiagramPoint swapped(DiagramPoint p) noexcept { return {p.y, p.x}; }

/// Both bars vertical, so the branch leaves and arrives horizontally.
std::vector<DiagramPoint> between_vertical_bars(DiagramPoint a, DiagramPoint b, int lane) {
    if (std::abs(a.y - b.y) < 0.5 && std::abs(a.x - b.x) > 0.5) return {a, b};
    const Real shift = lane * kLanePitch;
    const Real x = (std::abs(a.x - b.x) >= 2.0 * kStub)
        ? std::clamp(snap(0.5 * (a.x + b.x)) + shift, std::min(a.x, b.x) + 0.5 * kStub, std::max(a.x, b.x) - 0.5 * kStub)
        : (lane >= 0 ? std::max(a.x, b.x) + kLoopReach + shift : std::min(a.x, b.x) - kLoopReach + shift + kLanePitch);
    return {a, {x, a.y}, {x, b.y}, b};
}

/// One thing that needs a place along a bus bar.
struct Slot {
    Real* offset;
    Real sort_key;
    Real pitch;
};

template <class F>
void for_each_equipment(NetworkModel& net, F&& f) {
    for (auto& e : net.generators_mut()) f(e);
    for (auto& e : net.ibrs_mut()) f(e);
    for (auto& e : net.loads_mut()) f(e);
    for (auto& e : net.shunts_mut()) f(e);
    for (auto& e : net.grounding_banks_mut()) f(e);
}

struct Box {
    Real left, top, right, bottom;

    [[nodiscard]] bool meets(const Box& o) const noexcept {
        return left < o.right && o.left < right && top < o.bottom && o.top < bottom;
    }
};

Box box_around(DiagramPoint a, DiagramPoint b, Real margin) noexcept {
    return {std::min(a.x, b.x) - margin, std::min(a.y, b.y) - margin, std::max(a.x, b.x) + margin, std::max(a.y, b.y) + margin};
}

struct Run {
    DiagramPoint a, b;
};

/// Something a branch should not be drawn across.
struct Obstacle {
    Box box;
    Real cost;
    int bar_of = 0; // the bus, when this is its bar
};

void add_runs(std::vector<Run>& runs, const std::vector<DiagramPoint>& path) {
    for (std::size_t i = 1; i < path.size(); ++i) runs.push_back({path[i - 1], path[i]});
}

/// How badly two runs interfere: on top of each other, too close to tell apart, or crossing.
Real interference(const Run& r, const Run& s) noexcept {
    const bool r_vertical = std::abs(r.a.x - r.b.x) < 0.5;
    const bool s_vertical = std::abs(s.a.x - s.b.x) < 0.5;
    if (r_vertical != s_vertical) return box_around(r.a, r.b, 0.5).meets(box_around(s.a, s.b, 0.5)) ? 3.0 : 0.0;
    const Box p = box_around(r.a, r.b, 0.0);
    const Box q = box_around(s.a, s.b, 0.0);
    const Real shared = r_vertical ? std::min(p.bottom, q.bottom) - std::max(p.top, q.top)
                                   : std::min(p.right, q.right) - std::max(p.left, q.left);
    const Real apart = r_vertical ? std::abs(r.a.x - s.a.x) : std::abs(r.a.y - s.a.y);
    if (shared < -0.5 || apart > 15.0) return 0.0;
    return apart < 5.0 ? 200.0 : (shared > 0.5 ? 20.0 : 0.0);
}

std::vector<Obstacle> obstacles_of(const NetworkModel& net) {
    std::vector<Obstacle> found;
    const auto text_width = [](std::size_t characters) { return 5.5 * static_cast<Real>(characters); };
    for (const Bus& b : net.buses()) {
        const DiagramPoint start = bar_point(b, -b.bar_length);
        found.push_back({box_around(start, bar_point(b, b.bar_length), 8.0), 200.0, b.id});
        const Real width = std::max(text_width(b.name.size() + 4), 80.0);
        found.push_back({b.bar_vertical ? Box{start.x - 0.5 * width, start.y - 46.0, start.x + 0.5 * width, start.y - 2.0}
                                        : Box{start.x - 9.0 - width, start.y - 20.0, start.x - 9.0, start.y + 20.0}, 40.0});
    }
    const auto hanging = [&](const auto& items) {
        for (const auto& e : items) {
            const Bus& b = net.bus_by_id(e.bus_id);
            const DiagramPoint at = bar_point(b, e.graphic.offset);
            const Real side = e.graphic.side;
            const Real width = text_width(std::max<std::size_t>(e.name.size(), 14));
            const auto out = [&](Real d) { return b.bar_vertical ? DiagramPoint{at.x + side * d, at.y} : DiagramPoint{at.x, at.y + side * d}; };
            found.push_back({box_around(out(1.0), out(44.0), 11.0), 60.0});
            found.push_back({b.bar_vertical ? box_around(out(49.0), out(49.0 + width), 13.0)
                                            : box_around({at.x - 0.5 * width, out(49.0).y}, {at.x + 0.5 * width, out(76.0).y}, 0.0), 30.0});
        }
    };
    hanging(net.generators());
    hanging(net.ibrs());
    hanging(net.loads());
    hanging(net.shunts());
    hanging(net.grounding_banks());
    return found;
}

} // namespace

Real snap(Real v) noexcept { return std::round(v / kGrid) * kGrid; }

DiagramPoint bar_point(const Bus& bus, Real offset) noexcept {
    const Real half = 0.5 * std::max(bus.bar_length, kMinBarLength);
    const Real d = std::clamp(offset, -half, half);
    return bus.bar_vertical ? DiagramPoint{bus.pos_x, bus.pos_y + d} : DiagramPoint{bus.pos_x + d, bus.pos_y};
}

Real offset_near(const Bus& bus, DiagramPoint p) noexcept {
    const Real half = 0.5 * std::max(bus.bar_length, kMinBarLength);
    return std::clamp(snap(bus.bar_vertical ? p.y - bus.pos_y : p.x - bus.pos_x), -half, half);
}

int side_of(const Bus& bus, DiagramPoint p) noexcept {
    return (bus.bar_vertical ? p.x - bus.pos_x : p.y - bus.pos_y) < 0.0 ? -1 : 1;
}

std::vector<DiagramPoint> route(
    DiagramPoint from, bool from_bar_vertical,
    DiagramPoint to, bool to_bar_vertical,
    const std::vector<DiagramPoint>& bends, int lane) {
    if (!bends.empty()) {
        std::vector<DiagramPoint> path{from};
        path.insert(path.end(), bends.begin(), bends.end());
        path.push_back(to);
        return path;
    }
    if (from_bar_vertical && to_bar_vertical) return between_vertical_bars(from, to, lane);
    if (!from_bar_vertical && !to_bar_vertical) {
        auto path = between_vertical_bars(swapped(from), swapped(to), lane);
        for (auto& p : path) p = swapped(p);
        return path;
    }
    const DiagramPoint corner = from_bar_vertical ? DiagramPoint{to.x, from.y} : DiagramPoint{from.x, to.y};
    return {from, corner, to};
}

Lanes choose_lanes(const NetworkModel& net) {
    struct Candidate {
        int id;
        bool transformer;
        const Bus* from;
        const Bus* to;
        const BranchGraphic* graphic;
    };
    std::vector<Candidate> automatic;
    std::vector<Run> drawn;
    const auto path_of = [](const Candidate& c, int lane) {
        return route(bar_point(*c.from, c.graphic->from_offset), c.from->bar_vertical,
                     bar_point(*c.to, c.graphic->to_offset), c.to->bar_vertical, c.graphic->bends, lane);
    };
    const auto sort_in = [&](Candidate c) {
        const bool has_middle_run = c.graphic->bends.empty() && c.from->bar_vertical == c.to->bar_vertical && path_of(c, 0).size() == 4;
        if (has_middle_run) automatic.push_back(c);
        else add_runs(drawn, path_of(c, 0));
    };
    for (const auto& l : net.lines()) sort_in({l.id, false, &net.bus_by_id(l.bus_from), &net.bus_by_id(l.bus_to), &l.graphic});
    for (const auto& x : net.transformers_2w()) {
        sort_in({x.id, true, &net.bus_by_id(x.bus_primary), &net.bus_by_id(x.bus_secondary), &x.graphic});
    }
    for (const auto& x : net.transformers_3w()) {
        const int ends[] = {x.bus_primary, x.bus_secondary, x.bus_tertiary};
        for (std::size_t i = 0; i < 3; ++i) {
            const Bus& b = net.bus_by_id(ends[i]);
            add_runs(drawn, route(bar_point(b, x.graphic.offsets[i]), b.bar_vertical, x.graphic.center, !b.bar_vertical, {}));
        }
    }
    const auto obstacles = obstacles_of(net);

    Lanes lanes;
    for (const Candidate& c : automatic) {
        const auto widest = path_of(c, kMaxLane);
        const auto other = path_of(c, -kMaxLane);
        Box area = box_around(widest.front(), widest.back(), 20.0);
        for (const auto* path : {&widest, &other}) {
            for (const DiagramPoint p : *path) {
                area = {std::min(area.left, p.x - 20.0), std::min(area.top, p.y - 20.0),
                        std::max(area.right, p.x + 20.0), std::max(area.bottom, p.y + 20.0)};
            }
        }
        std::vector<Run> near_runs;
        std::copy_if(drawn.begin(), drawn.end(), std::back_inserter(near_runs),
                     [&](const Run& r) { return area.meets(box_around(r.a, r.b, 0.5)); });
        std::vector<Obstacle> near_obstacles;
        std::copy_if(obstacles.begin(), obstacles.end(), std::back_inserter(near_obstacles), [&](const Obstacle& o) {
            return o.bar_of != c.from->id && o.bar_of != c.to->id && area.meets(o.box);
        });

        int best = 0;
        Real best_cost = 1e18;
        for (int step = 0; step <= 2 * kMaxLane; ++step) {
            const int lane = step % 2 ? (step + 1) / 2 : -step / 2; // 0, 1, -1, 2, -2, ...
            std::vector<Run> runs;
            add_runs(runs, path_of(c, lane));
            Real cost = std::abs(lane);
            for (const Run& r : runs) {
                for (const Run& s : near_runs) cost += interference(r, s);
                for (const Obstacle& o : near_obstacles) {
                    if (o.box.meets(box_around(r.a, r.b, 0.5))) cost += o.cost;
                }
            }
            if (cost < best_cost) {
                best_cost = cost;
                best = lane;
            }
        }
        if (best != 0) (c.transformer ? lanes.transformers : lanes.lines)[c.id] = best;
        add_runs(drawn, path_of(c, best));
    }
    return lanes;
}

void follow_terminal(std::vector<DiagramPoint>& bends, bool from_end, DiagramPoint was, DiagramPoint now) {
    if (bends.empty()) return;
    DiagramPoint& next = from_end ? bends.front() : bends.back();
    if (std::abs(next.y - was.y) < 0.5) next.y = now.y;
    else if (std::abs(next.x - was.x) < 0.5) next.x = now.x;
}

std::vector<DiagramPoint> simplified_bends(const std::vector<DiagramPoint>& path) {
    std::vector<DiagramPoint> kept;
    if (path.size() < 3) return kept;
    DiagramPoint last = path.front();
    for (std::size_t i = 1; i + 1 < path.size(); ++i) {
        const DiagramPoint p = path[i];
        const DiagramPoint next = path[i + 1];
        const Real cross = (p.x - last.x) * (next.y - last.y) - (p.y - last.y) * (next.x - last.x);
        const Real along = (p.x - last.x) * (next.x - p.x) + (p.y - last.y) * (next.y - p.y);
        const bool repeats = std::hypot(p.x - last.x, p.y - last.y) < 0.5;
        if (repeats || (std::abs(cross) < 0.5 && along >= 0.0)) continue;
        kept.push_back(p);
        last = p;
    }
    return kept;
}

void place_missing(NetworkModel& net) {
    layout::SchematicAutoLayout::compute_layout(net, false);

    std::set<int> undrawn;
    for (auto& b : net.buses_mut()) {
        if (b.bar_length > 0.0) continue;
        undrawn.insert(b.id);
        b.bar_vertical = true; // the automatic layout arranges buses in columns
        b.bar_length = kDefaultBarLength;
    }

    for (auto& x : net.transformers_3w_mut()) {
        if (x.graphic.placed) continue;
        const Bus* ends[] = {&net.bus_by_id(x.bus_primary), &net.bus_by_id(x.bus_secondary), &net.bus_by_id(x.bus_tertiary)};
        DiagramPoint c{};
        for (const Bus* b : ends) { c.x += b->pos_x / 3.0; c.y += b->pos_y / 3.0; }
        c = {snap(c.x), snap(c.y)};
        for (const Bus* b : ends) {
            if (std::hypot(b->pos_x - c.x, b->pos_y - c.y) < 80.0) c.y = b->pos_y + 120.0;
        }
        x.graphic.center = c;
    }

    for (auto& bus : net.buses_mut()) {
        const bool fresh = undrawn.count(bus.id) > 0;
        std::vector<Slot> slots;
        std::vector<Real> taken;
        int toward_positive = 0;
        int toward_negative = 0;

        const auto branch = [&](Real& offset, bool placed, DiagramPoint other) {
            (side_of(bus, other) > 0 ? toward_positive : toward_negative) += 1;
            if (placed) taken.push_back(offset);
            else slots.push_back({&offset, bus.bar_vertical ? other.y : other.x, kBranchPitch});
        };
        const auto center = [&net](int id) {
            const Bus& b = net.bus_by_id(id);
            return DiagramPoint{b.pos_x, b.pos_y};
        };
        for (auto& l : net.lines_mut()) {
            if (l.bus_from == bus.id) branch(l.graphic.from_offset, l.graphic.placed, center(l.bus_to));
            if (l.bus_to == bus.id) branch(l.graphic.to_offset, l.graphic.placed, center(l.bus_from));
        }
        for (auto& x : net.transformers_2w_mut()) {
            if (x.bus_primary == bus.id) branch(x.graphic.from_offset, x.graphic.placed, center(x.bus_secondary));
            if (x.bus_secondary == bus.id) branch(x.graphic.to_offset, x.graphic.placed, center(x.bus_primary));
        }
        for (auto& x : net.transformers_3w_mut()) {
            const int ends[] = {x.bus_primary, x.bus_secondary, x.bus_tertiary};
            for (std::size_t i = 0; i < 3; ++i) {
                if (ends[i] == bus.id) branch(x.graphic.offsets[i], x.graphic.placed, x.graphic.center);
            }
        }
        std::stable_sort(slots.begin(), slots.end(), [](const Slot& a, const Slot& b) { return a.sort_key < b.sort_key; });

        const int free_side = toward_positive <= toward_negative ? 1 : -1;
        for_each_equipment(net, [&](auto& e) {
            if (e.bus_id != bus.id) return;
            if (e.graphic.placed) {
                taken.push_back(e.graphic.offset);
            } else {
                e.graphic.side = free_side;
                slots.push_back({&e.graphic.offset, 0.0, kEquipmentPitch});
            }
        });
        if (slots.empty()) continue;

        Real total = 0.0;
        for (const Slot& s : slots) total += s.pitch;
        Real at = -0.5 * total;
        if (fresh) {
            bus.bar_length = std::max(kDefaultBarLength, 2.0 * snap(0.5 * total));
        } else {
            // Keep the existing drawing and continue past the last connection.
            at = taken.empty() ? at : *std::max_element(taken.begin(), taken.end()) + 0.5 * kBranchPitch;
        }
        for (const Slot& s : slots) {
            *s.offset = snap(at + 0.5 * s.pitch);
            at += s.pitch;
        }
        bus.bar_length = std::max(bus.bar_length, 2.0 * snap(at));
    }

    for (auto& l : net.lines_mut()) l.graphic.placed = true;
    for (auto& x : net.transformers_2w_mut()) x.graphic.placed = true;
    for (auto& x : net.transformers_3w_mut()) x.graphic.placed = true;
    for_each_equipment(net, [](auto& e) { e.graphic.placed = true; });
}

} // namespace vail::diagram
