#pragma once

#include <QString>

class AppPaths
{
public:
    static QString repoRoot();
    static QString configDir();
    static QString stateDir();
    static QString defaultConfigFilePath();
    static QString defaultBackupRoot();
    static QString defaultProfileDir();
    static QString defaultCookieExportPath();
    static void ensureBootstrapDirs();
};
