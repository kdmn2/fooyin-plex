#include "session.h"

namespace Plex {
Session::Session(std::shared_ptr<Fooyin::AudioLoader> audioLoader)
    : m_audioLoader{std::move(audioLoader)}
{ }

std::shared_ptr<Fooyin::AudioLoader> Session::audioLoader() const
{
    return m_audioLoader;
}

Session::State Session::state() const
{
    const std::scoped_lock lock{m_mutex};
    return m_state;
}

void Session::setState(State state)
{
    {
        const std::scoped_lock lock{m_mutex};
        m_state = state;
    }
    m_changed.notify_all();
}

QString Session::clientId() const
{
    const std::scoped_lock lock{m_mutex};
    return m_clientId;
}

void Session::setClientId(const QString& id)
{
    const std::scoped_lock lock{m_mutex};
    m_clientId = id;
}

QString Session::userToken() const
{
    const std::scoped_lock lock{m_mutex};
    return m_userToken;
}

void Session::setUserToken(const QString& token)
{
    const std::scoped_lock lock{m_mutex};
    m_userToken = token;
}

void Session::setEndpoints(std::map<QString, Endpoint> endpoints)
{
    {
        const std::scoped_lock lock{m_mutex};
        m_endpoints = std::move(endpoints);
    }
    m_changed.notify_all();
}

std::map<QString, Session::Endpoint> Session::endpoints() const
{
    const std::scoped_lock lock{m_mutex};
    return m_endpoints;
}

std::optional<Session::Endpoint> Session::endpoint(const QString& machineId) const
{
    const std::scoped_lock lock{m_mutex};
    return findLocked(machineId);
}

std::optional<Session::Endpoint> Session::findLocked(const QString& machineId) const
{
    // Hosts in URLs are lower-cased, so match case-insensitively
    for(const auto& [id, endpoint] : m_endpoints) {
        if(id.compare(machineId, Qt::CaseInsensitive) == 0) {
            return endpoint;
        }
    }
    return {};
}

std::optional<Session::Endpoint> Session::waitForEndpoint(const QString& machineId, std::chrono::milliseconds timeout,
                                                          std::stop_token token) const
{
    std::unique_lock lock{m_mutex};
    m_changed.wait_for(lock, token, timeout, [this, &machineId] {
        return findLocked(machineId) || m_state == State::SignedOut || m_state == State::Ready;
    });
    return findLocked(machineId);
}
} // namespace Plex
