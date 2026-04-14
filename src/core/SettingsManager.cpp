#include "core/SettingsManager.h"

#include "core/AppPaths.h"

#include <QSettings>

SettingsManager::SettingsManager(QObject *parent)
    : QObject(parent)
    , m_configPath(AppPaths::defaultConfigFilePath())
{
    load();
}

const BackupSettings &SettingsManager::settings() const
{
    return m_settings;
}

QString SettingsManager::configPath() const
{
    return m_configPath;
}

QByteArray SettingsManager::mainWindowGeometry() const
{
    return m_mainWindowGeometry;
}

bool SettingsManager::mainWindowMaximized() const
{
    return m_mainWindowMaximized;
}

void SettingsManager::load()
{
    AppPaths::ensureBootstrapDirs();

    BackupSettings loaded;
    loaded.backupRoot = AppPaths::defaultBackupRoot();
    loaded.webEngineProfileDir = AppPaths::defaultProfileDir();
    loaded.cookieExportPath = AppPaths::defaultCookieExportPath();

    QSettings ini(m_configPath, QSettings::IniFormat);

    ini.beginGroup(QStringLiteral("auth"));
    loaded.userId = ini.value(QStringLiteral("user_id"), loaded.userId).toString();
    loaded.password = ini.value(QStringLiteral("password"), loaded.password).toString();
    loaded.autoFill = ini.value(QStringLiteral("auto_fill"), loaded.autoFill).toBool();
    loaded.passwordStoreMode = ini.value(QStringLiteral("password_store_mode"), loaded.passwordStoreMode).toString();
    ini.endGroup();

    ini.beginGroup(QStringLiteral("backup"));
    loaded.backupRoot = ini.value(QStringLiteral("root_dir"), loaded.backupRoot).toString();
    loaded.boardCd = ini.value(QStringLiteral("board_cd"), loaded.boardCd).toString();
    loaded.includeThreadComments = ini.value(QStringLiteral("include_thread_comments"), loaded.includeThreadComments).toBool();
    loaded.saveRawHtml = ini.value(QStringLiteral("save_raw_html"), loaded.saveRawHtml).toBool();
    loaded.preserveRevisions = ini.value(QStringLiteral("preserve_revisions"), loaded.preserveRevisions).toBool();
    loaded.saveSensitiveMeta = ini.value(QStringLiteral("save_sensitive_meta"), loaded.saveSensitiveMeta).toBool();
    ini.endGroup();

    ini.beginGroup(QStringLiteral("rate_limit"));
    loaded.pageDelayMinSec = ini.value(QStringLiteral("page_delay_min_sec"), loaded.pageDelayMinSec).toInt();
    loaded.pageDelayMaxSec = ini.value(QStringLiteral("page_delay_max_sec"), loaded.pageDelayMaxSec).toInt();
    loaded.imageDelayMinSec = ini.value(QStringLiteral("image_delay_min_sec"), loaded.imageDelayMinSec).toInt();
    loaded.imageDelayMaxSec = ini.value(QStringLiteral("image_delay_max_sec"), loaded.imageDelayMaxSec).toInt();
    loaded.batchSize = ini.value(QStringLiteral("batch_size"), loaded.batchSize).toInt();
    loaded.batchRestMinSec = ini.value(QStringLiteral("batch_rest_min_sec"), loaded.batchRestMinSec).toInt();
    loaded.batchRestMaxSec = ini.value(QStringLiteral("batch_rest_max_sec"), loaded.batchRestMaxSec).toInt();
    loaded.maxRetry = ini.value(QStringLiteral("max_retry"), loaded.maxRetry).toInt();
    loaded.requestTimeoutSec = qMax(5, ini.value(QStringLiteral("request_timeout_sec"), loaded.requestTimeoutSec).toInt());
    loaded.maxAssetConcurrency = ini.value(QStringLiteral("max_asset_concurrency"), loaded.maxAssetConcurrency).toInt();
    ini.endGroup();

    ini.beginGroup(QStringLiteral("resume"));
    // Startup auto-resume is intentionally disabled. Legacy INI values may still
    // contain true, but runtime behavior and UI should remain manual-resume only.
    loaded.autoResumeOnStart = false;
    loaded.checkpointIntervalSec = ini.value(QStringLiteral("checkpoint_interval_sec"), loaded.checkpointIntervalSec).toInt();
    loaded.progressSnapshotIntervalSec = ini.value(QStringLiteral("progress_snapshot_interval_sec"), loaded.progressSnapshotIntervalSec).toInt();
    loaded.resumeRunningJobsAs = ini.value(QStringLiteral("resume_running_jobs_as"), loaded.resumeRunningJobsAs).toString();
    loaded.retryWaitDefaultSec = ini.value(QStringLiteral("retry_wait_default_sec"), loaded.retryWaitDefaultSec).toInt();
    ini.endGroup();

    ini.beginGroup(QStringLiteral("profile"));
    loaded.webEngineProfileDir = ini.value(QStringLiteral("webengine_profile_dir"), loaded.webEngineProfileDir).toString();
    loaded.cookieExportPath = ini.value(QStringLiteral("cookie_export_path"), loaded.cookieExportPath).toString();
    ini.endGroup();

    ini.beginGroup(QStringLiteral("advanced"));
    loaded.authenticatedFetchMode = ini.value(QStringLiteral("authenticated_fetch_mode"), loaded.authenticatedFetchMode).toString();
    loaded.logRequestHeaders = ini.value(QStringLiteral("log_request_headers"), loaded.logRequestHeaders).toBool();
    ini.endGroup();

    ini.beginGroup(QStringLiteral("ui"));
    m_mainWindowGeometry = QByteArray::fromBase64(
        ini.value(QStringLiteral("main_window_geometry")).toByteArray());
    m_mainWindowMaximized = ini.value(QStringLiteral("main_window_maximized"), false).toBool();
    ini.endGroup();

    m_settings = loaded;
    emit settingsChanged(m_settings);
}

