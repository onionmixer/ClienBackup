#include "ui/SettingsWidget.h"

#include "core/SettingsManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSplitter>
#include <QSpinBox>
#include <QSizePolicy>
#include <QVBoxLayout>

namespace {
QSpinBox *createSpin(int min, int max)
{
    auto *spin = new QSpinBox;
    spin->setRange(min, max);
    return spin;
}
} // namespace

SettingsWidget::SettingsWidget(SettingsManager *settingsManager, QWidget *parent)
    : QWidget(parent)
    , m_settingsManager(settingsManager)
{
    m_userIdEdit = new QLineEdit;
    m_passwordEdit = new QLineEdit;
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    m_autoFillCheck = new QCheckBox(QStringLiteral("자동 입력"));
    m_passwordStoreModeCombo = new QComboBox;
    m_passwordStoreModeCombo->addItems({QStringLiteral("plain"), QStringLiteral("none")});

    m_backupRootEdit = new QLineEdit;
    m_boardCdEdit = new QLineEdit;
    m_includeThreadCommentsCheck = new QCheckBox(QStringLiteral("전체 스레드 댓글 포함"));
    m_saveRawHtmlCheck = new QCheckBox(QStringLiteral("원본 HTML 저장"));
    m_preserveRevisionsCheck = new QCheckBox(QStringLiteral("revision 보존"));
    m_saveSensitiveMetaCheck = new QCheckBox(QStringLiteral("민감 메타 저장"));

    m_pageDelayMinSpin = createSpin(0, 600);
    m_pageDelayMaxSpin = createSpin(0, 600);
    m_imageDelayMinSpin = createSpin(0, 600);
    m_imageDelayMaxSpin = createSpin(0, 600);
    m_batchSizeSpin = createSpin(1, 1000);
    m_batchRestMinSpin = createSpin(0, 3600);
    m_batchRestMaxSpin = createSpin(0, 3600);
    m_maxRetrySpin = createSpin(0, 100);
    m_requestTimeoutSpin = createSpin(5, 3600);
    m_maxAssetConcurrencySpin = createSpin(1, 8);

    m_autoResumeOnStartCheck = new QCheckBox(QStringLiteral("시작 시 자동 재개 사용 안 함"));
    m_autoResumeOnStartCheck->setEnabled(false);
    m_autoResumeOnStartCheck->setToolTip(QStringLiteral("자동 재개는 현재 의도적으로 비활성화되어 있습니다. 재개는 '백업 재개' 버튼으로만 수행합니다."));
    m_checkpointIntervalSpin = createSpin(1, 3600);
    m_progressSnapshotIntervalSpin = createSpin(1, 3600);
    m_resumeRunningJobsAsCombo = new QComboBox;
    m_resumeRunningJobsAsCombo->addItems({QStringLiteral("retry_wait"), QStringLiteral("queued")});
    m_retryWaitDefaultSpin = createSpin(1, 3600);

    m_profileDirEdit = new QLineEdit;
    m_cookieExportPathEdit = new QLineEdit;
    m_authenticatedFetchModeCombo = new QComboBox;
    m_authenticatedFetchModeCombo->addItems({QStringLiteral("webengine"), QStringLiteral("network")});
    m_logRequestHeadersCheck = new QCheckBox(QStringLiteral("요청 헤더 로그"));

    m_configPathLabel = new QLabel;
    m_configPathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_configPathLabel->setWordWrap(true);
    m_configPathLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_reloadButton = new QPushButton(QStringLiteral("다시 불러오기"));
    m_saveButton = new QPushButton(QStringLiteral("저장"));

    auto *authGroup = new QGroupBox(QStringLiteral("인증"));
    auto *authForm = new QFormLayout(authGroup);
    authForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    authForm->addRow(QStringLiteral("ID"), m_userIdEdit);
    authForm->addRow(QStringLiteral("비밀번호"), m_passwordEdit);
    authForm->addRow(QStringLiteral("저장 모드"), m_passwordStoreModeCombo);
    authForm->addRow(QString(), m_autoFillCheck);

    auto *backupGroup = new QGroupBox(QStringLiteral("백업"));
    auto *backupForm = new QFormLayout(backupGroup);
    backupForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    backupForm->addRow(QStringLiteral("백업 루트"), m_backupRootEdit);
    backupForm->addRow(QStringLiteral("boardCd"), m_boardCdEdit);
    backupForm->addRow(QString(), m_includeThreadCommentsCheck);
    backupForm->addRow(QString(), m_saveRawHtmlCheck);
    backupForm->addRow(QString(), m_preserveRevisionsCheck);
    backupForm->addRow(QString(), m_saveSensitiveMetaCheck);

    auto *rateGroup = new QGroupBox(QStringLiteral("속도 제한"));
    auto *rateForm = new QFormLayout(rateGroup);
    rateForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    rateForm->addRow(QStringLiteral("페이지 지연 최소"), m_pageDelayMinSpin);
    rateForm->addRow(QStringLiteral("페이지 지연 최대"), m_pageDelayMaxSpin);
    rateForm->addRow(QStringLiteral("이미지 지연 최소"), m_imageDelayMinSpin);
    rateForm->addRow(QStringLiteral("이미지 지연 최대"), m_imageDelayMaxSpin);
    rateForm->addRow(QStringLiteral("배치 크기"), m_batchSizeSpin);
    rateForm->addRow(QStringLiteral("배치 휴식 최소"), m_batchRestMinSpin);
    rateForm->addRow(QStringLiteral("배치 휴식 최대"), m_batchRestMaxSpin);
    rateForm->addRow(QStringLiteral("최대 재시도"), m_maxRetrySpin);
    rateForm->addRow(QStringLiteral("요청 timeout"), m_requestTimeoutSpin);
    rateForm->addRow(QStringLiteral("최대 asset 동시성"), m_maxAssetConcurrencySpin);

    auto *resumeGroup = new QGroupBox(QStringLiteral("재개"));
    auto *resumeForm = new QFormLayout(resumeGroup);
    resumeForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    resumeForm->addRow(QString(), m_autoResumeOnStartCheck);
    resumeForm->addRow(QStringLiteral("checkpoint 간격"), m_checkpointIntervalSpin);
    resumeForm->addRow(QStringLiteral("snapshot 간격"), m_progressSnapshotIntervalSpin);
    resumeForm->addRow(QStringLiteral("running job 재개"), m_resumeRunningJobsAsCombo);
    resumeForm->addRow(QStringLiteral("기본 retry 대기"), m_retryWaitDefaultSpin);

    auto *advancedGroup = new QGroupBox(QStringLiteral("프로필 / 고급"));
    auto *advancedForm = new QFormLayout(advancedGroup);
    advancedForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    advancedForm->addRow(QStringLiteral("WebEngine 프로필"), m_profileDirEdit);
    advancedForm->addRow(QStringLiteral("쿠키 export"), m_cookieExportPathEdit);
    advancedForm->addRow(QStringLiteral("인증 fetch 모드"), m_authenticatedFetchModeCombo);
    advancedForm->addRow(QString(), m_logRequestHeadersCheck);

    auto *buttonLayout = new QHBoxLayout;
    buttonLayout->addWidget(new QLabel(QStringLiteral("설정 파일")));
    buttonLayout->addWidget(m_configPathLabel, 1);
    buttonLayout->addWidget(m_reloadButton);
    buttonLayout->addWidget(m_saveButton);

    auto *leftPane = new QWidget;
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(authGroup);
    leftLayout->addWidget(backupGroup);
    leftLayout->addWidget(resumeGroup);
    leftLayout->addStretch(1);

    auto *rightPane = new QWidget;
    auto *rightLayout = new QVBoxLayout(rightPane);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->addWidget(rateGroup);
    rightLayout->addWidget(advancedGroup);
    rightLayout->addStretch(1);

    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->addWidget(leftPane);
    splitter->addWidget(rightPane);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(buttonLayout);
    layout->addWidget(splitter, 1);

    connect(m_reloadButton, &QPushButton::clicked, this, &SettingsWidget::loadFromManager);
    connect(m_saveButton, &QPushButton::clicked, this, &SettingsWidget::saveToManager);
    connect(m_settingsManager, &SettingsManager::settingsChanged, this, &SettingsWidget::applySettings);

    m_configPathLabel->setText(m_settingsManager->configPath());
    loadFromManager();
}

