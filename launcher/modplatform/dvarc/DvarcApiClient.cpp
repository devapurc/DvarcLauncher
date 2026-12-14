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

#include "DvarcApiClient.h"

#include <QDebug>
#include <QHash>
#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrlQuery>

#include <memory>

#include "net/RawHeaderProxy.h"
#include "net/ByteArraySink.h"
#include "settings/SettingsObject.h"

namespace {
// NOTE: QByteArrayLiteral uses sizeof(str) - 1, so the name must be an array,
// not a pointer, or the header name gets truncated.
constexpr char TOKEN_HEADER[] = "X-Dvarc-Token";
constexpr auto TOKEN_SETTING = "DvarcAPIToken";
constexpr auto CONFLICTS_SETTING = "DvarcBindingConflicts";

bool isSuccess(int status)
{
    return status >= 200 && status < 300;
}

QString statusText(int status, const QString& error)
{
    if (!error.isEmpty()) {
        return error;
    }
    if (status > 0) {
        return DvarcApiClient::tr("The Dvarc API responded with HTTP status %1").arg(status);
    }
    return DvarcApiClient::tr("Could not connect to the Dvarc API");
}

int replyStatus(Net::Request* action)
{
    const int status = action->replyStatusCode();
    if (status > 0) {
        return status;
    }
    // Qt turns a 401 into AuthenticationRequiredError and, when no credentials
    // are available, may leave the HTTP status attribute unset. Treat it as a
    // 401 so the client can refresh the token instead of surfacing a network
    // error to the user.
    if (action->error() == QNetworkReply::AuthenticationRequiredError) {
        return 401;
    }
    return status;
}
}  // namespace

DvarcApiClient::DvarcApiClient(QNetworkAccessManager* network, SettingsObject* settings, QString baseUrl, QObject* parent)
    : QObject(parent), m_network(network), m_settings(settings), m_baseUrl(std::move(baseUrl))
{
    while (m_baseUrl.endsWith('/')) {
        m_baseUrl.chop(1);
    }

    if (m_settings) {
        m_token = m_settings->get(TOKEN_SETTING).toString();
        m_conflicts = m_settings->get(CONFLICTS_SETTING).toStringList();
    }
}

DvarcApiClient::~DvarcApiClient()
{
    m_activeJobs.clear();
}

QUrl DvarcApiClient::apiUrl(const QString& path) const
{
    return QUrl(m_baseUrl).resolved(QUrl(path));
}

void DvarcApiClient::setToken(const QString& token)
{
    m_token = token;
    if (m_settings) {
        m_settings->set(TOKEN_SETTING, token);
    }
}

void DvarcApiClient::clearToken()
{
    setToken(QString());
}

void DvarcApiClient::addConflict(const QString& username)
{
    if (isConflict(username)) {
        return;
    }
    m_conflicts.append(username);
    saveConflicts();
}

bool DvarcApiClient::isConflict(const QString& username) const
{
    return m_conflicts.contains(username, Qt::CaseInsensitive);
}

void DvarcApiClient::saveConflicts()
{
    if (m_settings) {
        m_settings->set(CONFLICTS_SETTING, m_conflicts);
    }
}

void DvarcApiClient::clearBindingConflicts()
{
    m_conflicts.clear();
    saveConflicts();
}

void DvarcApiClient::releaseJob(NetJob* job)
{
    for (int i = 0; i < m_activeJobs.size(); ++i) {
        if (m_activeJobs.at(i).get() == job) {
            m_activeJobs.removeAt(i);
            return;
        }
    }
}

