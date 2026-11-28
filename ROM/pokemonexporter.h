#ifndef POKEMONEXPORTER_H
#define POKEMONEXPORTER_H

#include <QJsonValue>
#include <QJsonArray>
#include <QDir>
#include <QImage>
#include <QStringList>

class GBARom;

class PokemonExporter
{
public:
    PokemonExporter(GBARom *rom, QString output);

    // count < 0: detect the number of species
    QJsonArray find_pokemon_names(int offset, int count = -1);
    void export_basic_pokemon_sprites(int front_offset, int back_offset, int pal_offset, int pal_shiny_offset);
    void export_icons(int icon_offset, int icon_palette_index_offset, int icon_palette_offset);

    QImage sprite(int table_offset, int palette_table_offset, int species);
    QImage icon(int icon_offset, int icon_palette_index_offset, int icon_palette_offset, int species);

    // file name of a species: Essentials internal name or the old raw name
    QString file_name(int species) const;
    QStringList internal_names() const { return essentials_names; }

    bool essentials_names_enabled = true; //BULBASAUR.png instead of the name in the ROM
    bool scale_sprites = true;            //2x like the Essentials graphics

private:
    GBARom *rom;
    QString output;
    QJsonArray pokemon_names;
    QStringList essentials_names;
};

#endif // POKEMONEXPORTER_H
