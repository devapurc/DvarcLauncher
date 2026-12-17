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

#include "DvarcInstanceCreationTask.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QRegularExpression>

#include "Application.h"
#include "FileSystem.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "net/ChecksumValidator.h"
#include "net/NetJob.h"
#include "net/RawHeaderProxy.h"
#include "settings/INISettingsObject.h"

namespace {
// NOTE: QByteArrayLiteral uses sizeof(str) - 1, so the name must be an array,
// not a pointer, or the header name gets truncated.
constexpr char TOKEN_HEADER[] = "X-Dvarc-Token";

QString loaderComponent(const QString& loaderType)
{
    if (loaderType.compare("fabric", Qt::CaseInsensitive) == 0) {
        return QStringLiteral("net.fabricmc.fabric-loader");
    }
    if (loaderType.compare("quilt", Qt::CaseInsensitive) == 0) {
        return QStringLiteral("org.quiltmc.quilt-loader");
    }
    if (loaderType.compare("forge", Qt::CaseInsensitive) == 0) {
        return QStringLiteral("net.minecraftforge");
    }
    if (loaderType.compare("neoforge", Qt::CaseInsensitive) == 0) {
        return QStringLiteral("net.neoforged");
    }
    return {};
}

/*!
 * Converts a memory string like "4G", "4 GB" or "3072M" to megabytes.
 */
int memoryToMb(const QString& value)
{
    static const QRegularExpression pattern(QStringLiteral("^\\s*(\\d+)\\s*([GgMm]?)"));
    const auto match = pattern.match(value);
    if (!match.hasMatch()) {
        return 0;
    }
    int amount = match.captured(1).toInt();
    if (match.captured(2).compare("G", Qt::CaseInsensitive) == 0) {
        amount *= 1024;
    }
    return amount;
}
}  // namespace

DvarcInstanceCreationTask::DvarcInstanceCreationTask(DvarcManifest manifest,
                                                     SettingsObject* globalSettings,
                                                     QString token,
                                                     QWidget* parent)
    : m_manifest(std::move(manifest)), m_token(std::move(token)), m_parent(parent)
{
    setParentSettings(globalSettings);
}

DvarcInstanceCreationTask::~DvarcInstanceCreationTask() = default;

bool DvarcInstanceCreationTask::abort()
{
    if (m_task) {
        m_task->abort();
    }
    return InstanceTask::abort();
}

QString DvarcInstanceCreationTask::gameRoot() const
{
    return FS::PathCombine(m_stagingPath, "minecraft");
}

bool DvarcInstanceCreationTask::isSafeRelativePath(const QString& path) const
{
    if (path.isEmpty() || path.startsWith('/') || path.startsWith('\\') || path.contains("..")) {
        return false;
    }
    const QString root = QDir::cleanPath(QDir(gameRoot()).absolutePath());
    const QString target = QDir::cleanPath(QDir(root).absoluteFilePath(path));
    const QString relative = QDir(root).relativeFilePath(target);
    return !relative.isEmpty() && relative != QStringLiteral(".") && relative != QStringLiteral("..") &&
           !relative.startsWith(QStringLiteral("../")) && !QDir::isAbsolutePath(relative);
}

void DvarcInstanceCreationTask::executeTask()
{
    createInstance();
}

