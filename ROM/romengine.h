#ifndef ROMENGINE_H
#define ROMENGINE_H

#include <QString>

/*
 * Description of the engine a ROM is based on.
 *
 * The engine is NOT taken from the game code in the header (hacks often keep
 * or change it arbitrarily, e.g. Pokemon Clover is FireRed based but reports
 * BPEE). Instead it is detected from the layout of the tileset structures:
 *
 *   FireRed/LeafGreen (pokefirered include/global.fieldmap.h):
 *     0x0C metatiles, 0x10 callback (thumb -> odd or NULL), 0x14 u32 attributes
 *   Ruby/Sapphire/Emerald:
 *     0x0C metatiles, 0x10 u16 attributes, 0x14 callback (odd or NULL)
 */
enum class GameEngine
{
    Unknown,
    FRLG,
    RSE
};

struct EngineInfo
{
    GameEngine engine = GameEngine::Unknown;
    bool emerald = false; //only meaningful for RSE (script commands >= 0xD3)

    QString game_code;
    QString game_title;

    //fieldmap.h
    int primary_tiles = 640;
    int total_tiles = 1024;
    int primary_metatiles = 640;
    int total_metatiles = 1024;
    int primary_palettes = 7;
    int total_palettes = 13;

    //offset of the metatile attributes pointer inside the tileset struct
    int attributes_field = 0x14;
    int attribute_size = 4; //bytes per metatile

    QString name() const
    {
        switch (engine)
        {
        case GameEngine::FRLG: return "FireRed/LeafGreen";
        case GameEngine::RSE: return emerald ? "Emerald" : "Ruby/Sapphire";
        default: return "Unknown";
        }
    }

    static EngineInfo create(GameEngine engine, bool emerald = false)
    {
        EngineInfo info;
        info.engine = engine;
        info.emerald = emerald;
        if (engine == GameEngine::RSE)
        {
            info.primary_tiles = 512;
            info.total_tiles = 1024;
            info.primary_metatiles = 512;
            info.total_metatiles = 1024;
            info.primary_palettes = 6;
            info.total_palettes = 13;
            info.attributes_field = 0x10;
            info.attribute_size = 2;
        }
        return info;
    }

    // metatile attribute helpers
    int behavior(quint32 attr) const
    { return engine == GameEngine::RSE ? (attr & 0xFF) : (attr & 0x1FF); }
    int layer_type(quint32 attr) const
    { return engine == GameEngine::RSE ? ((attr >> 12) & 0xF) : ((attr >> 29) & 0x3); }
};

#endif // ROMENGINE_H
