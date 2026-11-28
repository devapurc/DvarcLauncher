// SPDX-License-Identifier: GPL-3.0-only
#include "DvarcPage.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include "Application.h"
#include "DesktopServices.h"
#include "BuildConfig.h"
#include "modplatform/dvarc/DvarcApiClient.h"

DvarcSettingsPage::DvarcSettingsPage(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    auto* intro = new QLabel(this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto* apiRow = new QHBoxLayout();
    m_apiStatus = new QLabel(this);
    m_refresh = new QPushButton(this);
    apiRow->addWidget(m_apiStatus, 1);
    apiRow->addWidget(m_refresh);
    layout->addLayout(apiRow);

    auto* tokenRow = new QHBoxLayout();
    m_token = new QLineEdit(this);
    m_token->setReadOnly(true);
    m_token->setEchoMode(QLineEdit::Password);
    m_reveal = new QPushButton(this);
    auto* copy = new QPushButton(this);
    tokenRow->addWidget(m_token, 1);
    tokenRow->addWidget(m_reveal);
    tokenRow->addWidget(copy);
    layout->addLayout(tokenRow);

    m_usernames = new QLabel(this);
    m_usernames->setWordWrap(true);
    layout->addWidget(m_usernames);

    auto* website = new QPushButton(this);
    layout->addWidget(website, 0, Qt::AlignLeft);
    layout->addStretch(1);

    retranslate();

    connect(m_refresh, &QPushButton::clicked, this, &DvarcSettingsPage::refresh);
    connect(m_reveal, &QPushButton::clicked, this, [this] {
        const bool hidden = m_token->echoMode() == QLineEdit::Password;
        m_token->setEchoMode(hidden ? QLineEdit::Normal : QLineEdit::Password);
        m_reveal->setText(hidden ? tr("Hide") : tr("Reveal"));
    });
    connect(copy, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(m_token->text()); });
    connect(website, &QPushButton::clicked, this, [this] {
        DesktopServices::openUrl(QUrl(APPLICATION->getDvarcWebURL()));
    });
}

QIcon DvarcSettingsPage::icon() const
{
    return APPLICATION->logo();
}

void DvarcSettingsPage::retranslate()
{
    if (!m_apiStatus) return;
    m_refresh->setText(tr("Refresh"));
    m_reveal->setText(m_token->echoMode() == QLineEdit::Password ? tr("Reveal") : tr("Hide"));
    m_usernames->setText(tr("Linked usernames: loading…"));
    findChildren<QLabel*>().first()->setText(tr("Your Dvarc installation token is private. It is used by the website to identify this launcher; it cannot be regenerated here."));
    findChildren<QPushButton*>().last()->setText(tr("Open website"));
}

void DvarcSettingsPage::openedImpl()
{
    auto* api = APPLICATION->dvarcApi();
    if (!api) return;
    m_token->setText(api->token());
    refresh();
}

void DvarcSettingsPage::refresh()
{
    auto* api = APPLICATION->dvarcApi();
    if (!api) return;
    m_apiStatus->setText(tr("Checking %1…").arg(api->baseUrl()));
    api->ensureToken([this, api](bool ok) {
        if (!ok) {
            m_apiStatus->setText(tr("API unavailable"));
            return;
        }
        m_token->setText(api->token());
        api->fetchMe([this](const DvarcApiClient::Response& response) {
            if (!response.ok) {
                m_apiStatus->setText(tr("API error: %1").arg(response.error));
                return;
            }
            m_apiStatus->setText(tr("API available: %1").arg(APPLICATION->getDvarcAPIURL()));
            const auto object = QJsonDocument::fromJson(response.body).object();
            QStringList names;
            for (const auto& value : object.value("usernames").toArray()) names << value.toString();
            m_usernames->setText(names.isEmpty() ? tr("Linked usernames: none") : tr("Linked usernames: %1").arg(names.join(", ")));
        });
    });
}
