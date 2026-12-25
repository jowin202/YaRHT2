#include "projectexporter.h"
#include "ROM/townmap.h"
#include <QScopedPointer>

#include "ROM/gbarom.h"
#include "ROM/mapexporter.h"
#include "ROM/tilesetexporter.h"
#include "ROM/maptorxio.h"
#include "ROM/pokemonexporter.h"
#include "ROM/trainerexporter.h"
#include "ROM/soundexporter.h"
#include "ROM/dataexporter.h"
#include "ROM/datcompiler.h"
#include "RXIO2/writer.h"

#include <QDebug>
#include <QDir>
#include <QImage>
#include <QFile>
#include <QJsonDocument>

ProjectExporter::ProjectExporter(GBARom *rom, const RomAnalysis &analysis, QString output_dir)
{
    this->rom = rom;
    this->analysis = analysis;
    if (!output_dir.endsWith(QDir::separator()) && !output_dir.endsWith('/'))
        output_dir += QDir::separator();
    this->output_dir = output_dir;
}

void ProjectExporter::create_project_files()
{
    QDir().mkpath(output_dir + "Data");
    if (!QFile::exists(output_dir + "Game.rxproj"))
    {
        QFile f(output_dir + "Game.rxproj");
        if (f.open(QIODevice::WriteOnly))
        {
            f.write("RPGXP 1.05");
            f.close();
        }
    }

    QJsonArray array;
    array.append(QJsonValue::Null);
    QJsonDocument doc;
    doc.setArray(array);

    QStringList filenames = { "Actors", "Animations", "Armors",
                              "Classes", "CommonEvents",
                              "Enemies", "Items", "Skills", "States", "System",
                              "Scripts", "Troops", "Weapons"};

    // never overwrite an existing (Essentials) project
    foreach (QString name, filenames)
    {
        QString file = output_dir + "Data" + QDir::separator() + name + ".rxdata";
        if (!QFile::exists(file))
            Writer writer(&doc, file);
    }
}

