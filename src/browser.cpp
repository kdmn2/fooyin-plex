#include "browser.h"

#include "client.h"
#include "session.h"
#include "tracks.h"

#include <core/player/playercontroller.h>
#include <core/playlist/playlist.h>
#include <core/playlist/playlisthandler.h>
#include <gui/playlist/currentplaylistcontroller.h>
#include <gui/playlist/playlistinteractor.h>
#include <gui/trackmimedata.h>

#include <QComboBox>
#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Plex {
namespace {
constexpr auto PlayPlaylistName = "Plex";

enum Role : int
{
    KindRole = Qt::UserRole + 1,
    ItemRole,
    LoadedRole,
    MachineRole,
};

enum class Kind : uint8_t
{
    Placeholder = 0,
    Artist,
    Album,
    Playlist,
    Track,
};

Kind kindOf(const QString& type)
{
    if(type == "artist"_L1) {
        return Kind::Artist;
    }
    if(type == "album"_L1) {
        return Kind::Album;
    }
    if(type == "playlist"_L1) {
        return Kind::Playlist;
    }
    if(type == "track"_L1) {
        return Kind::Track;
    }
    return Kind::Placeholder;
}

Kind kindOf(const QStandardItem* item)
{
    return item ? static_cast<Kind>(item->data(KindRole).toInt()) : Kind::Placeholder;
}

Item itemOf(const QStandardItem* item)
{
    return item->data(ItemRole).value<Item>();
}

QString formatDuration(qint64 ms)
{
    const qint64 secs = ms / 1000;
    if(secs >= 3600) {
        return u"%1:%2:%3"_s.arg(secs / 3600).arg((secs / 60) % 60, 2, 10, QChar{u'0'}).arg(secs % 60, 2, 10, QChar{u'0'});
    }
    return u"%1:%2"_s.arg(secs / 60).arg(secs % 60, 2, 10, QChar{u'0'});
}

QStandardItem* placeholder(const QString& text)
{
    auto* item = new QStandardItem(text);
    item->setData(static_cast<int>(Kind::Placeholder), KindRole);
    item->setFlags(Qt::ItemIsEnabled);
    return item;
}

//! Tracks already loaded under (or at) an item, without fetching anything.
Fooyin::TrackList loadedTracks(const QStandardItem* item)
{
    const QString machineId = item->data(MachineRole).toString();
    if(kindOf(item) == Kind::Track) {
        Fooyin::Track track = makeTrack(machineId, itemOf(item));
        return track.isValid() ? Fooyin::TrackList{track} : Fooyin::TrackList{};
    }
    Fooyin::TrackList tracks;
    for(int row{0}; row < item->rowCount(); ++row) {
        const auto childTracks = loadedTracks(item->child(row));
        tracks.insert(tracks.end(), childTracks.cbegin(), childTracks.cend());
    }
    return tracks;
}

//! Drags carry fooyin tracks, so rows can be dropped onto playlists.
class TrackModel : public QStandardItemModel
{
public:
    using QStandardItemModel::QStandardItemModel;

    [[nodiscard]] Qt::DropActions supportedDragActions() const override
    {
        return Qt::CopyAction;
    }

    [[nodiscard]] QMimeData* mimeData(const QModelIndexList& indexes) const override
    {
        Fooyin::TrackList tracks;
        for(const QModelIndex& index : indexes) {
            if(index.column() == 0) {
                const auto itemTracks = loadedTracks(itemFromIndex(index));
                tracks.insert(tracks.end(), itemTracks.cbegin(), itemTracks.cend());
            }
        }
        return tracks.empty() ? nullptr : new Fooyin::TrackMimeData(tracks);
    }
};

//! Filters the top level only, so an artist's albums still show when the artist matches.
class TopLevelFilter : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

protected:
    [[nodiscard]] bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override
    {
        return sourceParent.isValid() || QSortFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent);
    }
};

//! Visual order of an index, to keep multi-selections in the order they appear.
std::vector<int> rowPath(QModelIndex index)
{
    std::vector<int> path;
    while(index.isValid()) {
        path.insert(path.begin(), index.row());
        index = index.parent();
    }
    return path;
}
} // namespace

