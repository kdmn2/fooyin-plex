#include "client.h"

#include "session.h"

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSysInfo>

using namespace Qt::StringLiterals;

namespace Plex {
namespace {
constexpr auto PlexTv          = "https://plex.tv";
constexpr int RequestTimeoutMs = 30000;
constexpr int ProbeTimeoutMs   = 6000;

QString replyError(QNetworkReply* reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if(status == 401) {
        return Client::tr("Plex refused the sign-in (401). Try signing in again.");
    }
    if(status != 0) {
        return Client::tr("HTTP %1 from %2").arg(status).arg(reply->url().host());
    }
    return reply->errorString();
}

struct Probe
{
    std::vector<Server> servers;
    //! Per server, per connection: 0 pending, 1 works, -1 failed
    std::vector<std::vector<int>> status;
    std::vector<bool> decided;
    std::map<QString, Session::Endpoint> endpoints;
    int remaining{0};
    bool finished{false};
};
} // namespace

Client::Client(std::shared_ptr<QNetworkAccessManager> network, std::shared_ptr<Session> session, QObject* parent)
    : QObject{parent}
    , m_network{std::move(network)}
    , m_session{std::move(session)}
{ }

std::shared_ptr<Session> Client::session() const
{
    return m_session;
}

void Client::addClientHeaders(QNetworkRequest& request, const QString& clientId)
{
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("X-Plex-Product", "fooyin");
    request.setRawHeader("X-Plex-Version", QCoreApplication::applicationVersion().toUtf8());
    request.setRawHeader("X-Plex-Client-Identifier", clientId.toUtf8());
    request.setRawHeader("X-Plex-Platform", QSysInfo::productType().toUtf8());
    request.setRawHeader("X-Plex-Platform-Version", QSysInfo::productVersion().toUtf8());
    request.setRawHeader("X-Plex-Device", "fooyin");
    request.setRawHeader("X-Plex-Device-Name", QSysInfo::machineHostName().toUtf8());
}

QNetworkReply* Client::sendPlexTv(const QString& method, const QString& path, const QString& token)
{
    QNetworkRequest request{QUrl{QLatin1StringView{PlexTv} + path}};
    addClientHeaders(request, m_session->clientId());
    if(!token.isEmpty()) {
        request.setRawHeader("X-Plex-Token", token.toUtf8());
    }
    request.setTransferTimeout(RequestTimeoutMs);
    return m_network->sendCustomRequest(request, method.toLatin1());
}

void Client::requestPin(Callback<std::optional<Pin>> callback)
{
    // strong=false gives the short code that plex.tv/link accepts
    auto* reply = sendPlexTv(u"POST"_s, u"/api/v2/pins?strong=false"_s);
    QObject::connect(reply, &QNetworkReply::finished, this, [reply, callback = std::move(callback)] {
        reply->deleteLater();
        if(reply->error() != QNetworkReply::NoError) {
            callback({}, replyError(reply));
            return;
        }
        auto pin = parsePin(reply->readAll());
        callback(pin, pin ? QString{} : tr("Unexpected reply from plex.tv"));
    });
}

void Client::checkPin(qint64 id, Callback<std::optional<Pin>> callback)
{
    auto* reply = sendPlexTv(u"GET"_s, u"/api/v2/pins/%1"_s.arg(id));
    QObject::connect(reply, &QNetworkReply::finished, this, [reply, callback = std::move(callback)] {
        reply->deleteLater();
        if(reply->error() != QNetworkReply::NoError) {
            callback({}, replyError(reply));
            return;
        }
        callback(parsePin(reply->readAll()), {});
    });
}

void Client::fetchUsername(Callback<QString> callback)
{
    const QString token = m_session->userToken();
    if(token.isEmpty()) {
        callback({}, tr("Not signed in"));
        return;
    }
    auto* reply = sendPlexTv(u"GET"_s, u"/api/v2/user"_s, token);
    QObject::connect(reply, &QNetworkReply::finished, this, [reply, callback = std::move(callback)] {
        reply->deleteLater();
        if(reply->error() != QNetworkReply::NoError) {
            callback({}, replyError(reply));
            return;
        }
        callback(parseUsername(reply->readAll()), {});
    });
}

void Client::signIn(const QString& token)
{
    m_session->setUserToken(token);
    refreshServers();
}

void Client::signOut()
{
    ++m_generation;
    m_servers.clear();
    m_lastError.clear();
    m_session->setUserToken({});
    m_session->setEndpoints({});
    m_session->setState(Session::State::SignedOut);
    emit stateChanged();
}

const std::vector<Server>& Client::servers() const
{
    return m_servers;
}

QString Client::lastError() const
{
    return m_lastError;
}

void Client::refreshServers()
{
    const QString token = m_session->userToken();
    if(token.isEmpty()) {
        signOut();
        return;
    }

    const quint64 generation = ++m_generation;
    m_lastError.clear();
    m_session->setState(Session::State::Connecting);
    emit stateChanged();

    auto* reply = sendPlexTv(u"GET"_s, u"/api/v2/resources?includeHttps=1&includeRelay=1&includeIPv6=1"_s, token);
    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, generation] {
        reply->deleteLater();
        if(generation != m_generation) {
            return;
        }
        if(reply->error() != QNetworkReply::NoError) {
            m_lastError = replyError(reply);
            // Keep any connections found earlier; they may still work
            m_session->setState(Session::State::Ready);
            emit stateChanged();
            return;
        }
        probeServers(parseServers(reply->readAll()), generation);
    });
}

