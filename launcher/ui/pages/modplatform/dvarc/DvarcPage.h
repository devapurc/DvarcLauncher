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

#include <QList>
#include <QWidget>

#include "modplatform/dvarc/DvarcManifest.h"
#include "ui/pages/modplatform/ModpackProviderBasePage.h"

class NewInstanceDialog;
class DvarcApiClient;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QProgressBar;

struct DvarcVersionSummary {
    QString id;
    QString name;
    QString description;
    QString minecraft;
    QString loaderType;
    QString loaderVersion;
    QString iconUrl;
    qint64 size = 0;
    int fileCount = 0;
    bool restricted = false;
    bool editableMods = false;
    bool editableResourcePacks = false;
    bool editableShaderPacks = false;
};

/*!
 * Page of the "New Instance" dialog that lists the locked versions served by
 * the Dvarc API. Selecting a version prepares a DvarcInstanceCreationTask.
 */
class DvarcPage : public QWidget, public ModpackProviderBasePage {
    Q_OBJECT

   public:
    explicit DvarcPage(NewInstanceDialog* dialog, QWidget* parent = nullptr);
    ~DvarcPage() override = default;

    QString displayName() const override { return "Dvarc"; }
    QIcon icon() const override;
    QString id() const override { return "dvarc"; }
    bool shouldDisplay() const override { return true; }
    void retranslate() override;

    void openedImpl() override;

    void setSearchTerm(QString term) override;
    QString getSerachTerm() const override;

   private:
    void loadVersions();
    void populateList(const QByteArray& payload, const QString& error);
    void updateSearch();
    void onSelectionChanged(QListWidgetItem* current, QListWidgetItem* previous);
    void requestDetail(const QString& versionId);
    void suggestFromManifest(const DvarcManifest& manifest);
    void clearSuggestion();
    void showSummary(const DvarcVersionSummary& summary);
    QString formatSize(qint64 bytes) const;

    NewInstanceDialog* m_dialog = nullptr;
    DvarcApiClient* m_api = nullptr;

    QLabel* m_headerLabel = nullptr;
    QLineEdit* m_search = nullptr;
    QListWidget* m_list = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_details = nullptr;
    QLabel* m_status = nullptr;

    QList<DvarcVersionSummary> m_versions;
    DvarcManifest m_current;
    bool m_loaded = false;
    bool m_hasDetail = false;
    quint64 m_detailRequest = 0;
    quint64 m_iconRequest = 0;
};