Browser::Browser(Client* client, Fooyin::PlaylistInteractor* playlistInteractor,
                 Fooyin::CurrentPlaylistController* playlistController, std::function<void()> openSettings,
                 QWidget* parent)
    : FyWidget{parent}
    , m_client{client}
    , m_playlistInteractor{playlistInteractor}
    , m_playlistController{playlistController}
    , m_openSettings{std::move(openSettings)}
    , m_server{new QComboBox(this)}
    , m_library{new QComboBox(this)}
    , m_view{new QComboBox(this)}
    , m_refresh{new QToolButton(this)}
    , m_search{new QLineEdit(this)}
    , m_tree{new QTreeView(this)}
    , m_message{new QLabel(this)}
    , m_model{new TrackModel(this)}
    , m_proxy{new TopLevelFilter(this)}
{
    setObjectName(Browser::name());

    m_library->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_library->setMinimumContentsLength(8);
    m_library->setToolTip(tr("Plex library"));
    m_server->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_server->setMinimumContentsLength(8);
    m_server->setToolTip(tr("Plex server"));
    m_server->hide();
    m_view->addItem(tr("Artists"));
    m_view->addItem(tr("Albums"));
    m_view->addItem(tr("Playlists"));
    m_refresh->setIcon(QIcon::fromTheme(u"view-refresh"_s));
    m_refresh->setToolTip(tr("Reload from Plex"));
    m_refresh->setAutoRaise(true);
    m_search->setPlaceholderText(tr("Filter…"));
    m_search->setClearButtonEnabled(true);

    m_message->setWordWrap(true);
    m_message->setAlignment(Qt::AlignCenter);
    m_message->setContentsMargins(6, 6, 6, 6);
    m_message->hide();

    m_proxy->setSourceModel(m_model);
    m_proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);

    m_tree->setModel(m_proxy);
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setDragEnabled(true);
    m_tree->setDragDropMode(QAbstractItemView::DragOnly);
    m_tree->setContextMenuPolicy(Qt::NoContextMenu);

    auto* top = new QHBoxLayout();
    top->setContentsMargins(0, 0, 0, 0);
    top->addWidget(m_server, 1);
    top->addWidget(m_library, 1);
    top->addWidget(m_view);
    top->addWidget(m_refresh);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    layout->addLayout(top);
    layout->addWidget(m_search);
    layout->addWidget(m_message);
    layout->addWidget(m_tree, 1);

    QObject::connect(m_client, &Client::stateChanged, this, &Browser::updateState);
    QObject::connect(m_server, &QComboBox::currentIndexChanged, this, [this] {
        fillLibraries();
        selectLibrary();
    });
    QObject::connect(m_library, &QComboBox::currentIndexChanged, this, &Browser::selectLibrary);
    QObject::connect(m_view, &QComboBox::currentIndexChanged, this, &Browser::reload);
    QObject::connect(m_refresh, &QToolButton::clicked, this, &Browser::reload);
    QObject::connect(m_search, &QLineEdit::textChanged, m_proxy, &QSortFilterProxyModel::setFilterFixedString);
    QObject::connect(m_message, &QLabel::linkActivated, this, [this] { m_openSettings(); });
    QObject::connect(m_tree, &QTreeView::expanded, this,
                     [this](const QModelIndex& index) { fetchChildren(m_model->itemFromIndex(m_proxy->mapToSource(index))); });
    QObject::connect(m_tree, &QTreeView::doubleClicked, this, &Browser::playIndex);

    updateState();
}

Browser::~Browser() = default;

QString Browser::name() const
{
    return tr("Plex Browser");
}

QString Browser::layoutName() const
{
    return u"PlexBrowser"_s;
}

void Browser::saveLayoutData(QJsonObject& layout)
{
    layout["Library"_L1] = m_machineId.isEmpty() ? m_savedLibrary : m_machineId + u'/' + m_sectionKey;
    layout["View"_L1]    = m_view->currentIndex();
}

void Browser::loadLayoutData(const QJsonObject& layout)
{
    m_savedLibrary = layout.value("Library"_L1).toString();
    const QSignalBlocker blocker{m_view};
    m_view->setCurrentIndex(std::clamp(layout.value("View"_L1).toInt(), 0, m_view->count() - 1));
}