void ProjectExporter::export_maps(const Options &options, Progress progress)
{
    auto report = [&](const QString &m, int d, int t) { if (progress) progress(m, d, t); };

    QDir dir;
    dir.mkpath(output_dir + "Graphics/Tilesets");
    dir.mkpath(output_dir + "Graphics/Characters");
    dir.mkpath(output_dir + "Data");

    report("Reading maps", 0, 4);
    MapExporter exporter(output_dir + "Graphics/Tilesets");
    exporter.set_engine(analysis.engine);
    QJsonArray map_data = exporter.export_maps(rom, analysis.map_groups);

    QJsonArray map_names = analysis.map_names_fr_format ? exporter.export_names_FR_LG(rom, analysis.map_names)
                                                        : exporter.export_names_RU_SA_EM(rom, analysis.map_names);

    report(QString("Rendering %1 primary and %2 secondary tilesets")
           .arg(exporter.tileset_exporter->primary_tilesets.count())
           .arg(exporter.tileset_exporter->secondary_tilesets.count()), 1, 4);
    QJsonObject tileset_pos_information = exporter.tileset_exporter->generate_tilesets_individually(rom, options.layered_tilesets);

    report("Writing RPG Maker files", 2, 4);
    this->create_project_files();
    MapToRXIO converter(rom, output_dir + "Data", map_data, tileset_pos_information, map_names);
    converter.set_engine(analysis.engine);
    converter.set_species_names(RomAnalysis::species_internal_names(rom, analysis.species_names, analysis.species_count));
    {
        DataExporter data(rom, analysis);
        converter.set_item_names(data.item_ids());
        converter.set_move_names(data.move_ids());
        converter.set_trainers(data.trainer_battle_ids());
    }
    if (options.pbs_files)
        converter.set_encounters(exporter.export_encounters(rom, analysis.encounters));
    converter.set_pbs_path(output_dir + "PBS" + QDir::separator());
    if (options.songs && analysis.song_table >= 0)
    {
        converter.set_bgm_names(SoundExporter(rom).bgm_names(analysis.song_table));
        converter.set_audio_files(SoundExporter(rom).song_files(analysis.song_table));
    }
    QScopedPointer<TownMap> town_map;
    if (options.pbs_files)
    {
        int names_offset = -1;
        for (int g = 0; g < map_data.count(); g++)
            for (const QJsonValue &m : map_data.at(g).toArray())
            {
                int sec = m.toObject().value("name_index").toInt();
                if (names_offset < 0 || sec < names_offset) names_offset = sec;
            }
        town_map.reset(new TownMap(rom, analysis, map_data, map_names, qMax(0, names_offset)));
        converter.set_town_map(town_map.data());
    }
    converter.progress = [&](int done, int total) { report(QString("Writing map %1 / %2").arg(done).arg(total), done, total); };
    converter.write_data_to_rxio_files();
    lose_texts = converter.lose_texts();
    if (options.pbs_files)
    {
        if (!town_map->regions.isEmpty())
        {
            report("Rendering the town map", 3, 4);
            dir.mkpath(output_dir + "Graphics/UI/Town Map");
            town_map->render(rom, exporter.tileset_exporter, output_dir + "Graphics/UI/Town Map/");
        }
        for (const QString &m : compile_dat(output_dir + "PBS", output_dir + "Data", {"encounters", "map_metadata", "town_map"}))
            if (m.contains("not written"))
                qDebug().noquote() << m;
    }

    if (options.map_previews)
    {
        // every map as one image (same map ids as Data/MapXXX.rxdata)
        QString dir_preview = output_dir + "map_preview" + QDir::separator();
        dir.mkpath(dir_preview);
        int total = 0;
        for (int g = 0; g < map_data.count(); g++)
            total += map_data.at(g).toArray().count();
        int id = MapToRXIO::map_id_offset();
        for (int g = 0; g < map_data.count(); g++)
        {
            QJsonArray group = map_data.at(g).toArray();
            for (int m = 0; m < group.count(); m++, id++)
            {
                QJsonObject map = group.at(m).toObject();
                if (id % 50 == 0) report(QString("Rendering map preview %1 / %2").arg(id).arg(total), id, total);
                QImage img = exporter.tileset_exporter->render_map(rom, map.value("tileset1_offset").toInt(),
                                                                   map.value("tileset2_offset").toInt(),
                                                                   map.value("width").toInt(), map.value("height").toInt(),
                                                                   map.value("map_data").toArray());
                if (!img.isNull() && img.width() > 0 && img.height() > 0)
                    img.save(dir_preview + map_preview_name(id, converter.map_name(map)));
            }
        }
    }

    if (options.person_sprites)
    {
        report("Exporting overworld sprites", 3, 4);
        MapExporter sprite_exporter(output_dir + "Graphics/Characters");
        sprite_exporter.set_engine(analysis.engine);
        sprite_exporter.export_map_person_sprites(rom, analysis.event_pics, analysis.event_palettes);
    }
    report("Maps done", 4, 4);
}

