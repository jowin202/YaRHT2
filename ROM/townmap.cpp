#include "townmap.h"

#include "ROM/gbarom.h"
#include "ROM/offsetfinder.h"
#include "ROM/tilesetexporter.h"
#include "ROM/dataexporter.h"

#include <QImage>
#include <algorithm>

namespace {

const int SQUARE = 16;                   //Essentials: 16x16 pixels per town map square
const int TOWN_MAP_WIDTH = 30;           //squares of an Essentials town map image (480x320)
const int TOWN_MAP_HEIGHT = 20;
const quint32 BACKGROUND = 0x285088;     //40, 80, 136
const quint32 TOWN_BORDER = 0xE84030;    //232, 64, 48
const quint32 DUNGEON = 0x986030;        //152, 96, 48
const quint32 DUNGEON_BORDER = 0x382010; //56, 32, 16

bool cell_less_yx(const TownMap::Cell &a, const TownMap::Cell &b)
{
    return a.second != b.second ? a.second < b.second : a.first < b.first;
}

int bit_convert(int v) { return 255*v/31; }

quint32 gba_rgb(int v)
{
    return (quint32)(bit_convert(v & 0x1F) << 16 | bit_convert((v >> 5) & 0x1F) << 8 | bit_convert((v >> 10) & 0x1F));
}

struct Canvas
{
    QVector<quint32> &pix;
    int w, h;
    void set(int x, int y, quint32 c) { if (x >= 0 && x < w && y >= 0 && y < h) pix[y*w + x] = c; }
    void fill(int x, int y, int fw, int fh, quint32 c)
    {
        for (int yy = qMax(0, y); yy < qMin(h, y + fh); yy++)
            for (int xx = qMax(0, x); xx < qMin(w, x + fw); xx++)
                pix[yy*w + xx] = c;
    }
};

}

TownMap::TownMap(GBARom *rom, const RomAnalysis &analysis, const QJsonArray &map_data, const QJsonArray &map_names,
                 int names_offset)
{
    this->rom = rom;
    this->analysis = analysis;
    this->names_offset = names_offset;
    for (int i = 0; i < map_names.count(); i++)
        this->map_names << map_names.at(i).toString();

    int id = 1;
    for (int g = 0; g < map_data.count(); g++)
    {
        QJsonArray group = map_data.at(g).toArray();
        QVector<Map> list;
        for (int i = 0; i < group.count(); i++, id++)
        {
            QJsonObject o = group.at(i).toObject();
            Map m;
            m.id = id;
            m.type = o.value("map_type").toInt();
            m.section = o.value("name_index").toInt();
            m.width = o.value("width").toInt();
            m.height = o.value("height").toInt();
            m.tileset1 = o.value("tileset1_offset").toInt();
            m.tileset2 = o.value("tileset2_offset").toInt();
            m.data = o.value("map_data").toArray();
            QJsonArray warps = o.value("warp_events").toArray();
            for (int w = 0; w < warps.count(); w++)
            {
                QJsonObject e = warps.at(w).toObject();
                m.warps << Warp{e.value("x").toInt(), e.value("y").toInt(), e.value("target_bank").toInt(),
                                e.value("target_map").toInt()};
            }
            QJsonArray conns = o.value("map_connections").toArray();
            for (int c = 0; c < conns.count(); c++)
            {
                QJsonObject e = conns.at(c).toObject();
                m.connections << Connection{e.value("direction").toInt(), e.value("offset").toInt(),
                                            e.value("bank").toInt(), e.value("map").toInt()};
            }
            list << m;
            section_maps[m.section] << Key(g, i);
        }
        maps << list;
    }

    find_layout();
    for (const QList<int> &h : find_heal_locations())
    {
        int g = h.at(0), i = h.at(1), x = h.at(2), y = h.at(3);
        const Map &m = maps.at(g).at(i);
        for (const Warp &w : m.warps)
            if (w.x == x && w.y == y - 1)
            {
                Key key(w.bank, w.map);
                if (valid(key) && !healing_spots.contains(key))
                    healing_spots.insert(key, {m.id, x, y});
                break;
            }
        if (!section_heal.contains(m.section))
            section_heal.insert(m.section, {m.id, x, y});
    }
    place_maps();
    compute_positions();
}