void DvarcApiClient::getRaw(const QUrl& url, bool withToken, RawCallback callback)
{
    auto job = makeShared<NetJob>(QString("Dvarc::GET %1").arg(url.path()), m_network);
    auto [action, response] = Net::Request::makeByteArray(url);
    // The client refreshes the token itself: do not retry failing API calls blindly
    // and do not show the generic retry dialog for them.
    action->enableAutoRetry(false);
    job->setAskRetry(false);

    if (withToken && !m_token.isEmpty()) {
        auto headers = std::make_unique<Net::RawHeaderProxy>();
        headers->addHeader(QByteArrayLiteral(TOKEN_HEADER), m_token.toUtf8());
        action->addHeaderProxy(std::move(headers));
    }

    job->addNetAction(action);

    auto jobPtr = job.get();
    auto actionPtr = action.get();
    m_activeJobs.append(job);

    // NOTE: defer processing so the job is not destroyed from inside its own signal
    connect(job.get(), &NetJob::succeeded, this, [this, jobPtr, actionPtr, response, callback]() {
        QMetaObject::invokeMethod(
            this,
            [this, jobPtr, actionPtr, response, callback]() {
                const int status = replyStatus(actionPtr);
                QByteArray body = std::move(*response);
                releaseJob(jobPtr);
                callback(status, body, QString());
            },
            Qt::QueuedConnection);
    });
    connect(job.get(), &NetJob::failed, this, [this, jobPtr, actionPtr, response, callback](const QString& reason) {
        QMetaObject::invokeMethod(
            this,
            [this, jobPtr, actionPtr, response, callback, reason]() {
                const int status = replyStatus(actionPtr);
                QByteArray body = std::move(*response);
                releaseJob(jobPtr);
                // 4xx responses still carry a JSON body with the error details
                callback(status, body, reason);
            },
            Qt::QueuedConnection);
    });

    job->start();
}

void DvarcApiClient::ensureToken(std::function<void(bool)> callback)
{
    if (!m_token.isEmpty()) {
        if (callback) {
            callback(true);
        }
        return;
    }

    if (callback) {
        m_tokenCallbacks.append(callback);
    }
    if (m_tokenRequestInFlight) {
        return;
    }
    fetchToken();
}

void DvarcApiClient::fetchToken()
{
    m_tokenRequestInFlight = true;

    getRaw(apiUrl("/api/v1/token"), false, [this](int status, const QByteArray& body, const QString& error) {
        m_tokenRequestInFlight = false;

        QString token;
        if (isSuccess(status)) {
            token = QJsonDocument::fromJson(body).object().value("token").toString();
        }

        const bool ok = !token.isEmpty();
        if (ok) {
            setToken(token);
            qInfo() << "Dvarc: obtained an installation token.";
            emit tokenReady(token);
        } else {
            const QString reason = statusText(status, error);
            qWarning() << "Dvarc: could not obtain an installation token:" << reason;
            emit tokenFailed(reason);
        }

        const auto callbacks = m_tokenCallbacks;
        m_tokenCallbacks.clear();
        for (const auto& entry : callbacks) {
            entry(ok);
        }
    });
}

void DvarcApiClient::requestJson(const QString& path, Callback callback)
{
    ensureToken([this, path, callback](bool ok) {
        if (!ok) {
            Response response;
            response.status = 401;
            response.error = tr("Could not obtain a Dvarc API token");
            callback(response);
            return;
        }
        requestJsonWithToken(apiUrl(path), callback, true);
    });
}

void DvarcApiClient::requestJsonWithToken(const QUrl& url, Callback callback, bool allowTokenRefresh)
{
    getRaw(url, true, [this, url, callback, allowTokenRefresh](int status, const QByteArray& body, const QString& error) {
        if (status == 401 && allowTokenRefresh) {
            qInfo() << "Dvarc: token rejected, requesting a new one.";
            clearToken();
            ensureToken([this, url, callback](bool ok) {
                if (!ok) {
                    Response response;
                    response.status = 401;
                    response.error = tr("The Dvarc API token is no longer valid");
                    callback(response);
                    return;
                }
                requestJsonWithToken(url, callback, false);
            });
            return;
        }

        Response response;
        response.status = status;
        response.body = body;
        response.ok = isSuccess(status);
        if (!response.ok) {
            response.error = statusText(status, error);
        }
        callback(response);
    });
}

