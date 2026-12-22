#pragma once

#include "core/plexapi.h"

#include <core/track.h>
#include <gui/fywidget.h>

#include <functional>
#include <map>
#include <vector>

class QComboBox;
class QLabel;
class QLineEdit;
class QModelIndex;
class QSortFilterProxyModel;
class QStandardItem;
class QStandardItemModel;
class QToolButton;
class QTreeView;

namespace Fooyin {
class CurrentPlaylistController;
class PlaylistInteractor;
} // namespace Fooyin

namespace Plex {
class Client;

/*!
 * Browses the music libraries on the signed-in Plex account by artist, album or playlist,
 * and sends tracks to fooyin playlists. Children are fetched when a row is first expanded.
 */
class Browser : public Fooyin::FyWidget
{
    Q_OBJECT

public:
    Browser(Client* client, Fooyin::PlaylistInteractor* playlistInteractor,
            Fooyin::CurrentPlaylistController* playlistController, std::function<void()> openSettings,
            QWidget* parent = nullptr);
    ~Browser() override;

    [[nodiscard]] QString name() const override;
    [[nodiscard]] QString layoutName() const override;

    void saveLayoutData(QJsonObject& layout) override;
    void loadLayoutData(const QJsonObject& layout) override;
    void populateContextMenu(QMenu* menu) override;

protected:
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    enum class View : uint8_t
    {
        Artists = 0,
        Albums,
        Playlists,
    };

    void updateState();
    void loadLibraries();
    void fillServers();
    void fillLibraries();
    void selectLibrary();
    void reload();
    void fetchChildren(QStandardItem* item);
    void fillChildren(QStandardItem* parent, const std::vector<Item>& items);
    [[nodiscard]] QStandardItem* makeItem(const Item& item) const;
    void showMessage(const QString& text, bool offerSettings = false);

    //! Resolves the selected rows to tracks, fetching what isn't loaded yet.
    void selectedTracks(std::function<void(Fooyin::TrackList tracks, QString name)> callback);
    void playIndex(const QModelIndex& index);
    void playTracks(const Fooyin::TrackList& tracks, int startIndex);

    Client* m_client;
    Fooyin::PlaylistInteractor* m_playlistInteractor;
    Fooyin::CurrentPlaylistController* m_playlistController;
    std::function<void()> m_openSettings;

    QComboBox* m_server;
    QComboBox* m_library;
    QComboBox* m_view;
    QToolButton* m_refresh;
    QLineEdit* m_search;
    QTreeView* m_tree;
    QLabel* m_message;
    QStandardItemModel* m_model;
    QSortFilterProxyModel* m_proxy;

    QString m_machineId;
    QString m_sectionKey;
    //! Library to select once libraries are loaded, from the saved layout
    QString m_savedLibrary;
    //! Music libraries of each reachable server, by machine identifier
    std::map<QString, std::vector<Section>> m_sections;
    quint64 m_loadGeneration{0};
};
} // namespace Plex
