#include "offsetfinder.h"

#include "ROM/gbarom.h"

#include <QVector>
#include <functional>
#include <algorithm>

namespace {

// matches a byte pattern, -1 entries in the pattern are wildcards
bool match(GBARom *rom, int pos, const QList<int> &pattern)
{
    if (pos < 0 || pos + pattern.count() > rom->rom_data.length()) return false;
    const char *d = rom->rom_data.constData() + pos;
    for (int i = 0; i < pattern.count(); i++)
        if (pattern.at(i) >= 0 && (0xFF & d[i]) != pattern.at(i))
            return false;
    return true;
}

// calls func for every position where the pattern matches
void for_each_match(GBARom *rom, const QList<int> &pattern, int step, std::function<bool(int)> func)
{
    int len = rom->rom_data.length() - pattern.count();
    int first = pattern.first();
    const char *d = rom->rom_data.constData();
    for (int i = 0; i < len; i += step)
    {
        if ((0xFF & d[i]) != first) continue;
        if (match(rom, i, pattern))
            if (!func(i)) return; //stop if func returns false
    }
}

// calls func(pos, target) for every aligned ROM pointer in the ROM
void for_each_pointer(GBARom *rom, std::function<void(int,int)> func)
{
    int len = rom->rom_data.length() - 4;
    const unsigned char *d = (const unsigned char*)rom->rom_data.constData();
    for (int i = 0; i < len; i += 4)
    {
        if (d[i+3] != 0x08 && d[i+3] != 0x09) continue;
        int target = rom->read_offset(i);
        if (target >= 0)
            func(i, target);
    }
}

bool is_name_char(int c)
{
    return GBARom::isPrintableChar(c);
}

// checks a fixed size, 0xFF terminated name field
bool is_fixed_name(GBARom *rom, int pos, int field_len)
{
    int c = rom->read8bit(pos);
    if (c == 0xFF || c == 0x00) return false; //no empty names, no leading space
    for (int i = 1; i < field_len; i++)
    {
        c = rom->read8bit(pos+i);
        if (c == 0xFF) return true;
        if (!is_name_char(c)) return false;
    }
    return false;
}

}

OffsetFinder::OffsetFinder()
{

}

// =====================================================================
// structure validation (layouts from include/global.fieldmap.h)
// =====================================================================

bool OffsetFinder::validate_tileset(GBARom *rom, int offset)
{
    if (offset < 0 || offset + 0x18 > rom->size()) return false;
    if (rom->read8bit(offset) > 1 || rom->read8bit(offset+1) > 1) return false; //isCompressed, isSecondary
    if (rom->read_offset(offset+4) < 0) return false;  //tiles
    if (rom->read_offset(offset+8) < 0) return false;  //palettes
    if (rom->read_offset(offset+12) < 0) return false; //metatiles
    for (int f = 0x10; f <= 0x14; f += 4) //callback / attributes
        if (!rom->is_null(offset+f) && !rom->is_rom_pointer((quint32)rom->read32bit(offset+f)))
            return false;
    return true;
}

bool OffsetFinder::validate_layout(GBARom *rom, int offset)
{
    if (offset < 0 || offset + 0x18 > rom->size()) return false;
    int width = rom->read32bit(offset);
    int height = rom->read32bit(offset+4);
    if (width <= 0 || height <= 0 || width > 0x400 || height > 0x400) return false;
    if (rom->read_offset(offset+8) < 0) return false;  //border
    if (rom->read_offset(offset+12) < 0) return false; //map
    if (!validate_tileset(rom, rom->read_offset(offset+16))) return false;
    int tileset2 = rom->read_offset(offset+20);
    if (!rom->is_null(offset+20) && !validate_tileset(rom, tileset2)) return false;
    return true;
}

bool OffsetFinder::validate_map_header(GBARom *rom, int offset)
{
    if (offset < 0 || offset + 0x1C > rom->size()) return false;
    if (!validate_layout(rom, rom->read_offset(offset))) return false;
    if (rom->read_offset(offset+4) < 0 && !rom->is_null(offset+4)) return false; //events (NULL in some hacks)
    if (rom->read_offset(offset+8) < 0 && !rom->is_null(offset+8)) return false;   //map scripts
    if (rom->read_offset(offset+12) < 0 && !rom->is_null(offset+12)) return false; //connections
    return true;
}

