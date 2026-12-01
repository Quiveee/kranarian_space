#ifndef SOLAR_SYSTEM_DIAGNOSTICS_H
#define SOLAR_SYSTEM_DIAGNOSTICS_H
#include <string>
namespace solar {
// Checks core runtime invariants and appends a timestamped result to the
// per-user diagnostics log. It never silently rewrites game state.
bool RunRuntimeDiagnostics(std::string& report);
}
#endif
