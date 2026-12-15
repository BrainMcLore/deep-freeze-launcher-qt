// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDir>
#include <QString>

class Application;

namespace deep_freeze_qa {
bool runPackSeedSmoke(Application& app, const QDir& output, QString& reason);
}
