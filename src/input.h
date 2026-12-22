#pragma once

#include <core/engine/audioinput.h>
#include <core/engine/audioloader.h>

#include <memory>

namespace Plex {
class Session;

/*!
 * Plays plex:// tracks. The plex:// URL names a server and a media part rather than an address,
 * so it keeps working when the server's address or the sign-in token changes. At playback the
 * URL is turned into an HTTP stream for the server's current connection, and decoding is handed
 * to whichever of fooyin's decoders handles that stream.
 */
class PlexDecoder : public Fooyin::AudioDecoder
{
public:
    explicit PlexDecoder(std::shared_ptr<Session> session);
    ~PlexDecoder() override;

    [[nodiscard]] QStringList extensions() const override;
    [[nodiscard]] QStringList supportedSchemes() const override;
    [[nodiscard]] bool isSeekable() const override;
    [[nodiscard]] bool needsMoreInput() const override;
    [[nodiscard]] bool allowsConcurrentDecoding() const override;
    [[nodiscard]] int playbackPrebufferMs() const override;
    [[nodiscard]] QStringList takeWarnings() override;
    [[nodiscard]] int bitrate() const override;

    std::optional<Fooyin::AudioFormat> init(const Fooyin::AudioSource& source, const Fooyin::Track& track,
                                            DecoderOptions options) override;
    void start() override;
    void stop() override;
    void seek(uint64_t pos) override;
    ReadResult readAudio(size_t bytes) override;
    Fooyin::AudioBuffer readBuffer(size_t bytes) override;

protected:
    void playbackHintsChanged(PlaybackHints hints) override;
    void interruptRead() override;

private:
    std::shared_ptr<Session> m_session;
    Fooyin::LoadedDecoder m_inner;
    QStringList m_warnings;
};

//! Supplies artwork for plex:// tracks, and metadata for ones that arrive without it.
class PlexReader : public Fooyin::AudioReader
{
public:
    explicit PlexReader(std::shared_ptr<Session> session);

    [[nodiscard]] QStringList extensions() const override;
    [[nodiscard]] QStringList supportedSchemes() const override;
    [[nodiscard]] bool canReadCover() const override;
    [[nodiscard]] bool canWriteMetaData() const override;

    bool init(const Fooyin::AudioSource& source) override;
    [[nodiscard]] bool readTrack(const Fooyin::AudioSource& source, Fooyin::Track& track) override;
    [[nodiscard]] QByteArray readCover(const Fooyin::AudioSource& source, const Fooyin::Track& track,
                                       Fooyin::Track::Cover cover) override;

private:
    std::shared_ptr<Session> m_session;
};
} // namespace Plex
