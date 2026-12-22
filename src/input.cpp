#include "input.h"

#include "session.h"
#include "tracks.h"

#include <QLoggingCategory>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

Q_LOGGING_CATEGORY(PLEX_INPUT, "fy.plex.input")

namespace Plex {
namespace {
// Long enough for sign-in and server lookup at startup, when the last track may resume
constexpr auto EndpointWait = 20s;
constexpr auto FetchTimeout = 15s;
constexpr int CoverSize     = 1200;
} // namespace

PlexDecoder::PlexDecoder(std::shared_ptr<Session> session)
    : m_session{std::move(session)}
{ }

PlexDecoder::~PlexDecoder()
{
    PlexDecoder::stop();
}

QStringList PlexDecoder::extensions() const
{
    return {};
}

QStringList PlexDecoder::supportedSchemes() const
{
    return {QString::fromLatin1(Scheme)};
}

bool PlexDecoder::isSeekable() const
{
    return m_inner.decoder && m_inner.decoder->isSeekable();
}

bool PlexDecoder::needsMoreInput() const
{
    return m_inner.decoder && m_inner.decoder->needsMoreInput();
}

bool PlexDecoder::allowsConcurrentDecoding() const
{
    return !m_inner.decoder || m_inner.decoder->allowsConcurrentDecoding();
}

int PlexDecoder::playbackPrebufferMs() const
{
    return m_inner.decoder ? m_inner.decoder->playbackPrebufferMs() : 0;
}

QStringList PlexDecoder::takeWarnings()
{
    QStringList warnings = std::exchange(m_warnings, {});
    if(m_inner.decoder) {
        warnings.append(m_inner.decoder->takeWarnings());
    }
    return warnings;
}

int PlexDecoder::bitrate() const
{
    return m_inner.decoder ? m_inner.decoder->bitrate() : 0;
}

std::optional<Fooyin::AudioFormat> PlexDecoder::init(const Fooyin::AudioSource& source, const Fooyin::Track& track,
                                                     DecoderOptions options)
{
    stop();

    const auto ref = parseTrackUrl(source.filepath.isEmpty() ? track.filepath() : source.filepath);
    if(!ref) {
        qCWarning(PLEX_INPUT) << "Not a Plex track URL:" << track.filepath();
        return {};
    }

    const auto loader = m_session->audioLoader();
    if(!loader) {
        return {};
    }

    const auto endpoint = m_session->waitForEndpoint(ref->machineId, EndpointWait, abortToken());
    if(!endpoint) {
        const QString message = m_session->state() == Session::State::SignedOut
                                  ? u"Not signed in to Plex"_s
                                  : u"Plex server %1 is not reachable"_s.arg(ref->machineId);
        qCWarning(PLEX_INPUT) << message;
        m_warnings.append(message);
        return {};
    }

    Fooyin::Track stream{track};
    stream.setFilePath(serverUrl(endpoint->baseUri, ref->partKey, endpoint->token).toString(QUrl::FullyEncoded));

    m_inner = loader->loadDecoderForTrack(stream, options, playbackHints());
    if(!m_inner.decoder) {
        qCWarning(PLEX_INPUT) << "No decoder could open the stream for" << track.prettyFilepath() << "from"
                              << endpoint->name;
        return {};
    }
    return m_inner.format;
}

void PlexDecoder::start()
{
    if(m_inner.decoder) {
        m_inner.decoder->start();
    }
}

void PlexDecoder::stop()
{
    if(m_inner.decoder) {
        m_inner.decoder->stop();
    }
    m_inner = {};
}

void PlexDecoder::seek(uint64_t pos)
{
    if(m_inner.decoder) {
        m_inner.decoder->seek(pos);
    }
}

Fooyin::AudioDecoder::ReadResult PlexDecoder::readAudio(size_t bytes)
{
    if(!m_inner.decoder) {
        return ReadResult::errorResult(u"Plex stream is not open"_s);
    }
    return m_inner.decoder->readAudio(bytes);
}

Fooyin::AudioBuffer PlexDecoder::readBuffer(size_t bytes)
{
    return m_inner.decoder ? m_inner.decoder->readBuffer(bytes) : Fooyin::AudioBuffer{};
}

void PlexDecoder::playbackHintsChanged(PlaybackHints hints)
{
    if(m_inner.decoder) {
        m_inner.decoder->setPlaybackHints(hints);
    }
}

void PlexDecoder::interruptRead()
{
    if(m_inner.decoder) {
        m_inner.decoder->requestAbort();
    }
}

PlexReader::PlexReader(std::shared_ptr<Session> session)
    : m_session{std::move(session)}
{ }

QStringList PlexReader::extensions() const
{
    return {};
}

QStringList PlexReader::supportedSchemes() const
{
    return {QString::fromLatin1(Scheme)};
}

bool PlexReader::canReadCover() const
{
    return true;
}

bool PlexReader::canWriteMetaData() const
{
    return false;
}

bool PlexReader::init(const Fooyin::AudioSource& source)
{
    return parseTrackUrl(source.filepath).has_value();
}

bool PlexReader::readTrack(const Fooyin::AudioSource& source, Fooyin::Track& track)
{
    const auto ref = parseTrackUrl(source.filepath);
    if(!ref) {
        return false;
    }
    const bool hasMetadata = !track.title().isEmpty();

    const auto endpoint = ref->ratingKey.isEmpty() ? std::nullopt
                                                   : m_session->waitForEndpoint(ref->machineId, FetchTimeout);
    if(endpoint) {
        const QUrl url  = serverUrl(endpoint->baseUri, u"/library/metadata/"_s + ref->ratingKey, endpoint->token);
        const auto data = blockingGet(*m_session, url, FetchTimeout);
        if(const auto items = parseItems(data); !items.empty() && items.front().isTrack()) {
            populateTrack(track, items.front());
            return true;
        }
    }
    // Offline: keep what the playlist already knows
    return hasMetadata;
}

QByteArray PlexReader::readCover(const Fooyin::AudioSource& source, const Fooyin::Track& /*track*/,
                                 Fooyin::Track::Cover cover)
{
    const auto ref = parseTrackUrl(source.filepath);
    if(!ref) {
        return {};
    }

    QString key;
    if(cover == Fooyin::Track::Cover::Front) {
        key = ref->albumKey.isEmpty() ? ref->ratingKey : ref->albumKey;
    }
    else if(cover == Fooyin::Track::Cover::Artist) {
        key = ref->artistKey;
    }
    if(key.isEmpty()) {
        return {};
    }

    const auto endpoint = m_session->waitForEndpoint(ref->machineId, FetchTimeout);
    if(!endpoint) {
        return {};
    }

    // Scaled on the server: originals can be several megabytes
    const QString size = QString::number(CoverSize);
    const QUrl url     = serverUrl(endpoint->baseUri, u"/photo/:/transcode"_s, endpoint->token,
                                   {{u"width"_s, size},
                                    {u"height"_s, size},
                                    {u"minSize"_s, u"1"_s},
                                    {u"upscale"_s, u"0"_s},
                                    {u"url"_s, u"/library/metadata/%1/thumb"_s.arg(key)}});
    return blockingGet(*m_session, url, FetchTimeout);
}
} // namespace Plex