QString ProjectExporter::map_preview_name(int map_id, const QString &map_name)
{
    // only ASCII letters and digits, everything else becomes one '_'
    QString safe;
    for (QChar c : map_name)
    {
        ushort u = c.unicode();
        bool ok = (u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z');
        if (ok) safe += c;
        else if (!safe.isEmpty() && !safe.endsWith('_')) safe += '_';
    }
    while (safe.endsWith('_')) safe.chop(1);
    QString name = QString("Map%1").arg(map_id, 3, 10, QChar('0'));
    if (!safe.isEmpty()) name += "_" + safe;
    return name + ".png";
}

void ProjectExporter::export_pokemon(const Options &options, Progress progress)
{
    QString base = output_dir + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator();
    QDir dir;
    for (QString sub : {"Back", "Back shiny", "Front", "Front shiny", "Icons"})
        dir.mkpath(base + sub);

    PokemonExporter exporter(rom, output_dir);
    exporter.essentials_names_enabled = options.essentials_names;
    exporter.scale_sprites = options.scale_sprites;
    if (progress) progress("Reading species names", 0, 3);
    exporter.find_pokemon_names(analysis.species_names, analysis.species_count);
    if (progress) progress("Exporting battle sprites", 1, 3);
    exporter.export_basic_pokemon_sprites(analysis.front_pics, analysis.back_pics, analysis.palettes, analysis.shiny_palettes);
    if (options.icons)
    {
        if (progress) progress("Exporting icons", 2, 3);
        exporter.export_icons(analysis.icons, analysis.icon_palette_indices, analysis.icon_palettes);
    }
    if (progress) progress("Pokemon done", 3, 3);
}

QString ProjectExporter::export_data(const Options &options, Progress progress)
{
    if (!options.pbs_pokemon && !options.pbs_trainers) return QString();
    // always the normal PBS folder, existing files are merged (same ID replaced, everything else kept)
    QString pbs = output_dir + "PBS" + QDir::separator();
    // an Essentials project in the output folder is used to check the IDs
    QString reference = QFile::exists(output_dir + "PBS/moves.txt") ? output_dir + "PBS" : QString();
    DataExporter data(rom, analysis);
    DataExporter::Result r = data.export_pbs(pbs, reference, options.pbs_pokemon, options.pbs_trainers, true, progress,
                                             lose_texts);
    QString report = QString("%1 species, %2 trainers, %3 trainer types, %4 berry plants written to %5")
                         .arg(r.species).arg(r.trainers).arg(r.trainer_types).arg(r.berries).arg(pbs);
    if (!r.missing.isEmpty())
        report += QString("\n%1 IDs were not defined in the Essentials project and were %2 (see missing_ids.txt)")
                      .arg(r.missing.count()).arg("added to PBS/");
    if (options.pbs_pokemon)
    {
        if (progress) progress("Exporting item icons", 0, 1);
        int icons = data.export_item_icons(output_dir + "Graphics" + QDir::separator() + "Items" + QDir::separator(),
                                           options.scale_sprites);
        if (icons)
            report += QString("\n%1 item icons written to Graphics%2Items").arg(icons).arg(QDir::separator());
    }
    QStringList bases;
    if (options.pbs_pokemon) bases << "berry_plants";
    if (options.pbs_trainers) bases << "trainer_types" << "trainers";
    if (!bases.isEmpty())
    {
        QString dat = output_dir + "Data"; //always the normal RPG Maker data folder
        QStringList messages = compile_dat(pbs, dat, bases);
        if (!messages.isEmpty())
            report += QString("\n%1%2: %3").arg(dat.mid(output_dir.length())).arg(QDir::separator()).arg(messages.join(", "));
    }
    return report;
}

QStringList ProjectExporter::compile_dat(const QString &pbs_dir, const QString &data_dir, const QStringList &bases)
{
    QStringList messages;
    for (const QString &base : bases)
    {
        QString error;
        int n = DatCompiler::compile(pbs_dir, data_dir, base, &error);
        if (n < 0)
            messages << error;
        else if (n > 0)
            messages << QString("%1.dat: %2 entries").arg(base).arg(n);
    }
    return messages;
}

void ProjectExporter::export_audio(const Options &options, Progress progress)
{
    SoundExporter sound(rom);
    QStringList species = RomAnalysis::species_internal_names(rom, analysis.species_names, analysis.species_count);
    sound.export_audio(output_dir, species, options.songs, options.cries, progress, analysis.song_table, analysis.cry_table);
}

void ProjectExporter::export_trainers(const Options &options, Progress progress)
{
    QDir().mkpath(output_dir + "Graphics" + QDir::separator() + "Trainers");
    TrainerExporter exporter(rom, output_dir);
    exporter.scale_sprites = options.scale_sprites;
    if (progress) progress("Exporting trainer sprites", 0, 1);
    exporter.export_trainer_front_sprites(analysis.trainer_pics, analysis.trainer_palettes);
    if (options.trainer_type_graphics)
    {
        // Essentials looks for Graphics/Trainers/<TRAINERTYPE>.png
        DataExporter data(rom, analysis);
        QMap<QString,int> pics = data.trainer_type_pics();
        for (auto it = pics.begin(); it != pics.end(); ++it)
        {
            QImage img = exporter.trainer_pic(analysis.trainer_pics, analysis.trainer_palettes, it.value());
            if (!img.isNull())
                img.save(output_dir + "Graphics" + QDir::separator() + "Trainers" + QDir::separator() + it.key() + ".png");
        }
    }

    // list of the trainer classes (for the trainer_types PBS file)
    QJsonArray classes = exporter.find_trainer_class_names(analysis.trainer_class_names);
    QFile f(output_dir + "trainer_classes.txt");
    if (f.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        for (int i = 0; i < classes.count(); i++)
            f.write(QString("%1 %2\n").arg(i).arg(classes.at(i).toString()).toUtf8());
        f.close();
    }
    if (progress) progress("Trainers done", 1, 1);
}
