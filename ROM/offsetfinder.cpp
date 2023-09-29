#include "offsetfinder.h"

#include "ROM/gbarom.h"

OffsetFinder::OffsetFinder()
{

}

int OffsetFinder::find_map_header_offset(GBARom *rom)
{
    for (int i = 0; i < rom->rom_data.length()-4; i++)
    {
        if (rom->rom_data.at(i) == 0x08
                && rom->rom_data.at(i+1) == 0x68
                && rom->rom_data.at(i+2) == 0x70
                && rom->rom_data.at(i+3) == 0x47)
        {
            int offset = rom->read_offset(i+4);
            if (offset >= 0) return offset;
        }
    }
    return -1;
}

int OffsetFinder::find_map_name_offset_FR_LG(GBARom *rom)
{
    for (int i = 0; i < rom->rom_data.length()-16; i++)
    {
        if (rom->rom_data.at(i) == 0x44
                && rom->rom_data.at(i+1) == 0x40
                && rom->rom_data.at(i+2) == 0x46
                && rom->rom_data.at(i+3) == 0x42)
        {
            if (rom->rom_data.at(i+11) == 0x08 || rom->rom_data.at(i+11) == 0x09)
            {
                return i+8;
            }
        }
    }
    return -1;
}

int OffsetFinder::find_map_name_offset_EM(GBARom *rom)
{
    for (int i = 0; i < rom->rom_data.length()-32; i++)
    {
        if (rom->rom_data.at(i) == 0x01
                && rom->rom_data.at(i+1) == 0x1C
                && rom->rom_data.at(i+2) == ((char)0x0A) //minus
                && rom->rom_data.at(i+3) == ((char)0xE0) //minus
                && rom->rom_data.at(i+8) == 0x00
                && rom->rom_data.at(i+9) == 0x2C
                && rom->rom_data.at(i+10) == 0x00
                && rom->rom_data.at(i+11) == ((char)0xD1)//minus
                )
        {
            int offset = rom->read_offset(i+4);
            if (offset >= 0)
                return offset;
        }
    }
    return -1;
}

int OffsetFinder::find_map_name_offset_RU_SA(GBARom *rom)
{
    for (int i = 0; i < rom->rom_data.length()-32; i++)
    {
        if (rom->rom_data.at(i) == 0x69
                && rom->rom_data.at(i+1) == ((char)0xFD) //minus
                && rom->rom_data.at(i+2) == 0x08
                && rom->rom_data.at(i+3) == ((char)0xE0) //minus
                && rom->rom_data.at(i+8) == 0x00
                && rom->rom_data.at(i+9) == 0x2A
                && rom->rom_data.at(i+10) == 0x00
                && rom->rom_data.at(i+11) == ((char)0xD1)//minus
                )
        {
            int offset = rom->read_offset(i+4);
            if (offset >= 0)
                return offset;
        }
    }
    return -1;
}

int OffsetFinder::find_event_pic_offset(GBARom *rom)
{ //
    for (int i = 0; i < rom->rom_data.length()-32; i++)
    {
        if (rom->rom_data.at(i) == 0x10
                && rom->rom_data.at(i+1) == 0x21
                && rom->rom_data.at(i+2) == 0x03
                && rom->rom_data.at(i+3) == 0x48
                && rom->rom_data.at(i+4) == ((char)0x89) //minus
                && rom->rom_data.at(i+5) == 0x00
                && rom->rom_data.at(i+6) == 0x09
                && rom->rom_data.at(i+7) == 0x18
                && rom->rom_data.at(i+8) == 0x08
                && rom->rom_data.at(i+9) == 0x68
                && rom->rom_data.at(i+10) == 0x02
                && rom->rom_data.at(i+11) == ((char)0xBC)//minus
                )
        {
            int offset = rom->read_offset(i+16);
            if (offset >= 0)
                return offset;
        }
    }
    return -1;
}

int OffsetFinder::find_event_palettes_offset(GBARom *rom)
{
    for (int i = 0; i < rom->rom_data.length()-32; i++)
    {
        if (rom->rom_data.at(i) == 0x40
                && rom->rom_data.at(i+1) == 0x18
                && rom->rom_data.at(i+2) == 0x00
                && rom->rom_data.at(i+3) == ((char)0xF0) //minus
                && rom->rom_data.at(i+4) == 0x21
                && rom->rom_data.at(i+5) == ((char)0xF8) //minus
                && rom->rom_data.at(i+6) == 0x01
                && rom->rom_data.at(i+7) == ((char)0xBC) //minus
                && rom->rom_data.at(i+8) == 0x00
                && rom->rom_data.at(i+9) == 0x47
                && rom->rom_data.at(i+10) == 0x00
                && rom->rom_data.at(i+11) == 0x00
                )
        {
            int offset = rom->read_offset(i+16);
            if (offset >= 0)
                return offset;
        }
    }
    return -1;
}

