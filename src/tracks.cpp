#include "tracks.h"

#include "client.h"
#include "session.h"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace Plex {
void populateTrack(Fooyin::Track& track, const Item& item)
{
    track.setTitle(item.title);
    if(const QString artist = item.artist(); !artist.isEmpty()) {
        track.setArtists({artist});
    }
    track.setAlbum(item.parentTitle);
    if(!item.grandparentTitle.isEmpty()) {
        track.setAlbumArtists({item.grandparentTitle});
    }
    if(item.index > 0) {
        track.setTrackNumber(QString::number(item.index));
    }
    if(item.parentIndex > 0) {
        track.setDiscNumber(QString::number(item.parentIndex));
    }
    if(item.year > 0) {
        track.setYear(item.year);
        track.setDate(QString::number(item.year));
    }
    if(!item.genres.isEmpty()) {
        track.setGenres(item.genres);
    }
    if(item.userRating >= 0) {
        // Both use a 0-10 half-star scale
        track.setRatingStars(item.userRating);
    }
    if(item.duration > 0) {
        track.setDuration(static_cast<uint64_t>(item.duration));
    }
    if(item.size > 0) {
        track.setFileSize(static_cast<uint64_t>(item.size));
    }
    if(item.bitrate > 0) {
        track.setBitrate(item.bitrate);
    }
    if(item.channels > 0) {
        track.setChannels(item.channels);
    }
    if(!item.audioCodec.isEmpty()) {
        track.setCodec(item.audioCodec.toUpper());
    }
    if(item.addedAt > 0) {
        track.setAddedTime(static_cast<uint64_t>(item.addedAt) * 1000);
    }
    track.setMetadataWasRead(true);
}

Fooyin::Track makeTrack(const QString& machineId, const Item& item)
{
    const QString url = trackUrl(machineId, item);
    if(url.isEmpty()) {
        return {};
    }
    Fooyin::Track track{url};
    populateTrack(track, item);
    return track;
}

Fooyin::TrackList makeTracks(const QString& machineId, const std::vector<Item>& items)
{
    Fooyin::TrackList tracks;
    tracks.reserve(items.size());
    for(const auto& item : items) {
        if(item.isTrack()) {
            if(Fooyin::Track track = makeTrack(machineId, item); track.isValid()) {
                tracks.push_back(std::move(track));
            }
        }
    }
    return tracks;
}

QByteArray blockingGet(const Session& session, const QUrl& url, std::chrono::milliseconds timeout,
                       std::stop_token token)
{
    if(token.stop_requested()) {
        return {};
    }

    QNetworkAccessManager network;
    QNetworkRequest request{url};
    Client::addClientHeaders(request, session.clientId());
    request.setTransferTimeout(static_cast<int>(timeout.count()));

    QNetworkReply* reply = network.get(request);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    // Poll the stop token so playback changes don't wait for a slow server
    QTimer stopCheck;
    QObject::connect(&stopCheck, &QTimer::timeout, &loop, [&token, reply] {
        if(token.stop_requested()) {
            reply->abort();
        }
    });
    stopCheck.start(100);

    if(!reply->isFinished()) {
        loop.exec();
    }

    QByteArray data;
    if(reply->error() == QNetworkReply::NoError) {
        data = reply->readAll();
    }
    delete reply;
    return data;
}
} // namespace Plex
