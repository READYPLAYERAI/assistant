#include "KagiLoginDialog.h"

#include "BrowserEngine.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWebEnginePage>
#include <QWebEngineView>

KagiLoginDialog::KagiLoginDialog(BrowserEngine *engine, QWidget *parent)
    : QDialog(parent)
    , m_engine(engine)
{
    setWindowTitle(tr("Sign in to Kagi"));
    setModal(true);
    resize(1000, 640);
    setMinimumSize(720, 480);

    auto *layout = new QVBoxLayout(this);

    m_view = new QWebEngineView(this);
    auto *page = new QWebEnginePage(m_engine->profile(), m_view);
    m_view->setPage(page);
    layout->addWidget(m_view, 1);

    m_status = new QLabel(
        tr("Not signed in. Log in with your Kagi account; this window closes automatically."),
        this);
    m_status->setWordWrap(true);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *footer = new QHBoxLayout;
    footer->addWidget(m_status, 1);
    footer->addWidget(buttons);
    footer->setAlignment(m_status, Qt::AlignVCenter);
    layout->addLayout(footer);

    m_view->setUrl(QUrl(QStringLiteral("https://kagi.com/signin")));

    auto *timer = new QTimer(this);
    timer->setInterval(2000);
    connect(timer, &QTimer::timeout, this, &KagiLoginDialog::checkSession);
    timer->start();

    checkSession();
}

bool KagiLoginDialog::signedIn() const
{
    return m_signedIn;
}

void KagiLoginDialog::checkSession()
{
    if (m_signedIn)
        return;

    QPointer<KagiLoginDialog> self(this);
    m_engine->reloadCookies([self]() {
        if (!self || self->m_signedIn)
            return;
        if (self->m_engine->hasCookie(QStringLiteral("kagi_session"))) {
            self->m_signedIn = true;
            self->m_status->setText(tr("✓ Signed in to Kagi."));
            QTimer::singleShot(800, self, &QDialog::accept);
        }
    });
}
