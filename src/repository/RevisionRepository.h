#pragma once

#include "core/BackupTypes.h"

#include <QString>

class RevisionRepository
{
public:
    RevisionRepository(const QString &connectionName, const QString &backupRoot);

    int nextCommentRevisionNo(const QString &commentSn) const;
    bool saveArticleRevision(const ArticleDetailRecord &detail, int *revisionNo = nullptr, int preferredRevisionNo = 0) const;
    bool saveCommentRevision(const CommentDetailRecord &detail, int *revisionNo = nullptr) const;

private:
    QString articleRevisionDir(const QString &articleSn, int revisionNo) const;
    QString articleJsonPath(const QString &articleSn, int revisionNo) const;
    QString articleHtmlPath(const QString &articleSn, int revisionNo) const;
    QString commentRevisionDir(const QString &commentSn, int revisionNo) const;
    QString commentJsonPath(const QString &commentSn, int revisionNo) const;
    QString commentHtmlPath(const QString &commentSn, int revisionNo) const;

    QString m_connectionName;
    QString m_backupRoot;
};
