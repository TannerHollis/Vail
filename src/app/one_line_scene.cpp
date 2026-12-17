#include "one_line_scene.hpp"

#include <vail/edit/coupling.hpp>
#include <vail/protection/coordination.hpp>
#include <vail/study/pairs.hpp>

#include <vail/edit/diagram.hpp>

#include <QPainterPathStroker>
#include <QApplication>
#include <QClipboard>
#include <QGraphicsPathItem>
#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace vail::app {

namespace {

constexpr const char* kClipboardType = "application/x-vail-study";
constexpr Real kBusReach = 14.0; // how close to a bar counts as clicking it

template <class T>
T* find_id(std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    return find_id(const_cast<std::vector<T>&>(items), id);
}

/// The ends and drawing of a line or two-winding transformer.
struct Branch {
    int from;
    int to;
    BranchGraphic* graphic;
};

std::optional<Branch> find_branch(NetworkModel& net, Ref ref) {
    if (ref.kind == Kind::Line) {
        if (auto* l = find_id(net.lines_mut(), ref.id)) return Branch{l->bus_from, l->bus_to, &l->graphic};
    } else if (ref.kind == Kind::Transformer2W) {
        if (auto* x = find_id(net.transformers_2w_mut(), ref.id)) return Branch{x->bus_primary, x->bus_secondary, &x->graphic};
    }
    return std::nullopt;
}

/// Reading only; the caller must not write through the result.
std::optional<Branch> read_branch(const NetworkModel& net, Ref ref) {
    return find_branch(const_cast<NetworkModel&>(net), ref);
}

/// The bus and drawing of equipment that hangs from a bus.
struct Hanging {
    int bus;
    EquipmentGraphic* graphic;
};

std::optional<Hanging> find_hanging(NetworkModel& net, Ref ref) {
    const auto get = [&ref](auto& items) -> std::optional<Hanging> {
        if (auto* e = find_id(items, ref.id)) return Hanging{e->bus_id, &e->graphic};
        return std::nullopt;
    };
    switch (ref.kind) {
        case Kind::Generator: return get(net.generators_mut());
        case Kind::Inverter: return get(net.ibrs_mut());
        case Kind::Load: return get(net.loads_mut());
        case Kind::Shunt: return get(net.shunts_mut());
        case Kind::GroundingBank: return get(net.grounding_banks_mut());
        default: return std::nullopt;
    }
}

std::array<int, 3> ends_of(const Transformer3W& x) { return {x.bus_primary, x.bus_secondary, x.bus_tertiary}; }

/// Offsets along a bus bar already used by something.
std::vector<Real> used_offsets(const NetworkModel& net, int bus) {
    std::vector<Real> used;
    const auto branch = [&](int from, int to, const BranchGraphic& g) {
        if (from == bus) used.push_back(g.from_offset);
        if (to == bus) used.push_back(g.to_offset);
    };
    for (const auto& l : net.lines()) branch(l.bus_from, l.bus_to, l.graphic);
    for (const auto& x : net.transformers_2w()) branch(x.bus_primary, x.bus_secondary, x.graphic);
    for (const auto& x : net.transformers_3w()) {
        for (std::size_t i = 0; i < 3; ++i) {
            if (ends_of(x)[i] == bus) used.push_back(x.graphic.offsets[i]);
        }
    }
    const auto hanging = [&](const auto& items) {
        for (const auto& e : items) {
            if (e.bus_id == bus) used.push_back(e.graphic.offset);
        }
    };
    hanging(net.generators());
    hanging(net.ibrs());
    hanging(net.loads());
    hanging(net.shunts());
    hanging(net.grounding_banks());
    return used;
}

/// The free spot on the bar nearest to the wanted one, or the wanted one if the bar is full.
Real free_offset(const NetworkModel& net, const Bus& bus, Real wanted, Real clearance) {
    const auto used = used_offsets(net, bus.id);
    const Real half = 0.5 * std::max(bus.bar_length, diagram::kMinBarLength);
    for (Real d = 0.0; d <= 2.0 * half; d += diagram::kGrid) {
        for (const Real candidate : {wanted + d, wanted - d}) {
            if (std::abs(candidate) > half) continue;
            if (std::none_of(used.begin(), used.end(), [&](Real u) { return std::abs(u - candidate) < clearance; })) {
                return candidate;
            }
        }
    }
    return wanted;
}

Real distance_to_bar(const Bus& bus, QPointF p) {
    const Real half = 0.5 * std::max(bus.bar_length, diagram::kMinBarLength);
    const Real along = bus.bar_vertical ? p.y() - bus.pos_y : p.x() - bus.pos_x;
    const Real across = bus.bar_vertical ? p.x() - bus.pos_x : p.y() - bus.pos_y;
    return std::hypot(std::max(std::abs(along) - half, 0.0), across);
}

Real distance_to_run(QPointF a, QPointF b, QPointF p) {
    const QPointF d = b - a;
    const Real len2 = QPointF::dotProduct(d, d);
    const Real t = len2 > 0.0 ? std::clamp(QPointF::dotProduct(p - a, d) / len2, 0.0, 1.0) : 0.0;
    const QPointF off = p - (a + d * t);
    return std::hypot(off.x(), off.y());
}

/// How far along a path the point nearest to p lies, in percent.
Real percent_along(const std::vector<DiagramPoint>& path, QPointF p) {
    Real total = 0.0;
    Real at = 0.0;
    Real best = 1e18;
    for (std::size_t i = 1; i < path.size(); ++i) {
        const QPointF a = to_qt(path[i - 1]);
        const QPointF d = to_qt(path[i]) - a;
        const Real length = std::hypot(d.x(), d.y());
        if (length <= 0.0) continue;
        const Real t = std::clamp(QPointF::dotProduct(p - a, d) / (length * length), 0.0, 1.0);
        const QPointF off = p - (a + d * t);
        if (const Real distance = std::hypot(off.x(), off.y()); distance < best) {
            best = distance;
            at = total + t * length;
        }
        total += length;
    }
    return total > 0.0 ? 100.0 * at / total : 50.0;
}

/// The part of a path between two places on it, in percent.
std::vector<DiagramPoint> part_of(const std::vector<DiagramPoint>& path, Real from, Real to) {
    if (from > to) std::swap(from, to);
    Real total = 0.0;
    for (std::size_t i = 1; i < path.size(); ++i) total += std::hypot(path[i].x - path[i - 1].x, path[i].y - path[i - 1].y);
    const Real first = from / 100.0 * total, last = to / 100.0 * total;
    std::vector<DiagramPoint> part;
    Real at = 0.0;
    for (std::size_t i = 1; i < path.size(); ++i) {
        const DiagramPoint a = path[i - 1], b = path[i];
        const Real length = std::hypot(b.x - a.x, b.y - a.y);
        if (length <= 0.0) continue;
        const Real start = std::max(first, at), end = std::min(last, at + length);
        if (start <= end) {
            const auto point = [&](Real where) { return DiagramPoint{a.x + (b.x - a.x) * (where - at) / length, a.y + (b.y - a.y) * (where - at) / length}; };
            if (part.empty()) part.push_back(point(start));
            part.push_back(point(end));
        }
        at += length;
    }
    return part;
}

QPainterPath drawn(const std::vector<DiagramPoint>& points) {
    QPainterPath path;
    if (points.empty()) return path;
    path.moveTo(to_qt(points.front()));
    for (const auto& p : points) path.lineTo(to_qt(p));
    return path;
}

DiagramPoint snapped(QPointF p) { return {diagram::snap(p.x()), diagram::snap(p.y())}; }

/// Hold a new bend level with, or directly above or below, the point before it.
DiagramPoint square_to(DiagramPoint last, QPointF p) {
    const DiagramPoint s = snapped(p);
    return std::abs(p.x() - last.x) >= std::abs(p.y() - last.y) ? DiagramPoint{s.x, last.y} : DiagramPoint{last.x, s.y};
}

/// Small square that stays the same size on screen at any zoom.
class Handle : public QGraphicsRectItem {
public:
    Handle(QPointF at, Ref owner, int drag_kind, int number, const DiagramColors& colors)
        : QGraphicsRectItem(-4, -4, 8, 8), ref(owner), kind(drag_kind), index(number) {
        setPos(at);
        setFlag(ItemIgnoresTransformations);
        setZValue(10);
        setPen(QPen(colors.accent, 1.2));
        setBrush(colors.canvas);
        setCursor(Qt::SizeAllCursor);
    }

    Ref ref;
    int kind;
    int index;
};

/// What was deleted, drawn once. It is not equipment, so nothing reacts to it.
class Gone : public QGraphicsItem {
public:
    Gone(const QPicture& picture, const QRectF& area) : picture_(picture), area_(area) {
        setZValue(0.5);
        setAcceptedMouseButtons(Qt::NoButton);
    }
    [[nodiscard]] QRectF boundingRect() const override { return area_; }
    [[nodiscard]] QPainterPath shape() const override { return {}; }
    void paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) override { p->drawPicture(0, 0, picture_); }

private:
    QPicture picture_;
    QRectF area_;
};