void Client::probeServers(std::vector<Server> servers, quint64 generation)
{
    auto probe = std::make_shared<Probe>();
    probe->servers = std::move(servers);
    probe->decided.assign(probe->servers.size(), false);
    for(const auto& server : probe->servers) {
        probe->status.emplace_back(server.connections.size(), 0);
    }

    const auto finishIfDone = [this, probe, generation] {
        if(probe->finished || probe->remaining > 0 || generation != m_generation) {
            return;
        }
        probe->finished = true;
        m_servers = probe->servers;
        if(probe->endpoints.empty() && !m_servers.empty()) {
            m_lastError = tr("None of your Plex servers could be reached");
        }
        m_session->setEndpoints(probe->endpoints);
        m_session->setState(Session::State::Ready);
        emit stateChanged();
    };

    // Pick the most preferred connection once it works and everything ahead of it has failed
    const auto decide = [probe](size_t serverIndex) {
        if(probe->decided[serverIndex]) {
            return;
        }
        const auto& status = probe->status[serverIndex];
        for(size_t i{0}; i < status.size(); ++i) {
            if(status[i] == 0) {
                return;
            }
            if(status[i] == 1) {
                const Server& server = probe->servers[serverIndex];
                probe->endpoints[server.machineId]
                    = {.name = server.name, .baseUri = server.connections[i].uri, .token = server.accessToken};
                break;
            }
        }
        probe->decided[serverIndex] = true;
        --probe->remaining;
    };

    probe->remaining = static_cast<int>(probe->servers.size());
    for(size_t s{0}; s < probe->servers.size(); ++s) {
        const Server& server = probe->servers[s];
        if(server.connections.empty()) {
            decide(s);
            continue;
        }
        for(size_t c{0}; c < server.connections.size(); ++c) {
            QNetworkRequest request{serverUrl(server.connections[c].uri, u"/identity"_s, server.accessToken)};
            addClientHeaders(request, m_session->clientId());
            request.setTransferTimeout(ProbeTimeoutMs);
            auto* reply = m_network->get(request);
            QObject::connect(reply, &QNetworkReply::finished, this, [reply, probe, s, c, decide, finishIfDone] {
                reply->deleteLater();
                probe->status[s][c] = reply->error() == QNetworkReply::NoError ? 1 : -1;
                decide(s);
                finishIfDone();
            });
        }
    }
    finishIfDone();
}

void Client::get(const QString& machineId, const QString& path, const QList<std::pair<QString, QString>>& query,
                 QObject* context, Callback<QByteArray> callback)
{
    const auto endpoint = m_session->endpoint(machineId);
    if(!endpoint) {
        callback({}, tr("The Plex server is not connected"));
        return;
    }
    QNetworkRequest request{serverUrl(endpoint->baseUri, path, endpoint->token, query)};
    addClientHeaders(request, m_session->clientId());
    request.setTransferTimeout(RequestTimeoutMs);
    auto* reply = m_network->get(request);
    QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    QObject::connect(reply, &QNetworkReply::finished, context, [reply, callback = std::move(callback)] {
        if(reply->error() != QNetworkReply::NoError) {
            callback({}, replyError(reply));
            return;
        }
        callback(reply->readAll(), {});
    });
    // Nobody is waiting for the answer any more
    QObject::connect(context, &QObject::destroyed, reply, &QNetworkReply::abort);
}

void Client::ping(const QString& machineId, const QString& path, const QList<std::pair<QString, QString>>& query)
{
    const auto endpoint = m_session->endpoint(machineId);
    if(!endpoint) {
        return;
    }
    QNetworkRequest request{serverUrl(endpoint->baseUri, path, endpoint->token, query)};
    addClientHeaders(request, m_session->clientId());
    request.setTransferTimeout(RequestTimeoutMs);
    auto* reply = m_network->get(request);
    QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}
} // namespace Plex
