#include "romanalysis.h"
#include "ROM/gbarom.h"
#include "ROM/offsetfinder.h"
#include "ROM/essentialsnames.h"
#include "ROM/soundexporter.h"

RomAnalysis RomAnalysis::analyze(GBARom *rom)
{
    RomAnalysis a;
    OffsetFinder f;
    if (!rom || !rom->valid) return a;

    a.map_groups = f.find_map_header_offset(rom);
    a.map_group_count = f.count_map_groups(rom, a.map_groups, &a.map_count);
    a.engine = f.detect_engine(rom, a.map_groups);
    a.map_names = f.find_map_name_offset(rom, a.map_groups, &a.map_names_fr_format);
    a.event_pics = f.find_event_pic_offset(rom);
    a.event_pic_count = f.count_event_graphics(rom, a.event_pics);
    a.event_palettes = f.find_event_palettes_offset(rom, a.event_pics);
    a.encounters = f.find_map_encounter_offset(rom, a.map_groups);
    a.encounter_count = f.count_wild_headers(rom, a.encounters);

    a.species_names = f.find_pokemon_name_offset(rom);
    a.front_pics = f.find_front_sprite_offset(rom);
    a.back_pics = f.find_back_sprite_offset(rom);
    a.palettes = f.find_pokemon_palette_offset(rom);
    a.shiny_palettes = f.find_pokemon_shiny_palette_offset(rom);
    a.icons = f.find_pokemon_icon_offset(rom);
    a.icon_palette_indices = f.find_pokemon_icon_palette_index_offset(rom);
    a.icon_palettes = f.find_pokemon_icon_palette_offset(rom);
    a.species_count = f.count_species(rom, a.species_names, a.front_pics);

    a.items = f.find_item_offset(rom);
    a.item_count = f.count_items(rom, a.items);

    a.trainer_pics = f.find_trainer_front_pic_offset(rom);
    a.trainer_pic_count = f.count_compressed_sheets(rom, a.trainer_pics, 0x800);
    a.trainer_palettes = f.find_trainer_front_pic_palette_offset(rom, a.trainer_pics);
    a.trainer_class_names = f.find_trainer_class_names(rom);
    a.trainer_class_count = f.count_fixed_names(rom, a.trainer_class_names, 13, 256);

    SoundExporter sound(rom);
    a.song_table = sound.find_song_table();
    a.song_count = sound.count_songs(a.song_table);
    a.cry_table = sound.find_cry_table();
    a.cry_count = sound.count_cries(a.cry_table);
    return a;
}

QStringList RomAnalysis::species_internal_names(GBARom *rom, int offset, int count)
{
    QStringList names;
    int start = offset;
    while (rom->read8bit(start) == 0xFF && start - offset < 11)
        start++;
    for (int i = 0; i < count; i++)
        names << rom->readFixedText(start + 11*i, 11).trimmed();
    QStringList result = EssentialsNames::internal_names(names);
    if (!result.isEmpty()) result[0] = "";
    return result;
}

QStringList RomAnalysis::item_internal_names(GBARom *rom, int offset, int count)
{
    QStringList names;
    for (int i = 0; i < count; i++)
        names << rom->readFixedText(offset + 0x2C*i, 14).trimmed();
    QStringList result = EssentialsNames::internal_names(names);
    if (!result.isEmpty()) result[0] = "";
    return result;
}

QString RomAnalysis::summary() const
{
    auto h = [](int v) { return v < 0 ? QString("not found") : QString("0x%1").arg(v, 6, 16, QChar('0')); };
    QStringList l;
    l << QString("Engine: %1 (game code %2, title %3)").arg(engine.name(), engine.game_code, engine.game_title);
    l << QString("Map groups: %1 (%2 groups, %3 maps)").arg(h(map_groups)).arg(map_group_count).arg(map_count);
    l << QString("Map names: %1 (%2)").arg(h(map_names)).arg(map_names_fr_format ? "FRLG pointer table" : "RSE region map table");
    l << QString("Overworld sprites: %1 (%2), palettes: %3").arg(h(event_pics)).arg(event_pic_count).arg(h(event_palettes));
    l << QString("Wild encounters: %1 (%2 headers)").arg(h(encounters)).arg(encounter_count);
    l << QString("Species: %1 names (%2), front %3, back %4").arg(h(species_names)).arg(species_count).arg(h(front_pics)).arg(h(back_pics));
    l << QString("Items: %1 (%2)").arg(h(items)).arg(item_count);
    l << QString("Trainer pics: %1 (%2), palettes %3, classes %4 (%5)").arg(h(trainer_pics)).arg(trainer_pic_count)
         .arg(h(trainer_palettes)).arg(h(trainer_class_names)).arg(trainer_class_count);
    l << QString("Songs: %1 (%2), cries %3 (%4)").arg(h(song_table)).arg(song_count).arg(h(cry_table)).arg(cry_count);
    return l.join("\n");
}