void DvarcInstanceCreationTask::createInstance()
{
    qDebug() << "Dvarc: creating locked instance" << m_manifest.id << m_manifest.name;

    const QString configPath = FS::PathCombine(m_stagingPath, "instance.cfg");
    auto instanceSettings = std::make_unique<INISettingsObject>(configPath);
    m_newInstance = std::make_unique<MinecraftInstance>(m_globalSettings, std::move(instanceSettings), m_stagingPath);

    auto* components = m_newInstance->getPackProfile();
    components->buildingFromScratch();
    components->setComponentVersion("net.minecraft", m_manifest.minecraft, true);

    const auto component = loaderComponent(m_manifest.loaderType);
    if (!component.isEmpty() && !m_manifest.loaderVersion.isEmpty()) {
        components->setComponentVersion(component, m_manifest.loaderVersion);
    } else if (!component.isEmpty()) {
        emitFailed(tr("The version manifest does not specify a %1 version.").arg(m_manifest.loaderType));
        return;
    }

    // Locked instances cannot be edited from the UI, but the version may allow
    // the player to add their own files to individual categories.
    m_newInstance->settings()->set("Locked", true);
    m_newInstance->settings()->set("DvarcEditableMods", m_manifest.editable.mods);
    m_newInstance->settings()->set("DvarcEditableResourcePacks", m_manifest.editable.resourcepacks);
    m_newInstance->settings()->set("DvarcEditableShaderPacks", m_manifest.editable.shaderpacks);

    const int memoryMb = memoryToMb(m_manifest.memory);
    if (memoryMb > 0) {
        m_newInstance->settings()->set("OverrideMemory", true);
        m_newInstance->settings()->set("MaxMemAlloc", memoryMb);
    }

    if (!m_instIcon.isEmpty() && m_instIcon != "default") {
        m_newInstance->setIconKey(m_instIcon);
    }

    m_newInstance->setName(name());
    m_newInstance->saveNow();

    // Keep the manifest inside the instance so files can be verified before launch.
    const QString manifestPath = DvarcManifest::localPath(m_stagingPath);
    if (!m_manifest.writeTo(manifestPath)) {
        emitFailed(tr("Could not write the version manifest to the instance."));
        return;
    }

    if (m_manifest.files.isEmpty()) {
        downloadFiles(m_newInstance.get());
        return;
    }

    downloadPackFiles();
}

void DvarcInstanceCreationTask::downloadPackFiles()
{
    auto downloadJob = makeShared<NetJob>(tr("Download Dvarc pack files"), APPLICATION->network());
    const QString root = gameRoot();

    for (const auto& file : m_manifest.files) {
        if (!isSafeRelativePath(file.path)) {
            emitFailed(tr("The version contains an invalid file path (%1).").arg(file.path));
            return;
        }

        const QString target = FS::PathCombine(root, file.path);
        auto action = Net::Request::makeFile(file.url, target);

        if (!m_token.isEmpty()) {
            auto headers = std::make_unique<Net::RawHeaderProxy>();
            headers->addHeader(QByteArrayLiteral(TOKEN_HEADER), m_token.toUtf8());
            action->addHeaderProxy(std::move(headers));
        }
        if (!file.sha256.isEmpty()) {
            action->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha256, file.sha256));
        }

        downloadJob->addNetAction(action);
    }

    connect(downloadJob.get(), &NetJob::succeeded, this, &DvarcInstanceCreationTask::finishPackDownload);
    connect(downloadJob.get(), &NetJob::failed, this, [this](const QString& reason) {
        emitFailed(tr("Could not download the version files: %1").arg(reason));
    });
    connect(downloadJob.get(), &NetJob::aborted, this, &DvarcInstanceCreationTask::emitAborted);
    connect(downloadJob.get(), &NetJob::progress, this, [this](qint64 current, qint64 total) {
        setDetails(tr("%1 out of %2 files downloaded").arg(current).arg(total));
        setProgress(current, total);
    });
    connect(downloadJob.get(), &NetJob::stepProgress, this, &DvarcInstanceCreationTask::propagateStepProgress);

    setStatus(tr("Downloading %1...").arg(m_manifest.name));
    setAbortable(true);
    m_task = downloadJob;
    downloadJob->start();
}

void DvarcInstanceCreationTask::finishPackDownload()
{
    if (!m_newInstance) {
        emitFailed(tr("Could not create the instance."));
        return;
    }

    m_newInstance->saveNow();
    downloadFiles(m_newInstance.get());
}