int OffsetFinder::count_map_groups(GBARom *rom, int offset, int *num_maps)
{
    int groups = 0;
    int maps = 0;
    if (offset < 0) return 0;
    while (groups < 256)
    {
        int group = rom->read_offset(offset + 4*groups);
        if (group < 0 || !validate_map_header(rom, rom->read_offset(group)))
            break;
        int next_group = rom->read_offset(offset + 4*(groups+1));
        int m = 0;
        while (m < 256 && group + 4*m != offset && group + 4*m != next_group
               && validate_map_header(rom, rom->read_offset(group + 4*m)))
            m++;
        maps += m;
        groups++;
    }
    if (num_maps) *num_maps = maps;
    return groups;
}

// =====================================================================
// map headers
// =====================================================================

int OffsetFinder::find_map_header_offset(GBARom *rom)
{
    // Overworld_GetMapHeaderByGroupAndId: ldr r0,[r1]; bx lr; .pool gMapGroups
    int best = -1;
    int best_maps = 0;
    for_each_match(rom, {0x08, 0x68, 0x70, 0x47}, 2, [&](int i) {
        int offset = rom->read_offset(i+4);
        if (offset < 0) return true;
        int maps = 0;
        int groups = this->count_map_groups(rom, offset, &maps);
        if (groups > 0 && maps > best_maps)
        {
            best = offset;
            best_maps = maps;
        }
        return true;
    });
    if (best >= 0)
        return best;

    return find_map_header_offset_structural(rom);
}

int OffsetFinder::find_map_header_offset_structural(GBARom *rom)
{
    // gMapGroups: array of pointers to arrays of pointers to MapHeaders
    QHash<int,bool> header_cache;
    auto is_header = [&](int off) {
        if (off < 0) return false;
        auto it = header_cache.find(off);
        if (it != header_cache.end()) return it.value();
        bool v = this->validate_map_header(rom, off);
        header_cache.insert(off, v);
        return v;
    };

    int best = -1, best_maps = 0;
    QSet<int> checked;
    for_each_pointer(rom, [&](int pos, int target) {
        // target must be a group (array of header pointers)
        if (!is_header(rom->read_offset(target))) return;
        // pos+4 should also point to a group (at least 2 groups)
        int next = rom->read_offset(pos+4);
        if (next < 0 || !is_header(rom->read_offset(next))) return;
        // only start of table: previous entry is no group
        int prev = rom->read_offset(pos-4);
        if (prev >= 0 && is_header(rom->read_offset(prev))) return;
        if (checked.contains(pos)) return;
        checked.insert(pos);
        int maps = 0;
        int groups = this->count_map_groups(rom, pos, &maps);
        if (groups >= 2 && maps > best_maps)
        {
            best = pos;
            best_maps = maps;
        }
    });
    return best;
}

// =====================================================================
// engine detection
// =====================================================================

EngineInfo OffsetFinder::detect_engine(GBARom *rom, int map_groups_offset)
{
    int votes_fr = 0;
    int votes_rse = 0;

    auto is_code_or_null = [&](int pos) {
        quint32 v = (quint32)rom->read32bit(pos);
        return v == 0 || (rom->is_rom_pointer(v) && (v & 1));
    };
    auto is_data = [&](int pos) {
        quint32 v = (quint32)rom->read32bit(pos);
        return rom->is_rom_pointer(v) && !(v & 1);
    };

    QSet<int> tilesets;
    int groups = count_map_groups(rom, map_groups_offset);
    for (int g = 0; g < groups && tilesets.count() < 200; g++)
    {
        int group = rom->read_offset(map_groups_offset + 4*g);
        for (int m = 0; m < 256; m++)
        {
            int header = rom->read_offset(group + 4*m);
            if (!validate_map_header(rom, header)) break;
            int layout = rom->read_offset(header);
            tilesets.insert(rom->read_offset(layout+16));
            tilesets.insert(rom->read_offset(layout+20));
        }
    }
    foreach (int t, tilesets)
    {
        if (t < 0) continue;
        bool fr = is_code_or_null(t+0x10) && is_data(t+0x14);
        bool rse = is_data(t+0x10) && is_code_or_null(t+0x14);
        if (fr && !rse) votes_fr++;
        if (rse && !fr) votes_rse++;
    }

    QString code = rom->game_code();
    GameEngine engine = GameEngine::Unknown;
    if (votes_fr > votes_rse) engine = GameEngine::FRLG;
    else if (votes_rse > votes_fr) engine = GameEngine::RSE;
    else if (code.startsWith("BPR") || code.startsWith("BPG")) engine = GameEngine::FRLG;
    else if (code.startsWith("AXV") || code.startsWith("AXP") || code.startsWith("BPE")) engine = GameEngine::RSE;

    // R/S vs E only matters for script commands >= 0xD3, which do not exist
    // in R/S. So Emerald is the default for every RSE ROM that is not R/S.
    bool emerald = !(code.startsWith("AXV") || code.startsWith("AXP"));

    EngineInfo info = EngineInfo::create(engine, emerald);
    info.game_code = code;
    info.game_title = rom->game_title();
    return info;
}

