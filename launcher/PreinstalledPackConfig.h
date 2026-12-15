// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>

namespace DeepFreezePreinstall
{
// Empty unless the package builder pins a reviewed adjacent manifest.
QByteArray manifestSha256();
}
