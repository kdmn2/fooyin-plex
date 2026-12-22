#include "settings.h"

#include <utils/settings/settingsmanager.h>

#include <QUuid>

using namespace Qt::StringLiterals;

namespace Plex {
namespace {
const auto ClientIdKey = u"Plex/ClientIdentifier"_s;
const auto ScrobbleKey = u"Plex/Scrobble"_s;
} // namespace

QString clientIdentifier(Fooyin::SettingsManager& settings)
{
    QString id = settings.fileValue(ClientIdKey).toString();
    if(id.isEmpty()) {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        settings.fileSet(ClientIdKey, id);
    }
    return id;
}

bool scrobbleEnabled(const Fooyin::SettingsManager& settings)
{
    return settings.fileValue(ScrobbleKey, true).toBool();
}

void setScrobbleEnabled(Fooyin::SettingsManager& settings, bool enabled)
{
    settings.fileSet(ScrobbleKey, enabled);
}
} // namespace Plex