bool TownMap::is_outdoor(const Key &k) const
{
    int t = map(k).type;
    return t == 1 || t == 2 || t == 3 || t == 6; //MAP_TYPE_TOWN, CITY, ROUTE, OCEAN_ROUTE
}

QString TownMap::section_name(int sec) const
{
    int index = sec - names_offset;
    QString name = index >= 0 && index < map_names.count() ? map_names.at(index) : QString();
    return DataExporter::proper_case_name(name.trimmed()).replace(",", " ").simplified();
}

// ---- tables ----

void TownMap::find_layout()
{
    const RomAnalysis &a = analysis;
    QList<int> used = section_maps.keys();
    if (a.map_names < 0 || used.isEmpty()) return;
    OffsetFinder finder;
    if (!a.map_names_fr_format)
    {
        // RSE: struct RegionMapLocation {u8 x, y, width, height; const u8 *name}
        int count = finder.count_region_map_locations(rom, a.map_names);
        QMap<int, QList<int>> rects;
        for (int sec : used)
        {
            int index = sec - names_offset;
            if (index >= 0 && index < count)
            {
                int e = a.map_names + 8*index;
                rects.insert(sec, {rom->read8bit(e), rom->read8bit(e+1), rom->read8bit(e+2), rom->read8bit(e+3)});
            }
        }
        // sections that are not on the map are at 0,0 (INSIDE_OF_TRUCK, SECRET_BASE, ...)
        const QList<int> origin = {0, 0, 1, 1};
        int at_origin = 0;
        for (const QList<int> &r : rects) if (r == origin) at_origin++;
        if (at_origin > 1)
            for (auto it = rects.begin(); it != rects.end();)
                it = it.value() == origin ? rects.erase(it) : it + 1;
        if (rects.isEmpty()) return;
        int w = 0, h = 0;
        for (const QList<int> &r : rects) { w = qMax(w, r.at(0) + r.at(2)); h = qMax(h, r.at(1) + r.at(3)); }
        int region = new_region(w, h);
        for (auto it = rects.begin(); it != rects.end(); ++it)
        {
            const QList<int> &r = it.value();
            QList<Cell> cells;
            for (int cy = r.at(1); cy < r.at(1) + r.at(3); cy++)
                for (int cx = r.at(0); cx < r.at(0) + r.at(2); cx++)
                    cells << Cell(cx, cy);
            bool dungeon = true;
            for (const Key &k : section_maps.value(it.key()))
                if (is_outdoor(k)) dungeon = false;
            add_section(region, it.key(), cells, dungeon);
        }
        return;
    }
    // FRLG: u8 sRegionMapSections_<region>[LAYER_COUNT][MAP_HEIGHT][MAP_WIDTH]
    const int w = 22, h = 15, size = 2*w*h;
    int none = names_offset + finder.count_name_pointers(rom, a.map_names);
    const unsigned char *d = (const unsigned char*)rom->rom_data.constData();
    QList<int> found;
    for (int target : OffsetFinder::pointer_targets(rom))
    {
        if (target + size > rom->size() || (!found.isEmpty() && target < found.last() + size)) continue;
        int cells = 0, nones = 0;
        bool ok = true;
        for (int i = 0; i < size; i++)
        {
            int v = d[target + i];
            if (v == none) nones++;
            else
            {
                if (i < size/2) cells++;
                if (v < names_offset || v > none) ok = false;
            }
        }
        if (nones*2 < size || cells < 5 || !ok) continue;
        found << target;
    }
    for (int target : found)
    {
        int region = new_region(w, h);
        for (int layer = 0; layer < 2; layer++)
        {
            QMap<int, QList<Cell>> cells;
            for (int i = 0; i < w*h; i++)
            {
                int sec = d[target + layer*w*h + i];
                if (sec != none && section_maps.contains(sec))
                    cells[sec] << Cell(i % w, i / w);
            }
            for (auto it = cells.begin(); it != cells.end(); ++it)
                add_section(region, it.key(), it.value(), layer == 1);
        }
    }
}

int TownMap::new_region(int w, int h)
{
    Region r;
    r.w = w;
    r.h = h;
    r.ox = qMax(0, (TOWN_MAP_WIDTH - w) / 2);
    r.oy = qMax(0, (TOWN_MAP_HEIGHT - h) / 2);
    regions << r;
    return regions.count() - 1;
}