void Browser::showMessage(const QString& text, bool offerSettings)
{
    if(text.isEmpty()) {
        m_message->hide();
        return;
    }
    QString html = text.toHtmlEscaped();
    if(offerSettings) {
        html += u"<br><a href=\"settings\">%1</a>"_s.arg(tr("Open Plex settings"));
    }
    m_message->setText(html);
    m_message->show();
}

void Browser::updateState()
{
    const auto session = m_client->session();
    switch(session->state()) {
        case Session::State::Starting:
            showMessage(tr("Loading…"));
            return;
        case Session::State::SignedOut:
            m_sections.clear();
            m_server->clear();
            m_server->hide();
            m_library->clear();
            m_model->clear();
            showMessage(tr("Sign in to Plex to browse your music."), true);
            return;
        case Session::State::Connecting:
            showMessage(tr("Connecting to Plex…"));
            return;
        case Session::State::Ready:
            break;
    }

    if(session->endpoints().empty()) {
        m_sections.clear();
        m_server->clear();
        m_server->hide();
        m_library->clear();
        m_model->clear();
        const QString error = m_client->lastError();
        showMessage(error.isEmpty() ? tr("No Plex servers are reachable.") : error, true);
        return;
    }
    loadLibraries();
}

void Browser::loadLibraries()
{
    struct Pending
    {
        std::map<QString, std::vector<Section>> sections;
        int remaining{0};
    };

    if(!m_machineId.isEmpty()) {
        m_savedLibrary = m_machineId + u'/' + m_sectionKey;
    }
    showMessage(tr("Loading libraries…"));

    const auto endpoints = m_client->session()->endpoints();
    auto pending         = std::make_shared<Pending>();
    pending->remaining   = static_cast<int>(endpoints.size());

    for(const auto& [machineId, endpoint] : endpoints) {
        m_client->get(
            machineId, u"/library/sections"_s, {}, this,
            [this, pending, endpoints, machineId](const QByteArray& data, const QString& /*error*/) {
                pending->sections[machineId] = parseMusicSections(data);
                if(--pending->remaining > 0) {
                    return;
                }

                m_sections = std::move(pending->sections);
                fillServers();
                if(m_library->count() == 0) {
                    m_machineId.clear();
                    m_sectionKey.clear();
                    m_model->clear();
                    showMessage(tr("No music libraries were found on your Plex servers."));
                    return;
                }
                selectLibrary();
            });
    }
}

void Browser::fillServers()
{
    const QString wanted = m_savedLibrary.section(u'/', 0, 0);

    const QSignalBlocker blocker{m_server};
    m_server->clear();
    const auto endpoints = m_client->session()->endpoints();
    for(const auto& server : m_client->servers()) {
        const auto it = m_sections.find(server.machineId);
        if(it != m_sections.end() && !it->second.empty() && endpoints.contains(server.machineId)) {
            m_server->addItem(endpoints.at(server.machineId).name, server.machineId);
        }
    }
    m_server->setCurrentIndex(std::max(m_server->findData(wanted), 0));
    m_server->setVisible(m_server->count() > 1);
    fillLibraries();
}

void Browser::fillLibraries()
{
    const QString machineId = m_server->currentData().toString();
    const QString wanted    = m_savedLibrary.section(u'/', 0, 0) == machineId ? m_savedLibrary.section(u'/', 1) : QString{};

    const QSignalBlocker blocker{m_library};
    m_library->clear();
    const auto it = m_sections.find(machineId);
    if(it == m_sections.end()) {
        return;
    }
    int music{-1};
    for(const auto& section : it->second) {
        const QString title = section.title.trimmed();
        m_library->addItem(title.isEmpty() ? tr("Library %1").arg(section.key) : title, section.key);
        if(music < 0 && title.contains(u"music"_s, Qt::CaseInsensitive)) {
            music = m_library->count() - 1;
        }
    }
    int index = m_library->findData(wanted);
    if(index < 0) {
        index = std::max(music, 0);
    }
    m_library->setCurrentIndex(index);
}

void Browser::selectLibrary()
{
    m_machineId  = m_server->currentData().toString();
    m_sectionKey = m_library->currentData().toString();
    if(!m_machineId.isEmpty() && !m_sectionKey.isEmpty()) {
        m_savedLibrary = m_machineId + u'/' + m_sectionKey;
    }
    reload();
}

