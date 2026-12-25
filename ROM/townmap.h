#ifndef TOWNMAP_H
#define TOWNMAP_H

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QPair>
#include <QSet>
#include <QString>
#include <QVector>

#include "ROM/romanalysis.h"

class GBARom;
class TilesetExporter;

/*
 * Town map of the ROM -> PBS/town_map.txt, Graphics/UI/Town Map/mapRegionN.png
 * and MapPosition / MapSize / HealingSpot in map_metadata.txt.
 *
 * Ruby/Sapphire/Emerald: gRegionMapEntries (the map name table) contain the
 * rectangle of every map section on the 28x15 region map.
 * FireRed/LeafGreen: sRegionMapSections_<region>[2][15][22] (layer 0 map,
 * layer 1 dungeons) are found as byte arrays that contain only map section ids
 * and MAPSEC_NONE (= first id after the map names).
 * The heal locations (struct HealLocation {s8 group, num; u16 x, y} with 2
 * bytes padding) are the longest table of valid map positions of which most
 * are in front of a door (warp at x, y-1).
 * The image is drawn from the maps: every square shows the average colors of
 * the maps of its section, the maps are arranged by their connections.
 */
class TownMap
{
public:
    typedef QPair<int,int> Key;   //group, number
    typedef QPair<int,int> Cell;  //x, y

    TownMap(GBARom *rom, const RomAnalysis &analysis, const QJsonArray &map_data, const QJsonArray &map_names,
            int names_offset);

    struct Region
    {
        int w = 0, h = 0, ox = 0, oy = 0;
        QMap<Cell, QList<int>> map;      //outdoor sections per cell
        QMap<Cell, QList<int>> dungeon;  //dungeon sections per cell
    };
    QList<Region> regions;

    // "HealingSpot", "MapPosition", "MapSize" -> value for map_metadata.txt
    QMap<QString,QString> metadata_lines(int group, int num) const;
    // content of town_map.txt
    QString pbs() const;
    // writes path + mapRegionN.png
    void render(GBARom *rom, TilesetExporter *te, const QString &path);

private:
    struct Warp { int x, y, bank, map; };
    struct Connection { int direction, offset, bank, map; };
    struct Map
    {
        int type = 0, section = 0, width = 0, height = 0, tileset1 = 0, tileset2 = 0, id = 0;
        QList<Warp> warps;
        QList<Connection> connections;
        QJsonArray data;
    };
    struct Section { int region = 0; QList<Cell> cells; bool dungeon = false; };
    struct Position { int region = 0, x = 0, y = 0, width = 0; QString mask; };
    struct Placement { int component = 0, x = 0, y = 0; };

    const Map &map(const Key &k) const { return maps.at(k.first).at(k.second); }
    bool valid(const Key &k) const
    { return k.first >= 0 && k.first < maps.count() && k.second >= 0 && k.second < maps.at(k.first).count(); }
    bool is_outdoor(const Key &k) const;
    QString section_name(int sec) const;
    void find_layout();
    int new_region(int w, int h);
    void add_section(int region, int sec, const QList<Cell> &cells, bool dungeon);
    QList<QList<int>> find_heal_locations(); //group, num, x, y
    void place_maps();
    QList<Key> section_world(int sec, int box[4]) const;
    static void cell_box(const QList<Cell> &cells, int box[4]); //x, y, w, h
    void compute_positions();
    int smallest(const QList<int> &sections) const;
    void render_section(QVector<quint32> &img, int iw, int ih, const Region &reg, int sec,
                        const QMap<QPair<int,int>, QPair<QVector<quint32>, quint32>> &colors) const;

    GBARom *rom;
    RomAnalysis analysis;
    QVector<QVector<Map>> maps;
    QStringList map_names;
    int names_offset;
    QMap<int, QList<Key>> section_maps;
    QMap<int, Section> sections;
    QSet<int> underwater;              //sections with only underwater maps (MapPosition only)
    QMap<Key, QList<int>> healing_spots; //Pokemon Center -> map id, x, y in front of its door
    QMap<int, QList<int>> section_heal;  //section -> map id, x, y
    QMap<Key, Placement> placement;
    QMap<Key, Position> positions;
};

#endif // TOWNMAP_H
