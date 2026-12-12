#pragma once

#include <QDialog>

class BrowserEngine;
class QLabel;
class QWebEngineView;

// Modal sign-in window. Shares BrowserEngine's persistent profile, so the
// resulting session is reused by later headless searches.
class KagiLoginDialog : public QDialog {
    Q_OBJECT
public:
    explicit KagiLoginDialog(BrowserEngine *engine, QWidget *parent = nullptr);

    bool signedIn() const;

private:
    void checkSession();

    BrowserEngine *m_engine = nullptr;
    QWebEngineView *m_view = nullptr;
    QLabel *m_status = nullptr;
    bool m_signedIn = false;
};
