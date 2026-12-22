#pragma once

// Plex data types and JSON parsing, with no fooyin dependency so they can be unit tested.

#include <QByteArray>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>
#include <vector>

namespace Plex {
//! A PIN from plex.tv, used for the plex.tv/link sign-in flow.
struct Pin
{
    qint64 id{0};
    QString code;
    QString authToken;
    int expiresIn{0};
};

struct Connection
{
    QString uri;
    bool local{false};
    bool relay{false};
};

struct Server
{
    QString name;
    QString machineId;
    QString accessToken;
    bool owned{false};
    //! In the order they should be tried: local, then remote, then relay.
    std::vector<Connection> connections;
};

struct Section
{
    QString key;
    QString title;
};

//! An artist, album, playlist or track as Plex returns it.
struct Item
{
    QString type;
    QString ratingKey;
    QString parentRatingKey;
    QString grandparentRatingKey;
    QString title;
    QString parentTitle;
    QString grandparentTitle;
    QString originalTitle;
    QString thumb;
    QString parentThumb;
    QString composite;
    QStringList genres;
    int index{0};
    int parentIndex{0};
    int year{0};
    int leafCount{0};
    int userRating{-1};
    qint64 duration{0};
    qint64 addedAt{0};

    // Tracks only: the first media part
    QString partKey;
    QString container;
    QString audioCodec;
    int bitrate{0};
    int channels{0};
    qint64 size{0};

    [[nodiscard]] bool isTrack() const
    {
        return type == u"track";
    }
    //! The track artist, falling back to the album artist.
    [[nodiscard]] QString artist() const;
};

//! What a plex:// track URL refers to.
struct TrackRef
{
    QString machineId;
    QString partKey;
    QString ratingKey;
    QString albumKey;
    QString artistKey;
};

[[nodiscard]] std::optional<Pin> parsePin(const QByteArray& json);
//! Media servers from plex.tv's resources list, connections ordered by preference.
[[nodiscard]] std::vector<Server> parseServers(const QByteArray& json);
//! Music libraries only.
[[nodiscard]] std::vector<Section> parseMusicSections(const QByteArray& json);
[[nodiscard]] std::vector<Item> parseItems(const QByteArray& json);
//! The username from plex.tv's user endpoint.
[[nodiscard]] QString parseUsername(const QByteArray& json);

constexpr auto Scheme = "plex";

//! plex://<machine id><part key>?track=<key>&album=<key>&artist=<key>
[[nodiscard]] QString trackUrl(const QString& machineId, const Item& track);
[[nodiscard]] std::optional<TrackRef> parseTrackUrl(const QString& url);

//! A server URL with a path, query items and the token as X-Plex-Token.
[[nodiscard]] QUrl serverUrl(const QString& baseUri, const QString& path, const QString& token,
                             const QList<std::pair<QString, QString>>& query = {});
} // namespace Plex

Q_DECLARE_METATYPE(Plex::Item)
