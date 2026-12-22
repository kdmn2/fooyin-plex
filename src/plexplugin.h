#pragma once

#include <core/engine/inputplugin.h>
#include <core/plugins/coreplugin.h>
#include <core/plugins/plugin.h>
#include <core/track.h>
#include <gui/plugins/guiplugin.h>
#include <gui/plugins/pluginconfigguiplugin.h>

#include <QObject>
#include <QPointer>

#include <memory>

class QDialog;
class QWidget;

namespace Fooyin {
class AccountStore;
class CurrentPlaylistController;
class PlayerController;
class PlaylistInteractor;
class SettingsManager;
} // namespace Fooyin

namespace Plex {
class Client;
class Session;
class SettingsDialog;

class PlexPlugin : public QObject,
                   public Fooyin::Plugin,
                   public Fooyin::CorePlugin,
                   public Fooyin::InputPlugin,
                   public Fooyin::GuiPlugin,
                   public Fooyin::PluginConfigGuiPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOOYIN_PLUGIN_IID FILE "plex.json")
    Q_INTERFACES(Fooyin::Plugin Fooyin::CorePlugin Fooyin::InputPlugin Fooyin::GuiPlugin
                     Fooyin::PluginConfigGuiPlugin)

public:
    PlexPlugin();
    ~PlexPlugin() override;

    void initialise(const Fooyin::CorePluginContext& context) override;
    void initialise(const Fooyin::GuiPluginContext& context) override;

    [[nodiscard]] QString inputName() const override;
    [[nodiscard]] Fooyin::InputCreator inputCreator() const override;

    [[nodiscard]] std::unique_ptr<Fooyin::PluginSettingsProvider> settingsProvider() const override;

private:
    [[nodiscard]] SettingsDialog* createSettingsDialog(QWidget* parent) const;
    void openSettings();
    void saveToken(const QString& token) const;
    void handlePosition(uint64_t ms);

    Fooyin::SettingsManager* m_settings{nullptr};
    Fooyin::PlayerController* m_playerController{nullptr};
    Fooyin::PlaylistInteractor* m_playlistInteractor{nullptr};
    Fooyin::CurrentPlaylistController* m_playlistController{nullptr};
    std::unique_ptr<Fooyin::AccountStore> m_accounts;
    std::shared_ptr<Session> m_session;
    Client* m_client{nullptr};
    QPointer<QDialog> m_settingsDialog;

    // Marking the current track played on Plex
    QString m_playingPath;
    bool m_scrobbled{false};
};
} // namespace Plex
