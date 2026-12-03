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

#include "DvarcManifest.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include "FileSystem.h"

namespace {
QUrl absoluteUrl(const QString& apiBaseUrl, const QString& value)
{
    const QUrl url(value);
    if (url.isValid() && !url.scheme().isEmpty()) {
        return url;
    }
    return QUrl(apiBaseUrl).resolved(QUrl(value));
}

void setError(QString* error, const QString& message)
{
    if (error) {
        *error = message;
    }
}
}  // namespace

std::optional<DvarcManifest> DvarcManifest::fromDetailJson(const QByteArray& data, const QString& apiBaseUrl, QString* error)
{
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        setError(error, QStringLiteral("Invalid JSON: %1").arg(parseError.errorString()));
        return std::nullopt;
    }

    const auto root = document.object();
    const auto id = root.value("id").toString();
    const auto name = root.value("name").toString();
    const auto minecraft = root.value("minecraft").toString();
    if (id.isEmpty() || name.isEmpty() || minecraft.isEmpty()) {
        setError(error, QStringLiteral("The version manifest is missing required fields"));
        return std::nullopt;
    }

    DvarcManifest manifest;
    manifest.id = id;
    manifest.name = name;
    manifest.description = root.value("description").toString();
    manifest.minecraft = minecraft;
    manifest.java = root.value("java").toInt();
    manifest.memory = root.value("memory").toString();
    manifest.iconUrl = root.value("iconUrl").toString();
    manifest.apiBaseUrl = root.value("api").toString(apiBaseUrl);
    manifest.restricted = root.value("restricted").toBool(false);

    const auto editable = root.value("editable").toObject();
    manifest.editable.mods = editable.value("mods").toBool(false);
    manifest.editable.resourcepacks = editable.value("resourcepacks").toBool(false);
    manifest.editable.shaderpacks = editable.value("shaderpacks").toBool(false);

    const auto loader = root.value("loader").toObject();
    manifest.loaderType = loader.value("type").toString("vanilla");
    manifest.loaderVersion = loader.value("version").toString();

    const auto files = root.value("files").toArray();
    for (const auto& value : files) {
        const auto object = value.toObject();
        const auto path = object.value("path").toString();
        if (path.isEmpty() || path.contains("..")) {
            continue;
        }
        DvarcFile file;
        file.path = path;
        file.size = static_cast<qint64>(object.value("size").toDouble());
        file.sha256 = QByteArray::fromHex(object.value("sha256").toString().toLatin1());
        const auto urlValue = object.value("url").toString();
        if (urlValue.isEmpty()) {
            continue;
        }
        file.url = absoluteUrl(apiBaseUrl, urlValue);
        if (!file.url.isValid()) {
            continue;
        }
        manifest.files.append(file);
    }

    return manifest;
}

std::optional<DvarcManifest> DvarcManifest::fromLocalFile(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(error, QStringLiteral("Could not read %1").arg(path));
        return std::nullopt;
    }
    return fromDetailJson(file.readAll(), QString(), error);
}

QJsonObject DvarcManifest::toJson() const
{
    QJsonArray fileArray;
    for (const auto& file : files) {
        QJsonObject object;
        object.insert("path", file.path);
        object.insert("size", static_cast<double>(file.size));
        object.insert("sha256", QString::fromLatin1(file.sha256.toHex()));
        object.insert("url", file.url.toString());
        fileArray.append(object);
    }

    QJsonObject loader;
    loader.insert("type", loaderType);
    loader.insert("version", loaderVersion.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(loaderVersion));

    QJsonObject editableObject;
    editableObject.insert("mods", editable.mods);
    editableObject.insert("resourcepacks", editable.resourcepacks);
    editableObject.insert("shaderpacks", editable.shaderpacks);

    QJsonObject root;
    root.insert("formatVersion", 1);
    root.insert("id", id);
    root.insert("name", name);
    root.insert("description", description);
    root.insert("minecraft", minecraft);
    root.insert("loader", loader);
    root.insert("java", java);
    root.insert("memory", memory);
    root.insert("iconUrl", iconUrl);
    root.insert("restricted", restricted);
    root.insert("editable", editableObject);
    root.insert("api", apiBaseUrl);
    root.insert("files", fileArray);
    return root;
}

bool DvarcManifest::writeTo(const QString& path) const
{
    FS::ensureFilePathExists(path);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    return file.write(QJsonDocument(toJson()).toJson(QJsonDocument::Indented)) > 0;
}

QString DvarcManifest::localPath(const QString& instanceRoot)
{
    return FS::PathCombine(instanceRoot, "dvarc-manifest.json");
}

QString DvarcManifest::loaderText() const
{
    if (loaderType.isEmpty() || loaderType.compare("vanilla", Qt::CaseInsensitive) == 0) {
        return QStringLiteral("Vanilla");
    }
    QString pretty = loaderType;
    pretty[0] = pretty[0].toUpper();
    if (loaderVersion.isEmpty()) {
        return pretty;
    }
    return QStringLiteral("%1 %2").arg(pretty, loaderVersion);
}
