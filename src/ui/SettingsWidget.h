#pragma once

#include "core/BackupTypes.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QSpinBox;
class QPushButton;
class QLabel;
class SettingsManager;

class SettingsWidget : public QWidget
{
    Q_OBJECT

public:
    explicit SettingsWidget(SettingsManager *settingsManager, QWidget *parent = nullptr);

private slots:
    void loadFromManager();
    void saveToManager();

private:
    BackupSettings gatherSettings() const;
    void applySettings(const BackupSettings &settings);

    SettingsManager *m_settingsManager;

    QLineEdit *m_userIdEdit;
    QLineEdit *m_passwordEdit;
    QCheckBox *m_autoFillCheck;
    QComboBox *m_passwordStoreModeCombo;

    QLineEdit *m_backupRootEdit;
    QLineEdit *m_boardCdEdit;
    QCheckBox *m_includeThreadCommentsCheck;
    QCheckBox *m_saveRawHtmlCheck;
    QCheckBox *m_preserveRevisionsCheck;
    QCheckBox *m_saveSensitiveMetaCheck;

    QSpinBox *m_pageDelayMinSpin;
    QSpinBox *m_pageDelayMaxSpin;
    QSpinBox *m_imageDelayMinSpin;
    QSpinBox *m_imageDelayMaxSpin;
    QSpinBox *m_batchSizeSpin;
    QSpinBox *m_batchRestMinSpin;
    QSpinBox *m_batchRestMaxSpin;
    QSpinBox *m_maxRetrySpin;
    QSpinBox *m_requestTimeoutSpin;
    QSpinBox *m_maxAssetConcurrencySpin;

    QCheckBox *m_autoResumeOnStartCheck;
    QSpinBox *m_checkpointIntervalSpin;
    QSpinBox *m_progressSnapshotIntervalSpin;
    QComboBox *m_resumeRunningJobsAsCombo;
    QSpinBox *m_retryWaitDefaultSpin;

    QLineEdit *m_profileDirEdit;
    QLineEdit *m_cookieExportPathEdit;
    QComboBox *m_authenticatedFetchModeCombo;
    QCheckBox *m_logRequestHeadersCheck;

    QLabel *m_configPathLabel;
    QPushButton *m_reloadButton;
    QPushButton *m_saveButton;
};
