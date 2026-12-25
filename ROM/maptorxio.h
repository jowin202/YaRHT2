#ifndef MAPTORXIO_H
#define MAPTORXIO_H

#include <QObject>
#include <QDir>
#include <QList>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QJsonDocument>
#include <QVector>
#include <functional>

#include "ROM/romengine.h"
#include "ROM/scriptextractor.h"

class GBARom;
class TownMap;

/*
 * Writes the exported maps as RPG Maker XP / Pokemon Essentials project files.
 *
 * Data/MapXXX.rxdata, Data/MapInfos.rxdata, Data/Tilesets.rxdata,
 * Data/map_connections.dat and the PBS files encounters.txt,
 * map_connections.txt and map_metadata.txt (Essentials v21 format).
 */
class MapToRXIO : public QObject
{
    Q_OBJECT
public:
    explicit MapToRXIO(GBARom *rom, QString path, QJsonArray map_data, QJsonObject tileset_pos_information, QJsonArray map_names, QObject *parent = nullptr);

    void set_engine(const EngineInfo &engine) { this->engine = engine; }
    void set_names_offset(int offset) { this->names_offset = offset; }
    // internal names (Essentials) for the PBS files and scripts
    void set_species_names(const QStringList &names) { this->species_names = names; }
    void set_item_names(const QStringList &names) { this->item_names = names; }
    void set_encounters(const QJsonArray &encounters) { this->encounters = encounters; }
    // song id -> BGM file name, maps with this music play it automatically
    void set_bgm_names(const QMap<int,QString> &names) { this->bgm_names = names; }
    // data for the event script conversion (move names, trainers, audio files)
    void set_move_names(const QStringList &names) { this->context.move_names = names; }
    void set_trainers(const QList<TrainerBattleId> &trainers) { this->context.trainers = trainers; }
    void set_audio_files(const QMap<int,QPair<QString,QString>> &files) { this->context.audio = files; }
    // trainer id -> lose text of the converted trainer battles
    QMap<int,QString> lose_texts() const { return *context.lose_texts; }
    // town map for MapPosition / MapSize / HealingSpot and town_map.txt (optional)
    void set_town_map(const TownMap *town_map) { this->town_map = town_map; }
    // directory for the PBS files (default: <path>/../PBS)
    void set_pbs_path(const QString &path) { this->pbs_path = path; }

    void write_data_to_rxio_files();
    std::function<void(int,int)> progress; //maps written, total

    void write_map(int id, QJsonObject map);
    void write_tilesets();
    void write_pbs_files();

    int transform_map_value(int value, int first_id, int pos);

    // Essentials terrain tag for a metatile behavior
    int terrain_tag(int behavior) const;
    static int map_id_offset() { return 1; } //RPG Maker map ids start at 1

    QString map_name(const QJsonObject &map) const;
    QPair<int,int> map_bank_map(int id) const { return map_num_transformation.key(id); }

private:
    struct TilesetTables
    {
        int slot_count = 0;
        int primary_slots = 0;
        QVector<int> passage_votes; //>0 blocked, <0 free
        QVector<quint32> attributes;
        QVector<bool> top_empty;
    };

    bool is_layered() const { return tileset_pos_information.value("@mode").toString() == "layered"; }
    QString tileset_key(const QJsonObject &map) const;
    void collect_passages();
    bool is_water(int behavior) const;
    bool is_ledge(int behavior) const;
    // map id of the map reached by diving / emerging (CONNECTION_DIVE 5, CONNECTION_EMERGE 6)
    int dive_map(const QJsonObject &map) const;

    GBARom *rom;
    QString path;
    QString pbs_path;
    QJsonArray map_data;
    QJsonObject tileset_pos_information;
    QJsonArray map_names;
    int names_offset = 999999;
    EngineInfo engine;

    QMap< QPair<int,int>, int> map_num_transformation;

    QJsonDocument map_info_file;
    QMap<QString,int> names_already_used;
    QMap<QString,int> tileset_offset_to_id;
    QMap<QString,TilesetTables> tileset_tables;

    QJsonArray map_connections;
    QList< QPair<int,int> > already_connected_maps;

    QStringList species_names;
    QStringList item_names;
    QJsonArray encounters;
    QMap<int,QString> bgm_names;
    ScriptContext context;
    const TownMap *town_map = nullptr;

signals:

};

#endif // MAPTORXIO_H
