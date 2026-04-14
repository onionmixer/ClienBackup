#pragma once

#include <QString>

namespace FailureReasonPolicy {

QString normalizeReasonCode(const QString &reasonCode);
QString extractReasonCodeFromPayload(const QString &payloadJson);
bool isCommentRepairableReason(const QString &reasonCode,
                               bool includeExtendedReasons = false);
bool isCommentExcludedFromManualRetry(const QString &reasonCode);
bool isCommentManualRetryAllowed(const QString &reasonCode,
                                 bool includeUnknownReason = false);

} // namespace FailureReasonPolicy

