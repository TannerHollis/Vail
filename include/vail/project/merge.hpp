#pragma once

#include <vail/project/compare.hpp>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/// Brings the changes of two people together, who both started from the same version of a model. See docs/PROJECTS.md.
namespace vail::project {

enum class Side { Mine, Theirs };

/// One thing that can be taken from one side or the other: an item that one of them added or deleted, or values of an item that
/// belong together, such as the impedances of a line.
struct Decision {
    std::string id; // the same each time that these versions are merged
    bool system{false}; // about the whole model, so there is no kind
    RecordKind kind{};
    std::string key; // of the item, as in ItemChange
    int relay{0};    // for what is in a relay group, a number that all in the same group share
    std::string name;
    std::string within;
    std::string label; // what the values are, such as "Impedances". Empty if it is about the whole item
    Topic topic{Topic::Model};
    std::optional<ItemChange::What> mine; // what each side did, if anything
    std::optional<ItemChange::What> theirs;

    struct Value {
        std::string label;
        std::string base; // with units. Empty if there was none
        std::string mine;
        std::string theirs;
    };
    std::vector<Value> values;

    bool both{false}; // both did the same, so there is nothing to choose
    bool asks{false}; // both changed it, and neither can be assumed to be right
};

/// What became of a decision.
struct Taken {
    Side side{Side::Theirs}; // the side whose version is in the result. With `open`, only for now
    bool open{false};        // someone has to choose first
    bool follows{false};     // it goes with another one, whatever was chosen here
    std::string because;     // what it goes with, or what needs it
};

using Choices = std::map<std::string, Side>; // by the id of the decision

struct Merged {
    std::vector<Taken> taken; // one for each decision
    std::size_t open{0};
    Study study; // with the decisions that are open taken as they are for now, so only good for a look as long as there are any
    std::vector<std::string> notes; // what Vail had to change so that both fit, and what looks like the same thing twice
};

class Merge {
public:
    /// Numbers, names, and places on the diagram of the `home` side stay if both can't have theirs. Throws std::runtime_error if a model is
    /// damaged.
    Merge(const Study& base, const Study& mine, const Study& theirs, Side home = Side::Theirs);
    ~Merge();
    Merge(Merge&&) noexcept;
    Merge& operator=(Merge&&) noexcept;

    [[nodiscard]] const std::vector<Decision>& decisions() const;
    /// Something that both added was only matched by its number, because one of the files is older than identities.
    [[nodiscard]] bool by_number() const;
    /// The result for these choices. What isn't among them takes the change of the only side that has one.
    [[nodiscard]] Merged resolve(const Choices& choices = {}) const;

private:
    struct Parts;
    std::unique_ptr<const Parts> parts_;
};

} // namespace vail::project
