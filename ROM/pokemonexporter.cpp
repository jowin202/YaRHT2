#include "pokemonexporter.h"
#include "ROM/gbarom.h"
#include "ROM/gbapalette.h"
#include "ROM/gbaimage.h"
#include "ROM/offsetfinder.h"
#include "ROM/essentialsnames.h"

#include <QPainter>

PokemonExporter::PokemonExporter(GBARom *rom, QString output)
{
    this->rom = rom;
    this->output = output;
}

QJsonArray PokemonExporter::find_pokemon_names(int offset, int count)
{
    int start_offset = offset;
    while (this->rom->read8bit(start_offset) == 0xFF && start_offset - offset < 11)
        start_offset++;

    if (count < 0)
        count = OffsetFinder().count_species(rom, offset);

    pokemon_names = QJsonArray();
    QStringList names;
    for (int i = 0; i < count; i++)
    {
        QString name = this->rom->readFixedText(start_offset + 11*i, 11).trimmed();
        pokemon_names.append(name);
        names << name;
    }
    essentials_names = EssentialsNames::internal_names(names);
    if (!essentials_names.isEmpty())
        essentials_names[0] = ""; //SPECIES_NONE
    return pokemon_names;
}

QString PokemonExporter::file_name(int species) const
{
    if (essentials_names_enabled)
        return species < essentials_names.count() ? essentials_names.at(species) : QString();
    return species < pokemon_names.count() ? pokemon_names.at(species).toString() : QString();
}

QImage PokemonExporter::sprite(int table_offset, int palette_table_offset, int species)
{
    // struct CompressedSpriteSheet / CompressedSpritePalette (8 bytes)
    int pic = rom->read_offset(table_offset + 8*species);
    int pal_offset = rom->read_offset(palette_table_offset + 8*species);
    if (pic < 0 || pal_offset < 0) return QImage();
    GBAPalette pal(rom, pal_offset, true);
    QImage img = GBAImage(rom, &pal, pic).toImage(64,64); //first frame
    if (scale_sprites)
        img = img.scaled(128, 128);
    return img;
}

QImage PokemonExporter::icon(int icon_offset, int icon_palette_index_offset, int icon_palette_offset, int species)
{
    // gMonIconTable: uncompressed 32x64 (2 frames), gMonIconPaletteIndices: u8,
    // gMonIconPaletteTable: struct SpritePalette { const u16 *data; u16 tag; }
    int data = rom->read_offset(icon_offset + 4*species);
    int pal_index = rom->read8bit(icon_palette_index_offset + species);
    int pal_offset = rom->read_offset(icon_palette_offset + 8*pal_index);
    if (data < 0 || pal_offset < 0) return QImage();
    GBAPalette pal(rom, pal_offset, false);
    QImage frames = GBAImage(rom, &pal, data, false).toImage(32, 64);

    // Essentials: both frames side by side
    QImage img(64, 32, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    QPainter painter(&img);
    painter.drawImage(0, 0, frames.copy(0, 0, 32, 32));
    painter.drawImage(32, 0, frames.copy(0, 32, 32, 32));
    painter.end();
    if (scale_sprites)
        img = img.scaled(128, 64);
    return img;
}

void PokemonExporter::export_basic_pokemon_sprites(int front_offset, int back_offset, int pal_offset, int pal_shiny_offset)
{
    QString path = output + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator();
    QString path_front = path + "Front" + QDir::separator();
    QString path_back = path + "Back" + QDir::separator();
    QString path_front_shiny = path + "Front shiny" + QDir::separator();
    QString path_back_shiny = path + "Back shiny" + QDir::separator();

    for (int i = 0; i < pokemon_names.count(); i++)
    {
        //dont skip by changing the offsets, otherwise the numbers are not correct
        QString name = file_name(i);
        if (name.isEmpty()) continue;

        sprite(front_offset, pal_offset, i).save(path_front + name  + ".png");
        sprite(back_offset, pal_offset, i).save(path_back + name + ".png");
        sprite(front_offset, pal_shiny_offset, i).save(path_front_shiny+ name + ".png");
        sprite(back_offset, pal_shiny_offset, i).save(path_back_shiny + name + ".png");
    }
}

void PokemonExporter::export_icons(int icon_offset, int icon_palette_index_offset, int icon_palette_offset)
{
    if (icon_offset < 0 || icon_palette_index_offset < 0 || icon_palette_offset < 0) return;
    QString path = output + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator() + "Icons" + QDir::separator();
    QDir().mkpath(path);
    for (int i = 0; i < pokemon_names.count(); i++)
    {
        QString name = file_name(i);
        if (name.isEmpty()) continue;
        QImage img = icon(icon_offset, icon_palette_index_offset, icon_palette_offset, i);
        if (!img.isNull())
            img.save(path + name + ".png");
    }
}
