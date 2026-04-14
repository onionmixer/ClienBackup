#pragma once

#include "core/BackupTypes.h"

#include <QString>

#include <optional>

enum class RecordKeyKind {
    Unknown,
    Article,
    Comment,
    Source
};

struct RecordKeyParts {
    RecordKeyKind kind = RecordKeyKind::Unknown;
    QString articleSn;
    QString commentSn;
    QString sourceUrl;
    int revisionNo = 0;
    bool hasRevision = false;

    bool isValid() const;
    QString baseKey() const;
};

class RecordKey
{
public:
    static QString article(const QString &articleSn);
    static QString comment(const QString &articleSn, const QString &commentSn);
    static QString source(const QString &sourceUrl);
    static QString unknown(const QString &hint);
    static QString fromSeedRow(const SeedRowRecord &row);

    static QString withRevision(const QString &baseKey, int revisionNo);
    static QString articleRevision(const QString &articleSn, int revisionNo);
    static QString commentRevision(const QString &articleSn, const QString &commentSn, int revisionNo);

    static RecordKeyParts parse(const QString &key);
    static RecordKeyKind kind(const QString &key);
};
