#pragma once

#include "core/BackupTypes.h"

#include <QString>

class ResponseClassifier
{
public:
    static ResponseClassification classify(const QString &url, int statusCode, const QString &body);

private:
    static QString extractFirst(const QString &html, const QString &pattern);
    static bool hasArticleMarkers(const QString &html);
};
