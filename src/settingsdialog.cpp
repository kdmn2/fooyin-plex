#include "settingsdialog.h"

#include "client.h"
#include "session.h"
#include "settings.h"

#include <utils/settings/settingsmanager.h>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace Plex {
namespace {
constexpr auto LinkUrl    = "https://plex.tv/link";
constexpr int PollEveryMs = 2000;
} // namespace

SettingsDialog::SettingsDialog(Client* client, Fooyin::SettingsManager* settings, TokenSaver saveToken,
                               QWidget* parent)
    : QDialog{parent}
    , m_client{client}
    , m_settings{settings}
    , m_saveToken{std::move(saveToken)}
    , m_accountLabel{new QLabel(this)}
    , m_signIn{new QPushButton(tr("Sign in with plex.tv/link…"), this)}
    , m_signOut{new QPushButton(tr("Sign out"), this)}
    , m_linkPanel{new QWidget(this)}
    , m_code{new QLabel(this)}
    , m_linkStatus{new QLabel(this)}
    , m_servers{new QTreeWidget(this)}
    , m_refresh{new QPushButton(tr("Refresh"), this)}
    , m_serverStatus{new QLabel(this)}
    , m_scrobble{new QCheckBox(tr("Mark tracks as played on Plex"), this)}
    , m_pollTimer{new QTimer(this)}
{
    setWindowTitle(tr("Plex Settings"));
    resize(560, 520);

    // Account
    auto* account       = new QGroupBox(tr("Account"), this);
    auto* accountLayout = new QVBoxLayout(account);
    m_accountLabel->setWordWrap(true);
    auto* accountButtons = new QHBoxLayout();
    accountButtons->addWidget(m_signIn);
    accountButtons->addWidget(m_signOut);
    accountButtons->addStretch();
    accountLayout->addWidget(m_accountLabel);
    accountLayout->addLayout(accountButtons);

    // The code to type at plex.tv/link
    auto* linkLayout = new QVBoxLayout(m_linkPanel);
    linkLayout->setContentsMargins(0, 8, 0, 0);
    auto* instructions
        = new QLabel(tr("Open <b>plex.tv/link</b> in a browser, sign in to Plex if asked, and enter this code:"),
                     m_linkPanel);
    instructions->setWordWrap(true);
    QFont codeFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    codeFont.setPointSizeF(codeFont.pointSizeF() * 3);
    codeFont.setBold(true);
    codeFont.setLetterSpacing(QFont::PercentageSpacing, 125);
    m_code->setFont(codeFont);
    m_code->setAlignment(Qt::AlignCenter);
    m_code->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_linkStatus->setAlignment(Qt::AlignCenter);
    auto* openLink   = new QPushButton(tr("Open plex.tv/link"), m_linkPanel);
    auto* copyCode   = new QPushButton(tr("Copy code"), m_linkPanel);
    auto* cancelButton = new QPushButton(tr("Cancel"), m_linkPanel);
    auto* linkButtons = new QHBoxLayout();
    linkButtons->addStretch();
    linkButtons->addWidget(openLink);
    linkButtons->addWidget(copyCode);
    linkButtons->addWidget(cancelButton);
    linkButtons->addStretch();
    linkLayout->addWidget(instructions);
    linkLayout->addWidget(m_code);
    linkLayout->addWidget(m_linkStatus);
    linkLayout->addLayout(linkButtons);
    accountLayout->addWidget(m_linkPanel);
    m_linkPanel->hide();

    // Servers
    auto* servers       = new QGroupBox(tr("Servers"), this);
    auto* serversLayout = new QVBoxLayout(servers);
    m_servers->setHeaderLabels({tr("Server"), tr("Connection")});
    m_servers->setRootIsDecorated(false);
    m_servers->setSelectionMode(QAbstractItemView::NoSelection);
    m_servers->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_serverStatus->setWordWrap(true);
    auto* serverButtons = new QHBoxLayout();
    serverButtons->addWidget(m_serverStatus, 1);
    serverButtons->addWidget(m_refresh);
    serversLayout->addWidget(m_servers);
    serversLayout->addLayout(serverButtons);

    // Options
    auto* options       = new QGroupBox(tr("Options"), this);
    auto* optionsLayout = new QVBoxLayout(options);
    m_scrobble->setToolTip(tr("Tell Plex a track was played once 90% of it has been heard, "
                              "so play counts and history stay in step with other Plex apps."));
    m_scrobble->setChecked(scrobbleEnabled(*m_settings));
    optionsLayout->addWidget(m_scrobble);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(account);
    layout->addWidget(servers, 1);
    layout->addWidget(options);
    layout->addWidget(buttons);

    QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    QObject::connect(m_signIn, &QPushButton::clicked, this, &SettingsDialog::startLink);
    QObject::connect(m_signOut, &QPushButton::clicked, this, [this] {
        cancelLink();
        m_username.clear();
        m_saveToken({});
        m_client->signOut();
    });
    QObject::connect(openLink, &QPushButton::clicked, this,
                     [] { QDesktopServices::openUrl(QUrl{QString::fromLatin1(LinkUrl)}); });
    QObject::connect(copyCode, &QPushButton::clicked, this,
                     [this] { QApplication::clipboard()->setText(m_code->text()); });
    QObject::connect(cancelButton, &QPushButton::clicked, this, &SettingsDialog::cancelLink);
    QObject::connect(m_refresh, &QPushButton::clicked, m_client, &Client::refreshServers);
    QObject::connect(m_scrobble, &QCheckBox::toggled, this,
                     [this](bool on) { setScrobbleEnabled(*m_settings, on); });
    QObject::connect(m_client, &Client::stateChanged, this, &SettingsDialog::updateState);

    m_pollTimer->setInterval(PollEveryMs);
    QObject::connect(m_pollTimer, &QTimer::timeout, this, &SettingsDialog::pollPin);

    updateState();
}

