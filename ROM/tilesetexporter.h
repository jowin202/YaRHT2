#ifndef TILESETEXPORTER_H
#define TILESETEXPORTER_H

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>

#include <QMap>
#include <QImage>
#include <QPainter>
#include <QColor>
#include <QVector>

#include "ROM/romengine.h"

class GBARom;

/*
 * Exports the tilesets (struct Tileset, include/global.fieldmap.h).
 *
 * A map uses one primary and one secondary tileset. In VRAM the secondary
 * tiles always start at NUM_TILES_IN_PRIMARY (FRLG 640, RSE 512), the
 * secondary metatiles at NUM_METATILES_IN_PRIMARY (FRLG 640, RSE 512) and the
 * secondary palettes at NUM_PALS_IN_PRIMARY (FRLG 7, RSE 6).
 *
 * A metatile consists of 8 tiles: 4 for the bottom layer and 4 for the top
 * layer. The layer type in the metatile attributes decides whether the top
 * layer is drawn above the player.
 */
class TilesetExporter
{
public:
    TilesetExporter(QString path);

    void set_engine(const EngineInfo &engine) { this->engine = engine; }

    void get_tileset(GBARom *rom, int offset);
    // all secondaries of a primary in one image (old mode)
    QJsonObject generate_tilesets(GBARom *rom);
    // one image per primary/secondary combination
    // layered = false: bottom and top layer combined (old behaviour)
    // layered = true: image contains all bottom layers, then all top layers
    //                 (for the RPG Maker layers 1 and 2)
    QJsonObject generate_tilesets_individually(GBARom *rom, bool layered = false);


    QByteArray decompress(GBARom *rom, int offset);
    QJsonArray get_palette(GBARom *rom, int offset, bool compressed = false);
    QImage generate_block_image(GBARom *rom, QJsonObject tileset1, QJsonObject tileset2);

    QImage generate_tileset_image(GBARom *rom, QJsonObject tileset, QImage *block_image);
    QImage get_block_by_num(QImage *block_image, int n);

    // ---- fast rendering of a primary/secondary combination ----
    struct RenderedPair
    {
        int primary = -1;
        int secondary = -1;
        int primary_slots = 0;   //metatile id where the secondary starts
        int slot_count = 0;           //number of metatile slot_count (multiple of 8)
        QVector<quint32> attributes; //per slot
        QVector<bool> top_empty;     //top layer completely transparent
        QImage bottom;   //128 x slot_count/8*16
        QImage top;
        QImage combined;
    };
    RenderedPair render_pair(GBARom *rom, int primary_offset, int secondary_offset);
    // renders a complete map (metatile ids in map_data), used for previews
    QImage render_map(GBARom *rom, int primary_offset, int secondary_offset, int width, int height, const QJsonArray &map_data);

    int metatile_count(const QJsonObject &tileset, bool primary);
    QVector<QRgb> get_palettes(GBARom *rom, const QJsonObject &tileset1, const QJsonObject &tileset2);
    QJsonObject tileset_info(int offset);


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
    EngineInfo engine;

private:
    QByteArray tile_data(GBARom *rom, const QJsonObject &tileset, int max_tiles);
    QMap<QPair<int,int>, RenderedPair> render_cache;
};

#endif // TILESETEXPORTER_H
