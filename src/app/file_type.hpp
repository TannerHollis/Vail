#pragma once

#include <QString>

namespace vail::app {

/// Let Windows open .vail files with this program, for this user only. Leaves another copy of Vail in charge as long as that is still there.
/// Returns whether something changed. The classes are in `root`, and `program` is the path of the program.
bool take_file_type(const QString& root, const QString& program);
/// The same for the running program and the real place. Does nothing on other systems.
void take_file_type();

} // namespace vail::app