SettingsDialog::~SettingsDialog() = default;

void SettingsDialog::startLink()
{
    m_signIn->setEnabled(false);
    m_accountLabel->setText(tr("Asking plex.tv for a code…"));

    QPointer<SettingsDialog> self{this};
    m_client->requestPin([self](std::optional<Pin> pin, const QString& error) {
        if(!self) {
            return;
        }
        if(!pin) {
            self->m_signIn->setEnabled(true);
            self->m_accountLabel->setText(tr("Could not get a code from plex.tv: %1").arg(error));
            return;
        }
        self->m_pinId     = pin->id;
        self->m_pinExpiry = QDateTime::currentSecsSinceEpoch() + std::max(pin->expiresIn, 60);
        self->m_code->setText(pin->code);
        self->m_linkPanel->show();
        self->m_accountLabel->setText(tr("Waiting for you to enter the code…"));
        self->updateCountdown();
        self->m_pollTimer->start();
    });
}

void SettingsDialog::cancelLink()
{
    m_pollTimer->stop();
    m_pinId = 0;
    m_linkPanel->hide();
    updateState();
}

void SettingsDialog::updateCountdown()
{
    const qint64 left = std::max<qint64>(0, m_pinExpiry - QDateTime::currentSecsSinceEpoch());
    m_linkStatus->setText(tr("Code expires in %1:%2").arg(left / 60).arg(left % 60, 2, 10, QChar{u'0'}));
}

void SettingsDialog::pollPin()
{
    if(m_pinId == 0 || m_polling) {
        return;
    }
    if(QDateTime::currentSecsSinceEpoch() >= m_pinExpiry) {
        cancelLink();
        m_accountLabel->setText(tr("The code expired before it was entered. Try again."));
        return;
    }
    updateCountdown();

    m_polling = true;
    QPointer<SettingsDialog> self{this};
    m_client->checkPin(m_pinId, [self](std::optional<Pin> pin, const QString& /*error*/) {
        if(!self) {
            return;
        }
        self->m_polling = false;
        // Errors are usually transient, so keep polling until the code expires
        if(!pin || pin->authToken.isEmpty() || self->m_pinId == 0) {
            return;
        }
        self->m_pollTimer->stop();
        self->m_pinId = 0;
        self->m_linkPanel->hide();
        self->m_saveToken(pin->authToken);
        self->m_client->signIn(pin->authToken);
    });
}

void SettingsDialog::updateState()
{
    const auto session  = m_client->session();
    const auto state    = session->state();
    const bool signedIn = !session->userToken().isEmpty();
    const bool linking  = m_pinId != 0;

    m_signIn->setVisible(!signedIn);
    m_signIn->setEnabled(!linking);
    m_signOut->setVisible(signedIn);
    m_refresh->setEnabled(signedIn && state != Session::State::Connecting);

    if(!linking) {
        if(state == Session::State::Starting) {
            m_accountLabel->setText(tr("Loading…"));
        }
        else if(!signedIn) {
            m_accountLabel->setText(tr("Not signed in. Sign in to browse and play music from your Plex servers."));
        }
        else if(m_username.isEmpty()) {
            m_accountLabel->setText(tr("Signed in."));
            QPointer<SettingsDialog> self{this};
            m_client->fetchUsername([self](const QString& name, const QString& /*error*/) {
                if(self && !name.isEmpty()) {
                    self->m_username = name;
                    self->m_accountLabel->setText(tr("Signed in as <b>%1</b>.").arg(name.toHtmlEscaped()));
                }
            });
        }
        else {
            m_accountLabel->setText(tr("Signed in as <b>%1</b>.").arg(m_username.toHtmlEscaped()));
        }
    }

    m_servers->clear();
    const auto endpoints = session->endpoints();
    for(const auto& server : m_client->servers()) {
        auto* item = new QTreeWidgetItem(m_servers);
        item->setText(0, server.owned ? server.name : tr("%1 (shared)").arg(server.name));
        bool found{false};
        for(const auto& [id, endpoint] : endpoints) {
            if(id == server.machineId) {
                const auto it = std::ranges::find(server.connections, endpoint.baseUri, &Connection::uri);
                QString kind  = tr("remote");
                if(it != server.connections.cend()) {
                    kind = it->relay ? tr("relay") : (it->local ? tr("local") : tr("remote"));
                }
                item->setText(1, u"%1 (%2)"_s.arg(QUrl{endpoint.baseUri}.host(), kind));
                found = true;
            }
        }
        if(!found) {
            item->setText(1, state == Session::State::Connecting ? tr("Connecting…") : tr("Unreachable"));
        }
    }

    if(state == Session::State::Connecting) {
        m_serverStatus->setText(tr("Looking for servers…"));
    }
    else if(!m_client->lastError().isEmpty()) {
        m_serverStatus->setText(m_client->lastError());
    }
    else if(signedIn && m_client->servers().empty() && state == Session::State::Ready) {
        m_serverStatus->setText(tr("No servers were found on this Plex account."));
    }
    else {
        m_serverStatus->clear();
    }
}
} // namespace Plex
