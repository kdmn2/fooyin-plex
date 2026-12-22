#include "plexapi.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Plex {
namespace {
QJsonObject container(const QByteArray& json)
{
    return QJsonDocument::fromJson(json).object().value("MediaContainer"_L1).toObject();
}

QString str(const QJsonObject& obj, QLatin1StringView key)
{
    const QJsonValue value = obj.value(key);
    // Keys are strings in Plex's JSON, but some versions send numbers
    return value.isDouble() ? QString::number(value.toInteger()) : value.toString();
}

int connectionRank(const Connection& conn)
{
    if(conn.relay) {
        return 2;
    }
    return conn.local ? 0 : 1;
}

//! Prefers a non-empty value: some servers send empty titles but fill in the sort title
QString nonEmpty(const QJsonObject& obj, QLatin1StringView key, QLatin1StringView fallbackKey)
{
    const QString value = obj.value(key).toString();
    return value.isEmpty() ? obj.value(fallbackKey).toString() : value;
}

Item parseItem(const QJsonObject& obj)
{
    Item item;
    item.type                 = obj.value("type"_L1).toString();
    item.ratingKey            = str(obj, "ratingKey"_L1);
    item.parentRatingKey      = str(obj, "parentRatingKey"_L1);
    item.grandparentRatingKey = str(obj, "grandparentRatingKey"_L1);
    item.title                = nonEmpty(obj, "title"_L1, "titleSort"_L1);
    item.parentTitle          = obj.value("parentTitle"_L1).toString();
    item.grandparentTitle     = obj.value("grandparentTitle"_L1).toString();
    item.originalTitle        = obj.value("originalTitle"_L1).toString();
    item.thumb                = obj.value("thumb"_L1).toString();
    item.parentThumb          = obj.value("parentThumb"_L1).toString();
    item.composite            = obj.value("composite"_L1).toString();
    item.index                = obj.value("index"_L1).toInt();
    item.parentIndex          = obj.value("parentIndex"_L1).toInt();
    item.leafCount            = obj.value("leafCount"_L1).toInt();
    item.duration             = obj.value("duration"_L1).toInteger();
    item.addedAt              = obj.value("addedAt"_L1).toInteger();
    item.year = obj.value("year"_L1).toInt(obj.value("parentYear"_L1).toInt());
    if(obj.contains("userRating"_L1)) {
        item.userRating = static_cast<int>(obj.value("userRating"_L1).toDouble());
    }

    const QJsonArray genres = obj.value("Genre"_L1).toArray();
    for(const auto& genre : genres) {
        if(const QString tag = genre.toObject().value("tag"_L1).toString(); !tag.isEmpty()) {
            item.genres.append(tag);
        }
    }

    const QJsonArray media = obj.value("Media"_L1).toArray();
    if(!media.isEmpty()) {
        const QJsonObject first = media.first().toObject();
        item.container          = first.value("container"_L1).toString();
        item.audioCodec         = first.value("audioCodec"_L1).toString();
        item.bitrate            = first.value("bitrate"_L1).toInt();
        item.channels           = first.value("audioChannels"_L1).toInt();
        const QJsonArray parts  = first.value("Part"_L1).toArray();
        if(!parts.isEmpty()) {
            const QJsonObject part = parts.first().toObject();
            item.partKey           = part.value("key"_L1).toString();
            item.size              = part.value("size"_L1).toInteger();
            if(item.container.isEmpty()) {
                item.container = part.value("container"_L1).toString();
            }
        }
    }
    return item;
}
} // namespace

QString Item::artist() const
{
    return originalTitle.isEmpty() ? grandparentTitle : originalTitle;
}

std::optional<Pin> parsePin(const QByteArray& json)
{
    const QJsonObject obj = QJsonDocument::fromJson(json).object();
    if(!obj.contains("id"_L1) || !obj.contains("code"_L1)) {
        return {};
    }
    Pin pin;
    pin.id        = obj.value("id"_L1).toInteger();
    pin.code      = obj.value("code"_L1).toString();
    pin.authToken = obj.value("authToken"_L1).toString();
    pin.expiresIn = obj.value("expiresIn"_L1).toInt();
    return pin;
}

