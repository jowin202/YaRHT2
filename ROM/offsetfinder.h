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

    int find_map_encounter_offset_FR_LG(GBARom *rom);
    int find_map_encounter_offset_EM(GBARom *rom);
    int find_map_encounter_offset_RU_SA(GBARom *rom);
};

#endif // OFFSETFINDER_H
