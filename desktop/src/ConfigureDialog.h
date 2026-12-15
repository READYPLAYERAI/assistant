#pragma once

#include <QDialog>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class BrowserEngine;
class KPasswordLineEdit;
class SearchProvider;

class ConfigureDialog : public QDialog {
    Q_OBJECT
public:
    ConfigureDialog(QWidget *parent, const QString &apiKey, const QString &model,
                    bool rememberKey, BrowserEngine *engine, SearchProvider *provider,
                    const QString &approvalMode, bool askClipboard,
                    const QStringList &alwaysAllowed);

    QString apiKey() const;
    QString model() const;
    bool rememberKey() const;

    bool searchEnabled() const;
    bool fsToolsEnabled() const;
    QString approvalMode() const;
    bool askClipboard() const;
    QStringList alwaysAllowed() const;
    QString searchProvider() const;
    int searchNumResults() const;
    bool searchFetchContent() const;

private:
    void updateSessionStatus();
    void signIn();
    void testSearch();

    BrowserEngine *m_engine = nullptr;
    SearchProvider *m_provider = nullptr;

    KPasswordLineEdit *m_keyEdit = nullptr;
    QLineEdit *m_modelEdit = nullptr;
    QCheckBox *m_rememberCheck = nullptr;

    QCheckBox *m_searchEnabledCheck = nullptr;
    QCheckBox *m_fsEnabledCheck = nullptr;
    QComboBox *m_approvalModeCombo = nullptr;
    QCheckBox *m_askClipboardCheck = nullptr;
    QListWidget *m_grantsList = nullptr;
    QPushButton *m_revokeGrantButton = nullptr;
    QComboBox *m_providerCombo = nullptr;
    QSpinBox *m_resultsSpin = nullptr;
    QCheckBox *m_fetchContentCheck = nullptr;
    QLabel *m_searchStatus = nullptr;
    QPushButton *m_signInButton = nullptr;
    QPushButton *m_testButton = nullptr;
};