void SettingsWidget::loadFromManager()
{
    m_settingsManager->load();
}

void SettingsWidget::saveToManager()
{
    m_settingsManager->save(gatherSettings());
}

BackupSettings SettingsWidget::gatherSettings() const
{
    BackupSettings settings;

    settings.userId = m_userIdEdit->text().trimmed();
    settings.password = m_passwordEdit->text();
    settings.autoFill = m_autoFillCheck->isChecked();
    settings.passwordStoreMode = m_passwordStoreModeCombo->currentText();

    settings.backupRoot = m_backupRootEdit->text().trimmed();
    settings.boardCd = m_boardCdEdit->text().trimmed();
    settings.includeThreadComments = m_includeThreadCommentsCheck->isChecked();
    settings.saveRawHtml = m_saveRawHtmlCheck->isChecked();
    settings.preserveRevisions = m_preserveRevisionsCheck->isChecked();
    settings.saveSensitiveMeta = m_saveSensitiveMetaCheck->isChecked();

    settings.pageDelayMinSec = m_pageDelayMinSpin->value();
    settings.pageDelayMaxSec = m_pageDelayMaxSpin->value();
    settings.imageDelayMinSec = m_imageDelayMinSpin->value();
    settings.imageDelayMaxSec = m_imageDelayMaxSpin->value();
    settings.batchSize = m_batchSizeSpin->value();
    settings.batchRestMinSec = m_batchRestMinSpin->value();
    settings.batchRestMaxSec = m_batchRestMaxSpin->value();
    settings.maxRetry = m_maxRetrySpin->value();
    settings.requestTimeoutSec = m_requestTimeoutSpin->value();
    settings.maxAssetConcurrency = m_maxAssetConcurrencySpin->value();

    settings.autoResumeOnStart = m_autoResumeOnStartCheck->isChecked();
    settings.checkpointIntervalSec = m_checkpointIntervalSpin->value();
    settings.progressSnapshotIntervalSec = m_progressSnapshotIntervalSpin->value();
    settings.resumeRunningJobsAs = m_resumeRunningJobsAsCombo->currentText();
    settings.retryWaitDefaultSec = m_retryWaitDefaultSpin->value();

    settings.webEngineProfileDir = m_profileDirEdit->text().trimmed();
    settings.cookieExportPath = m_cookieExportPathEdit->text().trimmed();
    settings.authenticatedFetchMode = m_authenticatedFetchModeCombo->currentText();
    settings.logRequestHeaders = m_logRequestHeadersCheck->isChecked();

    return settings;
}

