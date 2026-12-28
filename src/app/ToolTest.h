// Uses one of the window's tools on the project that is open, without anyone clicking, and writes how it went.
#pragma once

#include <QString>

namespace e360 {

class Session;

// `tool` is "moves" (suggested camera moves), "travel" (look where I'm going) or "even" (even out colour). The project it
// leaves goes to `file`, the report beside it with .txt added. Then the app quits. False for a tool it doesn't know.
bool runToolTest(Session& session, const QString& tool, const QString& file);

}  // namespace e360