// =====================================================================
// map names
// =====================================================================

int OffsetFinder::find_map_name_offset_FR_LG(GBARom *rom)
{
    int result = -1;
    for_each_match(rom, {0x44, 0x40, 0x46, 0x42}, 1, [&](int i) {
        if (rom->read8bit(i+11) == 0x08 || rom->read8bit(i+11) == 0x09)
        {
            result = i+8;
            return false;
        }
        return true;
    });
    return result;
}

int OffsetFinder::find_map_name_offset_EM(GBARom *rom)
{
    int result = -1;
    for_each_match(rom, {0x01, 0x1C, 0x0A, 0xE0, -1, -1, -1, -1, 0x00, 0x2C, 0x00, 0xD1}, 1, [&](int i) {
        int offset = rom->read_offset(i+4);
        if (offset >= 0)
        {
            result = offset;
            return false;
        }
        return true;
    });
    return result;
}

int OffsetFinder::find_map_name_offset_RU_SA(GBARom *rom)
{
    int result = -1;
    for_each_match(rom, {0x69, 0xFD, 0x08, 0xE0, -1, -1, -1, -1, 0x00, 0x2A, 0x00, 0xD1}, 1, [&](int i) {
        int offset = rom->read_offset(i+4);
        if (offset >= 0)
        {
            result = offset;
            return false;
        }
        return true;
    });
    return result;
}

int OffsetFinder::count_name_pointers(GBARom *rom, int offset, int max)
{
    int n = 0;
    while (n < max)
    {
        int text = rom->read_offset(offset + 4*n);
        if (text < 0 || !rom->isText(text, 1, 30, true)) break;
        n++;
    }
    return n;
}

int OffsetFinder::count_region_map_locations(GBARom *rom, int offset, int max)
{
    // struct RegionMapLocation { u8 x, y, width, height; const u8 *name; }
    int n = 0;
    while (n < max)
    {
        int e = offset + 8*n;
        int x = rom->read8bit(e), y = rom->read8bit(e+1), w = rom->read8bit(e+2), h = rom->read8bit(e+3);
        if (x > 40 || y > 40 || w == 0 || h == 0 || w > 40 || h > 40) break;
        int text = rom->read_offset(e+4);
        if (text < 0 || !rom->isText(text, 0, 30, true) /*sections without name are empty*/) break;
        n++;
    }
    return n;
}

int OffsetFinder::find_map_name_offset(GBARom *rom, int map_groups_offset, bool *fr_format)
{
    // number of names needed = range of the region map section ids of the maps
    int min_sec = 255, max_sec = 0;
    int groups = count_map_groups(rom, map_groups_offset);
    for (int g = 0; g < groups; g++)
    {
        int group = rom->read_offset(map_groups_offset + 4*g);
        for (int m = 0; m < 256; m++)
        {
            int header = rom->read_offset(group + 4*m);
            if (!validate_map_header(rom, header)) break;
            int sec = rom->read8bit(header + 0x14);
            min_sec = qMin(min_sec, sec);
            max_sec = qMax(max_sec, sec);
        }
    }
    if (min_sec > max_sec) { min_sec = 0; max_sec = 0; }

    EngineInfo engine = detect_engine(rom, map_groups_offset);
    bool fr = engine.engine != GameEngine::RSE;
    if (fr_format) *fr_format = fr;
    int needed_fr = qMax(1, (max_sec - min_sec + 1) * 3 / 4);
    int needed_rse = qMax(1, (max_sec + 1) * 3 / 4); //RSE names start at section 0

    // 1. code patterns
    QList<int> candidates;
    if (fr)
        candidates << find_map_name_offset_FR_LG(rom) << find_map_name_offset_EM(rom) << find_map_name_offset_RU_SA(rom);
    else
        candidates << find_map_name_offset_EM(rom) << find_map_name_offset_RU_SA(rom) << find_map_name_offset_FR_LG(rom);
    foreach (int c, candidates)
    {
        if (c < 0) continue;
        if (count_name_pointers(rom, c) >= needed_fr && count_name_pointers(rom, c) > 1)
        {
            if (fr_format) *fr_format = true;
            return c;
        }
        if (count_region_map_locations(rom, c) >= needed_rse)
        {
            if (fr_format) *fr_format = false;
            return c;
        }
        //the RS/E pattern points directly to the name pointer (+4)
        if (count_region_map_locations(rom, c-4) >= needed_rse)
        {
            if (fr_format) *fr_format = false;
            return c-4;
        }
    }

    // 2. structural scan
    int best = -1;
    int best_diff = 1 << 30;
    bool best_fr = fr;
    for_each_pointer(rom, [&](int pos, int) {
        if (fr)
        {
            if (count_name_pointers(rom, pos-4, 1) == 1) return; //not start of table
            int n = count_name_pointers(rom, pos, max_sec - min_sec + 200);
            if (n >= needed_fr)
            {
                int diff = qAbs(n - (max_sec - min_sec + 1));
                if (diff < best_diff) { best = pos; best_diff = diff; best_fr = true; }
            }
        }
        else
        {
            int start = pos - 4;
            if (count_region_map_locations(rom, start-8, 1) == 1) return;
            int n = count_region_map_locations(rom, start, max_sec + 200);
            if (n >= needed_rse)
            {
                int diff = qAbs(n - (max_sec + 1));
                if (diff < best_diff) { best = start; best_diff = diff; best_fr = false; }
            }
        }
    });
    if (fr_format) *fr_format = best_fr;
    return best;
}