std::vector<Server> parseServers(const QByteArray& json)
{
    std::vector<Server> servers;
    const QJsonArray resources = QJsonDocument::fromJson(json).array();
    for(const auto& value : resources) {
        const QJsonObject res = value.toObject();
        if(!res.value("provides"_L1).toString().split(u',').contains("server"_L1)) {
            continue;
        }
        Server server;
        server.name        = res.value("name"_L1).toString();
        server.machineId   = res.value("clientIdentifier"_L1).toString();
        server.accessToken = res.value("accessToken"_L1).toString();
        server.owned       = res.value("owned"_L1).toBool();

        const QJsonArray connections = res.value("connections"_L1).toArray();
        for(const auto& connValue : connections) {
            const QJsonObject conn = connValue.toObject();
            Connection connection;
            connection.uri   = conn.value("uri"_L1).toString();
            connection.local = conn.value("local"_L1).toBool();
            connection.relay = conn.value("relay"_L1).toBool();
            if(!connection.uri.isEmpty()) {
                server.connections.push_back(connection);
            }
        }
        std::ranges::stable_sort(server.connections, {}, connectionRank);

        if(!server.machineId.isEmpty()) {
            servers.push_back(std::move(server));
        }
    }
    std::ranges::stable_sort(servers, [](const Server& a, const Server& b) {
        if(a.owned != b.owned) {
            return a.owned;
        }
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return servers;
}

std::vector<Section> parseMusicSections(const QByteArray& json)
{
    std::vector<Section> sections;
    const QJsonArray dirs = container(json).value("Directory"_L1).toArray();
    for(const auto& value : dirs) {
        const QJsonObject dir = value.toObject();
        if(dir.value("type"_L1).toString() == "artist"_L1) {
            sections.push_back({.key = str(dir, "key"_L1), .title = dir.value("title"_L1).toString()});
        }
    }
    return sections;
}

std::vector<Item> parseItems(const QByteArray& json)
{
    const QJsonObject mc = container(json);

    // Listings of one album or artist may leave the shared parent fields to the container
    const QString parentTitle      = mc.value("parentTitle"_L1).toString();
    const QString grandparentTitle = mc.value("grandparentTitle"_L1).toString();
    const QString grandparentKey   = str(mc, "grandparentRatingKey"_L1);
    const int parentYear           = mc.value("parentYear"_L1).toInt();

    std::vector<Item> items;
    const QJsonArray metadata = mc.value("Metadata"_L1).toArray();
    items.reserve(metadata.size());
    for(const auto& value : metadata) {
        Item item = parseItem(value.toObject());
        if(item.isTrack()) {
            if(item.parentTitle.isEmpty()) {
                item.parentTitle = parentTitle;
            }
            if(item.grandparentTitle.isEmpty()) {
                item.grandparentTitle = grandparentTitle;
            }
            if(item.grandparentRatingKey.isEmpty()) {
                item.grandparentRatingKey = grandparentKey;
            }
            if(item.year == 0) {
                item.year = parentYear;
            }
        }
        items.push_back(std::move(item));
    }
    return items;
}

QString parseUsername(const QByteArray& json)
{
    const QJsonObject obj = QJsonDocument::fromJson(json).object();
    const QString name    = obj.value("username"_L1).toString();
    return name.isEmpty() ? obj.value("title"_L1).toString() : name;
}

QString trackUrl(const QString& machineId, const Item& track)
{
    if(machineId.isEmpty() || !track.partKey.startsWith(u'/')) {
        return {};
    }
    QUrl url;
    url.setScheme(QString::fromLatin1(Scheme));
    url.setHost(machineId);
    url.setPath(track.partKey);
    QUrlQuery query;
    query.addQueryItem(u"track"_s, track.ratingKey);
    if(!track.parentRatingKey.isEmpty()) {
        query.addQueryItem(u"album"_s, track.parentRatingKey);
    }
    if(!track.grandparentRatingKey.isEmpty()) {
        query.addQueryItem(u"artist"_s, track.grandparentRatingKey);
    }
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded);
}

std::optional<TrackRef> parseTrackUrl(const QString& url)
{
    const QUrl parsed{url, QUrl::StrictMode};
    if(!parsed.isValid() || parsed.scheme().compare(QLatin1StringView{Scheme}, Qt::CaseInsensitive) != 0
       || parsed.host().isEmpty() || !parsed.path().startsWith("/library/parts/"_L1)) {
        return {};
    }
    const QUrlQuery query{parsed};
    TrackRef ref;
    ref.machineId = parsed.host();
    ref.partKey   = parsed.path(QUrl::FullyEncoded);
    ref.ratingKey = query.queryItemValue(u"track"_s);
    ref.albumKey  = query.queryItemValue(u"album"_s);
    ref.artistKey = query.queryItemValue(u"artist"_s);
    return ref;
}

QUrl serverUrl(const QString& baseUri, const QString& path, const QString& token,
               const QList<std::pair<QString, QString>>& query)
{
    QString base = baseUri;
    while(base.endsWith(u'/')) {
        base.chop(1);
    }
    // The path may already carry a query string (e.g. a key returned by Plex)
    QUrl url{base + path, QUrl::TolerantMode};
    QUrlQuery urlQuery{url};
    for(const auto& [key, value] : query) {
        urlQuery.addQueryItem(key, QString::fromLatin1(QUrl::toPercentEncoding(value)));
    }
    if(!token.isEmpty()) {
        urlQuery.addQueryItem(u"X-Plex-Token"_s, token);
    }
    url.setQuery(urlQuery);
    return url;
}
} // namespace Plex