void DvarcApiClient::requestCustom(const Net::Request::Spec& spec, Callback callback, bool allowTokenRefresh)
{
    auto action = Net::Request::makeCustomRequest(spec);
    auto sink = std::make_unique<Net::ByteArraySink>();
    auto* body = sink->output();
    action->setSink(std::move(sink));
    auto job = makeShared<NetJob>(QString("Dvarc::%1 %2").arg(spec.method.toString(), spec.url.path()), m_network);
    action->enableAutoRetry(false);
    job->setAskRetry(false);

    auto headers = std::make_unique<Net::RawHeaderProxy>();
    headers->addHeader(QByteArrayLiteral(TOKEN_HEADER), m_token.toUtf8());
    if (spec.method == Net::HttpMethod::Put) {
        headers->addHeader(QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json"));
    }
    action->addHeaderProxy(std::move(headers));
    job->addNetAction(action);

    auto jobPtr = job.get();
    auto actionPtr = action.get();
    m_activeJobs.append(job);
    connect(job.get(), &NetJob::succeeded, this, [this, jobPtr, actionPtr, body, callback, allowTokenRefresh, spec]() {
        QMetaObject::invokeMethod(this, [this, jobPtr, actionPtr, body, callback, allowTokenRefresh, spec]() mutable {
            const int status = replyStatus(actionPtr);
            const QByteArray responseBody = *body;
            releaseJob(jobPtr);
            if (status == 401 && allowTokenRefresh) {
                clearToken();
                ensureToken([this, spec, callback](bool ok) {
                    if (!ok) {
                        Response failed;
                        failed.status = 401;
                        failed.error = tr("The Dvarc API token is no longer valid");
                        callback(failed);
                        return;
                    }
                    requestCustom(spec, callback, false);
                });
                return;
            }
            Response response;
            response.status = status;
            response.ok = isSuccess(status);
            response.body = responseBody;
            if (!response.ok) {
                response.error = statusText(status, QString());
            }
            callback(response);
        }, Qt::QueuedConnection);
    });
    connect(job.get(), &NetJob::failed, this, [this, jobPtr, actionPtr, body, callback, allowTokenRefresh, spec](const QString& reason) {
        QMetaObject::invokeMethod(this, [this, jobPtr, actionPtr, body, callback, allowTokenRefresh, spec, reason]() mutable {
            const int status = replyStatus(actionPtr);
            const QByteArray responseBody = *body;
            releaseJob(jobPtr);
            if (status == 401 && allowTokenRefresh) {
                clearToken();
                ensureToken([this, spec, callback](bool ok) {
                    if (!ok) {
                        Response failed;
                        failed.status = 401;
                        failed.error = tr("The Dvarc API token is no longer valid");
                        callback(failed);
                        return;
                    }
                    requestCustom(spec, callback, false);
                });
                return;
            }
            Response response;
            response.status = status;
            response.body = responseBody;
            response.error = statusText(status, reason);
            callback(response);
        }, Qt::QueuedConnection);
    });
    job->start();
}

void DvarcApiClient::uploadAppearance(const QString& kind, const QString& path, const QString& name, const QString& model,
                                      Callback callback)
{
    ensureToken([this, kind, path, name, model, callback](bool ok) {
        if (!ok) {
            Response response;
            response.status = 401;
            response.error = tr("Could not obtain a Dvarc API token");
            callback(response);
            return;
        }
        uploadAppearanceImpl(kind, path, name, model, callback, true);
    });
}

void DvarcApiClient::uploadAppearanceImpl(const QString& kind, const QString& path, const QString& name, const QString& model,
                                          Callback callback, bool allowTokenRefresh)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        Response response;
        response.error = tr("Could not open appearance file");
        callback(response);
        return;
    }
    const QByteArray image = file.readAll();
    const QString endpoint = kind.compare("cape", Qt::CaseInsensitive) == 0 ? "/api/v1/appearance/capes" : "/api/v1/appearance/skins";
    Net::Request::MultiPartFactory factory = [image, path, name, model]() -> std::expected<QHttpMultiPart*, QString> {
        auto* multipart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
        QHttpPart imagePart;
        imagePart.setHeader(QNetworkRequest::ContentDispositionHeader,
                            QString("form-data; name=\"file\"; filename=\"%1\"").arg(QFileInfo(path).fileName()));
        imagePart.setHeader(QNetworkRequest::ContentTypeHeader, "image/png");
        imagePart.setBody(image);
        multipart->append(imagePart);
        if (!name.isEmpty()) {
            QHttpPart namePart;
            namePart.setHeader(QNetworkRequest::ContentDispositionHeader, "form-data; name=\"name\"");
            namePart.setBody(name.toUtf8());
            multipart->append(namePart);
        }
        if (!model.isEmpty()) {
            QHttpPart modelPart;
            modelPart.setHeader(QNetworkRequest::ContentDispositionHeader, "form-data; name=\"model\"");
            modelPart.setBody(model.toUtf8());
            multipart->append(modelPart);
        }
        return multipart;
    };
    requestCustom({ .method = Net::HttpMethod::Post, .url = apiUrl(endpoint), .data = std::move(factory) }, callback, allowTokenRefresh);
}