// =====================================================================
// overworld sprites (struct ObjectEventGraphicsInfo)
// =====================================================================

bool OffsetFinder::validate_event_graphics_info(GBARom *rom, int offset)
{
    if (offset < 0 || offset + 0x24 > rom->size()) return false;
    // the size field is not reliable (e.g. 0x200 for the 16x32 player), the
    // size of the first frame image is
    int width = rom->read16bit(offset+8);
    int height = rom->read16bit(offset+10);
    if (width <= 0 || height <= 0 || width > 128 || height > 128) return false;
    if ((width % 8) != 0 || (height % 8) != 0) return false;
    if (rom->read_offset(offset+0x10) < 0) return false; //oam
    int images = rom->read_offset(offset+0x1C);
    if (images < 0) return false;
    if (rom->read_offset(images) < 0) return false;
    // SpriteFrameImage.size: normally width*height/2, some objects use smaller frames
    int size = rom->read16bit(images+4);
    if (size <= 0 || size > width*height/2 || (size % 32) != 0) return false;
    return true;
}

int OffsetFinder::count_event_graphics(GBARom *rom, int table_offset)
{
    int n = 0;
    if (table_offset < 0) return 0;
    while (n < 4096 && validate_event_graphics_info(rom, rom->read_offset(table_offset + 4*n)))
        n++;
    return n;
}

int OffsetFinder::find_event_pic_offset(GBARom *rom)
{
    // structural: longest array of pointers to valid ObjectEventGraphicsInfos
    QHash<int,bool> cache;
    int len = rom->size()/4;
    QVector<quint8> valid(len, 0);
    for_each_pointer(rom, [&](int pos, int target) {
        auto it = cache.find(target);
        bool v;
        if (it == cache.end()) { v = validate_event_graphics_info(rom, target); cache.insert(target, v); }
        else v = it.value();
        valid[pos/4] = v;
    });
    int best = -1, best_len = 0, run = 0;
    for (int i = len-1; i >= 0; i--)
    {
        run = valid[i] ? run + 1 : 0;
        if (run >= best_len && run > 0) { best_len = run; best = 4*i; }
    }
    return best_len >= 20 ? best : -1;
}

int OffsetFinder::count_sprite_palettes(GBARom *rom, int offset, const QSet<int> &tags, int *covered)
{
    // struct SpritePalette { const u16 *data; u16 tag; u16 padding; }
    int n = 0;
    QSet<int> found;
    while (n < 1024)
    {
        int e = offset + 8*n;
        if (rom->read_offset(e) < 0 || rom->read16bit(e+6) != 0) break;
        int tag = rom->read16bit(e+4);
        if (tags.contains(tag)) found.insert(tag);
        n++;
    }
    if (covered) *covered = found.count();
    return n;
}

int OffsetFinder::find_event_palettes_offset(GBARom *rom)
{
    int result = -1;
    for_each_match(rom, {0x40, 0x18, 0x00, 0xF0, 0x21, 0xF8, 0x01, 0xBC, 0x00, 0x47, 0x00, 0x00}, 1, [&](int i) {
        int offset = rom->read_offset(i+16);
        if (offset >= 0)
        {
            result = offset;
            return false;
        }
        return true;
    });
    return result;
}