void Browser::reload()
{
    const quint64 generation = ++m_loadGeneration;
    m_model->clear();
    if(m_machineId.isEmpty()) {
        return;
    }

    const auto view = static_cast<View>(m_view->currentIndex());
    QString path;
    QList<std::pair<QString, QString>> query;
    switch(view) {
        case View::Artists:
            path  = u"/library/sections/%1/all"_s.arg(m_sectionKey);
            query = {{u"type"_s, u"8"_s}};
            break;
        case View::Albums:
            path  = u"/library/sections/%1/all"_s.arg(m_sectionKey);
            query = {{u"type"_s, u"9"_s}};
            break;
        case View::Playlists:
            path  = u"/playlists"_s;
            query = {{u"playlistType"_s, u"audio"_s}};
            break;
    }

    showMessage(tr("Loading…"));
    m_client->get(m_machineId, path, query, this, [this, generation](const QByteArray& data, const QString& error) {
        if(generation != m_loadGeneration) {
            return;
        }
        if(!error.isEmpty()) {
            showMessage(tr("Could not load from Plex: %1").arg(error));
            return;
        }
        const auto items = parseItems(data);
        showMessage(items.empty() ? tr("Nothing here yet.") : QString{});
        fillChildren(m_model->invisibleRootItem(), items);
    });
}

QStandardItem* Browser::makeItem(const Item& item) const
{
    const Kind kind      = kindOf(item.type);
    const auto view      = static_cast<View>(m_view->currentIndex());
    QString text;

    switch(kind) {
        case Kind::Artist:
            text = item.title.isEmpty() ? tr("[Unknown artist]") : item.title;
            break;
        case Kind::Album:
            text = (view == View::Albums && !item.parentTitle.isEmpty())
                     ? u"%1 – %2"_s.arg(item.parentTitle, item.title)
                     : item.title;
            if(item.year > 0) {
                text += u" (%1)"_s.arg(item.year);
            }
            break;
        case Kind::Playlist:
            text = item.leafCount > 0 ? u"%1 (%2)"_s.arg(item.title).arg(item.leafCount) : item.title;
            break;
        case Kind::Track:
        case Kind::Placeholder:
            text = item.title;
            break;
    }

    auto* row = new QStandardItem(text);
    row->setData(static_cast<int>(kind), KindRole);
    row->setData(QVariant::fromValue(item), ItemRole);
    row->setData(m_machineId, MachineRole);
    row->setEditable(false);
    if(kind != Kind::Track) {
        row->appendRow(placeholder(tr("Loading…")));
    }
    return row;
}

void Browser::fillChildren(QStandardItem* parent, const std::vector<Item>& children)
{
    const Kind parentKind = parent == m_model->invisibleRootItem() ? Kind::Placeholder : kindOf(parent);
    parent->removeRows(0, parent->rowCount());

    std::vector<Item> items = children;
    if(parentKind == Kind::Album) {
        // Fill in what the album listing left out, so playlists show the album
        const Item album = itemOf(parent);
        for(Item& item : items) {
            if(item.parentTitle.isEmpty()) {
                item.parentTitle = album.title;
            }
            if(item.parentRatingKey.isEmpty()) {
                item.parentRatingKey = album.ratingKey;
            }
            if(item.grandparentTitle.isEmpty()) {
                item.grandparentTitle = album.parentTitle;
            }
            if(item.year == 0) {
                item.year = album.year;
            }
        }
    }

    QList<QStandardItem*> rows;
    rows.reserve(static_cast<qsizetype>(items.size()));
    for(const auto& item : items) {
        QStandardItem* row = makeItem(item);
        if(item.isTrack()) {
            // Albums show numbers, playlists show who it's by
            QString text = item.title;
            if(parentKind == Kind::Playlist) {
                text = u"%1 – %2"_s.arg(item.artist(), item.title);
            }
            else {
                if(item.index > 0) {
                    text = u"%1. %2"_s.arg(item.index, 2, 10, QChar{u'0'}).arg(item.title);
                }
                if(!item.originalTitle.isEmpty() && item.originalTitle != item.grandparentTitle) {
                    text += u" – "_s + item.originalTitle;
                }
            }
            if(item.duration > 0) {
                text += u"  [%1]"_s.arg(formatDuration(item.duration));
            }
            row->setText(text);
            QStringList info;
            if(!item.audioCodec.isEmpty()) {
                info.append(item.audioCodec.toUpper());
            }
            if(item.bitrate > 0) {
                info.append(tr("%1 kbps").arg(item.bitrate));
            }
            row->setToolTip(info.join(u" · "_s));
        }
        rows.append(row);
    }
    if(parent == m_model->invisibleRootItem()) {
        for(QStandardItem* row : std::as_const(rows)) {
            m_model->appendRow(row);
        }
    }
    else {
        parent->appendRows(rows);
        if(rows.isEmpty()) {
            parent->appendRow(placeholder(tr("(empty)")));
        }
    }
}

