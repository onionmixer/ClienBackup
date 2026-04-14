#include "MainWindow.h"

#include "core/AppPaths.h"
#include "core/StderrCapture.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("ClienBackup"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));
    app.setOrganizationName(QStringLiteral("onion"));

    AppPaths::ensureBootstrapDirs();
    StderrCapture diagnostics;

    MainWindow window(&diagnostics);
    window.show();

    return app.exec();
}
