#pragma once

#include <vail/edit/records.hpp>
#include <vail/io/json.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

/// What differs between two versions of a model. See docs/PROJECTS.md.
namespace vail::project {

using edit::RecordKind;
using edit::Study;

/// What a difference is about. Only the first kind changes what the model says.
enum class Topic {
    Model,   // equipment, settings, and decisions
    Drawing, // where things are on the diagram
    Results  // what follows from the rest: accepted numbers, and what searches found
};

struct FieldChange {
    std::string field; // as in the file; a dot leads into a part, as in "graphic.placed"
    Topic topic{Topic::Model};
    std::optional<io::json::Value> before; // nothing: not there
    std::optional<io::json::Value> after;
    std::string before_text; // with the unit, as the dialogs show it
    std::string after_text;
};

struct ItemChange {
    enum class What { Added, Deleted, Changed };

    What what{What::Changed};
    RecordKind kind{};
    std::string key;      // tells it apart from all others of its kind: its identity if it has one
    int number{0};        // while comparing: that in the first model, or one that is free in both. Of the relay group for what is in one
    int before_number{0}; // 0 if it was not there
    int after_number{0};
    std::string name;
    std::string within;   // the relay group or study that it belongs to
    std::optional<Ref> before_place; // where it is on the diagram of the first model
    std::optional<Ref> after_place;  // for a deleted relay, its line if that is still there
    std::vector<FieldChange> fields; // for what was added or deleted, those that differ from a blank one

    [[nodiscard]] Topic topic() const;
};

struct Comparison {
    std::vector<FieldChange> system; // the bases, and what holds for all coordination pairs
    std::vector<ItemChange> items;
    bool other_base{false}; // values in per unit are then those on the base of the first model
    bool by_number{false};  // some were only matched by numbers, because one of the files was older than identities

    [[nodiscard]] bool empty() const { return system.empty() && items.empty(); }
    /// How many items have a change of this kind, with one more for the system.
    [[nodiscard]] std::size_t count(Topic topic) const;
};

[[nodiscard]] Comparison compare(const Study& before, const Study& after);

/// Make all the changes in the first model. The result is the second one, apart from the order of records.
[[nodiscard]] Study apply(const Study& before, const Comparison& changes);

// --- Words -----------------------------------------------------------------------------------------------------------------

/// "Line", "Distance zone".
[[nodiscard]] const char* kind_text(RecordKind kind);
/// What the dialogs call a field, or nothing for one that has no name yet.
[[nodiscard]] std::optional<std::string> field_text(RecordKind kind, const std::string& field);
/// The same for what belongs to the whole model.
[[nodiscard]] std::optional<std::string> system_field_text(const std::string& field);

} // namespace vail::project