int OffsetFinder::find_event_palettes_offset(GBARom *rom, int event_pic_offset)
{
    // palette tags used by the overworld sprites
    QSet<int> tags;
    int count = count_event_graphics(rom, event_pic_offset);
    for (int i = 0; i < count; i++)
        tags.insert(rom->read16bit(rom->read_offset(event_pic_offset + 4*i) + 2));
    int needed = qMax(1, tags.count()/2);

    int candidate = find_event_palettes_offset(rom);
    int covered = 0;
    if (candidate >= 0)
    {
        count_sprite_palettes(rom, candidate, tags, &covered);
        if (covered >= needed || tags.isEmpty())
            return candidate;
    }

    int best = -1, best_cov = 0;
    for_each_pointer(rom, [&](int pos, int) {
        if (rom->read16bit(pos+6) != 0 || !tags.contains(rom->read16bit(pos+4))) return;
        //start of table?
        if (rom->read_offset(pos-8) >= 0 && rom->read16bit(pos-2) == 0 && tags.contains(rom->read16bit(pos-4))) return;
        int cov = 0;
        count_sprite_palettes(rom, pos, tags, &cov);
        if (cov > best_cov) { best = pos; best_cov = cov; }
    });
    return best_cov >= needed ? best : candidate;
}

// =====================================================================
// wild encounters (struct WildPokemonHeader)
// =====================================================================

bool OffsetFinder::validate_wild_header(GBARom *rom, int offset, bool allow_empty)
{
    int valid_infos = 0;
    for (int i = 0; i < 4; i++)
    {
        int p = offset + 4 + 4*i;
        if (rom->is_null(p)) continue;
        int info = rom->read_offset(p);
        if (info < 0) return false;
        // struct WildPokemonInfo { u8 encounterRate; const struct WildPokemon *wildPokemon; }
        int mons = rom->read_offset(info+4);
        if (mons < 0) return false;
        int min = rom->read8bit(mons), max = rom->read8bit(mons+1), species = rom->read16bit(mons+2);
        if (min == 0 || max < min || max > 100 || species > 0x1000) return false; //species 0 in unused tables (rate 0)
        valid_infos++;
    }
    return valid_infos > 0 || allow_empty;
}

int OffsetFinder::count_wild_headers(GBARom *rom, int offset)
{
    int n = 0;
    if (offset < 0) return 0;
    while (n < 4096 && rom->read8bit(offset + 20*n) != 0xFF && validate_wild_header(rom, offset + 20*n, true))
        n++;
    return n;
}

int OffsetFinder::find_map_encounter_offset_FR_LG(GBARom *rom)
{
    int result = -1;
    for_each_match(rom, {0x14, 0xD0, 0x20, 0x1C, 0x13, 0xE0, 0x00, 0x00}, 1, [&](int i) {
        int offset = rom->read_offset(i+8);
        if (offset >= 0) { result = offset; return false; }
        return true;
    });
    return result;
}

int OffsetFinder::find_map_encounter_offset_EM(GBARom *rom)
{
    int result = -1;
    for_each_match(rom, {0x00, 0x04, 0x04, 0x0C, 0x20, 0x1C, 0x12, 0xE0}, 1, [&](int i) {
        int offset = rom->read_offset(i+8);
        if (offset >= 0) { result = offset; return false; }
        return true;
    });
    return result;
}

int OffsetFinder::find_map_encounter_offset_RU_SA(GBARom *rom)
{
    int result = -1;
    for_each_match(rom, {0x81, 0x42, 0x05, 0xD1, 0x18, 0x1C, 0x0E, 0xE0}, 1, [&](int i) {
        int offset = rom->read_offset(i+8);
        if (offset >= 0) { result = offset; return false; }
        return true;
    });
    return result;
}

int OffsetFinder::find_map_encounter_offset(GBARom *rom, int map_groups_offset)
{
    Q_UNUSED(map_groups_offset);
    QList<int> candidates = { find_map_encounter_offset_FR_LG(rom), find_map_encounter_offset_EM(rom), find_map_encounter_offset_RU_SA(rom) };
    foreach (int c, candidates)
        if (c >= 0 && count_wild_headers(rom, c) >= 5)
            return c;

    int best = -1, best_n = 0;
    QSet<int> checked;
    for (int pos = 0; pos + 20 < rom->size(); pos += 4)
    {
        //quick check: pointer or NULL at +4..+16, at least one pointer
        bool ok = true; int ptrs = 0;
        for (int i = 0; i < 4 && ok; i++)
        {
            int p = pos + 4 + 4*i;
            if (rom->is_null(p)) continue;
            if (rom->read_offset(p) < 0) ok = false; else ptrs++;
        }
        if (!ok || ptrs == 0) continue;
        if (!validate_wild_header(rom, pos)) continue;
        if (pos >= 20 && validate_wild_header(rom, pos-20)) continue; //not start
        int n = count_wild_headers(rom, pos);
        if (n > best_n) { best = pos; best_n = n; }
        pos += 20*qMax(0,n-1);
    }
    return best_n >= 5 ? best : -1;
}

