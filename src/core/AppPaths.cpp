#include "core/AppPaths.h"

#include <QDir>

QString AppPaths::repoRoot()
{
    return QDir::currentPath();
}

QString AppPaths::configDir()
{
    return repoRoot() + QStringLiteral("/config");
}

QString AppPaths::stateDir()
{
    return repoRoot() + QStringLiteral("/state");
}

QString AppPaths::defaultConfigFilePath()
{
    return configDir() + QStringLiteral("/clien_backup.ini");
}

QString AppPaths::defaultBackupRoot()
{
    return repoRoot() + QStringLiteral("/backup_root");
}

QString AppPaths::defaultProfileDir()
{
    return repoRoot() + QStringLiteral("/profile/webengine");
}

QString AppPaths::defaultCookieExportPath()
{
    return repoRoot() + QStringLiteral("/state/cookies.json");
}

void AppPaths::ensureBootstrapDirs()
{
    QDir().mkpath(configDir());
    QDir().mkpath(stateDir());
    QDir().mkpath(defaultBackupRoot());
    QDir().mkpath(defaultProfileDir());
}