void DvarcApiClient::selectAppearance(const QString& username, const QString& skinSha256, const QString& capeSha256, Callback callback)
{
    ensureToken([this, username, skinSha256, capeSha256, callback](bool ok) {
        if (!ok) {
            Response response;
            response.status = 401;
            response.error = tr("Could not obtain a Dvarc API token");
            callback(response);
            return;
        }
        QJsonObject object;
        object.insert("username", username);
        object.insert("skinSha256", skinSha256.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(skinSha256));
        object.insert("capeSha256", capeSha256.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(capeSha256));
        Net::Request::Spec spec{ .method = Net::HttpMethod::Put,
                                 .url = apiUrl("/api/v1/appearance/selection"),
                                 .data = QJsonDocument(object).toJson(QJsonDocument::Compact) };
        requestCustom(spec, callback, true);
    });
}

void DvarcApiClient::fetchAppearance(const QString& username, Callback callback)
{
    QUrl url = apiUrl("/api/v1/appearance");
    QUrlQuery query;
    if (!username.isEmpty()) {
        query.addQueryItem("username", username);
    }
    url.setQuery(query);
    requestJsonWithToken(url, callback, true);
}

void DvarcApiClient::syncAppearance(const QString& username, const QStringList& skinPaths, const QStringList& capePaths,
                                    const QString& selectedSkinPath, const QString& selectedCapePath, const QString& selectedModel,
                                    const QStringList& mojangCapePaths, Callback callback)
{
    struct State {
        QStringList paths;
        QStringList kinds;
        QStringList mojangCapePaths;
        int index = 0;
        QString selectedSkinHash;
        QString selectedCapeHash;
    };
    auto state = std::make_shared<State>();
    state->mojangCapePaths = mojangCapePaths;

    auto startSync = std::make_shared<std::function<void(const QHash<QString, QString>&)>>();
    *startSync = [this, state, username, skinPaths, capePaths, selectedSkinPath, selectedCapePath, selectedModel,
                  callback](const QHash<QString, QString>& existingMojangCapes) {
        for (const auto& path : skinPaths) {
            state->paths.append(path);
            state->kinds.append("skin");
        }
        for (const auto& path : capePaths) {
            const auto name = QFileInfo(path).completeBaseName();
            const bool isMojangCape = state->mojangCapePaths.contains(path);
            if (isMojangCape && existingMojangCapes.contains(name.toCaseFolded())) {
                if (path == selectedCapePath) {
                    state->selectedCapeHash = existingMojangCapes.value(name.toCaseFolded());
                }
                continue;
            }
            state->paths.append(path);
            state->kinds.append("cape");
        }

        auto uploadNext = std::make_shared<std::function<void()>>();
        *uploadNext = [this, state, uploadNext, username, selectedSkinPath, selectedCapePath, selectedModel, callback]() {
            if (state->index >= state->paths.size()) {
                selectAppearance(username, state->selectedSkinHash, state->selectedCapeHash, callback);
                return;
            }
            const int index = state->index++;
            const QString path = state->paths.at(index);
            const QString kind = state->kinds.at(index);
            const QString model = kind == "skin" && path == selectedSkinPath ? selectedModel : QString();
            uploadAppearance(kind, path, QFileInfo(path).completeBaseName(), model,
                             [state, uploadNext, path, kind, selectedSkinPath, selectedCapePath, callback](const Response& response) {
                                 if (!response.ok) {
                                     callback(response);
                                     return;
                                 }
                                 const QString hash = QJsonDocument::fromJson(response.body).object().value("sha256").toString();
                                 if (path == selectedSkinPath && kind == "skin") {
                                     state->selectedSkinHash = hash;
                                 }
                                 if (path == selectedCapePath && kind == "cape") {
                                     state->selectedCapeHash = hash;
                                 }
                                 (*uploadNext)();
                             });
        };
        (*uploadNext)();
    };

    fetchAppearance(username, [startSync](const Response& response) {
        QHash<QString, QString> existingMojangCapes;
        if (response.ok) {
            const auto capes = QJsonDocument::fromJson(response.body).object().value("capes").toArray();
            for (const auto& value : capes) {
                const auto cape = value.toObject();
                const auto name = cape.value("name").toString();
                const auto hash = cape.value("sha256").toString();
                if (!name.isEmpty() && !hash.isEmpty()) {
                    existingMojangCapes.insert(name.toCaseFolded(), hash);
                }
            }
        }
        (*startSync)(existingMojangCapes);
    });
}

