#ifndef POKEMONEXPORTER_H
#define POKEMONEXPORTER_H

#include <QJsonValue>
#include <QJsonArray>
#include <QDir>

class GBARom;

class PokemonExporter
{
public:
    PokemonExporter(GBARom *rom, QString output);

    QJsonArray find_pokemon_names(int offset);
    void export_basic_pokemon_sprites(int front_offset, int back_offset, int pal_offset, int pal_shiny_offset);


private:
    GBARom *rom;
    QString output;
    QJsonArray pokemon_names;
};

#endif // POKEMONEXPORTER_H