void SettingsWidget::applySettings(const BackupSettings &settings)
{
    m_userIdEdit->setText(settings.userId);
    m_passwordEdit->setText(settings.password);
    m_autoFillCheck->setChecked(settings.autoFill);
    m_passwordStoreModeCombo->setCurrentText(settings.passwordStoreMode);

    m_backupRootEdit->setText(settings.backupRoot);
    m_boardCdEdit->setText(settings.boardCd);
    m_includeThreadCommentsCheck->setChecked(settings.includeThreadComments);
    m_saveRawHtmlCheck->setChecked(settings.saveRawHtml);
    m_preserveRevisionsCheck->setChecked(settings.preserveRevisions);
    m_saveSensitiveMetaCheck->setChecked(settings.saveSensitiveMeta);

    m_pageDelayMinSpin->setValue(settings.pageDelayMinSec);
    m_pageDelayMaxSpin->setValue(settings.pageDelayMaxSec);
    m_imageDelayMinSpin->setValue(settings.imageDelayMinSec);
    m_imageDelayMaxSpin->setValue(settings.imageDelayMaxSec);
    m_batchSizeSpin->setValue(settings.batchSize);
    m_batchRestMinSpin->setValue(settings.batchRestMinSec);
    m_batchRestMaxSpin->setValue(settings.batchRestMaxSec);
    m_maxRetrySpin->setValue(settings.maxRetry);
    m_requestTimeoutSpin->setValue(settings.requestTimeoutSec);
    m_maxAssetConcurrencySpin->setValue(settings.maxAssetConcurrency);

    m_autoResumeOnStartCheck->setChecked(settings.autoResumeOnStart);
    m_checkpointIntervalSpin->setValue(settings.checkpointIntervalSec);
    m_progressSnapshotIntervalSpin->setValue(settings.progressSnapshotIntervalSec);
    m_resumeRunningJobsAsCombo->setCurrentText(settings.resumeRunningJobsAs);
    m_retryWaitDefaultSpin->setValue(settings.retryWaitDefaultSec);

    m_profileDirEdit->setText(settings.webEngineProfileDir);
    m_cookieExportPathEdit->setText(settings.cookieExportPath);
    m_authenticatedFetchModeCombo->setCurrentText(settings.authenticatedFetchMode);
    m_logRequestHeadersCheck->setChecked(settings.logRequestHeaders);
}
