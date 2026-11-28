#ifndef MAPEXPORTER_H
#define MAPEXPORTER_H

#include <QDebug>
#include <QDir>
#include <QJsonObject>
#include <QJsonArray>
#include <QImage>
#include <QMap>

#include "ROM/romengine.h"

class GBARom;
class TilesetExporter;

class MapExporter
{
public:
    MapExporter(QString path);
    ~MapExporter();

    void set_engine(const EngineInfo &engine);

    QJsonArray export_names_FR_LG(GBARom *rom, int offset);
    QJsonArray export_names_RU_SA_EM(GBARom *rom, int offset);

    QJsonArray export_maps(GBARom *rom, int offset);
    QJsonArray export_map_group(GBARom *rom, int current_offset, int next_offset, int global_offset);
    QJsonObject export_map(GBARom *rom, int offset);

    // struct WildPokemonHeader table -> list of {bank, map, land: {rate, mons: [[min,max,species]...]}, ...}
    QJsonArray export_encounters(GBARom *rom, int offset);

    void export_map_person_sprites(GBARom *rom, int sprite_offset, int palette_offset);
    // RPG Maker character sheet (4x4 frames) of one overworld sprite
    QImage person_sprite(GBARom *rom, int sprite_offset, int palette_offset, int index, bool scale = true);
    int count_person_sprites(GBARom *rom, int sprite_offset);


    TilesetExporter *tileset_exporter;
    QString path;
    EngineInfo engine;

private:
    QMap<int,int> person_palettes(GBARom *rom, int palette_offset);
};

#endif // MAPEXPORTER_H
