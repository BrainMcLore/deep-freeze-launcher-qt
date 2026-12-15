// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QString>
#include <memory>

namespace DeepFreezeInstalledLayout
{
enum class State { NotInstalled, Ready, Unsafe };
struct Result {
    State state;
    QString dataDirectory;
    QString setupLockPath;
};
class Lease final
{
public:
    ~Lease();
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;
private:
    explicit Lease(void* handle) : m_handle(handle) {}
    void* m_handle;
    friend std::unique_ptr<Lease> takeRunLease(const Result& layout);
};
// Read-only recognition of the current user's fixed native installer layout.
Result resolve(const QString& executableDirectory);
// Hold a shared read lease for the complete lifetime of an installed app.
std::unique_ptr<Lease> takeRunLease(const Result& layout);
#ifdef DEEP_FREEZE_INSTALLER_TEST
Result resolveForTest(const QString& executableDirectory, const QString& isolatedLocal);
#endif
}
