// SPDX-License-Identifier: GPL-3.0-only
// Run in a new empty QA directory, not in the stage. Generates a contact sheet and an ICO.
#include "ui/DeepFreezeArt.h"
#include <QGuiApplication>
#include <QBuffer>
#include <QDataStream>
#include <QElapsedTimer>
#include <QPainter>
#include <QFile>
#include <QByteArray>
#include <cstdio>
static unsigned scene(const QString& id){
    unsigned h=2166136261u;
    for(QChar c:id)h=(h^c.unicode())*16777619u;
    h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;
    return h%48;
}
int main(int argc,char** argv){
    QGuiApplication app(argc,argv);
    if(app.platformName()!="offscreen")return 1;
    QImage out(1072,614,QImage::Format_RGB32);out.fill(0x0b111d);QPainter q(&out);
    QElapsedTimer elapsed;elapsed.start();
    for(int j=0;j<6;++j) {
        QString id;
        for(int i=1;i<2000;++i){
            id="fixture"+QString::number(i);
            if(scene(id)==unsigned(j))break;
        }
        auto cover=DeepFreezeArt::cover(id,{344,122},1.5);
        if(cover.devicePixelRatio()!=1.5 || cover.size()!=QSize(516,183)) return 2;
        q.drawPixmap(8+356*(j%3),286+138*(j/3),cover);
        if(!j)q.drawPixmap(8,8,DeepFreezeArt::cover(id,{1056,261},1.));
        if(DeepFreezeArt::cover(id,{344,122},1.5).cacheKey()!=cover.cacheKey())return 3;
    }
    q.drawPixmap(8,563,DeepFreezeArt::logo(46,1.5));
    for (int i=0; i<=int(DeepFreezeArt::Glyph::Instances); ++i) {
        auto g=DeepFreezeArt::glyph(DeepFreezeArt::Glyph(i),QColor("#73e5ec"),2.);
        if(g.isNull())return 17;
        g.paint(&q,QRect(79+39*i,574,20,20));
    }
    q.end();
    if(!out.save("art-check.png"))return 4;
    qint64 time=elapsed.elapsed();
    auto a=DeepFreezeArt::cover("perf",{342,118},1.5);
    elapsed.restart();
    for(int i=0;i<200;++i)if(DeepFreezeArt::cover("perf",{342,118},1.5).cacheKey()!=a.cacheKey())return 5;
    std::printf("new 7 covers: %lld ms; warm 200 paints: %lld us\n",time,elapsed.nsecsElapsed()/1000);
    QFile file("deepfreeze.ico");if(!file.open(QIODevice::WriteOnly))return 6;
    QDataStream ds(&file);ds.setByteOrder(QDataStream::LittleEndian);
    QList<int> sizes{16,20,24,32,40,48,64,96,128,256};ds<<quint16(0)<<quint16(1)<<quint16(sizes.size());
    quint32 pos=6+16*sizes.size();
    QList<QByteArray> frames;
    for(int s:sizes){
        QByteArray data;QBuffer buf(&data);buf.open(QIODevice::WriteOnly);
        if(!DeepFreezeArt::logo(s,1).toImage().save(&buf,"PNG"))return 7;
        frames.push_back(data);
        ds<<quint8(s%256)<<quint8(s%256)<<quint8(0)<<quint8(0)<<quint16(1)<<quint16(32)<<quint32(data.size())<<pos;
        pos+=data.size();
    }
    for(const auto& frame:frames)file.write(frame);file.close();
    return 0;
}