void DvarcApiClient::fetchMe(Callback callback)
{
    requestJson("/api/v1/me", callback);
}

void DvarcApiClient::fetchVersions(Callback callback)
{
    requestJson("/api/v1/versions", callback);
}

void DvarcApiClient::fetchVersionDetail(const QString& versionId, Callback callback)
{
    requestJson(QString("/api/v1/versions/%1").arg(QString::fromUtf8(QUrl::toPercentEncoding(versionId))), callback);
}

void DvarcApiClient::downloadFile(const QString& url, const QString& path, Callback callback)
{
    downloadFileImpl(QUrl(url), path, callback, true);
}

void DvarcApiClient::downloadFileImpl(const QUrl& url, const QString& path, Callback callback, bool allowTokenRefresh)
{
    auto job = makeShared<NetJob>(QString("Dvarc::Download %1").arg(url.fileName()), m_network);
    auto action = Net::Request::makeFile(url, path);
    job->setAskRetry(false);

    if (!m_token.isEmpty()) {
        auto headers = std::make_unique<Net::RawHeaderProxy>();
        headers->addHeader(QByteArrayLiteral(TOKEN_HEADER), m_token.toUtf8());
        action->addHeaderProxy(std::move(headers));
    }

    job->addNetAction(action);

    auto jobPtr = job.get();
    auto actionPtr = action.get();
    m_activeJobs.append(job);

    connect(job.get(), &NetJob::succeeded, this, [this, jobPtr, actionPtr, callback]() {
        QMetaObject::invokeMethod(
            this,
            [this, jobPtr, actionPtr, callback]() {
                const int status = replyStatus(actionPtr);
                releaseJob(jobPtr);
                Response response;
                response.ok = true;
                response.status = status;
                callback(response);
            },
            Qt::QueuedConnection);
    });
    connect(job.get(), &NetJob::failed, this, [this, jobPtr, actionPtr, callback, allowTokenRefresh, url, path](const QString& reason) {
        QMetaObject::invokeMethod(
            this,
            [this, jobPtr, actionPtr, callback, allowTokenRefresh, url, path, reason]() {
                const int status = replyStatus(actionPtr);
                releaseJob(jobPtr);

                if (status == 401 && allowTokenRefresh) {
                    clearToken();
                    ensureToken([this, url, path, callback](bool ok) {
                        if (!ok) {
                            Response response;
                            response.status = 401;
                            response.error = tr("The Dvarc API token is no longer valid");
                            callback(response);
                            return;
                        }
                        downloadFileImpl(url, path, callback, false);
                    });
                    return;
                }

                Response response;
                response.ok = false;
                response.status = status;
                response.error = statusText(status, reason);
                callback(response);
            },
            Qt::QueuedConnection);
    });

    job->start();
}

