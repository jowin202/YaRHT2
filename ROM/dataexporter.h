#ifndef DATAEXPORTER_H
#define DATAEXPORTER_H

#include <QString>
#include <QStringList>
#include <QSet>
#include <QMap>
#include <functional>

#include "ROM/romanalysis.h"
#include "ROM/scriptextractor.h"

class GBARom;

/*
 * Exports the game data as Pokemon Essentials v21 PBS files:
 *   pokemon.txt       (struct SpeciesInfo, gLevelUpLearnsets, gEvolutionTable, gPokedexEntries)
 *   trainer_types.txt (gTrainerClassNames, gTrainerMoneyTable)
 *   trainers.txt      (struct Trainer gTrainers[], parties)
 *
 * All tables are found by their structure (see the comments of the find
 * functions), no ROM addresses are hardcoded.
 */
class DataExporter
{
public:
    DataExporter(GBARom *rom, const RomAnalysis &analysis);

    // ---- tables ----
    int find_species_info();
    int count_species_info(int offset);
    int find_learnsets();
    int find_evolutions(int *stride);
    int find_national_dex_table();
    int find_dex_entries(int *stride = nullptr);
    int count_dex_entries(int offset, int stride);
    int find_trainers();
    // trainer id -> battle as in trainers.txt (empty type: no battle)
    QList<TrainerBattleId> trainer_battle_ids();
    int count_trainers(int offset, int *with_party = nullptr);
    int find_trainer_money();
    int find_move_data();
    int find_move_descriptions();

    // ---- names (Essentials IDs) ----
    QStringList species_ids() const { return species; }
    QStringList move_ids() const { return moves; }
    QStringList item_ids() const { return items; }
    QStringList ability_ids() const { return abilities; }
    QStringList trainer_type_ids() const { return trainer_types; }

    // ---- export ----
    struct Result
    {
        int species = 0;
        int trainers = 0;
        int trainer_types = 0;
        QStringList missing; //IDs that do not exist in the Essentials project
    };
    // essentials_pbs: PBS folder of an Essentials project to check the IDs (optional).
    // Missing moves / abilities / items are defined from the ROM data.
    // merge: existing files in pbs_dir are merged (same ID replaced, new IDs
    // appended, everything else kept) instead of overwritten
    Result export_pbs(const QString &pbs_dir, const QString &essentials_pbs,
                      bool pokemon, bool trainers, bool merge = false,
                      std::function<void(const QString&,int,int)> progress = nullptr,
                      const QMap<int,QString> &lose_texts = QMap<int,QString>());

    // one line text for a PBS value
    static QString pbs_text(const QString &text);

    // PBS sections ([ID] blocks) of a file content
    struct Section { QString id; QStringList lines; };
    static QList<Section> parse_pbs(const QString &content, QStringList *header);
    static void write_pbs(const QString &file, const QString &content, bool merge);
    // trainer type id -> most used trainer pic (for Graphics/Trainers/<TYPE>.png)
    QMap<QString,int> trainer_type_pics();

    static QString type_id(int type);
    // like type_id, types added by hacks get the internal name of their ROM name
    QString type_id_rom(int type);
    int find_type_names(int needed);
    int find_type_chart();

private:
    QStringList read_names(int offset, int field_len, int count, const QMap<QString,QString> &renames);
    QString move_section(int move, int move_data, int descriptions);
    QString ability_section(int ability);
    QString item_section(int item);
    QString type_section(int type, int chart);
    bool valid_species_info(int e);
    bool valid_learnset(int offset, int format);
    // learnset entries: 0 = u16 (level << 9 | move), 1 = {u8 level; u16 move} (move expansion hacks)
    QList<QPair<int,int>> learnset(int offset);
    QList<QPair<int,int>> learnset_at(int offset, int format);
    bool valid_trainer(int e, bool *has_party);

    GBARom *rom;
    RomAnalysis analysis;
    QStringList species, moves, items, abilities, trainer_types, trainer_type_names;
    int move_count = 0;
    int learnset_format = 0;
    QStringList rom_type_ids; //index >= 18 only
};

#endif // DATAEXPORTER_H
