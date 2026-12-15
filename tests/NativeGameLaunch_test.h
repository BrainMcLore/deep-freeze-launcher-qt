// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QObject>

class NativeGameLaunchTest : public QObject {
    Q_OBJECT

   private slots:
    void onlineHandoffRejectsIncompleteShape();
    void childProtocolBoundariesAndJavaVersion();
    void normalizedProfileLayers_data();
    void normalizedProfileLayers();
    void exactObservedPublicMetadataIsCompatibleWithNativeParser();
};
