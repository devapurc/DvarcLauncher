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
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QUrl>
#include <optional>

/*!
 * Categories the player may extend with their own files after installing a
 * Dvarc version. Categories not listed here are read-only.
 */
struct DvarcEditable {
    bool mods = false;
    bool resourcepacks = false;
    bool shaderpacks = false;
};

/*!
 * One file of a locked Dvarc version.
 */
struct DvarcFile {
    QString path;
    qint64 size = 0;
    QByteArray sha256;
    QUrl url;
};

/*!
 * A locked, pre-made version published by the Dvarc API.
 *
 * The launcher keeps a copy of the manifest inside the instance
 * (``dvarc-manifest.json``) so the files can be verified before launch and
 * repaired if they were modified or deleted.
 */
struct DvarcManifest {
    QString id;
    QString name;
    QString description;
    QString minecraft;
    QString loaderType = "vanilla";
    QString loaderVersion;
    QString memory;
    QString iconUrl;
    QString apiBaseUrl;
    int java = 0;
    bool restricted = false;
    DvarcEditable editable;
    QList<DvarcFile> files;

    /*!
     * Parses the response of ``GET /api/v1/versions/{id}``. Relative file URLs
     * are resolved against ``apiBaseUrl``.
     */
    static std::optional<DvarcManifest> fromDetailJson(const QByteArray& data, const QString& apiBaseUrl, QString* error = nullptr);

    /*!
     * Reads a manifest previously written by writeTo().
     */
    static std::optional<DvarcManifest> fromLocalFile(const QString& path, QString* error = nullptr);

    QJsonObject toJson() const;
    bool writeTo(const QString& path) const;

    /*!
     * Absolute path of the manifest inside an instance directory.
     */
    static QString localPath(const QString& instanceRoot);

    /*!
     * Human readable loader, e.g. "Fabric 0.16.9" or "Vanilla".
     */
    QString loaderText() const;
};
