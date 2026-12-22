#pragma once

#include "core/plexapi.h"

#include <core/track.h>

#include <chrono>
#include <stop_token>

namespace Plex {
class Session;

//! Fills a fooyin track's metadata from a Plex track.
void populateTrack(Fooyin::Track& track, const Item& item);
//! A playable plex:// track, or an invalid track if Plex gave no media part.
[[nodiscard]] Fooyin::Track makeTrack(const QString& machineId, const Item& item);
[[nodiscard]] Fooyin::TrackList makeTracks(const QString& machineId, const std::vector<Item>& items);

/*!
 * Blocking GET for worker threads (the decoder and reader), which have no event loop of their own
 * to wait in. Returns an empty array on failure.
 */
[[nodiscard]] QByteArray blockingGet(const Session& session, const QUrl& url, std::chrono::milliseconds timeout,
                                     std::stop_token token = {});
} // namespace Plex