void TownMap::add_section(int region, int sec, const QList<Cell> &cells, bool dungeon)
{
    if (sections.contains(sec) || cells.isEmpty()) return;
    sections.insert(sec, Section{region, cells, dungeon});
    bool all_underwater = true;
    for (const Key &k : section_maps.value(sec))
        if (map(k).type != 5) all_underwater = false;
    if (all_underwater)
    {
        underwater.insert(sec);
        return;
    }
    QMap<Cell, QList<int>> &grid = dungeon ? regions[region].dungeon : regions[region].map;
    for (const Cell &c : cells)
        grid[c] << sec;
}

QList<QList<int>> TownMap::find_heal_locations()
{
    // struct HealLocation {s8 group, num; u16 x, y;} (+ 2 bytes padding)
    auto entry = [&](int p, bool *door) -> bool {
        int g = rom->read8bit(p), n = rom->read8bit(p+1), x = rom->read16bit(p+2), y = rom->read16bit(p+4);
        if (rom->read16bit(p+6) != 0 || g >= maps.count() || n >= maps.at(g).count()) return false;
        const Map &m = maps.at(g).at(n);
        if (x >= m.width || y >= m.height) return false;
        *door = false;
        for (const Warp &w : m.warps)
            if (w.x == x && w.y == y - 1) *door = true;
        return true;
    };
    int best = -1, best_doors = 0, best_count = 0;
    for (int target : OffsetFinder::pointer_targets(rom))
        for (int start : {target, target + 8})
        {
            if (start % 4) continue;
            int count = 0, doors = 0;
            bool door;
            while (count < 256 && entry(start + 8*count, &door))
            {
                count++;
                if (door) doors++;
            }
            if (count >= 4 && 2*doors >= count &&
                (doors > best_doors || (doors == best_doors && count > best_count)))
            {
                best = start;
                best_doors = doors;
                best_count = count;
            }
        }
    QList<QList<int>> result;
    for (int i = 0; i < best_count; i++)
    {
        int p = best + 8*i;
        result << QList<int>{rom->read8bit(p), rom->read8bit(p+1), rom->read16bit(p+2), rom->read16bit(p+4)};
    }
    return result;
}

// ---- map positions ----

void TownMap::place_maps()
{
    // outdoor maps -> (component, x, y) in metatiles, arranged by their connections
    int component = 0;
    for (int g = 0; g < maps.count(); g++)
        for (int i = 0; i < maps.at(g).count(); i++)
        {
            Key start(g, i);
            if (placement.contains(start) || !is_outdoor(start)) continue;
            placement.insert(start, Placement{component, 0, 0});
            QList<Key> queue = {start};
            while (!queue.isEmpty())
            {
                Key key = queue.takeFirst();
                Placement p = placement.value(key);
                const Map &m = map(key);
                for (const Connection &c : m.connections)
                {
                    Key t(c.bank, c.map);
                    if (!valid(t) || placement.contains(t) || !is_outdoor(t)) continue;
                    const Map &tm = map(t);
                    int x, y;
                    if (c.direction == 1) { x = p.x + c.offset; y = p.y + m.height; }       //south
                    else if (c.direction == 2) { x = p.x + c.offset; y = p.y - tm.height; } //north
                    else if (c.direction == 3) { x = p.x - tm.width; y = p.y + c.offset; }  //west
                    else if (c.direction == 4) { x = p.x + m.width; y = p.y + c.offset; }   //east
                    else continue;
                    placement.insert(t, Placement{component, x, y});
                    queue << t;
                }
            }
            component++;
        }
}

QList<TownMap::Key> TownMap::section_world(int sec, int box[4]) const
{
    // outdoor maps of a section (in the component of its largest map) and their bounding box
    QList<Key> keys;
    for (const Key &k : section_maps.value(sec))
        if (placement.contains(k)) keys << k;
    if (keys.isEmpty()) return keys;
    Key largest = keys.first();
    for (const Key &k : keys)
    {
        int a = map(k).width*map(k).height, b = map(largest).width*map(largest).height;
        if (a > b || (a == b && map(k).id < map(largest).id)) largest = k;
    }
    int comp = placement.value(largest).component;
    QList<Key> result;
    for (const Key &k : keys)
        if (placement.value(k).component == comp) result << k;
    for (int i = 0; i < result.count(); i++)
    {
        const Key &k = result.at(i);
        Placement p = placement.value(k);
        int x1 = p.x + map(k).width, y1 = p.y + map(k).height;
        if (i == 0) { box[0] = p.x; box[1] = p.y; box[2] = x1; box[3] = y1; }
        box[0] = qMin(box[0], p.x);
        box[1] = qMin(box[1], p.y);
        box[2] = qMax(box[2], x1);
        box[3] = qMax(box[3], y1);
    }
    if (box[2] <= box[0] || box[3] <= box[1]) return QList<Key>();
    return result;
}

