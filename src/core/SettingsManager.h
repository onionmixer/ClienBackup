#pragma once

#include "core/BackupTypes.h"

#include <QByteArray>
#include <QObject>
#include <QString>

class SettingsManager : public QObject
{
    Q_OBJECT

public:
    explicit SettingsManager(QObject *parent = nullptr);

    const BackupSettings &settings() const;
    QString configPath() const;
    QByteArray mainWindowGeometry() const;
    bool mainWindowMaximized() const;

public slots:
    void load();
    bool save(const BackupSettings &settings);
    bool saveMainWindowUiState(const QByteArray &geometry, bool maximized);

signals:
    void settingsChanged(const BackupSettings &settings);

private:
    QString m_configPath;
    BackupSettings m_settings;
    QByteArray m_mainWindowGeometry;
    bool m_mainWindowMaximized = false;
};
