#pragma once

#include <vail/core/identity.hpp>
#include <vail/edit/study_edit.hpp>

#include <functional>
#include <map>
#include <string>

/// Every record of a study, and every place where one names another by its number. Each is listed once, here.
namespace vail::edit {

enum class RecordKind {
    Substation, Bus, Line, Mutual, Transformer2W, Transformer3W, Generator, Inverter, Load, Shunt, GroundingBank,
    RelayGroup, Device, Overcurrent, Zone, Differential, // the last four are within a relay group
    PowerFlowCase, FaultCase, Study, Contingency, Pair, PairCase, Coverage
};

[[nodiscard]] RecordKind record_kind(Kind kind);

/// `number` is that of the relay group for what is within one, and `name` then tells it apart there.
/// Pairs, the cases that a search found, and coverage have no identity: what they are about tells them apart.
void for_each_identity(Study& study, const std::function<void(RecordKind kind, int number, const std::string& name, Identity& identity)>& visit);

/// Where a reference is: the record, with the identity of the part for those within a relay group, and the field as in the file.
struct Link {
    RecordKind kind{};
    int number{0};
    const Identity* part{nullptr};
    const char* field{""};
};

/// Visit every number that names another record. Those that name nothing are 0 or less.
void for_each_link(Study& study, const std::function<void(const Link& from, RecordKind to, int& number)>& visit);
/// The same for those who don't need to know where it is.
void for_each_reference(Study& study, const std::function<void(RecordKind to, int& number)>& visit);

/// Give new records an identity, and copies another one than their original. What has the number that it had in `before` is the original.
void settle_identities(Study& study, const Study* before = nullptr);

/// For a model from a file, where the same file should always give the same: make those that are missing from the numbers.
void derive_identities(Study& study);

void clear_identities(Study& study);

/// New numbers for some records, also everywhere that others name them. {kind: {old number: new number}}
void renumber(Study& study, const std::map<RecordKind, std::map<int, int>>& numbers);

} // namespace vail::edit
