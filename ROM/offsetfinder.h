#ifndef OFFSETFINDER_H
#define OFFSETFINDER_H

#include <QDebug>
#include <QList>
#include <QSet>
#include <QHash>
#include <functional>
#include <QVector>

#include "ROM/romengine.h"

class GBARom;

/*
 * Finds the tables of a ROM without any hardcoded ROM addresses.
 *
 * Only parts that do not change between versions and hacks are used as
 * anchors:
 *   - code sequences that reference a table through their literal pool
 *     (e.g. "ldr r0,[r1]; bx lr" + gMapGroups)
 *   - the layout of the structures known from the decompilation projects
 *     (pokefirered, pokeruby, pokeemerald), e.g. a map group table is an
 *     array of pointers to arrays of pointers to MapHeaders, which point to
 *     a MapLayout (sane width/height) which points to two Tilesets ...
 *   - the GameFreak ROM header at 0x100 (part of the format)
 *
 * Every candidate found by a code pattern is validated against the structure
 * layout. If no candidate is valid, the ROM is scanned for data matching the
 * structure layout (works for decomp based hacks and relocated tables).
 */
class OffsetFinder
{
public:
    OffsetFinder();

    // sorted distinct targets of all aligned ROM pointers
    static QVector<int> pointer_targets(GBARom *rom);
    // start offsets of the <count> longest tables at pointer targets (ordered by offset)
    QList<int> find_longest_tables(GBARom *rom, std::function<int(int)> counter, int min_len, int count);

    // ---- maps ----
    int find_map_header_offset(GBARom *rom);
    int find_map_header_offset_structural(GBARom *rom);

    int find_map_name_offset_FR_LG(GBARom *rom);
    int find_map_name_offset_EM(GBARom *rom);
    int find_map_name_offset_RU_SA(GBARom *rom);
    // tries all patterns, validates and falls back to a structural scan
    // fr_format is set to true if the table is an array of name pointers (FRLG)
    // and to false if it is an array of RegionMapLocations (RSE)
    int find_map_name_offset(GBARom *rom, int map_groups_offset, bool *fr_format);

    int find_event_pic_offset(GBARom *rom);
    int find_event_palettes_offset(GBARom *rom);
    int find_event_palettes_offset(GBARom *rom, int event_pic_offset);

    int find_map_encounter_offset_FR_LG(GBARom *rom);
    int find_map_encounter_offset_EM(GBARom *rom);
    int find_map_encounter_offset_RU_SA(GBARom *rom);
    int find_map_encounter_offset(GBARom *rom, int map_groups_offset = -1);

    // ---- pokemon (GameFreak ROM header at 0x100, see rom_header_gf.c) ----
    int find_pokemon_name_offset(GBARom *rom);
    int find_front_sprite_offset(GBARom * rom);
    int find_back_sprite_offset(GBARom * rom);
    int find_pokemon_palette_offset(GBARom *rom);
    int find_pokemon_shiny_palette_offset(GBARom *rom);
    int find_pokemon_icon_offset(GBARom *rom);
    int find_pokemon_icon_palette_index_offset(GBARom *rom);
    int find_pokemon_icon_palette_offset(GBARom *rom);
    int find_move_name_offset(GBARom *rom);
    int count_species(GBARom *rom, int name_offset = -1, int front_offset = -1);
    // struct Item (0x2C bytes, name[14], u16 itemId == index)
    int find_item_offset(GBARom *rom);
    int count_items(GBARom *rom, int offset);

    // ---- trainers ----
    int find_trainer_front_pic_offset(GBARom *rom);
    int find_trainer_front_pic_palette_offset(GBARom *rom, int pic_offset);

    int find_trainer_class_names(GBARom *rom);

    // ---- engine ----
    EngineInfo detect_engine(GBARom *rom, int map_groups_offset);

    // ---- structure validation ----
    bool validate_tileset(GBARom *rom, int offset);
    bool validate_layout(GBARom *rom, int offset);
    bool validate_map_header(GBARom *rom, int offset);
    int count_map_groups(GBARom *rom, int offset, int *num_maps = nullptr);
    bool validate_event_graphics_info(GBARom *rom, int offset);
    int count_event_graphics(GBARom *rom, int table_offset);
    int count_sprite_palettes(GBARom *rom, int offset, const QSet<int> &tags, int *covered = nullptr);
    bool validate_wild_header(GBARom *rom, int offset, bool allow_empty = false);
    int count_wild_headers(GBARom *rom, int offset);
    int count_compressed_sheets(GBARom *rom, int offset, int sheet_size);
    int count_compressed_palettes(GBARom *rom, int offset);
    int count_fixed_names(GBARom *rom, int offset, int field_len, int max = 2000);
    int count_name_pointers(GBARom *rom, int offset, int max = 1000);
    int count_region_map_locations(GBARom *rom, int offset, int max = 1000);

private:
    int gf_header_table(GBARom *rom, int field);
};

#endif // OFFSETFINDER_H
