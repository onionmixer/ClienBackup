#pragma once

#include "core/BackupTypes.h"

#include <QString>

class VerificationService
{
public:
    VerificationService(const QString &connectionName,
                        const QString &boardCd,
                        const QString &dbPath,
                        const QString &manifestPath,
                        const QString &reportPath,
                        const QString &sourceSnapshotHash,
                        bool readOnly);

    BackupVerificationReport verifyLocalBackup(bool applyRepairQueue) const;

private:
    QString m_connectionName;
    QString m_boardCd;
    QString m_dbPath;
    QString m_manifestPath;
    QString m_reportPath;
    QString m_sourceSnapshotHash;
    bool m_readOnly = false;
};
