#ifndef PROJECTEXPORTER_H
#define PROJECTEXPORTER_H

#include <QMap>
#include <QString>
#include <QStringList>
#include <functional>
#include "ROM/romanalysis.h"

class GBARom;

/*
 * Exports a ROM into an RPG Maker XP / Pokemon Essentials project folder.
 * Used by the GUI and the command line mode.
 */
class ProjectExporter
{
public:
    struct Options
    {
        bool layered_tilesets = true;    //bottom/top layer on RMXP layer 1/2 with priorities
        bool person_sprites = true;
        bool pbs_files = true;
        bool essentials_names = true;    //BULBASAUR.png
        bool scale_sprites = true;       //2x
        bool icons = true;
        bool songs = true;               //MIDI + SoundFont
        bool cries = true;               //WAV
        bool pbs_pokemon = true;         //pokemon.txt
        bool pbs_trainers = true;        //trainers.txt, trainer_types.txt
        bool replace_pbs = false;        //write them into PBS/ instead of PBS_YaRHT2/
        bool trainer_type_graphics = true; //Graphics/Trainers/<TYPE>.png
        bool map_previews = false;       //map_preview/MapXXX_NAME.png (every map rendered)
    };

    // progress(message, done, total)
    using Progress = std::function<void(const QString &, int, int)>;

    ProjectExporter(GBARom *rom, const RomAnalysis &analysis, QString output_dir);

    void export_maps(const Options &options, Progress progress = nullptr);
    void export_pokemon(const Options &options, Progress progress = nullptr);
    void export_trainers(const Options &options, Progress progress = nullptr);
    void export_audio(const Options &options, Progress progress = nullptr);
    // pokemon.txt, trainers.txt, trainer_types.txt; returns a short report
    QString export_data(const Options &options, Progress progress = nullptr);

    // creates missing RPG Maker data files, existing files are never touched
    void create_project_files();

    // file name of a map preview: Map001_PALLET_TOWN.png
    static QString map_preview_name(int map_id, const QString &map_name);

    RomAnalysis analysis;

private:
    // compiles PBS files into Essentials .dat files, returns the messages
    QStringList compile_dat(const QString &pbs_dir, const QString &data_dir, const QStringList &bases);

    GBARom *rom;
    QString output_dir;
    QMap<int,QString> lose_texts; // trainer id -> lose text, collected by export_maps
};

#endif // PROJECTEXPORTER_H
