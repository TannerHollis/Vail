#pragma once

#include "case_dialogs.hpp"

#include <vail/protection/relay_models.hpp>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vail::app {

/// Elements that got another name, in the order that happened.
using Renames = std::vector<std::pair<std::string, std::string>>;

/// Let the user change one of the relays in a group, or with an empty name add one. Returns its name then, or nothing if they
/// cancel, which leaves the study as it was. Its first relay gets the elements that the group has already.
std::optional<std::string> edit_relay(Study& study, int group_id, const std::string& relay, Renames& renames, QWidget* parent);

/// A relay group, which is also the breaker that its relays trip: whether that is closed and how fast it opens, which relays
/// there are and which of them are in service, and how it works with the other end. The settings of the elements are elsewhere.
class RelayGroupDialog : public FormDialog {
    Q_OBJECT

public:
    /// Changes `draft`, which may not be the study on screen, also if the user cancels.
    RelayGroupDialog(Study& draft, int id, bool is_new, QWidget* parent = nullptr);

    [[nodiscard]] QTableWidget* relays() const { return relays_; }
    void add();
    void edit();
    void remove();
    [[nodiscard]] const Renames& renames() const { return renames_; }
    /// The relay whose elements the user wants to go on with after this, with an empty name for the group as a whole.
    [[nodiscard]] const std::optional<std::string>& go_on_with() const { return go_on_with_; }

protected:
    void showEvent(QShowEvent* event) override;

private:
    /// A row of the list. Without a name, it stands for the elements of a group that says nothing about its relays.
    struct Row {
        std::string relay;
        bool loose{false}; // elements in no relay, next to others that are in one
    };
    [[nodiscard]] protection::RelayGroup& group() const;
    [[nodiscard]] const Row* selected() const;
    void fill(const std::string& select);
    void switch_relay(const Row& row, bool on);
    /// Let each relay say for itself whether it is in service.
    void settle_service();
    void update_buttons();

    Study& draft_;
    int id_;
    std::vector<Row> rows_;
    QTableWidget* relays_;
    QLabel* none_;
    QPushButton* edit_;
    QPushButton* remove_;
    Renames renames_;
    std::optional<std::string> go_on_with_;
    bool quiet_{false};
};

/// What one of the relays in a group is, for the records, and whether it is in service.
class RelayDialog : public FormDialog {
    Q_OBJECT

public:
    /// `taken` are the names of the others in this group.
    RelayDialog(protection::RelayDevice& draft, const QString& place, std::vector<std::string> taken, QWidget* parent = nullptr);
};

} // namespace vail::app
