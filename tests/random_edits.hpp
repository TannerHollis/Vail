#pragma once

#include <vail/edit/study_edit.hpp>

#include <random>

namespace vail::tests {

/// A small study with relays and a contingency.
edit::Study sample();

/// Some change that an engineer could make.
void change_something(edit::Study& s, std::mt19937& random);

} // namespace vail::tests
