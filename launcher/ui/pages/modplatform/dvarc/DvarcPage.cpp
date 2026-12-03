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

#include "DvarcPage.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QProgressBar>
#include <QStringList>
#include <QUrl>
#include <QVBoxLayout>

#include "Application.h"
#include "modplatform/dvarc/DvarcApiClient.h"
#include "modplatform/dvarc/DvarcInstanceCreationTask.h"
#include "ui/dialogs/NewInstanceDialog.h"

namespace {
QString loaderText(const QString& type, const QString& version)
{
    if (type.isEmpty() || type.compare("vanilla", Qt::CaseInsensitive) == 0) {
        return QStringLiteral("Vanilla");
    }
    QString pretty = type;
    pretty[0] = pretty[0].toUpper();
    return version.isEmpty() ? pretty : QStringLiteral("%1 %2").arg(pretty, version);
}
}  // namespace

DvarcPage::DvarcPage(NewInstanceDialog* dialog, QWidget* parent) : QWidget(parent), m_dialog(dialog)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    m_headerLabel = new QLabel(this);
    m_headerLabel->setWordWrap(true);

    m_search = new QLineEdit(this);
    m_search->setClearButtonEnabled(true);
    connect(m_search, &QLineEdit::textChanged, this, &DvarcPage::updateSearch);

    m_list = new QListWidget(this);
    m_list->setAlternatingRowColors(true);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setUniformItemSizes(false);
    connect(m_list, &QListWidget::currentItemChanged, this, &DvarcPage::onSelectionChanged);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 0);
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(6);
    m_progress->hide();

    m_details = new QLabel(this);
    m_details->setWordWrap(true);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);

    layout->addWidget(m_headerLabel);
    layout->addWidget(m_search);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_progress);
    layout->addWidget(m_details);
    layout->addWidget(m_status);

    retranslate();
}

QIcon DvarcPage::icon() const
{
    return APPLICATION->logo();
}

void DvarcPage::retranslate()
{
    m_headerLabel->setText(tr("Versions published by Dvarc Studios. Some of them let you add your own mods, resource "
                              "packs or shader packs; the rest of the pack stays fixed."));
    m_search->setPlaceholderText(tr("Search versions"));
    if (m_details->text().isEmpty()) {
        m_details->setText(tr("Select a version to see its details."));
    }
}

void DvarcPage::openedImpl()
{
    if (m_loaded) {
        return;
    }

    m_api = APPLICATION->dvarcApi();
    if (!m_api) {
        m_status->setText(tr("The Dvarc API client is not available."));
        return;
    }

    loadVersions();
}

void DvarcPage::loadVersions()
{
    m_loaded = true;
    m_status->setText(tr("Loading versions..."));
    m_progress->show();

    QPointer<DvarcPage> self(this);
    m_api->fetchVersions([self](const DvarcApiClient::Response& response) {
        if (!self) {
            return;
        }
        self->m_progress->hide();
        self->populateList(response.body, response.ok ? QString() : response.error);
    });
}

void DvarcPage::populateList(const QByteArray& payload, const QString& error)
{
    m_list->blockSignals(true);
    m_list->clear();
    m_versions.clear();

    if (!error.isEmpty()) {
        m_list->blockSignals(false);
        m_status->setText(tr("Could not load the versions: %1").arg(error));
        return;
    }

    const auto document = QJsonDocument::fromJson(payload);
    if (!document.isArray()) {
        m_list->blockSignals(false);
        m_status->setText(tr("The API returned an invalid version list."));
        return;
    }

    for (const auto& value : document.array()) {
        const auto object = value.toObject();
        DvarcVersionSummary summary;
        summary.id = object.value("id").toString();
        summary.name = object.value("name").toString();
        summary.description = object.value("description").toString();
        summary.minecraft = object.value("minecraft").toString();
        summary.iconUrl = object.value("iconUrl").toString();
        summary.size = static_cast<qint64>(object.value("size").toDouble());
        summary.fileCount = object.value("fileCount").toInt();
        summary.restricted = object.value("restricted").toBool(false);

        const auto editable = object.value("editable").toObject();
        summary.editableMods = editable.value("mods").toBool(false);
        summary.editableResourcePacks = editable.value("resourcepacks").toBool(false);
        summary.editableShaderPacks = editable.value("shaderpacks").toBool(false);

        const auto loader = object.value("loader").toObject();
        summary.loaderType = loader.value("type").toString("vanilla");
        summary.loaderVersion = loader.value("version").toString();

        if (summary.id.isEmpty() || summary.name.isEmpty()) {
            continue;
        }

        m_versions.append(summary);

        auto* item = new QListWidgetItem(m_list);
        item->setText(QStringLiteral("%1  -  MC %2  -  %3")
                          .arg(summary.name, summary.minecraft, loaderText(summary.loaderType, summary.loaderVersion)));
        item->setData(Qt::UserRole, summary.id);
        item->setToolTip(summary.description);
    }

    m_list->blockSignals(false);

    if (m_versions.isEmpty()) {
        m_status->setText(tr("There are no versions available for this account."));
    } else {
        m_status->setText(tr("%1 version(s) available.").arg(m_versions.size()));
    }

    updateSearch();
}