bool is_branch_tool(OneLineScene::Tool t) {
    return t == OneLineScene::Tool::Line || t == OneLineScene::Tool::Transformer2W || t == OneLineScene::Tool::Transformer3W;
}

/// Separate parallel branches of the network in a context.
void choose_lanes(DrawContext& ctx) {
    ctx.lanes.clear();
    const auto chosen = diagram::choose_lanes(*ctx.network);
    for (const auto& [id, lane] : chosen.lines) ctx.lanes[{Kind::Line, id}] = lane;
    for (const auto& [id, lane] : chosen.transformers) ctx.lanes[{Kind::Transformer2W, id}] = lane;
}

} // namespace

OneLineScene::OneLineScene(Document& doc, Editor editor, QObject* parent)
    : QGraphicsScene(parent), doc_(doc), editor_(std::move(editor)) {
    setSceneRect(-2000, -2000, 4000, 4000);
    ctx_.colors = ThemeManager::instance().current().diagram;
    connect(&ThemeManager::instance(), &ThemeManager::changed, this,
            [this] { set_colors(ThemeManager::instance().current().diagram); });
    connect(&doc_, &Document::changed, this, [this](Document::Change change) {
        if (change == Document::Change::Network) {
            results_.reset();
            fault_.reset();
            show_conditions(nullptr);
        }
        rebuild();
    });
    connect(this, &QGraphicsScene::selectionChanged, this, &OneLineScene::update_handles);
    rebuild();
}

OneLineScene::~OneLineScene() {
    // The base class deselects items as it deletes them; nothing should react to that any more.
    blockSignals(true);
}

// ---------------------------------------------------------------------------
// Showing the document
// ---------------------------------------------------------------------------

void OneLineScene::rebuild() {
    drag_ = {};
    const auto keep = select_after_rebuild_.empty() ? selected() : select_after_rebuild_;
    select_after_rebuild_.clear();
    {
        const QSignalBlocker quiet(this);
        handles_.clear();
        coupling_labels_.clear();
        items_.clear();
        marks_.clear();
        clear();
        preview_ = coupled_ = coupled_links_ = nullptr;

        const NetworkModel& net = doc_.network();
        ctx_.network = &net;
        ctx_.results = results_ ? &*results_ : nullptr;
        ctx_.fault = fault_ ? &*fault_ : nullptr;
        compute_lanes();
        ctx_.relays.clear();
        for (const auto& rg : doc_.study().relay_groups) ctx_.relays.insert({rg.branch, rg.end});

        const auto add = [this](Kind kind, const auto& equipment) {
            for (const auto& e : equipment) {
                auto* it = new EquipmentItem({kind, e.id}, ctx_);
                addItem(it);
                items_[it->ref()] = it;
            }
        };
        add(Kind::Bus, net.buses());
        add(Kind::Line, net.lines());
        add(Kind::Transformer2W, net.transformers_2w());
        add(Kind::Transformer3W, net.transformers_3w());
        add(Kind::Generator, net.generators());
        add(Kind::Inverter, net.ibrs());
        add(Kind::Load, net.loads());
        add(Kind::Shunt, net.shunts());
        add(Kind::GroundingBank, net.grounding_banks());
        for (const auto& rg : doc_.study().relay_groups) {
            const study::StudyTerminal at{rg.branch, rg.end};
            if (marks_.contains(at) || !items_.contains(at.branch)) continue;
            addItem(marks_[at] = new RelayMark(at, ctx_));
        }

        if (!gone_places_.empty()) addItem(new Gone(gone_picture_, gone_area_));

        marker_ = new QGraphicsPathItem;
        marker_->setZValue(8);
        marker_->setFlag(QGraphicsItem::ItemIgnoresTransformations); // easy to find at any zoom
        marker_->setAcceptedMouseButtons(Qt::NoButton);
        addItem(marker_);
        update_marker();

        preview_ = new QGraphicsPathItem;
        preview_->setPen(QPen(ctx_.colors.accent, 1.5, Qt::DashLine));
        preview_->setZValue(9);
        preview_->setAcceptedMouseButtons(Qt::NoButton);
        addItem(preview_);

        for (auto** it : {&coupled_, &coupled_links_}) {
            *it = new QGraphicsPathItem;
            (*it)->setZValue(it == &coupled_ ? 0.4 : 7.0); // the stretches lie under the lines
            (*it)->setAcceptedMouseButtons(Qt::NoButton);
            addItem(*it);
        }
    }
    // Leave room to pan and draw around whatever is there.
    setSceneRect(sceneRect().united(itemsBoundingRect().adjusted(-1500, -1500, 1500, 1500)));
    cancel_placement();
    select(keep);
}

void OneLineScene::compute_lanes() { choose_lanes(ctx_); }

void OneLineScene::set_differences(Differences differences) {
    ctx_.differences = std::move(differences);
    draw_gone();
    rebuild();
}

/// Draw it with the same items as everything else, on a diagram of its own.
void OneLineScene::draw_gone() {
    gone_picture_ = QPicture();
    gone_area_ = QRectF();
    gone_places_.clear();
    const Differences& d = ctx_.differences;
    if (d.gone.empty()) return;
    DrawContext then;
    then.network = &d.before->network;
    then.colors = ctx_.colors;
    const QColor color = d.arriving ? ctx_.colors.added : ctx_.colors.deleted;
    then.colors.text = then.colors.out_of_service = color;
    for (QColor& c : then.colors.voltage) c = color;
    for (const Ref& ref : d.gone) then.differences.equipment[ref] = d.arriving ? Difference::Added : Difference::Deleted;
    choose_lanes(then);
    QGraphicsScene scene;
    for (const Ref& ref : d.gone) {
        auto* it = new EquipmentItem(ref, then);
        scene.addItem(it);
        gone_places_[ref] = it->sceneBoundingRect().united(it->mapRectToScene(it->childrenBoundingRect()));
    }
    gone_area_ = scene.itemsBoundingRect();
    QPainter p(&gone_picture_);
    scene.render(&p, gone_area_, gone_area_);
}

std::optional<QRectF> OneLineScene::place_of_gone(Ref ref) const {
    const auto it = gone_places_.find(ref);
    return it == gone_places_.end() ? std::nullopt : std::optional(it->second);
}

void OneLineScene::refresh_all() {
    for (const auto& [ref, it] : items_) it->refresh();
    for (const auto& [at, m] : marks_) m->refresh();
    update_handles();
    update_marker();
}

/// An arrow with its point exactly on the fault.
void OneLineScene::update_marker() {
    marker_->setVisible(fault_.has_value());
    if (!fault_) return;
    const auto& spec = fault_->spec;
    QPointF tip;
    if (spec.location_kind == shortcircuit::FaultLocationKind::SeriesLine) { // a gap between two bars across the line
        const QPainterPath path = drawn(branch_path(ctx_, {Kind::Line, spec.target_line_id}));
        const Real length = std::max(path.length(), 1.0);
        const Real clear = std::min(40.0, 0.5 * length);
        const Real share = path.percentAtLength(std::clamp(spec.line_location_pct / 100.0 * length, clear, length - clear));
        const Real angle = path.angleAtPercent(share) * std::numbers::pi / 180.0;
        const QPointF along(std::cos(angle), -std::sin(angle)), across(-along.y(), along.x());
        QPainterPath bars;
        for (const Real side : {-1.0, 1.0}) {
            const QPointF at = along * (side * 4.5), thick = along * 1.2, reach = across * 9.0;
            bars.addPolygon(QPolygonF({at - thick - reach, at + thick - reach, at + thick + reach, at - thick + reach}));
            bars.closeSubpath();
        }
        marker_->setPath(bars);
        marker_->setPos(path.pointAtPercent(share));
        return;
    }
    if (spec.location_kind == shortcircuit::FaultLocationKind::Bus) {
        const Bus& b = ctx_.network->bus_by_id(spec.target_bus_id);
        tip = to_qt(diagram::bar_point(b, 0.5 * std::max(b.bar_length, diagram::kMinBarLength) - 4.0)); // on the bar, at its end
    } else {
        const QPainterPath path = drawn(branch_path(ctx_, {Kind::Line, spec.target_line_id}));
        Real percent = spec.line_location_pct;
        if (spec.location_kind == shortcircuit::FaultLocationKind::LineEndFrom) percent = 0.0;
        if (spec.location_kind == shortcircuit::FaultLocationKind::LineEndTo) percent = 100.0;
        // On the line side of the breaker and the arrow for its current when the fault is at an end.
        const Real length = std::max(path.length(), 1.0);
        const Real clear = std::min(40.0, 0.5 * length);
        tip = path.pointAtPercent(path.percentAtLength(std::clamp(percent / 100.0 * length, clear, length - clear)));
    }
    // A zigzag with a head, whose point is the origin.
    QPainterPath zigzag;
    zigzag.addPolygon(QPolygonF({{13.5, -25.0}, {4.5, -15.5}, {11.5, -14.5}, {4.5, -6.0}}));
    QPainterPathStroker stroker;
    stroker.setWidth(2.4);
    stroker.setJoinStyle(Qt::MiterJoin);
    QPainterPath head;
    head.addPolygon(QPolygonF({{0.0, 0.0}, {2.0, -9.2}, {8.2, -4.1}}));
    head.closeSubpath();
    const QPainterPath shape = stroker.createStroke(zigzag).united(head);
    // From the side where it covers the least text: above if that is as good as below.
    QPainterPath best;
    int fewest = std::numeric_limits<int>::max();
    for (const auto& [x, y] : {std::pair{1.0, 1.0}, {-1.0, 1.0}, {1.0, -1.0}, {-1.0, -1.0}}) {
        const QPainterPath turned = QTransform::fromScale(x, y).map(shape);
        int covered = 0;
        for (const QGraphicsItem* it : items(turned.boundingRect().translated(tip))) covered += dynamic_cast<const QGraphicsSimpleTextItem*>(it) ? 1 : 0;
        if (covered >= fewest) continue;
        fewest = covered;
        best = turned;
    }
    marker_->setPath(best);
    marker_->setPos(tip);
    marker_->setBrush(ctx_.colors.fault);
    marker_->setPen(Qt::NoPen); // an outline would cut off the point
}

