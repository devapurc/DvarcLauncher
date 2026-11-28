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
#include <QString>

#include <memory>

#include "DvarcManifest.h"
#include "InstanceTask.h"

class MinecraftInstance;
class QWidget;

/*!
 * Creates a locked instance from a manifest served by the Dvarc API.
 *
 * The instance is assembled in the staging directory provided by InstanceList:
 * the pack files are downloaded and verified with their SHA-256, the manifest
 * is stored inside the instance and the ``Locked`` flag is enabled so the UI
 * does not allow editing the pack.
 */
class DvarcInstanceCreationTask : public InstanceTask {
    Q_OBJECT

   public:
    DvarcInstanceCreationTask(DvarcManifest manifest, SettingsObject* globalSettings, QString token, QWidget* parent = nullptr);
    ~DvarcInstanceCreationTask() override;

    bool abort() override;

    void executeTask() override;

   private:
    void createInstance();
    void downloadPackFiles();
    void finishPackDownload();

    QString gameRoot() const;
    bool isSafeRelativePath(const QString& path) const;

    DvarcManifest m_manifest;
    QString m_token;
    QWidget* m_parent = nullptr;
    std::unique_ptr<MinecraftInstance> m_newInstance;
    Task::Ptr m_task;
};
