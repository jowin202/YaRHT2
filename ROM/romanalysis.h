#ifndef ROMANALYSIS_H
#define ROMANALYSIS_H

#include <QString>
#include <QStringList>
#include "ROM/romengine.h"

class GBARom;

/*
 * Result of the analysis of a ROM: all table offsets (found by OffsetFinder)
 * and the detected engine. Offsets are -1 if a table was not found.
 */
struct RomAnalysis
{
    EngineInfo engine;

    int map_groups = -1;
    int map_group_count = 0;
    int map_count = 0;
    int map_names = -1;
    bool map_names_fr_format = true;
    int event_pics = -1;
    int event_pic_count = 0;
    int event_palettes = -1;
    int encounters = -1;
    int encounter_count = 0;

    int species_names = -1;
    int species_count = 0;
    int front_pics = -1;
    int back_pics = -1;
    int palettes = -1;
    int shiny_palettes = -1;
    int icons = -1;
    int icon_palette_indices = -1;
    int icon_palettes = -1;

    int items = -1;
    int item_count = 0;

    int trainer_pics = -1;
    int trainer_pic_count = 0;
    int trainer_palettes = -1;
    int trainer_class_names = -1;
    int trainer_class_count = 0;

    int song_table = -1;
    int song_count = 0;
    int cry_table = -1;
    int cry_count = 0;

    static RomAnalysis analyze(GBARom *rom);

    // Essentials internal names, index = id
    static QStringList species_internal_names(GBARom *rom, int offset, int count);
    static QStringList item_internal_names(GBARom *rom, int offset, int count);

    QString summary() const;
};

#endif // ROMANALYSIS_H
