#include "plexplugin.h"

#include "browser.h"
#include "client.h"
#include "input.h"
#include "session.h"
#include "settings.h"
#include "settingsdialog.h"

#include <core/accountstore.h>
#include <core/network/networkaccessmanager.h>
#include <core/player/playercontroller.h>
#include <core/plugins/coreplugincontext.h>
#include <gui/guiconstants.h>
#include <gui/plugins/guiplugincontext.h>
#include <gui/widgetprovider.h>
#include <utils/actions/actioncontainer.h>
#include <utils/actions/actionmanager.h>
#include <utils/actions/command.h>
#include <utils/settings/settingsmanager.h>
#include <utils/utils.h>

#include <QAction>
#include <QFutureWatcher>
#include <QMainWindow>
#include <QMessageBox>

using namespace Qt::StringLiterals;

namespace Plex {
namespace {
const auto AccountName = u"Plugin/Plex"_s;
const auto TokenField  = u"Token"_s;
const auto WidgetKey   = u"PlexBrowser"_s;

class SettingsProvider : public Fooyin::PluginSettingsProvider
{
public:
    explicit SettingsProvider(std::function<QDialog*(QWidget*)> create)
        : m_create{std::move(create)}
    { }

protected:
    QDialog* createSettings(QWidget* parent) override
    {
        return m_create(parent);
    }

private:
    std::function<QDialog*(QWidget*)> m_create;
};
} // namespace

PlexPlugin::PlexPlugin()  = default;
PlexPlugin::~PlexPlugin() = default;

void PlexPlugin::initialise(const Fooyin::CorePluginContext& context)
{
    qRegisterMetaType<Plex::Item>();

    m_settings         = context.settingsManager;
    m_playerController = context.playerController;
    m_session          = std::make_shared<Session>(context.audioLoader);
    m_session->setClientId(clientIdentifier(*m_settings));
    m_client   = new Client(context.networkAccess, m_session, this);
    m_accounts = std::make_unique<Fooyin::AccountStore>(context.dbPool);

    // Don't block startup on loading the token
    using Values  = std::optional<Fooyin::AccountStore::Values>;
    auto* watcher = new QFutureWatcher<Values>(this);
    QObject::connect(watcher, &QFutureWatcher<Values>::finished, this, [this, watcher] {
        watcher->deleteLater();
        QString token;
        if(watcher->future().resultCount() > 0) {
            if(const Values values = watcher->result()) {
                if(const auto it = values->find(TokenField); it != values->cend()) {
                    token = it->second;
                }
            }
        }
        // Signed in from the settings dialog while this was loading
        if(!m_session->userToken().isEmpty()) {
            return;
        }
        if(token.isEmpty()) {
            m_client->signOut();
        }
        else {
            m_client->signIn(token);
        }
    });
    watcher->setFuture(m_accounts->loadAsync(AccountName, {TokenField}));

    QObject::connect(m_playerController, &Fooyin::PlayerController::currentTrackChanged, this,
                     [this](const Fooyin::Track& track) {
                         m_playingPath = track.filepath();
                         m_scrobbled   = false;
                     });
    QObject::connect(m_playerController, &Fooyin::PlayerController::positionChanged, this,
                     &PlexPlugin::handlePosition);
}

void PlexPlugin::initialise(const Fooyin::GuiPluginContext& context)
{
    m_playlistInteractor = context.playlistInteractor;
    m_playlistController = context.playlistSelection;

    const auto createBrowser = [this] {
        return new Browser(m_client, m_playlistInteractor, m_playlistController, [this] { openSettings(); });
    };

    context.widgetProvider->registerWidget(WidgetKey, createBrowser, tr("Plex Browser"));
    context.widgetProvider->setSubMenus(WidgetKey, {tr("Library")});

    auto* libraryMenu = context.actionManager->actionContainer(Fooyin::Constants::Menus::Library);

    auto* showBrowser = new QAction(tr("&Plex Browser"), this);
    showBrowser->setStatusTip(tr("Browse your Plex music in a separate window"));
    auto* browserCmd = context.actionManager->registerAction(showBrowser, "Plex.ShowBrowser");
    browserCmd->setCategories({tr("Library"), tr("Plex")});
    QObject::connect(showBrowser, &QAction::triggered, this, [createBrowser] {
        createBrowser()->showStandaloneWindow(tr("Plex Browser"), u"Plex/BrowserWindowState"_s, QSize{420, 640});
    });

    auto* showSettings = new QAction(tr("Plex &Settings…"), this);
    auto* settingsCmd  = context.actionManager->registerAction(showSettings, "Plex.Settings");
    settingsCmd->setCategories({tr("Library"), tr("Plex")});
    QObject::connect(showSettings, &QAction::triggered, this, &PlexPlugin::openSettings);

    if(libraryMenu) {
        libraryMenu->addSeparator();
        libraryMenu->addAction(browserCmd);
        libraryMenu->addAction(settingsCmd);
    }
}

QString PlexPlugin::inputName() const
{
    return u"Plex"_s;
}

Fooyin::InputCreator PlexPlugin::inputCreator() const
{
    Fooyin::InputCreator creator;
    creator.decoder = [session = m_session] { return std::make_unique<PlexDecoder>(session); };
    creator.reader  = [session = m_session] { return std::make_unique<PlexReader>(session); };
    return creator;
}

std::unique_ptr<Fooyin::PluginSettingsProvider> PlexPlugin::settingsProvider() const
{
    return std::make_unique<SettingsProvider>([this](QWidget* parent) { return createSettingsDialog(parent); });
}

SettingsDialog* PlexPlugin::createSettingsDialog(QWidget* parent) const
{
    return new SettingsDialog(m_client, m_settings, [this](const QString& token) { saveToken(token); }, parent);
}

void PlexPlugin::openSettings()
{
    if(m_settingsDialog) {
        m_settingsDialog->raise();
        m_settingsDialog->activateWindow();
        return;
    }
    m_settingsDialog = createSettingsDialog(Fooyin::Utils::getMainWindow());
    m_settingsDialog->setAttribute(Qt::WA_DeleteOnClose);
    m_settingsDialog->show();
}

void PlexPlugin::saveToken(const QString& token) const
{
    const bool ok = token.isEmpty() ? m_accounts->remove(AccountName, {TokenField})
                                    : m_accounts->save(AccountName, {{TokenField, token}});
    if(!ok && !token.isEmpty()) {
        QMessageBox::warning(Fooyin::Utils::getMainWindow(), tr("Plex"),
                             tr("The Plex sign-in could not be stored. It will be used until fooyin is closed."));
    }
}

void PlexPlugin::handlePosition(uint64_t ms)
{
    if(!m_playingPath.startsWith(u"plex:"_s, Qt::CaseInsensitive)) {
        return;
    }
    const Fooyin::Track track = m_playerController->currentTrack();
    const uint64_t duration   = track.duration();
    if(duration == 0) {
        return;
    }
    // Repeating the same track starts it again from the top
    if(m_scrobbled && ms < duration / 10) {
        m_scrobbled = false;
        return;
    }
    if(m_scrobbled || ms < duration * 9 / 10 || !scrobbleEnabled(*m_settings)) {
        return;
    }
    m_scrobbled = true;
    if(const auto ref = parseTrackUrl(m_playingPath); ref && !ref->ratingKey.isEmpty()) {
        m_client->ping(ref->machineId, u"/:/scrobble"_s,
                       {{u"identifier"_s, u"com.plexapp.plugins.library"_s}, {u"key"_s, ref->ratingKey}});
    }
}
} // namespace Plex
