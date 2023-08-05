#ifndef MAPEXPORTER_H
#define MAPEXPORTER_H

#include <QDebug>
#include <QDir>
#include <QJsonObject>
#include <QJsonArray>


class GBARom;
class TilesetExporter;

class MapExporter
{
public:
    MapExporter(QString path);
    ~MapExporter();

    QJsonArray export_names_FR_LG(GBARom *rom, int offset);
    QJsonArray export_names_RU_SA_EM(GBARom *rom, int offset);

    QJsonArray export_maps(GBARom *rom, int offset);
    QJsonArray export_map_group(GBARom *rom, int current_offset, int next_offset, int global_offset);
    QJsonObject export_map(GBARom *rom, int offset);


    void export_map_person_sprites(GBARom *rom, int sprite_offset, int palette_offset);





    TilesetExporter *tileset_exporter;
    QString path;
};

#endif // MAPEXPORTER_H
