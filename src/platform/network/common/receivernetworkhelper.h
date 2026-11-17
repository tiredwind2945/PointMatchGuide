#pragma once
#include <QString>
#include <functional>

namespace ReceiverNetworkHelper {
struct CombinedPrelude {
    std::function<QString()> apply104;
    std::function<QString()> synchronize;
    std::function<bool(const QString &)> advance;
};
// Returns an error or cancellation before any later network stage may run.
QString runCombinedPrelude(bool needs104, bool needsSync, const CombinedPrelude &operations);
}
// Run only in an independent QCoreApplication helper process.
int runReceiverNetworkHelper(const QString &requestPath);
