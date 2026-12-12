#include "MainWindow.h"

#include <KAboutData>
#include <KAboutLicense>
#include <KActionCollection>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QPixmap>
#include <QSplitter>
#include <QTimer>
#include <QWidget>

#include <cstdio>

namespace {

bool saveGrab(QWidget *widget, const QString &path)
{
    if (!widget) {
        std::fprintf(stderr, "cannot grab %s: no widget\n", qPrintable(path));
        return false;
    }
    const QPixmap pixmap = widget->grab();
    if (pixmap.isNull() || !pixmap.save(path, "PNG")) {
        std::fprintf(stderr, "cannot save %s\n", qPrintable(path));
        return false;
    }
    std::fprintf(stdout, "saved %s (%dx%d)\n", qPrintable(path),
                 pixmap.width(), pixmap.height());
    return true;
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("assistant"));
    QApplication::setOrganizationName(QStringLiteral("assistant"));
    QApplication::setApplicationDisplayName(QStringLiteral("assistant"));
    QApplication::setDesktopFileName(QStringLiteral("assistant"));

    KAboutData about(QStringLiteral("assistant"),
                     QStringLiteral("assistant"),
                     QStringLiteral("0.1.0"),
                     QStringLiteral("Minimal OpenRouter chat client"),
                     KAboutLicense::Unknown);
    KAboutData::setApplicationData(about);

    const QString outDir = argc > 1 ? QString::fromLocal8Bit(argv[1])
                                    : QStringLiteral("docs/screenshots");
    if (!QDir().mkpath(outDir)) {
        std::fprintf(stderr, "cannot create %s\n", qPrintable(outDir));
        return 2;
    }

    MainWindow window;
    window.resize(1400, 900);
    window.show();

    if (auto *splitter = window.findChild<QSplitter *>())
        splitter->setSizes({300, 1100});

    bool ok = true;

    QTimer::singleShot(1200, &app, [&]() {
        ok = saveGrab(&window, outDir + QStringLiteral("/main-window.png")) && ok;
        if (QAction *action = window.actionCollection()->action(QStringLiteral("show_archived")))
            action->setChecked(true);
    });

    QTimer::singleShot(2000, &app, [&]() {
        ok = saveGrab(&window, outDir + QStringLiteral("/archived-chats.png")) && ok;
        if (QAction *action = window.actionCollection()->action(QStringLiteral("show_archived")))
            action->setChecked(false);
    });

    QTimer::singleShot(2400, &app, [&]() {
        QMetaObject::invokeMethod(&window, "configure", Qt::QueuedConnection);
    });

    QTimer::singleShot(10000, &app, [&]() {
        QWidget *dialog = QApplication::activeModalWidget();
        if (dialog) {
            dialog->resize(460, 760);
            QApplication::processEvents();
        }
        ok = saveGrab(dialog, outDir + QStringLiteral("/configure.png")) && ok;
        if (dialog)
            dialog->close();
        QTimer::singleShot(200, &app, [&, ok]() { app.exit(ok ? 0 : 1); });
    });

    return app.exec();
}
