#pragma once

#include "filevalidationworker.h"
#include "coherencecheckworker.h"
#include <functional>

struct ValidationBatch
{
    ValidationDataSnapshot snapshot;
    ValidateResult files;
    QVector<CoherenceRowResult> coherence;
    QString error;
    bool completed = false;
};

// Owns a read-only connection on the calling worker thread. No UI or database writes.
class ValidationTask
{
public:
    static ValidationBatch run(const QString &directory,
                               const std::function<void(const QString &)> &progress = {});
};