// =====================================================================
// pokemon (GameFreak ROM header)
// =====================================================================

// The GameFreak ROM header (src/rom_header_gf.c) directly follows the
// cartridge header at 0x100 in FRLG, RS and E. It is part of the format (used
// by the GameCube games), so it is a reliable anchor. Every entry is validated
// and if the header is broken the tables are searched structurally.

int OffsetFinder::gf_header_table(GBARom *rom, int field)
{
    return rom->read_offset(0x100 + field);
}

QVector<int> OffsetFinder::pointer_targets(GBARom *rom)
{
    QVector<int> targets;
    for_each_pointer(rom, [&](int, int target) { targets << target; });
    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    return targets;
}

QList<int> OffsetFinder::find_longest_tables(GBARom *rom, std::function<int(int)> counter, int min_len, int count)
{
    // returns the start offsets of the <count> longest tables (ordered by offset)
    QList<QPair<int,int>> found; //len, offset
    for_each_pointer(rom, [&](int pos, int) {
        if (counter(pos-8) > 0) return; //not the start of a table
        int n = counter(pos);
        if (n >= min_len) found << QPair<int,int>(n, pos);
    });
    std::sort(found.begin(), found.end(), [](const QPair<int,int> &a, const QPair<int,int> &b) { return a.first > b.first; });
    QList<int> result;
    for (int i = 0; i < found.count() && result.count() < count; i++)
        result << found.at(i).second;
    std::sort(result.begin(), result.end());
    return result;
}

int OffsetFinder::find_pokemon_name_offset(GBARom *rom)
{
    int offset = gf_header_table(rom, 0x44);
    if (count_fixed_names(rom, offset, 11) >= 100)
        return offset;

    // longest u8[][11] table (gSpeciesNames)
    int len = rom->size();
    QVector<quint16> run(len + 11, 0);
    for (int p = len - 11; p >= 0; p--)
        if (is_fixed_name(rom, p, 11))
            run[p] = (quint16)qMin(60000, 1 + run[p+11]);
    int best = -1, best_n = 0;
    for (int p = 0; p < len - 11; p++)
        if (run[p] > best_n) { best_n = run[p]; best = p; }
    return best_n >= 100 ? best : offset;
}

int OffsetFinder::find_front_sprite_offset(GBARom *rom)
{
    int offset = gf_header_table(rom, 0x28);
    if (count_compressed_sheets(rom, offset, 0x800) >= 100)
        return offset;
    QList<int> t = find_longest_tables(rom, [&](int p) { return count_compressed_sheets(rom, p, 0x800); }, 200, 2);
    return t.isEmpty() ? offset : t.first();
}

int OffsetFinder::find_back_sprite_offset(GBARom *rom)
{
    int offset = gf_header_table(rom, 0x2C);
    if (count_compressed_sheets(rom, offset, 0x800) >= 100)
        return offset;
    QList<int> t = find_longest_tables(rom, [&](int p) { return count_compressed_sheets(rom, p, 0x800); }, 200, 2);
    return t.count() < 2 ? offset : t.last();
}

int OffsetFinder::find_pokemon_palette_offset(GBARom *rom)
{
    int offset = gf_header_table(rom, 0x30);
    if (count_compressed_palettes(rom, offset) >= 100)
        return offset;
    QList<int> t = find_longest_tables(rom, [&](int p) { return count_compressed_palettes(rom, p); }, 200, 2);
    return t.isEmpty() ? offset : t.first();
}

int OffsetFinder::find_pokemon_shiny_palette_offset(GBARom *rom)
{
    int offset = gf_header_table(rom, 0x34);
    if (count_compressed_palettes(rom, offset) >= 100)
        return offset;
    QList<int> t = find_longest_tables(rom, [&](int p) { return count_compressed_palettes(rom, p); }, 200, 2);
    return t.count() < 2 ? offset : t.last();
}

int OffsetFinder::find_pokemon_icon_offset(GBARom *rom)
{
    return gf_header_table(rom, 0x38);
}

