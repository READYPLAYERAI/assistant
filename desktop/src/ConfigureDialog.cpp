#include "ConfigureDialog.h"

#include "BrowserEngine.h"
#include "KagiLoginDialog.h"
#include "SearchProvider.h"
#include "Settings.h"

#include <KPasswordLineEdit>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

ConfigureDialog::ConfigureDialog(QWidget *parent, const QString &apiKey,
                                 const QString &model, bool rememberKey,
                                 BrowserEngine *engine, SearchProvider *provider,
                                 const QString &approvalMode, bool askClipboard,
                                 const QStringList &alwaysAllowed)
    : QDialog(parent)
    , m_engine(engine)
    , m_provider(provider)
{
    setWindowTitle(tr("Configure assistant"));
    setModal(true);

    auto *layout = new QVBoxLayout(this);

    auto *form = new QFormLayout;
    m_keyEdit = new KPasswordLineEdit(this);
    m_keyEdit->setPassword(apiKey);
    form->addRow(tr("API key:"), m_keyEdit);

    m_modelEdit = new QLineEdit(this);
    m_modelEdit->setText(model);
    form->addRow(tr("Model:"), m_modelEdit);

    m_rememberCheck = new QCheckBox(tr("Remember key"), this);
    m_rememberCheck->setChecked(rememberKey);
    form->addRow(QString(), m_rememberCheck);

    layout->addLayout(form);

    auto *hint = new QLabel(this);
    hint->setTextFormat(Qt::RichText);
    hint->setText(QStringLiteral("<a href=\"https://openrouter.ai/keys\">Get an OpenRouter API key</a>"));
    hint->setOpenExternalLinks(true);
    layout->addWidget(hint);

    auto *searchBox = new QGroupBox(tr("Web search"), this);
    auto *searchLayout = new QVBoxLayout(searchBox);

    m_searchEnabledCheck = new QCheckBox(tr("Enable web search tools"), searchBox);
    m_searchEnabledCheck->setChecked(Settings::instance().searchEnabled());
    searchLayout->addWidget(m_searchEnabledCheck);

    auto *searchForm = new QFormLayout;

    m_providerCombo = new QComboBox(searchBox);
    m_providerCombo->addItem(tr("Kagi"), QStringLiteral("kagi"));
    const int providerIndex = m_providerCombo->findData(Settings::instance().searchProvider());
    m_providerCombo->setCurrentIndex(providerIndex >= 0 ? providerIndex : 0);
    searchForm->addRow(tr("Provider:"), m_providerCombo);

    m_resultsSpin = new QSpinBox(searchBox);
    m_resultsSpin->setRange(1, 10);
    m_resultsSpin->setValue(Settings::instance().searchNumResults());
    searchForm->addRow(tr("Results per search:"), m_resultsSpin);

    m_fetchContentCheck =
        new QCheckBox(tr("Fetch page content with search results"), searchBox);
    m_fetchContentCheck->setChecked(Settings::instance().searchFetchContent());
    searchForm->addRow(QString(), m_fetchContentCheck);

    searchLayout->addLayout(searchForm);

    auto *searchButtons = new QHBoxLayout;

    m_signInButton = new QPushButton(tr("Sign in to Kagi…"), searchBox);
    connect(m_signInButton, &QPushButton::clicked, this, &ConfigureDialog::signIn);
    searchButtons->addWidget(m_signInButton);

    m_testButton = new QPushButton(tr("Test search"), searchBox);
    connect(m_testButton, &QPushButton::clicked, this, &ConfigureDialog::testSearch);
    searchButtons->addWidget(m_testButton);

    searchButtons->addStretch(1);
    searchLayout->addLayout(searchButtons);

    m_searchStatus = new QLabel(searchBox);
    m_searchStatus->setWordWrap(true);
    m_searchStatus->setText(tr("Checking sign-in status…"));
    searchLayout->addWidget(m_searchStatus);

    auto *searchHint = new QLabel(
        tr("Web search uses an embedded browser and your Kagi account. Kagi requires a paid "
           "subscription and a one-time sign-in: the sign-in window opens once and the session "
           "is reused afterwards. Results respect your Kagi site blocking and snippet settings."),
        searchBox);
    searchHint->setWordWrap(true);
    searchLayout->addWidget(searchHint);

    layout->addWidget(searchBox);

    auto *fsBox = new QGroupBox(tr("Filesystem"), this);
    auto *fsLayout = new QVBoxLayout(fsBox);

    m_fsEnabledCheck = new QCheckBox(tr("Enable filesystem tools (read-only)"), fsBox);
    m_fsEnabledCheck->setChecked(Settings::instance().fsToolsEnabled());
    fsLayout->addWidget(m_fsEnabledCheck);

    auto *fsHint = new QLabel(
        tr("Gives the model list_dir, read_file, glob and grep. It can read any file under "
           "your home directory or /tmp — including hidden files — but never writes, moves or "
           "deletes anything. Searches skip .git, node_modules, .cache, build, __pycache__, "
           ".venv, target and dist."),
        fsBox);
    fsHint->setWordWrap(true);
    fsLayout->addWidget(fsHint);

    layout->addWidget(fsBox);

    auto *approvalBox = new QGroupBox(tr("Approvals"), this);
    auto *approvalLayout = new QVBoxLayout(approvalBox);

    m_approvalModeCombo = new QComboBox(approvalBox);
    m_approvalModeCombo->addItem(tr("Ask only for risky actions"), QStringLiteral("smart"));
    m_approvalModeCombo->addItem(tr("Ask before every tool call"), QStringLiteral("strict"));
    m_approvalModeCombo->addItem(tr("Never ask (not recommended)"), QStringLiteral("off"));
    {
        const int index = m_approvalModeCombo->findData(approvalMode);
        m_approvalModeCombo->setCurrentIndex(index >= 0 ? index : 0);
    }
    auto *modeRow = new QFormLayout;
    modeRow->addRow(tr("Ask before tools:"), m_approvalModeCombo);
    approvalLayout->addLayout(modeRow);

    m_askClipboardCheck = new QCheckBox(tr("Ask before reading the clipboard"), approvalBox);
    m_askClipboardCheck->setChecked(askClipboard);
    approvalLayout->addWidget(m_askClipboardCheck);

    auto *grantsLabel = new QLabel(tr("Always-allowed tools:"), approvalBox);
    approvalLayout->addWidget(grantsLabel);

    m_grantsList = new QListWidget(approvalBox);
    m_grantsList->setSelectionMode(QAbstractItemView::SingleSelection);
    for (const QString &key : alwaysAllowed)
        m_grantsList->addItem(key);
    approvalLayout->addWidget(m_grantsList);

    m_revokeGrantButton = new QPushButton(tr("Revoke selected"), approvalBox);
    m_revokeGrantButton->setEnabled(false);
    approvalLayout->addWidget(m_revokeGrantButton);

    auto *approvalHint = new QLabel(
        tr("Smart mode asks before clipboard reads, sensitive files (SSH keys, wallets, browser "
           "profiles) and network probes. Strict mode asks before every tool call. Grants last "
           "for one call, one turn, or one chat; \"Always allow\" is saved and can be revoked "
           "here."),
        approvalBox);
    approvalHint->setWordWrap(true);
    approvalLayout->addWidget(approvalHint);

    const auto updateGrants = [grantsLabel, this]() {
        const bool empty = m_grantsList->count() == 0;
        grantsLabel->setVisible(!empty);
        m_grantsList->setVisible(!empty);
        m_revokeGrantButton->setVisible(!empty);
    };
    updateGrants();
    connect(m_grantsList, &QListWidget::itemSelectionChanged, this, [this]() {
        m_revokeGrantButton->setEnabled(m_grantsList->currentItem() != nullptr);
    });
    connect(m_revokeGrantButton, &QPushButton::clicked, this, [this, updateGrants]() {
        delete m_grantsList->takeItem(m_grantsList->currentRow());
        m_revokeGrantButton->setEnabled(false);
        updateGrants();
    });

    layout->addWidget(approvalBox);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    if (m_searchEnabledCheck->isChecked())
        updateSessionStatus();
    else
        m_searchStatus->setText(tr("Web search is disabled."));

    const auto updateControls = [this]() {
        const bool enabled = m_searchEnabledCheck->isChecked();
        m_signInButton->setEnabled(enabled);
        m_testButton->setEnabled(enabled);
        m_providerCombo->setEnabled(enabled);
        m_resultsSpin->setEnabled(enabled);
        m_fetchContentCheck->setEnabled(enabled);
        if (!enabled)
            m_searchStatus->setText(tr("Web search is disabled."));
        else
            updateSessionStatus();
    };
    connect(m_searchEnabledCheck, &QCheckBox::toggled, this, updateControls);
}

