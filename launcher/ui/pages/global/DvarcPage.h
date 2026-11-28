// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "ui/pages/BasePage.h"

class QLabel;
class QLineEdit;
class QPushButton;

class DvarcSettingsPage : public QWidget, public BasePage {
    Q_OBJECT

   public:
    explicit DvarcSettingsPage(QWidget* parent = nullptr);

    QString displayName() const override { return tr("Dvarc"); }
    QIcon icon() const override;
    QString id() const override { return QStringLiteral("dvarc"); }
    QString helpPage() const override { return QString(); }
    void openedImpl() override;
    void retranslate() override;

   private:
    void refresh();
    void updateToken(const QString& token);

    QLabel* m_apiStatus = nullptr;
    QLabel* m_usernames = nullptr;
    QLineEdit* m_token = nullptr;
    QPushButton* m_reveal = nullptr;
    QPushButton* m_refresh = nullptr;
};