void TownMap::cell_box(const QList<Cell> &cells, int box[4])
{
    int x0 = cells.first().first, y0 = cells.first().second, x1 = x0, y1 = y0;
    for (const Cell &c : cells)
    {
        x0 = qMin(x0, c.first);
        y0 = qMin(y0, c.second);
        x1 = qMax(x1, c.first);
        y1 = qMax(y1, c.second);
    }
    box[0] = x0;
    box[1] = y0;
    box[2] = x1 + 1 - x0;
    box[3] = y1 + 1 - y0;
}

void TownMap::compute_positions()
{
    for (auto it = sections.begin(); it != sections.end(); ++it)
    {
        const Section &s = it.value();
        const Region &r = regions.at(s.region);
        int cb[4];
        cell_box(s.cells, cb);
        int cx = cb[0], cy = cb[1], cw = cb[2], ch = cb[3];
        Cell first = *std::min_element(s.cells.begin(), s.cells.end(), cell_less_yx);
        QSet<Cell> cellset(s.cells.begin(), s.cells.end());
        int box[4] = {0, 0, 0, 0};
        QList<Key> keys = s.dungeon ? QList<Key>() : section_world(it.key(), box);
        for (const Key &key : section_maps.value(it.key()))
        {
            Position pos{s.region, r.ox + first.first, r.oy + first.second, 0, QString()};
            if (keys.contains(key))
            {
                const Map &m = map(key);
                Placement p = placement.value(key);
                int bw = box[2] - box[0], bh = box[3] - box[1];
                int x0 = (p.x - box[0])*cw / bw;
                int y0 = (p.y - box[1])*ch / bh;
                int x1 = qMax(x0 + 1, ((p.x + m.width - box[0])*cw + bw - 1) / bw);
                int y1 = qMax(y0 + 1, ((p.y + m.height - box[1])*ch + bh - 1) / bh);
                QString mask;
                for (int y = y0; y < y1; y++)
                    for (int x = x0; x < x1; x++)
                        mask += cellset.contains(Cell(cx + x, cy + y)) ? '1' : '0';
                if (mask.contains('1'))
                {
                    pos.x = r.ox + cx + x0;
                    pos.y = r.oy + cy + y0;
                    if (mask.length() > 1) { pos.width = x1 - x0; pos.mask = mask; }
                }
            }
            positions.insert(key, pos);
        }
    }
}

QMap<QString,QString> TownMap::metadata_lines(int group, int num) const
{
    QMap<QString,QString> result;
    Key key(group, num);
    if (healing_spots.contains(key))
    {
        QList<int> h = healing_spots.value(key);
        result.insert("HealingSpot", QString("%1,%2,%3").arg(h.at(0)).arg(h.at(1)).arg(h.at(2)));
    }
    if (positions.contains(key))
    {
        Position p = positions.value(key);
        result.insert("MapPosition", QString("%1,%2,%3").arg(p.region).arg(p.x).arg(p.y));
        if (p.width > 0)
            result.insert("MapSize", QString("%1,%2").arg(p.width).arg(p.mask));
    }
    return result;
}

// ---- town_map.txt ----

int TownMap::smallest(const QList<int> &list) const
{
    int best = -1;
    for (int s : list)
    {
        if (best < 0) { best = s; continue; }
        int a = sections.value(s).cells.count(), b = sections.value(best).cells.count();
        if (a < b || (a == b && s < best)) best = s;
    }
    return best;
}