EquipmentItem* OneLineScene::item(Ref ref) const {
    const auto it = items_.find(ref);
    return it == items_.end() ? nullptr : it->second;
}

std::vector<Ref> OneLineScene::selected() const {
    std::vector<Ref> refs;
    for (const auto& [ref, it] : items_) {
        if (it->isSelected()) refs.push_back(ref);
    }
    return refs;
}

void OneLineScene::select(const std::vector<Ref>& refs) {
    {
        const QSignalBlocker quiet(this);
        clearSelection();
        for (const Ref& r : refs) {
            if (auto* it = item(r)) it->setSelected(true);
        }
    }
    update_handles();
    emit selectionChanged();
}

// ---------------------------------------------------------------------------
// Relays
// ---------------------------------------------------------------------------

void OneLineScene::update_relays() {
    const auto in = [](const std::vector<study::StudyTerminal>& all, const study::StudyTerminal& at) { return std::find(all.begin(), all.end(), at) != all.end(); };
    for (const auto& [at, m] : marks_) {
        QStringList names;
        bool in_service = false;
        bool chosen = false;
        for (const auto& rg : doc_.study().relay_groups) {
            const study::StudyTerminal where{rg.branch, rg.end};
            if (where != at) continue;
            const bool on = rg.in_service && (rg.devices.empty() || std::any_of(rg.devices.begin(), rg.devices.end(), [](const auto& d) { return d.in_service; }));
            names << QString::fromStdString(rg.name) + (on ? QString() : tr(" (out of service)"));
            for (const auto& d : rg.devices) names << tr("Relay %1").arg(QString::fromStdString(d.id)) + (on && !d.in_service ? tr(" (out of service)") : QString());
            in_service = in_service || on;
            chosen = chosen || rg.id == chosen_relay_;
        }
        using Look = RelayMark::Look;
        const bool picked = in(picked_, at);
        const Look look = picking_ ? (picked ? Look::Picked : Look::Candidate) : in(study_, at) ? Look::InStudy : Look::Plain;
        const auto* branch = item(at.branch);
        m->set_look(look, in_service, chosen && !picking_ && branch && branch->isSelected());
        m->setToolTip(names.join("\n") + "\n" + (picking_ ? (picked ? tr("Click to leave out of the study") : tr("Click to add to the study")) : tr("Double-click for its breaker and relays")));
    }
}

void OneLineScene::set_study(std::vector<study::StudyTerminal> terminals) {
    if (study_ == terminals) return;
    study_ = std::move(terminals);
    update_relays();
}

void OneLineScene::set_chosen_relay(int id) {
    chosen_relay_ = id;
    update_relays();
}

const RelayMark* OneLineScene::mark(const study::StudyTerminal& at) const {
    const auto it = marks_.find(at);
    return it == marks_.end() ? nullptr : it->second;
}

std::optional<study::StudyTerminal> OneLineScene::end_near(Ref branch, QPointF pos) const {
    Real best = 50.0;
    std::optional<study::StudyTerminal> found;
    for (const End end : protection::ends_of(*ctx_.network, branch)) {
        const auto place = mark_place(ctx_, {branch, end});
        if (!place) continue;
        const QPointF d = place->at - pos;
        if (const Real away = std::hypot(d.x(), d.y()); away < best) {
            best = away;
            found = study::StudyTerminal{branch, end};
        }
    }
    return found;
}

std::optional<study::StudyTerminal> OneLineScene::terminal_at(QPointF pos) const {
    // Easier to hit while that is all there is to do.
    Real best = picking_ ? 16.0 : 9.0;
    std::optional<study::StudyTerminal> found;
    for (const auto& [at, m] : marks_) {
        const QPointF d = m->pos() - pos;
        if (const Real away = std::hypot(d.x(), d.y()); away < best) {
            best = away;
            found = at;
        }
    }
    return found;
}

void OneLineScene::begin_picking(std::vector<study::StudyTerminal> terminals) {
    set_tool(Tool::Select);
    clearSelection();
    picking_ = true;
    picked_ = std::move(terminals);
    update_relays();
    for (QGraphicsView* v : views()) prepare_view(v);
    emit picked_changed();
}

void OneLineScene::end_picking() {
    if (!picking_) return;
    picking_ = false;
    picked_.clear();
    update_relays();
    for (QGraphicsView* v : views()) prepare_view(v);
}

void OneLineScene::toggle_pick(const study::StudyTerminal& at) {
    if (std::erase(picked_, at) == 0) picked_.push_back(at);
    update_relays();
    emit picked_changed();
}

void OneLineScene::pick_all(bool on) {
    for (const auto& [at, m] : marks_) {
        const bool there = std::find(picked_.begin(), picked_.end(), at) != picked_.end();
        if (on && !there) picked_.push_back(at);
        if (!on && there) std::erase(picked_, at);
    }
    update_relays();
    emit picked_changed();
}

static QFont coupling_font() {
    QFont font("Segoe UI");
    font.setPointSizeF(7.5);
    font.setWeight(QFont::DemiBold);
    return font;
}

CouplingLabel::CouplingLabel(const QString& text, const DiagramColors& colors) : text_(text), accent_(colors.accent), canvas_(colors.canvas) {
    const QFontMetricsF metrics(coupling_font());
    size_ = {metrics.horizontalAdvance(text) + 10.0, metrics.height() + 2.0};
    setZValue(7.5);
    setAcceptedMouseButtons(Qt::NoButton);
}

QRectF CouplingLabel::boundingRect() const { return QRectF(QPointF(-0.5 * size_.width(), -0.5 * size_.height()), size_).adjusted(-1, -1, 1, 1); }

void CouplingLabel::paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) {
    p->setPen(QPen(accent_, 1.0));
    p->setBrush(canvas_);
    p->drawRoundedRect(boundingRect().adjusted(1, 1, -1, -1), 4.0, 4.0);
    p->setFont(coupling_font());
    p->drawText(boundingRect(), Qt::AlignCenter, text_);
}

