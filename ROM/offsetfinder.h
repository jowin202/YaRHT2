#ifndef OFFSETFINDER_H
#define OFFSETFINDER_H

#include <QDebug>

class GBARom;

class OffsetFinder
{
public:
    OffsetFinder();

    int find_map_header_offset(GBARom *rom);

    int find_map_name_offset_FR_LG(GBARom *rom);
    int find_map_name_offset_EM(GBARom *rom);
    int find_map_name_offset_RU_SA(GBARom *rom);

    int find_event_pic_offset_FR_LG(GBARom *rom);
    int find_event_pic_offset_EM(GBARom *rom);
    int find_event_pic_offset_RU_SA(GBARom *rom);
    int find_event_palettes_offset(GBARom *rom);

    int find_map_encounter_offset_FR_LG(GBARom *rom);
    int find_map_encounter_offset_EM(GBARom *rom);
    int find_map_encounter_offset_RU_SA(GBARom *rom);


    int find_pokemon_name_offset(GBARom *rom);
    int find_front_sprite_offset(GBARom * rom);
    int find_back_sprite_offset(GBARom * rom);
    int find_pokemon_palette_offset(GBARom *rom);
    int find_pokemon_shiny_palette_offset(GBARom *rom);






    int find_trainer_front_pic_offset_FR_LG(GBARom *rom);
    int find_trainer_front_pic_palette_offset_FR_LG(GBARom *rom);
    int find_trainer_front_pic_offset_EM(GBARom *rom);
    int find_trainer_front_pic_palette_offset_EM(GBARom *rom);
    int find_trainer_front_pic_offset_RU_SA(GBARom *rom);
    int find_trainer_front_pic_palette_offset_RU_SA(GBARom *rom);

    int find_trainer_class_names_FR_LG(GBARom *rom);
    int find_trainer_class_names_EM(GBARom *rom);
    int find_trainer_class_names_RU_SA(GBARom *rom);


};

#endif // OFFSETFINDER_H