QString ConfigureDialog::apiKey() const
{
    return m_keyEdit->password();
}

QString ConfigureDialog::model() const
{
    return m_modelEdit->text();
}

bool ConfigureDialog::rememberKey() const
{
    return m_rememberCheck->isChecked();
}

bool ConfigureDialog::searchEnabled() const
{
    return m_searchEnabledCheck->isChecked();
}

QString ConfigureDialog::searchProvider() const
{
    const QString id = m_providerCombo->currentData().toString();
    return id.isEmpty() ? QStringLiteral("kagi") : id;
}

int ConfigureDialog::searchNumResults() const
{
    return m_resultsSpin->value();
}

bool ConfigureDialog::searchFetchContent() const
{
    return m_fetchContentCheck->isChecked();
}

bool ConfigureDialog::fsToolsEnabled() const
{
    return m_fsEnabledCheck && m_fsEnabledCheck->isChecked();
}

QString ConfigureDialog::approvalMode() const
{
    return m_approvalModeCombo
        ? m_approvalModeCombo->currentData().toString()
        : QStringLiteral("smart");
}

bool ConfigureDialog::askClipboard() const
{
    return m_askClipboardCheck && m_askClipboardCheck->isChecked();
}

QStringList ConfigureDialog::alwaysAllowed() const
{
    QStringList keys;
    if (!m_grantsList)
        return keys;
    for (int i = 0; i < m_grantsList->count(); ++i)
        keys.append(m_grantsList->item(i)->text());
    return keys;
}

