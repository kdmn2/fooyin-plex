#pragma once

#include <QDialog>

#include <functional>

class QCheckBox;
class QLabel;
class QPushButton;
class QTimer;
class QTreeWidget;
class QWidget;

namespace Fooyin {
class SettingsManager;
}

namespace Plex {
class Client;

//! Sign in with a plex.tv/link code, see which servers were found, and set options.
class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    using TokenSaver = std::function<void(const QString& token)>;

    SettingsDialog(Client* client, Fooyin::SettingsManager* settings, TokenSaver saveToken, QWidget* parent = nullptr);
    ~SettingsDialog() override;

private:
    void startLink();
    void cancelLink();
    void pollPin();
    void updateState();
    void updateCountdown();

    Client* m_client;
    Fooyin::SettingsManager* m_settings;
    TokenSaver m_saveToken;

    QLabel* m_accountLabel;
    QPushButton* m_signIn;
    QPushButton* m_signOut;

    QWidget* m_linkPanel;
    QLabel* m_code;
    QLabel* m_linkStatus;

    QTreeWidget* m_servers;
    QPushButton* m_refresh;
    QLabel* m_serverStatus;
    QCheckBox* m_scrobble;

    QTimer* m_pollTimer;
    qint64 m_pinId{0};
    qint64 m_pinExpiry{0};
    bool m_polling{false};
    QString m_username;
};
} // namespace Plex