void Browser::fetchChildren(QStandardItem* item)
{
    if(!item || item->data(LoadedRole).toBool()) {
        return;
    }
    const Kind kind = kindOf(item);
    const Item data = itemOf(item);
    QString path;
    if(kind == Kind::Artist || kind == Kind::Album) {
        path = u"/library/metadata/%1/children"_s.arg(data.ratingKey);
    }
    else if(kind == Kind::Playlist) {
        path = u"/playlists/%1/items"_s.arg(data.ratingKey);
    }
    else {
        return;
    }

    item->setData(true, LoadedRole);
    const QPersistentModelIndex index{item->index()};
    m_client->get(item->data(MachineRole).toString(), path, {}, this,
                  [this, index](const QByteArray& reply, const QString& error) {
                      if(!index.isValid()) {
                          return;
                      }
                      QStandardItem* parent = m_model->itemFromIndex(index);
                      if(!error.isEmpty()) {
                          parent->setData(false, LoadedRole);
                          parent->removeRows(0, parent->rowCount());
                          parent->appendRow(placeholder(tr("Could not load: %1").arg(error)));
                          return;
                      }
                      fillChildren(parent, parseItems(reply));
                  });
}

void Browser::selectedTracks(std::function<void(Fooyin::TrackList, QString)> callback)
{
    QModelIndexList selected;
    for(const QModelIndex& index : m_tree->selectionModel()->selectedRows()) {
        selected.append(m_proxy->mapToSource(index));
    }
    std::ranges::sort(selected, [](const QModelIndex& a, const QModelIndex& b) { return rowPath(a) < rowPath(b); });

    // Drop rows whose parent is also selected, so tracks aren't added twice
    std::vector<QStandardItem*> items;
    for(const QModelIndex& index : std::as_const(selected)) {
        bool parentSelected{false};
        for(QModelIndex parent = index.parent(); parent.isValid(); parent = parent.parent()) {
            parentSelected |= selected.contains(parent);
        }
        QStandardItem* item = m_model->itemFromIndex(index);
        if(!parentSelected && kindOf(item) != Kind::Placeholder) {
            items.push_back(item);
        }
    }
    if(items.empty()) {
        return;
    }

    QString name = QString::fromLatin1(PlayPlaylistName);
    if(items.size() == 1 && kindOf(items.front()) != Kind::Track) {
        name = itemOf(items.front()).title;
    }

    struct Pending
    {
        std::vector<Fooyin::TrackList> parts;
        int remaining{0};
        QStringList errors;
    };
    auto pending       = std::make_shared<Pending>();
    pending->parts.resize(items.size());
    pending->remaining = static_cast<int>(items.size());

    const auto finishOne = [this, pending, callback, name] {
        if(--pending->remaining > 0) {
            return;
        }
        Fooyin::TrackList tracks;
        for(const auto& part : pending->parts) {
            tracks.insert(tracks.end(), part.cbegin(), part.cend());
        }
        if(!pending->errors.isEmpty()) {
            showMessage(tr("Some tracks could not be loaded: %1").arg(pending->errors.constFirst()));
        }
        if(!tracks.empty()) {
            callback(tracks, name);
        }
    };

    for(size_t i{0}; i < items.size(); ++i) {
        QStandardItem* item     = items[i];
        const Kind kind         = kindOf(item);
        const QString machineId = item->data(MachineRole).toString();
        const bool loaded       = item->data(LoadedRole).toBool() && kindOf(item->child(0)) != Kind::Placeholder;

        if(kind == Kind::Track || (loaded && kind != Kind::Artist)) {
            pending->parts[i] = loadedTracks(item);
            finishOne();
            continue;
        }

        const Item data    = itemOf(item);
        const QString path = kind == Kind::Playlist ? u"/playlists/%1/items"_s.arg(data.ratingKey)
                                                    : u"/library/metadata/%1/allLeaves"_s.arg(data.ratingKey);
        m_client->get(machineId, path, {}, this,
                      [pending, i, machineId, finishOne](const QByteArray& reply, const QString& error) {
                          if(error.isEmpty()) {
                              pending->parts[i] = makeTracks(machineId, parseItems(reply));
                          }
                          else {
                              pending->errors.append(error);
                          }
                          finishOne();
                      });
    }
}