void DvarcPage::updateSearch()
{
    const QString term = m_search->text().trimmed();
    for (int i = 0; i < m_list->count(); ++i) {
        auto* item = m_list->item(i);
        item->setHidden(!term.isEmpty() && !item->text().contains(term, Qt::CaseInsensitive));
    }
}

void DvarcPage::setSearchTerm(QString term)
{
    m_search->setText(term);
}

QString DvarcPage::getSerachTerm() const
{
    return m_search->text();
}

void DvarcPage::onSelectionChanged(QListWidgetItem* current, QListWidgetItem* previous)
{
    Q_UNUSED(previous)

    if (!isOpened) {
        return;
    }

    if (!current) {
        clearSuggestion();
        return;
    }

    const QString id = current->data(Qt::UserRole).toString();
    for (const auto& summary : m_versions) {
        if (summary.id == id) {
            showSummary(summary);
            break;
        }
    }
    requestDetail(id);
}

void DvarcPage::requestDetail(const QString& versionId)
{
    m_hasDetail = false;
    m_current = {};
    m_progress->show();

    const quint64 request = ++m_detailRequest;
    QPointer<DvarcPage> self(this);
    m_api->fetchVersionDetail(versionId, [self, request](const DvarcApiClient::Response& response) {
        if (!self || request != self->m_detailRequest) {
            return;
        }
        self->m_progress->hide();

        if (!response.ok) {
            self->m_status->setText(tr("Could not load the version: %1").arg(response.error));
            self->clearSuggestion();
            return;
        }

        QString error;
        auto manifest = DvarcManifest::fromDetailJson(response.body, self->m_api->baseUrl(), &error);
        if (!manifest) {
            self->m_status->setText(tr("Could not read the version manifest: %1").arg(error));
            self->clearSuggestion();
            return;
        }

        self->m_current = *manifest;
        self->m_hasDetail = true;
        self->suggestFromManifest(self->m_current);
    });
}

void DvarcPage::suggestFromManifest(const DvarcManifest& manifest)
{
    if (!isOpened) {
        return;
    }

    auto* task = new DvarcInstanceCreationTask(manifest, APPLICATION->settings(), m_api->token());
    m_dialog->setSuggestedPack(manifest.name, manifest.minecraft, task);

    m_status->setText(tr("%1 is ready to install.").arg(manifest.name));

    if (manifest.iconUrl.isEmpty()) {
        return;
    }

    const quint64 request = ++m_iconRequest;
    const QString id = manifest.id;
    const QString path = QDir(QDir::tempPath()).filePath(QStringLiteral("dvarc-%1.png").arg(id));
    const QUrl url = QUrl(m_api->baseUrl()).resolved(QUrl(manifest.iconUrl));

    QPointer<DvarcPage> self(this);
    m_api->downloadFile(url.toString(), path, [self, request, path, id](const DvarcApiClient::Response& response) {
        if (!self || request != self->m_iconRequest || !response.ok || !self->isOpened) {
            return;
        }
        self->m_dialog->setSuggestedIconFromFile(path, QStringLiteral("dvarc_%1.png").arg(id));
    });
}

void DvarcPage::clearSuggestion()
{
    m_hasDetail = false;
    m_current = {};
    if (m_dialog) {
        m_dialog->setSuggestedPack();
    }
}

void DvarcPage::showSummary(const DvarcVersionSummary& summary)
{
    QString text = QStringLiteral("<b>%1</b><br/>Minecraft %2 &middot; %3")
                       .arg(summary.name.toHtmlEscaped(), summary.minecraft.toHtmlEscaped(),
                            loaderText(summary.loaderType, summary.loaderVersion).toHtmlEscaped());
    if (summary.size > 0) {
        text += QStringLiteral(" &middot; %1").arg(formatSize(summary.size));
    }
    text += QStringLiteral(" &middot; ") + tr("%n file(s)", nullptr, summary.fileCount);
    if (summary.restricted) {
        text += QStringLiteral("<br/><i>%1</i>").arg(tr("Only available to certain accounts."));
    }

    QStringList editableCategories;
    if (summary.editableMods) {
        editableCategories << tr("mods");
    }
    if (summary.editableResourcePacks) {
        editableCategories << tr("resource packs");
    }
    if (summary.editableShaderPacks) {
        editableCategories << tr("shader packs");
    }
    if (editableCategories.isEmpty()) {
        text += QStringLiteral("<br/><i>%1</i>").arg(tr("Fully locked: you cannot add or remove files."));
    } else {
        text += QStringLiteral("<br/>%1").arg(
            tr("You can add your own: %1.").arg(editableCategories.join(QStringLiteral(", "))));
    }

    if (!summary.description.isEmpty()) {
        text += QStringLiteral("<br/>%1").arg(summary.description.toHtmlEscaped());
    }
    m_details->setText(text);
}

QString DvarcPage::formatSize(qint64 bytes) const
{
    if (bytes >= 1024LL * 1024 * 1024) {
        return QStringLiteral("%1 GB").arg(QString::number(bytes / (1024.0 * 1024 * 1024), 'f', 1));
    }
    if (bytes >= 1024LL * 1024) {
        return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024), 'f', 1));
    }
    return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 0));
}
