// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QString>

QString qaFtbHome();
bool qaPrepareFtb(const QString& root, const char* leaf);
QString qaFtbPath(const char* leaf);
QString qaMakeManualFtbPath();

bool qaFtbRejectsEscape();
