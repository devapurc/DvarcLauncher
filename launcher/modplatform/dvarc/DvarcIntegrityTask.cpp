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

#include "DvarcIntegrityTask.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QThreadPool>

#include <QtConcurrent>

#include "Application.h"
#include "FileSystem.h"
#include "modplatform/dvarc/DvarcApiClient.h"
#include "net/ChecksumValidator.h"
#include "net/NetJob.h"
#include "net/RawHeaderProxy.h"

namespace {
// NOTE: QByteArrayLiteral uses sizeof(str) - 1, so the name must be an array,
// not a pointer, or the header name gets truncated.
constexpr char TOKEN_HEADER[] = "X-Dvarc-Token";

QByteArray fileSha256(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        return {};
    }
    return hash.result();
}

bool isSafeRelativePath(const QString& root, const QString& path)
{
    if (path.isEmpty() || path.startsWith('/') || path.startsWith('\\') || path.contains("..")) {
        return false;
    }
    const QString base = QDir::cleanPath(QDir(root).absolutePath());
    const QString target = QDir::cleanPath(QDir(base).absoluteFilePath(path));
    const QString relative = QDir(base).relativeFilePath(target);
    return !relative.isEmpty() && relative != QStringLiteral(".") && relative != QStringLiteral("..") &&
           !relative.startsWith(QStringLiteral("../")) && !QDir::isAbsolutePath(relative);
}

QList<DvarcFile> findDamagedFiles(const QString& root, const QList<DvarcFile>& files)
{
    QList<DvarcFile> damaged;
    for (const auto& file : files) {
        if (!isSafeRelativePath(root, file.path)) {
            qWarning() << "Dvarc: ignoring unsafe path in manifest" << file.path;
            continue;
        }

        const QString path = FS::PathCombine(root, file.path);
        if (!QFile::exists(path)) {
            damaged.append(file);
            continue;
        }

        if (!file.sha256.isEmpty() && fileSha256(path) != file.sha256) {
            qWarning() << "Dvarc: hash mismatch for" << file.path;
            damaged.append(file);
        }
    }
    return damaged;
}
}  // namespace

DvarcIntegrityTask::DvarcIntegrityTask(QString instanceRoot, QObject* parent)
    : Task(parent), m_root(std::move(instanceRoot))
{
    setStatus(tr("Checking the version files..."));
}

bool DvarcIntegrityTask::abort()
{
    if (m_task) {
        m_task->abort();
    }
    m_watcher.cancel();
    return Task::abort();
}

void DvarcIntegrityTask::executeTask()
{
    const QString manifestPath = DvarcManifest::localPath(m_root);
    if (!QFile::exists(manifestPath)) {
        // Not a locked Dvarc instance (or a very old one): nothing to verify.
        emitSucceeded();
        return;
    }

    QString error;
    const auto manifest = DvarcManifest::fromLocalFile(manifestPath, &error);
    if (!manifest) {
        emitFailed(tr("Could not read the version manifest: %1").arg(error));
        return;
    }

    m_files = manifest->files;
    if (m_files.isEmpty()) {
        emitSucceeded();
        return;
    }

    verify();
}

void DvarcIntegrityTask::verify()
{
    setStatus(tr("Checking the version files..."));
    setAbortable(true);

    // NOTE: the worker only captures plain data, so the task can be destroyed
    // without leaving a dangling 'this' behind.
    const QString root = FS::PathCombine(m_root, "minecraft");
    const QList<DvarcFile> files = m_files;

    m_future = QtConcurrent::run(QThreadPool::globalInstance(), [root, files]() { return findDamagedFiles(root, files); });
    m_watcher.setFuture(m_future);
    connect(&m_watcher, &QFutureWatcher<QList<DvarcFile>>::finished, this, &DvarcIntegrityTask::finishVerification);
}

void DvarcIntegrityTask::finishVerification()
{
    if (!isRunning()) {
        return;
    }

    const QList<DvarcFile> damaged = m_watcher.result();
    if (damaged.isEmpty()) {
        qDebug() << "Dvarc: all version files are intact";
        setAbortable(false);
        emitSucceeded();
        return;
    }

    qWarning() << "Dvarc:" << damaged.size() << "version file(s) need to be repaired";
    repair(damaged);
}

void DvarcIntegrityTask::repair(const QList<DvarcFile>& files)
{
    auto* api = APPLICATION->dvarcApi();
    if (!api) {
        emitFailed(tr("The Dvarc API client is not available, so the version cannot be repaired."));
        return;
    }

    if (api->hasToken()) {
        downloadFiles(files, api->token());
        return;
    }

    setStatus(tr("Requesting a token to repair the version..."));
    api->ensureToken([this, files, api](bool ok) {
        if (!isRunning()) {
            return;
        }
        if (!ok || !api->hasToken()) {
            emitFailed(tr("Could not repair the version: the Dvarc API is not available."));
            return;
        }
        downloadFiles(files, api->token());
    });
}

void DvarcIntegrityTask::downloadFiles(const QList<DvarcFile>& files, const QString& token)
{
    setStatus(tr("Repairing %n file(s)...", nullptr, static_cast<int>(files.size())));

    auto job = makeShared<NetJob>(tr("Repair Dvarc version files"), APPLICATION->network());
    const QString root = FS::PathCombine(m_root, "minecraft");

    for (const auto& file : files) {
        if (!isSafeRelativePath(root, file.path)) {
            emitFailed(tr("The version contains an invalid file path (%1).").arg(file.path));
            return;
        }

        const QString target = FS::PathCombine(root, file.path);
        auto action = Net::Request::makeFile(file.url, target);

        if (!token.isEmpty()) {
            auto headers = std::make_unique<Net::RawHeaderProxy>();
            headers->addHeader(QByteArrayLiteral(TOKEN_HEADER), token.toUtf8());
            action->addHeaderProxy(std::move(headers));
        }
        if (!file.sha256.isEmpty()) {
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha256, file.sha256));
        }

        job->addNetAction(action);
    }

    connect(job.get(), &NetJob::succeeded, this, [this]() {
        qInfo() << "Dvarc: version repaired";
        setAbortable(false);
        emitSucceeded();
    });
    connect(job.get(), &NetJob::failed, this, [this](const QString& reason) {
        emitFailed(tr("Could not repair the version files: %1").arg(reason));
    });
    connect(job.get(), &NetJob::aborted, this, &DvarcIntegrityTask::emitAborted);
    connect(job.get(), &NetJob::progress, this, [this](qint64 current, qint64 total) {
        setDetails(tr("%1 out of %2 files repaired").arg(current).arg(total));
        setProgress(current, total);
    });

    m_task = job;
    job->start();
}
