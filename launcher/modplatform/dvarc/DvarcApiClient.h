// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Dvarc Launcher - Minecraft Launcher
 *  Copyright (C) 2026 Dvarc
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <functional>

#include "QObjectPtr.h"
#include "net/NetJob.h"

class QNetworkAccessManager;
class SettingsObject;

/*!
 * Client for the Dvarc API.
 *
 * The launcher obtains a token the first time it talks to the API and stores it
 * in the ``DvarcAPIToken`` setting. The token is sent as ``X-Dvarc-Token`` on
 * every request. Usernames of the accounts added to the launcher are bound to
 * that token so the API can decide which versions they can see.
 *
 * Binding rules are enforced server side: the first installation that binds a
 * username owns it. When another installation tries to bind the same username
 * it gets a 409. The token remains available so other accounts from the same
 * installation can still be linked. The client remembers those usernames in
 * ``DvarcBindingConflicts`` so it never retries them automatically.
 */
class DvarcApiClient : public QObject {
    Q_OBJECT

   public:
    struct Response {
        bool ok = false;
        int status = -1;
        QByteArray body;
        QString error;
    };

    using Callback = std::function<void(const Response&)>;

    DvarcApiClient(QNetworkAccessManager* network, SettingsObject* settings, QString baseUrl, QObject* parent = nullptr);
    ~DvarcApiClient() override;

    QString baseUrl() const { return m_baseUrl; }
    QString token() const { return m_token; }
    bool hasToken() const { return !m_token.isEmpty(); }

    /*!
     * Requests a token if there is none yet. The callback is invoked once the
     * token is available (or the request failed).
     */
    void ensureToken(std::function<void(bool)> callback = {});

    /*!
     * Binds every username that is not already known to conflict.
     */
    void syncAccounts(const QStringList& usernames);

    /*!
     * Binds a single username. Conflicts are never retried automatically.
     */
    void bindUsername(const QString& username);

    /*!
     * Accounts currently bound to this installation token.
     */
    void fetchMe(Callback callback);

    /*!
     * Lists the versions published by the API.
     */
    void fetchVersions(Callback callback);

    /*!
     * Full manifest (including files and SHA-256 hashes) of a version.
     */
    void fetchVersionDetail(const QString& versionId, Callback callback);

    /*!
     * Downloads a file to ``path`` using the installation token.
     */
    void downloadFile(const QString& url, const QString& path, Callback callback);

    /*! Uploads one local PNG to the token-scoped appearance library. */
    void uploadAppearance(const QString& kind, const QString& path, const QString& name, const QString& model, Callback callback);

    /*! Selects appearance assets by SHA-256 for one username. Empty hashes clear the selection. */
    void selectAppearance(const QString& username, const QString& skinSha256, const QString& capeSha256, Callback callback);

    /*! Fetches the token-scoped appearance library and optional account selection. */
    void fetchAppearance(const QString& username, Callback callback);

    /*! Uploads all local assets and selects the requested skin/cape. */
    void syncAppearance(const QString& username, const QStringList& skinPaths, const QStringList& capePaths,
                        const QString& selectedSkinPath, const QString& selectedCapePath, const QString& selectedModel,
                        const QStringList& mojangCapePaths, Callback callback);

    QStringList bindingConflicts() const { return m_conflicts; }
    void clearBindingConflicts();

   signals:
    void tokenReady(const QString& token);
    void tokenFailed(const QString& error);

    void usernameBound(const QString& username, const QString& status);
    void bindingConflict(const QString& username, const QString& owner, bool discarded);
    void accountsSynced();

   private:
    using RawCallback = std::function<void(int status, const QByteArray& body, const QString& error)>;

    QUrl apiUrl(const QString& path) const;

    void getRaw(const QUrl& url, bool withToken, RawCallback callback);

    void requestJson(const QString& path, Callback callback);
    void requestJsonWithToken(const QUrl& url, Callback callback, bool allowTokenRefresh);
    void requestCustom(const Net::Request::Spec& spec, Callback callback, bool allowTokenRefresh);
    void uploadAppearanceImpl(const QString& kind, const QString& path, const QString& name, const QString& model,
                              Callback callback, bool allowTokenRefresh);
    void fetchToken();

    void downloadFileImpl(const QUrl& url, const QString& path, Callback callback, bool allowTokenRefresh);

    void sendBindRequest(const QString& username, bool allowTokenRefresh);
    void handleBindResult(const QString& username, int status, const QByteArray& body, const QString& error,
                          bool allowTokenRefresh);
    void processBindQueue();
    void finishBind();

    void setToken(const QString& token);
    void clearToken();

    void addConflict(const QString& username);
    bool isConflict(const QString& username) const;
    void saveConflicts();

    void releaseJob(NetJob* job);

    QNetworkAccessManager* m_network = nullptr;
    SettingsObject* m_settings = nullptr;
    QString m_baseUrl;
    QString m_token;
    QStringList m_conflicts;

    QList<NetJob::Ptr> m_activeJobs;

    bool m_tokenRequestInFlight = false;
    QList<std::function<void(bool)>> m_tokenCallbacks;

    bool m_bindInProgress = false;
    QStringList m_bindQueue;
};
