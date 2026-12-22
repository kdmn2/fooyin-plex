#pragma once

#include "core/plexapi.h"

#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>

namespace Fooyin {
class AudioLoader;
}

namespace Plex {
/*!
 * Sign-in state shared between the GUI thread and the decoder and reader threads.
 * All methods are thread-safe.
 */
class Session
{
public:
    enum class State : uint8_t
    {
        //! The stored token has not been loaded yet
        Starting,
        SignedOut,
        //! Signed in, servers are being looked up
        Connecting,
        Ready,
    };

    struct Endpoint
    {
        QString name;
        QString baseUri;
        QString token;
    };

    explicit Session(std::shared_ptr<Fooyin::AudioLoader> audioLoader);

    [[nodiscard]] std::shared_ptr<Fooyin::AudioLoader> audioLoader() const;

    [[nodiscard]] State state() const;
    void setState(State state);

    [[nodiscard]] QString clientId() const;
    void setClientId(const QString& id);

    [[nodiscard]] QString userToken() const;
    void setUserToken(const QString& token);

    void setEndpoints(std::map<QString, Endpoint> endpoints);
    [[nodiscard]] std::map<QString, Endpoint> endpoints() const;
    [[nodiscard]] std::optional<Endpoint> endpoint(const QString& machineId) const;

    /*!
     * For worker threads: waits while fooyin is starting or servers are being looked up,
     * so tracks restored at startup can play once the connection is known.
     */
    [[nodiscard]] std::optional<Endpoint> waitForEndpoint(const QString& machineId, std::chrono::milliseconds timeout,
                                                          std::stop_token token = {}) const;

private:
    [[nodiscard]] std::optional<Endpoint> findLocked(const QString& machineId) const;

    std::shared_ptr<Fooyin::AudioLoader> m_audioLoader;
    mutable std::mutex m_mutex;
    mutable std::condition_variable_any m_changed;
    State m_state{State::Starting};
    QString m_clientId;
    QString m_userToken;
    std::map<QString, Endpoint> m_endpoints;
};
} // namespace Plex
