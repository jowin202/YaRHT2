#ifndef TILESETEXPORTER_H
#define TILESETEXPORTER_H

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>

#include <QMap>
#include <QImage>
#include <QPainter>
#include <QColor>

class GBARom;

class TilesetExporter
{
public:
    TilesetExporter(QString path);

    void get_tileset(GBARom *rom, int offset);
    QJsonObject generate_tilesets(GBARom *rom);
    QJsonObject generate_tilesets_individually(GBARom *rom);


    QByteArray decompress(GBARom *rom, int offset);
    QJsonArray get_palette(GBARom *rom, int offset, bool compressed = false);
    QImage generate_block_image(GBARom *rom, QJsonObject tileset1, QJsonObject tileset2);

    QImage generate_tileset_image(GBARom *rom, QJsonObject tileset, QImage *block_image);
    QImage get_block_by_num(QImage *block_image, int n);


    int bit_convert(int v)
    { return 255*v/31; }
    int get_red(int v)
    { return bit_convert((v >> 0) & 0x1F); }
    int get_green(int v)
    { return bit_convert((v >> 5) & 0x1F); }
    int get_blue(int v)
    { return bit_convert((v >> 10) & 0x1F); }

    QMap<int,QJsonObject> primary_tilesets;
    QMap<int,QJsonObject> secondary_tilesets;
    QMultiMap<int,int> secondaries_to_primary_tileset;

    QString path;
};

#endif // TILESETEXPORTER_H