void OneLineScene::update_couplings() {
    if (!coupled_) return;
    for (auto* l : coupling_labels_) delete l;
    coupling_labels_.clear();
    QPainterPath stretches, links;
    const auto middle = [](const QPainterPath& p) { return p.pointAtPercent(p.percentAtLength(0.5 * p.length())); };
    const auto add = [&](int line, Real from, Real to) {
        const QPainterPath p = drawn(part_of(branch_path(ctx_, {Kind::Line, line}), from, to));
        stretches.addPath(p);
        return p;
    };
    const auto join = [&](const QPainterPath& a, const QPainterPath& b) {
        if (a.isEmpty() || b.isEmpty()) return;
        links.moveTo(middle(a));
        links.lineTo(middle(b));
    };
    if (tool_ == Tool::MutualCoupling) {
        QPainterPath one;
        if (first_stretch_) one = add(first_stretch_->line, first_stretch_->from, first_stretch_->to);
        if (stretch_) {
            const QPainterPath two = add(stretch_->line, stretch_->from, stretch_->to);
            if (first_stretch_ && stretch_->line != first_stretch_->line) join(one, two);
        }
    } else if (const auto refs = selected(); tool_ == Tool::Select && refs.size() == 1 && refs.front().kind == Kind::Line) {
        for (const auto& m : ctx_.network->mutuals()) {
            if (m.line1_id != refs.front().id && m.line2_id != refs.front().id) continue;
            if (!item({Kind::Line, m.line1_id}) || !item({Kind::Line, m.line2_id})) continue;
            const QPainterPath one = add(m.line1_id, m.from_pct_1, m.to_pct_1), two = add(m.line2_id, m.from_pct_2, m.to_pct_2);
            join(one, two);
            const bool first = m.line1_id == refs.front().id;
            const QPainterPath& there = first ? two : one;
            if (there.isEmpty()) continue;
            const auto& lines = ctx_.network->lines();
            const Real ohms = std::abs(m.zm0_pu()) * edit::coupling_base_ohms(*ctx_.network, *find_id(lines, m.line1_id), *find_id(lines, m.line2_id));
            const Real from = first ? m.from_pct_2 : m.from_pct_1, to = first ? m.to_pct_2 : m.to_pct_1;
            QString text = tr("%1 Ω").arg(ohms, 0, 'f', 1);
            if (from > 0.0 || to < 100.0) text = tr("%1, %2 to %3%").arg(text).arg(from).arg(to);
            auto* label = new CouplingLabel(text, ctx_.colors);
            addItem(label);
            // In the middle, or else where it covers the least other text.
            int fewest = std::numeric_limits<int>::max();
            for (const Real share : {0.5, 0.35, 0.65, 0.2, 0.8}) {
                const QPointF at = there.pointAtPercent(there.percentAtLength(share * there.length()));
                int covered = 0;
                for (const QGraphicsItem* it : items(label->boundingRect().translated(at))) {
                    covered += dynamic_cast<const QGraphicsSimpleTextItem*>(it) || (it != label && dynamic_cast<const CouplingLabel*>(it)) ? 1 : 0;
                }
                if (covered >= fewest) continue;
                fewest = covered;
                label->setPos(at);
            }
            coupling_labels_.push_back(label);
        }
    }
    QColor wash = ctx_.colors.accent;
    wash.setAlphaF(0.32F);
    coupled_->setPen(QPen(wash, 14.0, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
    coupled_->setPath(stretches);
    coupled_links_->setPen(QPen(ctx_.colors.accent, 1.4, Qt::DashLine));
    coupled_links_->setPath(links);
}

void OneLineScene::update_handles() {
    update_couplings();
    if (drag_.active) return;
    update_relays();
    for (auto* h : handles_) delete h;
    handles_.clear();
    const auto refs = selected();
    if (refs.size() != 1 || tool_ != Tool::Select) return;
    const Ref ref = refs.front();
    const NetworkModel& net = *ctx_.network;
    const auto add = [&](DiagramPoint at, DragKind kind, int index) {
        auto* h = new Handle(to_qt(at), ref, static_cast<int>(kind), index, ctx_.colors);
        addItem(h);
        handles_.push_back(h);
    };
    if (ref.kind == Kind::Bus) {
        const Bus& b = net.bus_by_id(ref.id);
        add(diagram::bar_point(b, -b.bar_length), DragKind::BarEnd, 0);
        add(diagram::bar_point(b, b.bar_length), DragKind::BarEnd, 1);
    } else if (const auto branch = read_branch(net, ref)) {
        const auto path = branch_path(ctx_, ref);
        add(path.front(), DragKind::Terminal, 0);
        add(path.back(), DragKind::Terminal, 1);
        for (std::size_t i = 0; i < branch->graphic->bends.size(); ++i) {
            add(branch->graphic->bends[i], DragKind::Bend, static_cast<int>(i));
        }
    } else if (ref.kind == Kind::Transformer3W) {
        const auto& x = *find_id(net.transformers_3w(), ref.id);
        for (int i = 0; i < 3; ++i) {
            const auto n = static_cast<std::size_t>(i);
            add(diagram::bar_point(net.bus_by_id(ends_of(x)[n]), x.graphic.offsets[n]), DragKind::Terminal, i);
        }
    }
}

void OneLineScene::show_conditions(const study::Case* conditions) {
    const study::Case& c = conditions ? *conditions : contingency_;
    ctx_.outages = {c.outages.begin(), c.outages.end()};
    ctx_.restored = {c.restored.begin(), c.restored.end()};
}

void OneLineScene::set_contingency(const study::Case* contingency) {
    contingency_ = contingency ? *contingency : study::Case{};
    show_conditions(nullptr);
    refresh_all();
}

void OneLineScene::set_results(std::optional<powerflow::PowerFlowResult> results, const study::Case* conditions) {
    results_ = std::move(results);
    if (results_) fault_.reset();
    if (!fault_) show_conditions(conditions);
    ctx_.results = results_ ? &*results_ : nullptr;
    ctx_.fault = fault_ ? &*fault_ : nullptr;
    refresh_all();
}

void OneLineScene::set_fault(std::optional<shortcircuit::FaultResult> fault, const study::Case* conditions) {
    fault_ = std::move(fault);
    if (fault_) results_.reset();
    if (!results_) show_conditions(conditions);
    ctx_.results = results_ ? &*results_ : nullptr;
    ctx_.fault = fault_ ? &*fault_ : nullptr;
    refresh_all();
}

void OneLineScene::set_quantity(FaultQuantity quantity) {
    ctx_.quantity = quantity;
    refresh_all();
}

void OneLineScene::set_colors(const DiagramColors& colors) {
    ctx_.colors = colors;
    if (ctx_.differences.gone.empty()) {
        preview_->setPen(QPen(colors.accent, 1.5, Qt::DashLine));
        refresh_all();
        update();
        return;
    }
    draw_gone();
    rebuild();
}

void OneLineScene::set_grid_visible(bool visible) {
    grid_visible_ = visible;
    update();
}

void OneLineScene::drawBackground(QPainter* painter, const QRectF& rect) {
    painter->fillRect(rect, ctx_.colors.canvas);
    const Real scale = painter->worldTransform().m11();
    if (!grid_visible_ || scale < 0.5) return;
    const Real step = 2.0 * diagram::kGrid;
    QPen pen(ctx_.colors.grid, 1.2);
    pen.setCosmetic(true);
    painter->setPen(pen);
    QPolygonF dots;
    for (Real x = std::floor(rect.left() / step) * step; x < rect.right(); x += step) {
        for (Real y = std::floor(rect.top() / step) * step; y < rect.bottom(); y += step) dots << QPointF(x, y);
    }
    painter->drawPoints(dots);
}

// ---------------------------------------------------------------------------
// Finding things under the pointer
// ---------------------------------------------------------------------------

EquipmentItem* OneLineScene::equipment_at(QPointF pos) const {
    for (QGraphicsItem* it : items(pos)) {
        if (auto* e = dynamic_cast<EquipmentItem*>(it->parentItem() ? it->parentItem() : it)) return e;
    }
    return nullptr;
}

const Bus* OneLineScene::bus_near(QPointF pos) const {
    const Bus* best = nullptr;
    Real best_distance = kBusReach;
    for (const Bus& b : doc_.network().buses()) {
        const Real d = distance_to_bar(b, pos);
        if (d <= best_distance) {
            best = &b;
            best_distance = d;
        }
    }
    return best;
}

// ---------------------------------------------------------------------------
// Mouse and keyboard
// ---------------------------------------------------------------------------

void OneLineScene::mousePressEvent(QGraphicsSceneMouseEvent* event) {
    press_pos_ = event->scenePos();
    if (picking_) {
        const auto at = event->button() == Qt::LeftButton ? terminal_at(event->scenePos()) : std::nullopt;
        if (at) toggle_pick(*at);
        event->accept();
        return;
    }
    if (tool_ != Tool::Select) {
        if (event->button() == Qt::LeftButton) place(event->scenePos());
        else if (event->button() == Qt::RightButton) cancel_placement();
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        event->accept(); // keep the selection; contextMenuEvent handles the right button
        return;
    }
    for (QGraphicsItem* it : items(event->scenePos())) {
        if (const auto* h = dynamic_cast<Handle*>(it)) {
            drag_ = {};
            drag_.kind = static_cast<DragKind>(h->kind);
            drag_.ref = h->ref;
            drag_.index = h->index;
            drag_.start = event->scenePos();
            event->accept();
            return;
        }
    }
    if (const auto at = terminal_at(event->scenePos())) {
        if (const auto ids = study::relays_at(doc_.study(), *at); !ids.empty()) emit relay_chosen(ids.front(), false);
    }
    QGraphicsScene::mousePressEvent(event);
    begin_drag(event->scenePos());
}

void OneLineScene::mouseMoveEvent(QGraphicsSceneMouseEvent* event) {
    if (tool_ != Tool::Select) {
        if (stretching_ && !stretch_->dragged) {
            const QPoint moved = event->screenPos() - event->buttonDownScreenPos(Qt::LeftButton);
            if (moved.manhattanLength() < QApplication::startDragDistance()) return;
            stretch_->dragged = true;
            stretch_->from = tidy_percent(percent_along(branch_path(ctx_, {Kind::Line, stretch_->line}), press_pos_));
        }
        update_preview(event->scenePos());
        event->accept();
        return;
    }
    if (drag_.kind != DragKind::None && (event->buttons() & Qt::LeftButton)) {
        const QPoint moved = event->screenPos() - event->buttonDownScreenPos(Qt::LeftButton);
        if (!drag_.active && moved.manhattanLength() >= QApplication::startDragDistance()) activate_drag();
        if (drag_.active) {
            update_drag(event->scenePos());
            update_couplings();
        }
        event->accept();
        return;
    }
    QGraphicsScene::mouseMoveEvent(event);
}

void OneLineScene::mouseReleaseEvent(QGraphicsSceneMouseEvent* event) {
    if (picking_) {
        event->accept();
        return;
    }
    if (tool_ != Tool::Select) {
        if (event->button() == Qt::LeftButton && stretching_) finish_stretch();
        // Pressing on one bus and releasing on another also draws a branch.
        if (event->button() == Qt::LeftButton && (tool_ == Tool::Line || tool_ == Tool::Transformer2W) &&
            chosen_buses_.size() == 1 && drawn_bends_.empty()) {
            const Bus* to = bus_near(event->scenePos());
            if (to && to->id != chosen_buses_.front()) finish_branch(*to, event->scenePos());
        }
        event->accept();
        return;
    }
    if (drag_.active) {
        // Let the base class drop its mouse grab without treating this as a click.
        const bool was_blocked = blockSignals(true);
        const auto keep = selected();
        QGraphicsScene::mouseReleaseEvent(event);
        for (const auto& [ref, it] : items_) it->setSelected(std::find(keep.begin(), keep.end(), ref) != keep.end());
        blockSignals(was_blocked);
        finish_drag();
        return;
    }
    drag_ = {};
    QGraphicsScene::mouseReleaseEvent(event);
}

void OneLineScene::mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) {
    if (picking_) { // two quick clicks
        mousePressEvent(event);
        return;
    }
    if (tool_ != Tool::Select) {
        event->accept();
        return;
    }
    if (const auto at = event->button() == Qt::LeftButton ? terminal_at(event->scenePos()) : std::nullopt) {
        drag_ = {};
        event->accept();
        if (const auto ids = study::relays_at(doc_.study(), *at); !ids.empty()) emit relay_chosen(ids.front(), true);
        return;
    }
    if (auto* e = event->button() == Qt::LeftButton ? equipment_at(event->scenePos()) : nullptr) {
        drag_ = {};
        event->accept();
        QTimer::singleShot(0, this, [this, ref = e->ref()] { edit_properties(ref); });
    }
}

void OneLineScene::contextMenuEvent(QGraphicsSceneContextMenuEvent* event) {
    if (tool_ != Tool::Select || picking_) {
        event->accept();
        return;
    }
    if (auto* e = equipment_at(event->scenePos()); e && !e->isSelected()) select({e->ref()});
    event->ignore(); // the window shows the menu
}

void OneLineScene::keyPressEvent(QKeyEvent* event) {
    if (picking_ && (event->key() == Qt::Key_Escape || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        event->accept();
        emit picking_finished(event->key() != Qt::Key_Escape);
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        if (drag_.kind != DragKind::None) cancel_drag();
        else if (!chosen_buses_.empty() || first_stretch_ || stretching_) cancel_placement();
        else if (tool_ != Tool::Select) set_tool(Tool::Select);
        else clearSelection();
        event->accept();
        return;
    }
    QGraphicsScene::keyPressEvent(event);
}

// ---------------------------------------------------------------------------
// Dragging. Only positions change, and only in working_, until the button is released.
// ---------------------------------------------------------------------------

void OneLineScene::begin_drag(QPointF pos) {
    drag_ = {};
    const auto* e = equipment_at(pos);
    if (!e || !e->isSelected()) return;
    const NetworkModel& net = doc_.network();
    drag_.ref = e->ref();
    drag_.start = pos;

    const auto is_selected = [this](Ref r) {
        const auto* it = item(r);
        return it && it->isSelected();
    };
    if (drag_.ref.kind == Kind::Bus || drag_.ref.kind == Kind::Transformer3W) {
        drag_.kind = DragKind::Move;
    } else if (const auto h = find_hanging(const_cast<NetworkModel&>(net), drag_.ref)) {
        drag_.kind = is_selected({Kind::Bus, h->bus}) ? DragKind::Move : DragKind::SlideEquipment;
    } else if (const auto b = read_branch(net, drag_.ref)) {
        if (is_selected({Kind::Bus, b->from}) && is_selected({Kind::Bus, b->to})) {
            drag_.kind = DragKind::Move;
            return;
        }
        drag_.kind = DragKind::Run;
        const auto path = branch_path(ctx_, drag_.ref);
        Real best = 1e18;
        for (std::size_t i = 1; i < path.size(); ++i) {
            const Real d = distance_to_run(to_qt(path[i - 1]), to_qt(path[i]), pos);
            if (d < best) {
                best = d;
                drag_.index = static_cast<int>(i) - 1;
            }
        }
    }
}

void OneLineScene::activate_drag() {
    drag_.active = true;
    for (auto* h : handles_) h->setVisible(false);
    working_ = doc_.network();
    ctx_.network = &working_;
    if (read_branch(working_, drag_.ref)) drag_.path = branch_path(ctx_, drag_.ref);

    if (drag_.kind != DragKind::Move) {
        if (drag_.kind == DragKind::BarEnd) {
            drag_.affected = {item(drag_.ref)};
        } else if (auto* it = item(drag_.ref)) {
            drag_.affected = {it};
        }
        return;
    }
    for (const Ref& r : selected()) {
        if (r.kind == Kind::Bus) drag_.buses.push_back(r.id);
        if (r.kind == Kind::Transformer3W) drag_.transformers3.push_back(r.id);
    }
    const std::set<int> moving(drag_.buses.begin(), drag_.buses.end());
    for (const auto& [ref, it] : items_) {
        bool hit = false;
        if (ref.kind == Kind::Bus) {
            hit = moving.count(ref.id) > 0;
        } else if (const auto b = read_branch(working_, ref)) {
            hit = moving.count(b->from) || moving.count(b->to);
        } else if (const auto h = find_hanging(working_, ref)) {
            hit = moving.count(h->bus) > 0;
        } else if (ref.kind == Kind::Transformer3W) {
            const auto ends = ends_of(*find_id(working_.transformers_3w(), ref.id));
            hit = it->isSelected() || std::any_of(ends.begin(), ends.end(), [&](int b) { return moving.count(b) > 0; });
        }
        if (hit) drag_.affected.push_back(it);
    }
}

void OneLineScene::update_drag(QPointF pos) {
    const NetworkModel& before = doc_.network();
    const Ref ref = drag_.ref;

    switch (drag_.kind) {
        case DragKind::Move: {
            const DiagramPoint d{diagram::snap(pos.x() - drag_.start.x()), diagram::snap(pos.y() - drag_.start.y())};
            const std::set<int> moving(drag_.buses.begin(), drag_.buses.end());
            for (const int id : drag_.buses) {
                const Bus& was = before.bus_by_id(id);
                Bus& now = working_.bus_by_id(id);
                now.pos_x = was.pos_x + d.x;
                now.pos_y = was.pos_y + d.y;
            }
            for (const int id : drag_.transformers3) {
                const DiagramPoint c = find_id(before.transformers_3w(), id)->graphic.center;
                find_id(working_.transformers_3w_mut(), id)->graphic.center = {c.x + d.x, c.y + d.y};
            }
            for (auto* it : drag_.affected) {
                const auto now = find_branch(working_, it->ref());
                if (!now) continue;
                const auto was = read_branch(before, it->ref());
                auto bends = was->graphic->bends;
                const bool from = moving.count(now->from) > 0;
                const bool to = moving.count(now->to) > 0;
                if (from && to) {
                    for (auto& p : bends) p = {p.x + d.x, p.y + d.y};
                } else {
                    const int bus = from ? now->from : now->to;
                    const Real offset = from ? now->graphic->from_offset : now->graphic->to_offset;
                    diagram::follow_terminal(bends, from, diagram::bar_point(before.bus_by_id(bus), offset),
                                             diagram::bar_point(working_.bus_by_id(bus), offset));
                }
                now->graphic->bends = std::move(bends);
            }
            break;
        }
        case DragKind::SlideEquipment: {
            const auto h = find_hanging(working_, ref);
            const Bus& bus = working_.bus_by_id(h->bus);
            h->graphic->offset = diagram::offset_near(bus, from_qt(pos));
            h->graphic->side = diagram::side_of(bus, from_qt(pos));
            break;
        }
        case DragKind::BarEnd: {
            Bus& bus = working_.bus_by_id(ref.id);
            // Never shorter than what is connected to it.
            Real half = 0.5 * diagram::kMinBarLength;
            for (const Real u : used_offsets(working_, bus.id)) half = std::max(half, std::abs(u));
            const Real reach = std::abs(bus.bar_vertical ? pos.y() - bus.pos_y : pos.x() - bus.pos_x);
            bus.bar_length = 2.0 * std::max(half, diagram::snap(reach));
            break;
        }
        case DragKind::Bend:
            find_branch(working_, ref)->graphic->bends[static_cast<std::size_t>(drag_.index)] = snapped(pos);
            break;
        case DragKind::Terminal: {
            if (ref.kind == Kind::Transformer3W) {
                auto& x = *find_id(working_.transformers_3w_mut(), ref.id);
                const auto n = static_cast<std::size_t>(drag_.index);
                x.graphic.offsets[n] = diagram::offset_near(working_.bus_by_id(ends_of(x)[n]), from_qt(pos));
                break;
            }
            const auto b = find_branch(working_, ref);
            const bool from = drag_.index == 0;
            const Bus& bus = working_.bus_by_id(from ? b->from : b->to);
            Real& offset = from ? b->graphic->from_offset : b->graphic->to_offset;
            offset = diagram::offset_near(bus, from_qt(pos));
            b->graphic->bends = read_branch(before, ref)->graphic->bends;
            diagram::follow_terminal(b->graphic->bends, from, from ? drag_.path.front() : drag_.path.back(),
                                     diagram::bar_point(bus, offset));
            break;
        }
        case DragKind::Run: drag_run(pos); break;
        case DragKind::None: break;
    }
    for (auto* it : drag_.affected) it->refresh();
    for (const auto& [at, m] : marks_) m->refresh();
    update_marker();
}

/// Slide one straight run of a branch sideways, keeping its neighbors at right angles.
void OneLineScene::drag_run(QPointF pos) {
    const auto b = find_branch(working_, drag_.ref);
    const auto was = read_branch(doc_.network(), drag_.ref);
    const auto& path = drag_.path;
    const auto i = static_cast<std::size_t>(drag_.index);
    const DiagramPoint p = path[i];
    const DiagramPoint q = path[i + 1];
    const bool horizontal = std::abs(p.y - q.y) < 0.5;
    if (!horizontal && std::abs(p.x - q.x) >= 0.5) {
        // A slanted run gets a new bend where it is pulled.
        std::vector<DiagramPoint> bent = path;
        bent.insert(bent.begin() + static_cast<std::ptrdiff_t>(i) + 1, snapped(pos));
        b->graphic->bends = diagram::simplified_bends(bent);
        return;
    }

    const Bus& from = working_.bus_by_id(b->from);
    const Bus& to = working_.bus_by_id(b->to);
    // A run that meets a bar squarely slides along it; otherwise a short new run keeps it attached.
    const bool slide_from = i == 0 && from.bar_vertical == horizontal;
    const bool slide_to = i + 2 == path.size() && to.bar_vertical == horizontal;
    Real level = diagram::snap(horizontal ? pos.y() : pos.x());
    const auto hold_on_bar = [&](const Bus& bus) {
        const Real center = horizontal ? bus.pos_y : bus.pos_x;
        level = std::clamp(level, center - 0.5 * bus.bar_length, center + 0.5 * bus.bar_length);
    };
    if (slide_from) hold_on_bar(from);
    if (slide_to) hold_on_bar(to);
    if (slide_from) b->graphic->from_offset = level - (horizontal ? from.pos_y : from.pos_x);
    if (slide_to) b->graphic->to_offset = level - (horizontal ? to.pos_y : to.pos_x);

    const bool only_slid = (i == 0 ? slide_from : false) || (i + 2 == path.size() ? slide_to : false);
    if (was->graphic->bends.empty() && only_slid && (i != 0 || slide_from) && (i + 2 != path.size() || slide_to)) {
        b->graphic->bends.clear(); // still routed automatically
        return;
    }
    const auto at_level = [&](DiagramPoint r) { return horizontal ? DiagramPoint{r.x, level} : DiagramPoint{level, r.y}; };
    std::vector<DiagramPoint> moved(path.begin(), path.begin() + static_cast<std::ptrdiff_t>(i));
    if (i == 0 && !slide_from) moved.push_back(p);
    moved.push_back(at_level(p));
    moved.push_back(at_level(q));
    if (i + 2 == path.size() && !slide_to) moved.push_back(q);
    moved.insert(moved.end(), path.begin() + static_cast<std::ptrdiff_t>(i) + 2, path.end());
    b->graphic->bends = diagram::simplified_bends(moved);
}

void OneLineScene::finish_drag() {
    const DragKind kind = drag_.kind;
    Study edited = doc_.study();
    edited.network = std::move(working_);
    working_ = {};
    if (kind == DragKind::Bend) {
        // Dropping a bend in line with its neighbors removes it.
        if (const auto b = find_branch(edited.network, drag_.ref)) {
            ctx_.network = &edited.network;
            b->graphic->bends = diagram::simplified_bends(branch_path(ctx_, drag_.ref));
        }
    }
    ctx_.network = &doc_.network();
    const QString text = kind == DragKind::Move ? tr("Move") : (kind == DragKind::BarEnd ? tr("Resize Bus") : tr("Reroute"));
    doc_.commit(text, std::move(edited), Document::Change::Drawing); // rebuilds the scene
}

void OneLineScene::cancel_drag() {
    const bool was_active = drag_.active;
    drag_ = {};
    working_ = {};
    ctx_.network = &doc_.network();
    if (was_active) refresh_all();
}

// ---------------------------------------------------------------------------
// Drawing tools
// ---------------------------------------------------------------------------

static bool hangs(OneLineScene::Tool tool) {
    using Tool = OneLineScene::Tool;
    return tool == Tool::Generator || tool == Tool::Inverter || tool == Tool::Load || tool == Tool::Shunt || tool == Tool::GroundingBank;
}

void OneLineScene::set_tool(Tool tool) {
    cancel_placement();
    cancel_drag();
    const auto before = selected();
    const bool is_new = tool != tool_;
    tool_ = tool;
    if (is_new) turned_ = false;
    if (tool_ != Tool::Select) clearSelection();
    if (tool_ == Tool::MutualCoupling && before.size() == 1 && before.front().kind == Kind::Line) {
        first_stretch_ = Stretch{before.front().id};
        first_stretch_->selected = true;
    }
    update_handles();
    for (QGraphicsView* v : views()) prepare_view(v);
    show_tool_hint();
    if (is_new) emit tool_changed(tool_);
    if (picking_ && tool_ != Tool::Select) emit picking_finished(false);
}

void OneLineScene::prepare_view(QGraphicsView* view) const {
    view->setDragMode(tool_ == Tool::Select && !picking_ ? QGraphicsView::RubberBandDrag : QGraphicsView::NoDrag);
    view->viewport()->setCursor(tool_ == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
}

void OneLineScene::show_tool_hint() {
    QString text;
    switch (tool_) {
        case Tool::Select: break;
        case Tool::Fault: text = tr("Click a bus, or anywhere along a line, to fault it. Press Esc when you are done."); break;
        case Tool::MutualCoupling:
            text = first_stretch_ ? tr("Now drag along the line that runs next to it, or click that line for all of it. Press Esc to start over.")
                                  : tr("Drag along a line where it runs next to another one, or click it for all of it.");
            break;
        case Tool::Bus: text = tr("Click where the bus should go. Press R to turn it, and Esc when you are done."); break;
        case Tool::Line:
        case Tool::Transformer2W:
            text = chosen_buses_.empty()
                ? tr("Click the bus to start from.")
                : tr("Click the bus to connect to, or click empty space to add a bend. Press Esc to start over.");
            break;
        case Tool::Transformer3W:
            text = chosen_buses_.empty() ? tr("Click the primary bus.")
                                         : (chosen_buses_.size() == 1 ? tr("Click the secondary bus.") : tr("Click the tertiary bus."));
            break;
        default: text = tr("Click the bus to connect it to. Press R for the other side of the bus, and Esc when you are done."); break;
    }
    emit hint(text);
}

void OneLineScene::cancel_placement() {
    chosen_buses_.clear();
    drawn_bends_.clear();
    first_stretch_.reset();
    stretch_.reset();
    stretching_ = false;
    if (preview_) preview_->setPath({});
    update_couplings();
    show_tool_hint();
}

void OneLineScene::place(QPointF pos) {
    if (tool_ == Tool::Bus) {
        create(tr("Add Bus"), [at = snapped(pos), vertical = turned_](Study& s) {
            Bus b{};
            b.bar_vertical = vertical;
            const auto& buses = s.network.buses();
            b.base_kv = buses.empty() ? 138.0 : buses.back().base_kv;
            b.type = std::any_of(buses.begin(), buses.end(), [](const Bus& o) { return o.type == BusType::Slack; })
                ? BusType::PQ : BusType::Slack;
            b.pos_x = at.x;
            b.pos_y = at.y;
            b.has_position = true;
            b.bar_length = diagram::kDefaultBarLength;
            const int id = s.network.add_bus(b);
            s.network.bus_by_id(id).name = "Bus " + std::to_string(id);
            return Ref{Kind::Bus, id};
        });
        return;
    }
    if (is_branch_tool(tool_)) {
        place_branch_point(pos);
        return;
    }
    if (tool_ == Tool::Fault) {
        place_fault(pos);
        return;
    }
    if (tool_ == Tool::MutualCoupling) {
        begin_stretch(pos);
        return;
    }

    const Bus* bus = bus_near(pos);
    if (!bus) {
        emit hint(tr("That is not on a bus. Click a bus to connect it to."));
        return;
    }
    EquipmentGraphic g;
    g.offset = free_offset(doc_.network(), *bus, diagram::offset_near(*bus, from_qt(pos)), 40.0);
    g.side = diagram::side_of(*bus, from_qt(pos)) * (turned_ ? -1 : 1);
    g.placed = true;
    const auto attach = [this, g, id = bus->id](const QString& text, auto equipment, const char* prefix, Kind kind, auto add) {
        equipment.bus_id = id;
        equipment.graphic = g;
        create(text, [=](Study& s) {
            auto e = equipment;
            const int new_id = add(s.network, e);
            auto set_name = [&](auto& items) { find_id(items, new_id)->name = prefix + std::to_string(new_id); };
            if constexpr (std::is_same_v<decltype(e), Generator>) set_name(s.network.generators_mut());
            else if constexpr (std::is_same_v<decltype(e), InverterBasedResource>) set_name(s.network.ibrs_mut());
            else if constexpr (std::is_same_v<decltype(e), Load>) set_name(s.network.loads_mut());
            else if constexpr (std::is_same_v<decltype(e), GroundingBank>) set_name(s.network.grounding_banks_mut());
            else set_name(s.network.shunts_mut());
            return Ref{kind, new_id};
        });
    };
    switch (tool_) {
        case Tool::Generator:
            attach(tr("Add Generator"), edit::blank_generator(), "G", Kind::Generator,
                   [](NetworkModel& n, const Generator& x) { return n.add_generator(x); });
            break;
        case Tool::Inverter:
            attach(tr("Add Inverter"), InverterBasedResource{}, "INV", Kind::Inverter,
                   [](NetworkModel& n, const InverterBasedResource& x) { return n.add_ibr(x); });
            break;
        case Tool::Load:
            attach(tr("Add Load"), Load{}, "Load ", Kind::Load, [](NetworkModel& n, const Load& x) { return n.add_load(x); });
            break;
        case Tool::Shunt:
            attach(tr("Add Shunt"), Shunt{}, "Shunt ", Kind::Shunt, [](NetworkModel& n, const Shunt& x) { return n.add_shunt(x); });
            break;
        case Tool::GroundingBank:
            attach(tr("Add Grounding Bank"), GroundingBank{}, "ZZ", Kind::GroundingBank, [](NetworkModel& n, const GroundingBank& x) { return n.add_grounding_bank(x); });
            break;
        default: break;
    }
}

void OneLineScene::place_fault(QPointF pos) {
    if (const Bus* bus = bus_near(pos)) {
        emit fault_requested({Kind::Bus, bus->id}, 0.0);
        return;
    }
    if (const Ref line{Kind::Line, line_at(pos)}; line.id) {
        emit fault_requested(line, percent_along(branch_path(ctx_, line), pos));
        return;
    }
    emit hint(tr("Click a bus, or anywhere along a line."));
}

int OneLineScene::line_at(QPointF pos) const {
    for (QGraphicsItem* it : items(pos)) {
        const auto* e = dynamic_cast<EquipmentItem*>(it);
        if (e && e->ref().kind == Kind::Line) return e->ref().id;
    }
    return 0;
}

void OneLineScene::begin_stretch(QPointF pos) {
    const int line = line_at(pos);
    if (!line) {
        emit hint(first_stretch_ ? tr("That is not a line. Drag along the line that runs next to the first one.") : tr("That is not a line. Drag along one, or click it."));
        return;
    }
    stretch_ = Stretch{line};
    stretching_ = true;
    update_couplings();
}

void OneLineScene::finish_stretch() {
    stretching_ = false;
    const Stretch got = *stretch_;
    stretch_.reset();
    if (got.from == got.to) { // dragged back to where it began
        update_couplings();
        return;
    }
    if (!first_stretch_ || first_stretch_->line == got.line) { // a second try on the same line replaces the first
        first_stretch_ = got;
        show_tool_hint();
        update_couplings();
        return;
    }
    const Stretch first = *first_stretch_;
    DrawnCoupling c;
    c.line = first.line;
    c.other = got.line;
    c.mine = {std::min(first.from, first.to), std::max(first.from, first.to)};
    c.facing = {std::min(got.from, got.to), std::max(got.from, got.to)};
    if (first.dragged && got.dragged) {
        c.opposite = (first.to > first.from) != (got.to > got.from);
    } else {
        const auto& lines = doc_.network().lines();
        c.opposite = edit::likely_opposite(*find_id(lines, first.line), *find_id(lines, got.line));
        // Nobody said where it is on the selected line. The same stretch is the best guess, and the table is next.
        if (first.selected) c.mine = c.opposite ? std::array<Real, 2>{100.0 - c.facing[1], 100.0 - c.facing[0]} : c.facing;
    }
    // After this event, as a dialog follows. Then the line is selected, which shows what was drawn.
    QTimer::singleShot(0, this, [this, c] {
        set_tool(Tool::Select);
        emit coupling_drawn(c);
    });
}

void OneLineScene::place_branch_point(QPointF pos) {
    const Bus* bus = bus_near(pos);
    if (chosen_buses_.empty()) {
        if (!bus) {
            emit hint(tr("That is not on a bus. Click the bus to start from."));
            return;
        }
        chosen_buses_ = {bus->id};
        start_offset_ = diagram::offset_near(*bus, from_qt(pos));
        show_tool_hint();
        return;
    }
    if (bus && std::find(chosen_buses_.begin(), chosen_buses_.end(), bus->id) != chosen_buses_.end()) {
        emit hint(tr("That bus is already one of its ends. Click a different bus."));
        return;
    }

    if (tool_ != Tool::Transformer3W) {
        if (bus) {
            finish_branch(*bus, pos);
            return;
        }
        const DiagramPoint last = drawn_bends_.empty()
            ? diagram::bar_point(doc_.network().bus_by_id(chosen_buses_.front()), start_offset_) : drawn_bends_.back();
        drawn_bends_.push_back(square_to(last, pos));
        update_preview(pos);
        return;
    }

    if (!bus) return;
    chosen_buses_.push_back(bus->id);
    show_tool_hint();
    if (chosen_buses_.size() < 3) return;
    const std::array<int, 3> ends{chosen_buses_[0], chosen_buses_[1], chosen_buses_[2]};
    cancel_placement();
    create(tr("Add Three-Winding Transformer"), [ends](Study& s) {
        Transformer3W x = edit::blank_transformer3();
        x.bus_primary = ends[0];
        x.bus_secondary = ends[1];
        x.bus_tertiary = ends[2];
        const int id = s.network.add_transformer_3w(x);
        find_id(s.network.transformers_3w_mut(), id)->name = "T3-" + std::to_string(id);
        diagram::place_missing(s.network);
        return Ref{Kind::Transformer3W, id};
    });
}

void OneLineScene::finish_branch(const Bus& to, QPointF pos) {
    const NetworkModel& net = doc_.network();
    const Bus& from = net.bus_by_id(chosen_buses_.front());
    const bool line = tool_ == Tool::Line;
    if (line && std::abs(from.base_kv - to.base_kv) > 1e-6) {
        emit hint(tr("Those buses are %1 kV and %2 kV. A line must join buses at the same voltage; use a transformer.")
                      .arg(from.base_kv).arg(to.base_kv));
        return;
    }
    BranchGraphic g;
    g.placed = true;
    g.bends = drawn_bends_;
    if (g.bends.empty()) {
        g.from_offset = free_offset(net, from, start_offset_, 15.0);
        g.to_offset = free_offset(net, to, diagram::offset_near(to, from_qt(pos)), 15.0);
    } else {
        g.from_offset = start_offset_;
        const DiagramPoint last = g.bends.back();
        g.to_offset = diagram::offset_near(to, last);
        const DiagramPoint end = diagram::bar_point(to, g.to_offset);
        if (std::abs(end.x - last.x) > 0.5 && std::abs(end.y - last.y) > 0.5) {
            g.bends.push_back(to.bar_vertical ? DiagramPoint{last.x, end.y} : DiagramPoint{end.x, last.y});
        }
        std::vector<DiagramPoint> path = g.bends;
        path.insert(path.begin(), diagram::bar_point(from, g.from_offset));
        path.push_back(end);
        g.bends = diagram::simplified_bends(path);
    }
    const int a = from.id;
    const int b = to.id;
    cancel_placement();

    if (line) {
        create(tr("Add Line"), [=](Study& s) {
            TransmissionLine l = edit::blank_line();
            l.name = "Line " + std::to_string(a) + "-" + std::to_string(b);
            l.bus_from = a;
            l.bus_to = b;
            l.graphic = g;
            const auto parallel = std::count_if(s.network.lines().begin(), s.network.lines().end(), [&](const auto& o) {
                return std::minmax(o.bus_from, o.bus_to) == std::minmax(a, b);
            });
            l.circuit_id = std::to_string(parallel + 1);
            return Ref{Kind::Line, s.network.add_line(l)};
        });
    } else {
        create(tr("Add Transformer"), [=](Study& s) {
            Transformer2W x = edit::blank_transformer(s.network.base_mva());
            x.bus_primary = a;
            x.bus_secondary = b;
            x.graphic = g;
            const int id = s.network.add_transformer_2w(x);
            find_id(s.network.transformers_2w_mut(), id)->name = "T" + std::to_string(id);
            return Ref{Kind::Transformer2W, id};
        });
    }
}

void OneLineScene::update_preview(QPointF pos) {
    if (!preview_) return;
    pointer_ = pos;
    QPainterPath path;
    const NetworkModel& net = doc_.network();
    if (tool_ == Tool::MutualCoupling) {
        if (stretching_) {
            if (stretch_->dragged) stretch_->to = tidy_percent(percent_along(branch_path(ctx_, {Kind::Line, stretch_->line}), pos));
        } else if (const int line = line_at(pos)) { // what a click would take
            stretch_ = Stretch{line};
        } else {
            stretch_.reset();
        }
        update_couplings();
        return;
    }
    if (tool_ == Tool::Bus) {
        const QPointF c = to_qt(snapped(pos));
        const QPointF half = turned_ ? QPointF(0, 0.5 * diagram::kDefaultBarLength) : QPointF(0.5 * diagram::kDefaultBarLength, 0);
        path.moveTo(c - half);
        path.lineTo(c + half);
    } else if (hangs(tool_)) { // only over a bus, where a click would connect it
        if (const Bus* bus = bus_near(pos)) {
            const Real offset = free_offset(net, *bus, diagram::offset_near(*bus, from_qt(pos)), 40.0);
            const Real side = diagram::side_of(*bus, from_qt(pos)) * (turned_ ? -1 : 1);
            const QPointF at = to_qt(diagram::bar_point(*bus, offset)), out = bus->bar_vertical ? QPointF(side, 0) : QPointF(0, side);
            path.moveTo(at);
            path.lineTo(at + out * 22.0);
            path.addEllipse(at + out * 33.0, 11.0, 11.0);
        }
    } else if (tool_ == Tool::Transformer3W) {
        for (const int id : chosen_buses_) {
            const Bus& b = net.bus_by_id(id);
            path.moveTo(b.pos_x, b.pos_y);
            path.lineTo(pos);
        }
    } else if (!chosen_buses_.empty()) {
        const Bus& from = net.bus_by_id(chosen_buses_.front());
        const DiagramPoint start = diagram::bar_point(from, start_offset_);
        const Bus* to = bus_near(pos);
        std::vector<DiagramPoint> pts;
        if (drawn_bends_.empty() && to && to->id != from.id) {
            pts = diagram::route(start, from.bar_vertical, diagram::bar_point(*to, diagram::offset_near(*to, from_qt(pos))),
                                 to->bar_vertical, {});
        } else {
            pts = drawn_bends_;
            pts.insert(pts.begin(), start);
            pts.push_back(to ? diagram::bar_point(*to, diagram::offset_near(*to, pts.back())) : square_to(pts.back(), pos));
        }
        path.moveTo(to_qt(pts.front()));
        for (const auto& p : pts) path.lineTo(to_qt(p));
    }
    preview_->setPath(path);
}

void OneLineScene::create(const QString& description, std::function<Ref(Study&)> add) {
    // Run after the current mouse event finishes: the dialog and the rebuild must not happen inside it.
    QTimer::singleShot(0, this, [this, description, add = std::move(add)] {
        Study draft = doc_.study();
        Ref ref = add(draft);
        if (!editor_(draft, ref, true)) return;
        if (ref.kind == Kind::Generator || ref.kind == Kind::Inverter) {
            // A source makes an ordinary bus hold its voltage.
            Bus& bus = draft.network.bus_by_id(find_hanging(draft.network, ref)->bus);
            if (bus.type == BusType::PQ) bus.type = BusType::PV;
        }
        select_after_rebuild_ = {ref};
        doc_.commit(description, std::move(draft));
    });
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

void OneLineScene::edit_properties(Ref ref) {
    if (!edit::exists(doc_.network(), ref)) return;
    Study draft = doc_.study();
    if (!editor_(draft, ref, false)) return;
    select_after_rebuild_ = {ref};
    doc_.commit(tr("Edit Properties"), std::move(draft));
}

void OneLineScene::delete_selected() {
    const auto refs = selected();
    if (refs.empty()) return;
    Study edited = doc_.study();
    edit::remove(edited, refs);
    doc_.commit(tr("Delete"), std::move(edited));
}

void OneLineScene::copy_selected() const {
    const Study clip = edit::extract(doc_.study(), selected());
    if (clip.network.buses().empty()) return;
    auto* mime = new QMimeData;
    mime->setData(kClipboardType, QByteArray::fromStdString(io::JsonModelIO::to_json_string(clip.network)));
    QApplication::clipboard()->setMimeData(mime);
}

void OneLineScene::paste() {
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    if (!mime || !mime->hasFormat(kClipboardType)) return;
    try {
        const Study clip = io::JsonModelIO::from_json_string(mime->data(kClipboardType).toStdString());
        Study edited = doc_.study();
        // Step clear of anything already there, so repeated pastes do not stack.
        Real shift = 40.0;
        const auto occupied = [&](Real d) {
            for (const Bus& c : clip.network.buses()) {
                for (const Bus& b : edited.network.buses()) {
                    if (std::abs(b.pos_x - c.pos_x - d) < 1.0 && std::abs(b.pos_y - c.pos_y - d) < 1.0) return true;
                }
            }
            return false;
        };
        while (occupied(shift)) shift += 40.0;
        select_after_rebuild_ = edit::paste(edited, clip, shift, shift);
        doc_.commit(tr("Paste"), std::move(edited));
    } catch (const std::exception&) {
        emit hint(tr("The clipboard does not hold equipment that can be pasted here."));
    }
}

bool OneLineScene::can_rotate() const {
    if (tool_ != Tool::Select) return tool_ == Tool::Bus || hangs(tool_);
    const auto refs = selected();
    return std::any_of(refs.begin(), refs.end(), [this](const Ref& r) { return r.kind == Kind::Bus || r.kind >= Kind::Generator; });
}

void OneLineScene::rotate() {
    if (tool_ == Tool::Select) {
        rotate_selected();
    } else if (can_rotate()) {
        turned_ = !turned_;
        update_preview(pointer_);
    }
}

void OneLineScene::rotate_selected() {
    Study edited = doc_.study();
    bool any = false;
    for (const Ref& r : selected()) {
        if (const auto hanging = find_hanging(edited.network, r)) {
            hanging->graphic->side = -hanging->graphic->side;
            any = true;
        }
        if (r.kind != Kind::Bus) continue;
        Bus& b = edited.network.bus_by_id(r.id);
        b.bar_vertical = !b.bar_vertical;
        any = true;
        // Hand-placed bends no longer fit the new direction.
        const auto reroute = [&r](auto& branches, auto from, auto to) {
            for (auto& x : branches) {
                if (x.*from == r.id || x.*to == r.id) x.graphic.bends.clear();
            }
        };
        reroute(edited.network.lines_mut(), &TransmissionLine::bus_from, &TransmissionLine::bus_to);
        reroute(edited.network.transformers_2w_mut(), &Transformer2W::bus_primary, &Transformer2W::bus_secondary);
    }
    if (any) doc_.commit(tr("Rotate"), std::move(edited), Document::Change::Drawing);
}

void OneLineScene::remove_bends() {
    Study edited = doc_.study();
    bool any = false;
    for (const Ref& r : selected()) {
        const auto b = find_branch(edited.network, r);
        if (!b || b->graphic->bends.empty()) continue;
        b->graphic->bends.clear();
        any = true;
    }
    if (any) doc_.commit(tr("Remove Bends"), std::move(edited), Document::Change::Drawing);
}

// ---------------------------------------------------------------------------

OneLineView::OneLineView(OneLineScene* scene, QWidget* parent) : QGraphicsView(scene, parent) {
    setRenderHint(QPainter::Antialiasing);
    setTransformationAnchor(AnchorUnderMouse);
    setResizeAnchor(AnchorViewCenter);
    setViewportUpdateMode(SmartViewportUpdate);
    setMouseTracking(true);
    setFrameShape(NoFrame);
    scene->prepare_view(this);
}

void OneLineView::zoom_by(Real factor) {
    const Real scale_now = transform().m11();
    const Real f = std::clamp(scale_now * factor, 0.05, 8.0) / scale_now;
    scale(f, f);
}

void OneLineView::zoom_to_fit() {
    const QRectF bounds = scene()->itemsBoundingRect();
    if (bounds.isEmpty()) {
        resetTransform();
        centerOn(0, 0);
        return;
    }
    zoom_to(bounds);
}

void OneLineView::zoom_to(const QRectF& area) {
    constexpr Real kClosest = 1.5;
    fitInView(area.adjusted(-40, -40, 40, 40), Qt::KeepAspectRatio);
    if (transform().m11() > kClosest) {
        resetTransform();
        scale(kClosest, kClosest);
        centerOn(area.center());
    }
}

void OneLineView::wheelEvent(QWheelEvent* event) {
    emit activated();
    zoom_by(std::pow(1.0015, event->angleDelta().y()));
    event->accept();
}

void OneLineView::mousePressEvent(QMouseEvent* event) {
    emit activated();
    if (event->button() == Qt::MiddleButton) {
        panning_ = true;
        pan_from_ = event->pos();
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QGraphicsView::mousePressEvent(event);
}

void OneLineView::mouseMoveEvent(QMouseEvent* event) {
    emit pointer_moved(mapToScene(event->pos()));
    if (panning_) {
        const QPoint d = event->pos() - pan_from_;
        pan_from_ = event->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - d.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - d.y());
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void OneLineView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::MiddleButton && panning_) {
        panning_ = false;
        static_cast<OneLineScene*>(scene())->prepare_view(this);
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

} // namespace vail::app
