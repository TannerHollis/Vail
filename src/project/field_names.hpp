#pragma once

#include <vail/edit/records.hpp>

#include <vector>

namespace vail::project {

using edit::RecordKind;

/// How a value is written for people.
enum class Show {
    Number,     // with the unit; also text, and yes or no
    Nameplate,  // an impedance in per unit, which the dialog shows on the nameplate base
    NameplateY, // an admittance
    BankOhms,   // an impedance of a grounding bank, which the dialog shows in ohms
    Enum,       // one of the words
    Record,     // the number of another record
    Breaker,    // three poles
    FaultTypes, // which of the four are on
    Equipment,  // one or several, as kind and number
    Complex,
    Count       // too much to write out
};

struct Field {
    const char* key; // as in the file. With the kind in front for a name that means something else elsewhere
    const char* label;
    const char* unit{""};
    Show show{Show::Number};
    std::vector<const char*> words{};
    RecordKind to{RecordKind::Bus};
};

/// Every field in src/io/study_fields.hpp has to be here, which a test checks.
[[nodiscard]] const std::vector<Field>& all_fields();

} // namespace vail::project
