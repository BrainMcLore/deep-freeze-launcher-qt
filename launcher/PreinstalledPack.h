// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>

namespace DeepFreezePreinstall {

enum class Result { Disabled, Installed, AlreadyHandled, Missing, Rejected };

// No application, network, process or account access. The caller must pass the
// clean portable data root selected for this run and the build-pinned digest.
Result install(const QString& appRoot, const QString& dataRoot, const QByteArray& expectedManifestSha256);

}  // namespace DeepFreezePreinstall