void Browser::playIndex(const QModelIndex& proxyIndex)
{
    QStandardItem* item = m_model->itemFromIndex(m_proxy->mapToSource(proxyIndex));
    if(kindOf(item) != Kind::Track) {
        return;
    }

    // Play the whole album or playlist, starting from this track
    QStandardItem* parent = item->parent();
    if(!parent) {
        playTracks(loadedTracks(item), 0);
        return;
    }
    Fooyin::TrackList tracks;
    int start{0};
    for(int row{0}; row < parent->rowCount(); ++row) {
        QStandardItem* sibling = parent->child(row);
        if(sibling == item) {
            start = static_cast<int>(tracks.size());
        }
        const auto siblingTracks = loadedTracks(sibling);
        tracks.insert(tracks.end(), siblingTracks.cbegin(), siblingTracks.cend());
    }
    playTracks(tracks, start);
}

void Browser::playTracks(const Fooyin::TrackList& tracks, int startIndex)
{
    if(tracks.empty()) {
        return;
    }
    Fooyin::PlaylistHandler* handler = m_playlistInteractor->handler();
    Fooyin::Playlist* playlist       = handler->createPlaylist(QString::fromLatin1(PlayPlaylistName), tracks);
    if(!playlist) {
        return;
    }
    m_playlistController->changeCurrentPlaylist(playlist->id());
    playlist->changeCurrentIndex(std::clamp(startIndex, 0, static_cast<int>(tracks.size()) - 1));
    m_playlistInteractor->playerController()->startPlayback(playlist);
}

void Browser::populateContextMenu(QMenu* menu)
{
    const bool hasSelection = m_tree->selectionModel() && m_tree->selectionModel()->hasSelection();

    auto* play = menu->addAction(tr("Play"));
    play->setEnabled(hasSelection);
    QObject::connect(play, &QAction::triggered, this, [this] {
        selectedTracks([this](const Fooyin::TrackList& tracks, const QString&) { playTracks(tracks, 0); });
    });

    auto* add = menu->addAction(tr("Add to current playlist"));
    add->setEnabled(hasSelection);
    QObject::connect(add, &QAction::triggered, this, [this] {
        selectedTracks([this](const Fooyin::TrackList& tracks, const QString&) {
            m_playlistInteractor->tracksToCurrentPlaylist(tracks);
        });
    });

    auto* send = menu->addAction(tr("Send to new playlist"));
    send->setEnabled(hasSelection);
    QObject::connect(send, &QAction::triggered, this, [this] {
        selectedTracks([this](const Fooyin::TrackList& tracks, const QString& name) {
            m_playlistInteractor->tracksToNewPlaylist(name, tracks, false);
        });
    });

    auto* queue = menu->addAction(tr("Add to playback queue"));
    queue->setEnabled(hasSelection);
    QObject::connect(queue, &QAction::triggered, this, [this] {
        selectedTracks([this](const Fooyin::TrackList& tracks, const QString&) {
            m_playlistInteractor->playerController()->queueTracks(tracks);
        });
    });

    menu->addSeparator();
    QObject::connect(menu->addAction(tr("Reload")), &QAction::triggered, this, &Browser::reload);
    QObject::connect(menu->addAction(tr("Plex settings…")), &QAction::triggered, this, [this] { m_openSettings(); });
}

void Browser::contextMenuEvent(QContextMenuEvent* event)
{
    if(!m_tree->geometry().contains(event->pos())) {
        return;
    }
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    populateContextMenu(menu);
    menu->popup(event->globalPos());
}
} // namespace Plex