int OffsetFinder::find_pokemon_icon_palette_index_offset(GBARom *rom)
{
    return gf_header_table(rom, 0x3C);
}

int OffsetFinder::find_pokemon_icon_palette_offset(GBARom *rom)
{
    return gf_header_table(rom, 0x40);
}

int OffsetFinder::find_move_name_offset(GBARom *rom)
{
    return gf_header_table(rom, 0x48);
}

int OffsetFinder::count_fixed_names(GBARom *rom, int offset, int field_len, int max)
{
    int n = 0;
    if (offset < 0) return 0;
    while (n < max && is_fixed_name(rom, offset + field_len*n, field_len))
        n++;
    return n;
}

int OffsetFinder::count_compressed_sheets(GBARom *rom, int offset, int sheet_size)
{
    // struct CompressedSpriteSheet { const u32 *data; u16 size; u16 tag; }
    // sheet_size > 0: the decompressed data must be a multiple of sheet_size
    // (up to 4 frames, e.g. castform or trainer pics with size 0x1000)
    // the size field itself is not reliable
    int n = 0;
    if (offset < 0) return 0;
    while (n < 4096)
    {
        int e = offset + 8*n;
        int data = rom->read_offset(e);
        if (data < 0 || !rom->is_lz77(data)) break;
        if (sheet_size > 0)
        {
            int size = rom->lz77_size(data);
            int field = rom->read16bit(e+4);
            if (size % sheet_size != 0 || size > 4*sheet_size) break;
            if (field == 0 || field % sheet_size != 0 || field > 4*sheet_size) break;
        }
        n++;
    }
    return n;
}

int OffsetFinder::count_compressed_palettes(GBARom *rom, int offset)
{
    // struct CompressedSpritePalette { const u32 *data; u16 tag; }
    int n = 0;
    if (offset < 0) return 0;
    while (n < 4096)
    {
        int data = rom->read_offset(offset + 8*n);
        if (data < 0 || !rom->is_lz77(data, 0x20)) break;
        n++;
    }
    return n;
}

int OffsetFinder::count_species(GBARom *rom, int name_offset, int front_offset)
{
    if (name_offset < 0) name_offset = find_pokemon_name_offset(rom);
    if (front_offset < 0) front_offset = find_front_sprite_offset(rom);

    int start = name_offset;
    while (rom->read8bit(start) == 0xFF && start - name_offset < 11) //see find_pokemon_names
        start++;
    // the first species (SPECIES_NONE) is "??????????", count names
    int names = count_fixed_names(rom, start, 11, 4096);
    // in the vanilla games the move names (u8[][13]) directly follow the
    // species names (u8[][11])
    int move_names = find_move_name_offset(rom);
    if (move_names > start && (move_names - start) % 11 == 0 && (move_names - start)/11 < names)
        names = (move_names - start)/11;
    else
    {
        for (int k = 100; k < names; k++)
            if (count_fixed_names(rom, start + 11*k, 13, 200) >= 200)
            {
                names = k;
                break;
            }
    }
    int pics = count_compressed_sheets(rom, front_offset, 0);
    int count = names;
    if (pics > 0 && pics < count) count = pics;
    if (count < 100) count = 412; //vanilla value as fallback
    return count;
}

int OffsetFinder::count_items(GBARom *rom, int offset)
{
    int n = 0;
    if (offset < 0) return 0;
    while (n < 2000)
    {
        int e = offset + 0x2C*n;
        int id = rom->read16bit(e+14);
        if (id != n && id != 0) break;       //unused items are ITEM_NONE ("????????")
        if (n > 0 && !is_fixed_name(rom, e, 14)) break;
        if (rom->read_offset(e+0x14) < 0 && !rom->is_null(e+0x14)) break; //description
        n++;
    }
    return n;
}

int OffsetFinder::find_item_offset(GBARom *rom)
{
    int offset = gf_header_table(rom, 0xC8);
    if (count_items(rom, offset) >= 100)
        return offset;

    int best = -1, best_n = 0;
    for (int p = 0; p + 3*0x2C < rom->size(); p += 4)
    {
        if (rom->read16bit(p+14) != 0 || rom->read16bit(p+0x2C+14) != 1 || rom->read16bit(p+2*0x2C+14) != 2) continue;
        int n = count_items(rom, p);
        if (n > best_n) { best_n = n; best = p; }
    }
    return best_n >= 100 ? best : -1;
}

// =====================================================================
// trainers
// =====================================================================