QString TownMap::pbs() const
{
    QString out = "# See the documentation on the wiki to learn how to edit this file.\n";
    for (int index = 0; index < regions.count(); index++)
    {
        const Region &r = regions.at(index);
        out += "#-------------------------------\n";
        out += QString("[%1]\n").arg(index);
        out += QString("Name = Region %1\n").arg(index);
        out += QString("Filename = mapRegion%1.png\n").arg(index);
        QList<Cell> cells = r.map.keys();
        for (const Cell &c : r.dungeon.keys())
            if (!r.map.contains(c)) cells << c;
        std::sort(cells.begin(), cells.end(), cell_less_yx);
        for (const Cell &c : cells)
        {
            int outdoor = smallest(r.map.value(c));
            int dungeon = smallest(r.dungeon.value(c));
            int sec = outdoor >= 0 ? outdoor : dungeon;
            QString line = QString("Point = %1,%2,%3").arg(r.ox + c.first).arg(r.oy + c.second).arg(section_name(sec));
            QString poi = outdoor >= 0 && dungeon >= 0 ? section_name(dungeon) : QString();
            if (section_heal.contains(sec))
            {
                QList<int> h = section_heal.value(sec);
                line += QString(",%1,%2,%3,%4").arg(poi).arg(h.at(0)).arg(h.at(1)).arg(h.at(2));
            }
            else if (!poi.isEmpty())
                line += "," + poi;
            out += line + "\n";
        }
    }
    return out;
}

// ---- image ----

void TownMap::render(GBARom *rom, TilesetExporter *te, const QString &path)
{
    // (primary, secondary) -> average color of every metatile, backdrop color
    QMap<QPair<int,int>, QPair<QVector<quint32>, quint32>> colors;
    auto metatile_colors = [&](const Map &m) {
        QPair<int,int> key(m.tileset1, m.tileset2);
        if (!colors.contains(key))
        {
            TilesetExporter::RenderedPair pair = te->render_pair(rom, key.first, key.second);
            quint32 backdrop = gba_rgb(rom->read16bit(te->tileset_info(key.first).value("palette_offset").toInt()));
            QVector<quint32> list;
            const QImage &comb = pair.combined;
            for (int mt = 0; mt < pair.slot_count; mt++)
            {
                int ox = 16*(mt % 8), oy = 16*(mt / 8);
                int r = 0, g = 0, b = 0;
                for (int y = 0; y < 16; y++)
                {
                    const QRgb *line = (const QRgb*)comb.constScanLine(oy + y);
                    for (int x = 0; x < 16; x++)
                    {
                        QRgb p = line[ox + x];
                        quint32 c = qAlpha(p) == 0 ? backdrop : (p & 0xFFFFFF);
                        r += (c >> 16) & 0xFF;
                        g += (c >> 8) & 0xFF;
                        b += c & 0xFF;
                    }
                }
                list << (quint32)(((r + 128) >> 8) << 16 | ((g + 128) >> 8) << 8 | ((b + 128) >> 8));
            }
            colors.insert(key, QPair<QVector<quint32>, quint32>(list, backdrop));
        }
    };

    for (int index = 0; index < regions.count(); index++)
    {
        const Region &reg = regions.at(index);
        int iw = qMax(TOWN_MAP_WIDTH, reg.w)*SQUARE, ih = qMax(TOWN_MAP_HEIGHT, reg.h)*SQUARE;
        QVector<quint32> pix(iw*ih, BACKGROUND);
        Canvas img{pix, iw, ih};
        QList<int> secs;
        for (auto it = sections.begin(); it != sections.end(); ++it)
            if (it.value().region == index && !it.value().dungeon) secs << it.key();
        std::stable_sort(secs.begin(), secs.end(), [&](int a, int b) {
            int na = sections.value(a).cells.count(), nb = sections.value(b).cells.count();
            return na != nb ? na > nb : a < b;
        });
        for (int sec : secs)
        {
            int box[4];
            for (const Key &k : section_world(sec, box))
                metatile_colors(map(k));
            render_section(pix, iw, ih, reg, sec, colors);
        }
        for (int sec : secs)
        {
            bool town = false;
            for (const Key &k : section_maps.value(sec))
                if (map(k).type == 1 || map(k).type == 2) town = true;
            if (!town) continue;
            const QList<Cell> &cells = sections.value(sec).cells;
            QSet<Cell> cellset(cells.begin(), cells.end());
            for (const Cell &c : cells)
            {
                int x = (reg.ox + c.first)*SQUARE, y = (reg.oy + c.second)*SQUARE;
                if (!cellset.contains(Cell(c.first, c.second - 1))) img.fill(x, y, SQUARE, 2, TOWN_BORDER);
                if (!cellset.contains(Cell(c.first, c.second + 1))) img.fill(x, y + SQUARE - 2, SQUARE, 2, TOWN_BORDER);
                if (!cellset.contains(Cell(c.first - 1, c.second))) img.fill(x, y, 2, SQUARE, TOWN_BORDER);
                if (!cellset.contains(Cell(c.first + 1, c.second))) img.fill(x + SQUARE - 2, y, 2, SQUARE, TOWN_BORDER);
            }
        }
        for (auto it = sections.begin(); it != sections.end(); ++it)
        {
            if (it.value().region != index || !it.value().dungeon || underwater.contains(it.key())) continue;
            for (const Cell &c : it.value().cells)
            {
                int x = (reg.ox + c.first)*SQUARE + 4, y = (reg.oy + c.second)*SQUARE + 4;
                img.fill(x, y, 8, 8, DUNGEON_BORDER);
                img.fill(x + 1, y + 1, 6, 6, DUNGEON);
            }
        }
        QImage out(iw, ih, QImage::Format_ARGB32);
        for (int y = 0; y < ih; y++)
        {
            QRgb *line = (QRgb*)out.scanLine(y);
            for (int x = 0; x < iw; x++)
                line[x] = 0xFF000000u | pix.at(y*iw + x);
        }
        out.save(path + QString("mapRegion%1.png").arg(index));
    }
}

