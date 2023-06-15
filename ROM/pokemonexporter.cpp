#include "pokemonexporter.h"
#include "ROM/gbarom.h"
#include "ROM/gbapalette.h"
#include "ROM/gbaimage.h"

PokemonExporter::PokemonExporter(GBARom *rom, QString output)
{
    this->rom = rom;
    this->output = output;
}

QJsonArray PokemonExporter::find_pokemon_names(int offset)
{
    int start_offset = offset;
    while (this->rom->read8bit(start_offset) == 0xFF)
        start_offset++;

    for (int i = 0; i < 412; i++) //TODO
    {
        int expected_length;
        QString name = this->rom->readText_until_FF(start_offset + 11*i, &expected_length);
        pokemon_names.append(name.trimmed());
    }
    return pokemon_names;
}

void PokemonExporter::export_basic_pokemon_sprites(int front_offset, int back_offset, int pal_offset, int pal_shiny_offset)
{
    QString path = output + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator();
    QString path_front = path + "Front" + QDir::separator();
    QString path_back = path + "Back" + QDir::separator();
    QString path_front_shiny = path + "Front shiny" + QDir::separator();
    QString path_back_shiny = path + "Back shiny" + QDir::separator();

    for (int i = 0; i < 412; i++) //TODO
    {
        GBAPalette pal_normal(rom, this->rom->read_offset(pal_offset), true);
        GBAPalette pal_shiny(rom, this->rom->read_offset(pal_shiny_offset), true);

        QString name = pokemon_names.at(i).toString();

        GBAImage(rom, &pal_normal, this->rom->read_offset(front_offset)).toImage(64,64).save(path_front + name  + ".png");
        GBAImage(rom, &pal_normal, this->rom->read_offset(back_offset)).toImage(64,64).save(path_back + name + ".png");
        GBAImage(rom, &pal_shiny, this->rom->read_offset(front_offset)).toImage(64,64).save(path_front_shiny+ name + ".png");
        GBAImage(rom, &pal_shiny, this->rom->read_offset(back_offset)).toImage(64,64).save(path_back_shiny + name + ".png");

        //dont skip this by break, otherwise the numbers are not correct
        front_offset += 8;
        back_offset += 8;
        pal_offset += 8;
        pal_shiny_offset += 8;
    }
}