int OffsetFinder::find_map_encounter_offset_FR_LG(GBARom *rom)
{
    for (int i = 0; i < rom->rom_data.length()-16; i++)
    {
        if (rom->rom_data.at(i) == 0x14
                && rom->rom_data.at(i+1) == ((char)0xD0) //minus
                && rom->rom_data.at(i+2) == 0x20
                && rom->rom_data.at(i+3) == 0x1C
                && rom->rom_data.at(i+4) == 0x13
                && rom->rom_data.at(i+5) == ((char)0xE0) //minus
                && rom->rom_data.at(i+6) == 0x00
                && rom->rom_data.at(i+7) == 0x00)
        {
            int offset = rom->read_offset(i+8);
            if (offset >= 0)
                return offset;
        }
    }
    return -1;
}

int OffsetFinder::find_map_encounter_offset_EM(GBARom *rom)
{
    for (int i = 0; i < rom->rom_data.length()-16; i++)
    {
        if (rom->rom_data.at(i) == 0x00
                && rom->rom_data.at(i+1) == 0x04
                && rom->rom_data.at(i+2) == 0x04
                && rom->rom_data.at(i+3) == 0x0C
                && rom->rom_data.at(i+4) == 0x20
                && rom->rom_data.at(i+5) == 0x1C
                && rom->rom_data.at(i+6) == 0x12
                && rom->rom_data.at(i+7) == ((char)0xE0))
        {
            int offset = rom->read_offset(i+8);
            if (offset >= 0)
                return offset;
        }
    }
    return -1;
}

int OffsetFinder::find_map_encounter_offset_RU_SA(GBARom *rom)
{
    for (int i = 0; i < rom->rom_data.length()-16; i++)
    {//81 42 05 D1 18 1C 0E E0
        if (rom->rom_data.at(i) == ((char)0x81)
                && rom->rom_data.at(i+1) == 0x42
                && rom->rom_data.at(i+2) == 0x05
                && rom->rom_data.at(i+3) == ((char)0xD1)
                && rom->rom_data.at(i+4) == 0x18
                && rom->rom_data.at(i+5) == 0x1C
                && rom->rom_data.at(i+6) == 0x0E
                && rom->rom_data.at(i+7) == ((char)0xE0)
                )
        {
            int offset = rom->read_offset(i+8);
            if (offset >= 0)
                return offset;
        }
    }
    return -1;
}

int OffsetFinder::find_pokemon_name_offset(GBARom *rom)
{
    return rom->read_offset(0x144);
}

int OffsetFinder::find_front_sprite_offset(GBARom *rom)
{
    return rom->read_offset(0x128);
}

int OffsetFinder::find_back_sprite_offset(GBARom *rom)
{
    return rom->read_offset(0x12C);
}

int OffsetFinder::find_pokemon_palette_offset(GBARom *rom)
{
    return rom->read_offset(0x130);
}

int OffsetFinder::find_pokemon_shiny_palette_offset(GBARom *rom)
{
    return rom->read_offset(0x134);
}

int OffsetFinder::find_trainer_front_pic_offset_FR_LG(GBARom *rom)
{
    return rom->read_offset(0x3473C);
}

int OffsetFinder::find_trainer_front_pic_palette_offset_FR_LG(GBARom *rom)
{
    return rom->read_offset(0x3474C);
}

int OffsetFinder::find_trainer_front_pic_offset_EM(GBARom *rom)
{
    return rom->read_offset(0x5DF78);
}

int OffsetFinder::find_trainer_front_pic_palette_offset_EM(GBARom *rom)
{
    return rom->read_offset(0x5b784);
}

int OffsetFinder::find_trainer_front_pic_offset_RU_SA(GBARom *rom)
{
    return rom->read_offset(0x31ADC);
}

int OffsetFinder::find_trainer_front_pic_palette_offset_RU_SA(GBARom *rom)
{
    return rom->read_offset(0x31Af0);
}

int OffsetFinder::find_trainer_class_names_FR_LG(GBARom *rom)
{
    return rom->read_offset(0xD80A0);
}

int OffsetFinder::find_trainer_class_names_EM(GBARom *rom)
{
    return rom->read_offset(0x183B4);
}

int OffsetFinder::find_trainer_class_names_RU_SA(GBARom *rom)
{
    return rom->read_offset(0xF7088);
}
