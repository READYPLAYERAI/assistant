#include <QApplication>

#include "MainWindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("assistant");
    QApplication::setOrganizationName("assistant");
    QApplication::setApplicationDisplayName("assistant");
    QApplication::setDesktopFileName("assistant");

    MainWindow window;
    window.show();

    return app.exec();
}
