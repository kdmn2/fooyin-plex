#pragma once

#include <QString>

namespace Fooyin {
class SettingsManager;
}

namespace Plex {
//! Random id identifying this fooyin install to Plex, created on first use.
[[nodiscard]] QString clientIdentifier(Fooyin::SettingsManager& settings);

[[nodiscard]] bool scrobbleEnabled(const Fooyin::SettingsManager& settings);
void setScrobbleEnabled(Fooyin::SettingsManager& settings, bool enabled);
} // namespace Plex