int OffsetFinder::find_trainer_front_pic_offset(GBARom *rom)
{
    QSet<int> mon_tables = { find_front_sprite_offset(rom), find_back_sprite_offset(rom) };
    int species = count_species(rom);
    // structural: longest table of 64x64 compressed sprite sheets that is not
    // one of the pokemon tables
    QList<QPair<int,int>> excluded; //[start, end)
    foreach (int t, mon_tables)
        if (t >= 0) excluded << QPair<int,int>(t, t + 8*count_compressed_sheets(rom, t, 0x800));

    int best = -1, best_n = 0;
    for_each_pointer(rom, [&](int pos, int target) {
        if ((rom->read16bit(pos+4) & 0x7FF) != 0) return;
        for (auto &e : excluded) if (pos >= e.first && pos < e.second) return;
        if (!rom->is_lz77(target, 0x800)) return;
        if (count_compressed_sheets(rom, pos-8, 0x800) > 0) return; //not the start
        int n = count_compressed_sheets(rom, pos, 0x800);
        // tables with one entry per species are pokemon tables (e.g. the
        // additional gMonStillFrontPicTable of Emerald)
        if (n >= species * 9 / 10) return;
        if (n > best_n) { best = pos; best_n = n; }
    });
    return best_n >= 10 ? best : -1;
}

int OffsetFinder::find_trainer_front_pic_palette_offset(GBARom *rom, int pic_offset)
{
    int pics = count_compressed_sheets(rom, pic_offset, 0x800);
    QSet<int> mon_tables = { find_pokemon_palette_offset(rom), find_pokemon_shiny_palette_offset(rom) };
    QList<QPair<int,int>> excluded;
    foreach (int t, mon_tables)
        if (t >= 0) excluded << QPair<int,int>(t, t + 8*count_compressed_palettes(rom, t));

    int best = -1, best_diff = 1 << 30;
    for_each_pointer(rom, [&](int pos, int target) {
        for (auto &e : excluded) if (pos >= e.first && pos < e.second) return;
        if (!rom->is_lz77(target, 0x20)) return;
        if (count_compressed_palettes(rom, pos-8) > 0) return;
        int n = count_compressed_palettes(rom, pos);
        if (n < 10) return;
        int diff = qAbs(n - pics) * 0x10000 + qMin(0xFFFF, qAbs(pos - pic_offset) / 256);
        if (diff < best_diff) { best = pos; best_diff = diff; }
    });
    return best;
}

int OffsetFinder::find_trainer_class_names(GBARom *rom)
{
    // tables with 13 byte names that are something else
    QSet<int> excluded = { find_move_name_offset(rom), gf_header_table(rom, 0xC0) /*ability names*/ };

    // structural: gTrainerClassNames is u8[][13]
    int len = rom->size();
    QVector<quint16> run(len + 13, 0);
    for (int p = len - 13; p >= 0; p--)
    {
        if (is_fixed_name(rom, p, 13))
            run[p] = (quint16)qMin(60000, 1 + run[p+13]);
    }
    // all table starts, longest first. A table that overlaps a longer one is
    // a phase shifted part of it (e.g. inside the move names) and is ignored.
    // the correct phase of a fixed size table: every entry is preceded by the
    // padding (00 / FF) of the previous entry. A shifted phase starts in the
    // middle of the names.
    struct Start { int len; int offset; int aligned; };
    QList<Start> starts;
    for (int p = 0; p < len - 13; p++)
    {
        int n = run[p];
        if (n < 20) continue;
        if (p >= 13 && run[p-13] > 0) continue; //not the start
        int aligned = 0;
        for (int i = 1; i < n; i++)
        {
            int c = rom->read8bit(p + 13*i - 1);
            if (c == 0x00 || c == 0xFF) aligned++;
        }
        starts << Start{n, p, aligned};
    }
    std::sort(starts.begin(), starts.end(), [](const Start &x, const Start &y) {
        if (x.aligned != y.aligned) return x.aligned > y.aligned;
        return x.len > y.len;
    });
    QList<QPair<int,int>> covered;
    foreach (int e, excluded)
        if (e >= 0) covered << QPair<int,int>(e, e + 13*count_fixed_names(rom, e, 13));
    int best = -1;
    for (auto &c : starts)
    {
        int begin = c.offset, end = c.offset + 13*c.len;
        bool overlaps = false;
        for (auto &iv : covered)
            if (begin < iv.second && iv.first < end) overlaps = true;
        covered << QPair<int,int>(begin, end);
        if (overlaps) continue;
        // trainer class ids are u8 -> at most 256 entries
        if (c.len <= 256) { best = begin; break; }
    }
    return best;
}