void DvarcApiClient::syncAccounts(const QStringList& usernames)
{
    for (const auto& username : usernames) {
        bindUsername(username);
    }
}

void DvarcApiClient::bindUsername(const QString& username)
{
    const QString name = username.trimmed();
    if (name.isEmpty() || isConflict(name)) {
        return;
    }
    if (m_bindQueue.contains(name, Qt::CaseInsensitive)) {
        return;
    }
    m_bindQueue.append(name);
    processBindQueue();
}

void DvarcApiClient::processBindQueue()
{
    if (m_bindInProgress || m_bindQueue.isEmpty()) {
        return;
    }

    m_bindInProgress = true;
    const QString username = m_bindQueue.first();

    ensureToken([this, username](bool ok) {
        if (!ok) {
            qWarning() << "Dvarc: could not bind the accounts because the API is not available.";
            m_bindQueue.clear();
            m_bindInProgress = false;
            emit accountsSynced();
            return;
        }
        sendBindRequest(username, true);
    });
}

void DvarcApiClient::sendBindRequest(const QString& username, bool allowTokenRefresh)
{
    QUrl url = apiUrl("/api/v1/token/bind");
    QUrlQuery query;
    query.addQueryItem("username", username);
    url.setQuery(query);

    getRaw(url, true, [this, username, allowTokenRefresh](int status, const QByteArray& body, const QString& error) {
        handleBindResult(username, status, body, error, allowTokenRefresh);
    });
}

void DvarcApiClient::handleBindResult(const QString& username, int status, const QByteArray& body, const QString& error,
                                      bool allowTokenRefresh)
{
    if (status == 401 && allowTokenRefresh) {
        qInfo() << "Dvarc: token rejected while binding" << username << ", requesting a new one.";
        clearToken();
        ensureToken([this, username](bool ok) {
            if (!ok) {
                m_bindQueue.clear();
                m_bindInProgress = false;
                emit accountsSynced();
                return;
            }
            sendBindRequest(username, false);
        });
        return;
    }

    if (status == 409) {
        const auto obj = QJsonDocument::fromJson(body).object();
        const QString owner = obj.value("username").toString();

        qWarning() << "Dvarc: account" << username << "is already bound to another installation (owner:" << owner << ")";
        addConflict(username);
        emit bindingConflict(username, owner, false);
    } else if (isSuccess(status)) {
        const QString state = QJsonDocument::fromJson(body).object().value("status").toString("bound");
        qInfo() << "Dvarc: account" << username << "bound (" << state << ")";
        emit usernameBound(username, state);
    } else {
        qWarning() << "Dvarc: could not bind account" << username << ":" << statusText(status, error);
    }

    finishBind();
}

void DvarcApiClient::finishBind()
{
    if (!m_bindQueue.isEmpty()) {
        m_bindQueue.removeFirst();
    }
    m_bindInProgress = false;

    if (m_bindQueue.isEmpty()) {
        emit accountsSynced();
        return;
    }
    processBindQueue();
}