bool SettingsManager::save(const BackupSettings &settings)
{
    AppPaths::ensureBootstrapDirs();

    QSettings ini(m_configPath, QSettings::IniFormat);
    ini.setIniCodec("UTF-8");

    ini.beginGroup(QStringLiteral("auth"));
    ini.setValue(QStringLiteral("user_id"), settings.userId);
    ini.setValue(QStringLiteral("password"), settings.password);
    ini.setValue(QStringLiteral("auto_fill"), settings.autoFill);
    ini.setValue(QStringLiteral("password_store_mode"), settings.passwordStoreMode);
    ini.endGroup();

    ini.beginGroup(QStringLiteral("backup"));
    ini.setValue(QStringLiteral("root_dir"), settings.backupRoot);
    ini.setValue(QStringLiteral("board_cd"), settings.boardCd);
    ini.setValue(QStringLiteral("include_thread_comments"), settings.includeThreadComments);
    ini.setValue(QStringLiteral("save_raw_html"), settings.saveRawHtml);
    ini.setValue(QStringLiteral("preserve_revisions"), settings.preserveRevisions);
    ini.setValue(QStringLiteral("save_sensitive_meta"), settings.saveSensitiveMeta);
    ini.endGroup();

    ini.beginGroup(QStringLiteral("rate_limit"));
    ini.setValue(QStringLiteral("page_delay_min_sec"), settings.pageDelayMinSec);
    ini.setValue(QStringLiteral("page_delay_max_sec"), settings.pageDelayMaxSec);
    ini.setValue(QStringLiteral("image_delay_min_sec"), settings.imageDelayMinSec);
    ini.setValue(QStringLiteral("image_delay_max_sec"), settings.imageDelayMaxSec);
    ini.setValue(QStringLiteral("batch_size"), settings.batchSize);
    ini.setValue(QStringLiteral("batch_rest_min_sec"), settings.batchRestMinSec);
    ini.setValue(QStringLiteral("batch_rest_max_sec"), settings.batchRestMaxSec);
    ini.setValue(QStringLiteral("max_retry"), settings.maxRetry);
    ini.setValue(QStringLiteral("request_timeout_sec"), qMax(5, settings.requestTimeoutSec));
    ini.setValue(QStringLiteral("max_asset_concurrency"), settings.maxAssetConcurrency);
    ini.endGroup();

    ini.beginGroup(QStringLiteral("resume"));
    ini.setValue(QStringLiteral("auto_resume_on_start"), settings.autoResumeOnStart);
    ini.setValue(QStringLiteral("checkpoint_interval_sec"), settings.checkpointIntervalSec);
    ini.setValue(QStringLiteral("progress_snapshot_interval_sec"), settings.progressSnapshotIntervalSec);
    ini.setValue(QStringLiteral("resume_running_jobs_as"), settings.resumeRunningJobsAs);
    ini.setValue(QStringLiteral("retry_wait_default_sec"), settings.retryWaitDefaultSec);
    ini.endGroup();

    ini.beginGroup(QStringLiteral("profile"));
    ini.setValue(QStringLiteral("webengine_profile_dir"), settings.webEngineProfileDir);
    ini.setValue(QStringLiteral("cookie_export_path"), settings.cookieExportPath);
    ini.endGroup();

    ini.beginGroup(QStringLiteral("advanced"));
    ini.setValue(QStringLiteral("authenticated_fetch_mode"), settings.authenticatedFetchMode);
    ini.setValue(QStringLiteral("log_request_headers"), settings.logRequestHeaders);
    ini.endGroup();

    ini.beginGroup(QStringLiteral("ui"));
    ini.setValue(QStringLiteral("main_window_geometry"), m_mainWindowGeometry.toBase64());
    ini.setValue(QStringLiteral("main_window_maximized"), m_mainWindowMaximized);
    ini.endGroup();

    ini.sync();
    m_settings = settings;
    emit settingsChanged(m_settings);
    return ini.status() == QSettings::NoError;
}

bool SettingsManager::saveMainWindowUiState(const QByteArray &geometry, bool maximized)
{
    AppPaths::ensureBootstrapDirs();

    QSettings ini(m_configPath, QSettings::IniFormat);
    ini.setIniCodec("UTF-8");
    ini.beginGroup(QStringLiteral("ui"));
    ini.setValue(QStringLiteral("main_window_geometry"), geometry.toBase64());
    ini.setValue(QStringLiteral("main_window_maximized"), maximized);
    ini.endGroup();
    ini.sync();

    if (ini.status() != QSettings::NoError) {
        return false;
    }

    m_mainWindowGeometry = geometry;
    m_mainWindowMaximized = maximized;
    return true;
}
