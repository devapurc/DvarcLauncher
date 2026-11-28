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

#include <QFuture>
#include <QFutureWatcher>
#include <QList>
#include <QString>

#include "DvarcManifest.h"
#include "tasks/Task.h"

/*!
 * Verifies the files of a locked Dvarc version before launching it.
 *
 * The SHA-256 stored in the manifest that ships with the instance is compared
 * against the files on disk. Missing or modified files are downloaded again
 * from the API, so the registration order never starts with a corrupted pack.
 */
class DvarcIntegrityTask : public Task {
    Q_OBJECT

   public:
    explicit DvarcIntegrityTask(QString instanceRoot, QObject* parent = nullptr);
    ~DvarcIntegrityTask() override = default;

    bool abort() override;

    void executeTask() override;

   private:
    void verify();
    void finishVerification();
    void repair(const QList<DvarcFile>& files);
    void downloadFiles(const QList<DvarcFile>& files, const QString& token);

    QString m_root;
    QList<DvarcFile> m_files;

    QFuture<QList<DvarcFile>> m_future;
    QFutureWatcher<QList<DvarcFile>> m_watcher;

    Task::Ptr m_task;
};
