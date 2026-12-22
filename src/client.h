#pragma once

#include "core/plexapi.h"

#include <QObject>

#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

namespace Plex {
class Session;

//! Talks to plex.tv and media servers. Lives on the GUI thread; callbacks run there too.
class Client : public QObject
{
    Q_OBJECT

public:
    template <typename T>
    using Callback = std::function<void(T result, QString error)>;

    Client(std::shared_ptr<QNetworkAccessManager> network, std::shared_ptr<Session> session,
           QObject* parent = nullptr);

    [[nodiscard]] std::shared_ptr<Session> session() const;

    //! Standard X-Plex-* headers identifying this client.
    static void addClientHeaders(QNetworkRequest& request, const QString& clientId);

    void requestPin(Callback<std::optional<Pin>> callback);
    void checkPin(qint64 id, Callback<std::optional<Pin>> callback);
    void fetchUsername(Callback<QString> callback);

    //! Looks up servers on plex.tv, finds a working connection to each and publishes them to the session.
    void refreshServers();
    [[nodiscard]] const std::vector<Server>& servers() const;
    [[nodiscard]] QString lastError() const;

    //! GET a path on a connected server and return the raw JSON.
    void get(const QString& machineId, const QString& path, const QList<std::pair<QString, QString>>& query,
             QObject* context, Callback<QByteArray> callback);
    //! Fire-and-forget request to a server, e.g. marking a track played.
    void ping(const QString& machineId, const QString& path, const QList<std::pair<QString, QString>>& query);

    void signIn(const QString& token);
    void signOut();

Q_SIGNALS:
    //! Sign-in state or server list changed.
    void stateChanged();

private:
    QNetworkReply* sendPlexTv(const QString& method, const QString& path, const QString& token = {});
    void probeServers(std::vector<Server> servers, quint64 generation);

    std::shared_ptr<QNetworkAccessManager> m_network;
    std::shared_ptr<Session> m_session;
    std::vector<Server> m_servers;
    QString m_lastError;
    quint64 m_generation{0};
};
} // namespace Plex