void ConfigureDialog::updateSessionStatus()
{
    if (!m_engine || !m_provider) {
        m_searchStatus->setText(tr("Web search is unavailable."));
        return;
    }

    m_searchStatus->setText(tr("Checking sign-in status…"));

    QPointer<ConfigureDialog> self(this);
    m_engine->reloadCookies([self]() {
        if (!self)
            return;
        QString reason;
        if (self->m_provider->isReady(&reason))
            self->m_searchStatus->setText(tr("✓ Signed in to Kagi."));
        else
            self->m_searchStatus->setText(
                tr("Not signed in — %1. Use “Sign in to Kagi…” to authenticate.").arg(reason));
    });
}

void ConfigureDialog::signIn()
{
    if (!m_engine) {
        m_searchStatus->setText(tr("Web search is unavailable."));
        return;
    }
    KagiLoginDialog dialog(m_engine, this);
    dialog.exec();
    updateSessionStatus();
}

void ConfigureDialog::testSearch()
{
    if (!m_engine || !m_provider) {
        m_searchStatus->setText(tr("Web search is unavailable."));
        return;
    }

    m_testButton->setEnabled(false);
    m_searchStatus->setText(tr("Testing search…"));

    QPointer<ConfigureDialog> self(this);
    m_engine->reloadCookies([self]() {
        if (!self)
            return;

        QString reason;
        if (!self->m_provider->isReady(&reason)) {
            self->m_searchStatus->setText(
                tr("✗ %1. Sign in first, then test again.").arg(reason));
            self->m_testButton->setEnabled(true);
            return;
        }

        self->m_provider->search(
            QStringLiteral("kagi"), 1, false,
            [self](const SearchOutcome &outcome) {
                if (!self)
                    return;
                if (!outcome.error.isEmpty())
                    self->m_searchStatus->setText(QStringLiteral("✗ ") + outcome.error);
                else if (outcome.results.isEmpty())
                    self->m_searchStatus->setText(tr("✗ Search returned no results."));
                else
                    self->m_searchStatus->setText(tr("✓ Search works."));
                self->m_testButton->setEnabled(true);
            });
    });
}