void TownMap::render_section(QVector<quint32> &pix, int iw, int ih, const Region &reg, int sec,
                             const QMap<QPair<int,int>, QPair<QVector<quint32>, quint32>> &colors) const
{
    const QList<Cell> &cells = sections.value(sec).cells;
    int box[4];
    QList<Key> keys = section_world(sec, box);
    if (keys.isEmpty()) return;
    // metatile colors of the world box
    int bw = box[2] - box[0], bh = box[3] - box[1];
    QVector<qint64> grid(bw*bh, -1);
    std::sort(keys.begin(), keys.end(), [&](const Key &a, const Key &b) { return map(a).id < map(b).id; });
    for (const Key &key : keys)
    {
        const Map &m = map(key);
        QPair<QVector<quint32>, quint32> c = colors.value(QPair<int,int>(m.tileset1, m.tileset2));
        Placement p = placement.value(key);
        for (int y = 0; y < m.height; y++)
            for (int x = 0; x < m.width; x++)
            {
                int i = y*m.width + x;
                int v = i < m.data.count() ? (m.data.at(i).toInt() & 0x3FF) : 0x3FF;
                grid[(p.y - box[1] + y)*bw + (p.x - box[0] + x)] = v < c.first.count() ? c.first.at(v) : c.second;
            }
    }
    int cb[4];
    cell_box(cells, cb);
    int cx = cb[0], cy = cb[1], dw = cb[2]*SQUARE, dh = cb[3]*SQUARE;
    QSet<Cell> cellset(cells.begin(), cells.end());
    Canvas img{pix, iw, ih};
    for (int py = 0; py < dh; py++)
    {
        int sy0 = py*bh / dh;
        int sy1 = qMax(sy0 + 1, (py + 1)*bh / dh);
        for (int px = 0; px < dw; px++)
        {
            if (!cellset.contains(Cell(cx + px / SQUARE, cy + py / SQUARE))) continue;
            int sx0 = px*bw / dw;
            int sx1 = qMax(sx0 + 1, (px + 1)*bw / dw);
            qint64 r = 0, g = 0, b = 0, n = 0;
            for (int sy = sy0; sy < sy1; sy++)
                for (int sx = sx0; sx < sx1; sx++)
                {
                    qint64 c = grid.at(sy*bw + sx);
                    if (c < 0) continue;
                    r += (c >> 16) & 0xFF;
                    g += (c >> 8) & 0xFF;
                    b += c & 0xFF;
                    n++;
                }
            if (n)
                img.set((reg.ox + cx)*SQUARE + px, (reg.oy + cy)*SQUARE + py,
                        (quint32)(((r + n/2)/n) << 16 | ((g + n/2)/n) << 8 | ((b + n/2)/n)));
        }
    }
}
