// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QDir>
#include <QString>

namespace deep_freeze_qa {
bool runVaultSmoke(const QDir& base, QString& error);
}
