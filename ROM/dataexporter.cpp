#include "dataexporter.h"

#include "ROM/gbarom.h"
#include "ROM/offsetfinder.h"
#include "ROM/essentialsnames.h"
#include "ROM/gbaimage.h"
#include "ROM/gbapalette.h"

#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <QtMath>

namespace {

void set_utf8(QTextStream &out)
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    out.setCodec("UTF-8");
#else
    out.setEncoding(QStringConverter::Utf8);
#endif
}

// names that were changed after generation III (Essentials uses the new ones)
const QMap<QString,QString> move_renames = {
    {"HIJUMPKICK", "HIGHJUMPKICK"}, {"FAINTATTACK", "FEINTATTACK"},
    {"SMELLINGSALT", "SMELLINGSALTS"}, {"VICEGRIP", "VISEGRIP"},
};
const QMap<QString,QString> item_renames = {
    {"PARLYZHEAL", "PARALYZEHEAL"}, {"XDEFEND", "XDEFENSE"}, {"XSPECIAL", "XSPATK"},
    {"ELIXER", "ELIXIR"}, {"MAXELIXER", "MAXELIXIR"}, {"STICK", "LEEK"},
};
const QMap<QString,QString> no_renames;

// IDs defined in an Essentials PBS file ([ID] sections)
QSet<QString> pbs_ids(const QString &file)
{
    QSet<QString> ids;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return ids;
    QRegularExpression re("^\\[([A-Za-z0-9_]+)\\]");
    while (!f.atEnd())
    {
        QString line = QString::fromUtf8(f.readLine());
        QRegularExpressionMatch m = re.match(line);
        if (m.hasMatch()) ids.insert(m.captured(1));
    }
    return ids;
}

QString proper_case(const QString &name)
{
    // "BULBASAUR" -> "Bulbasaur" (only if the ROM uses upper case names)
    if (name != name.toUpper()) return name;
    QString result;
    bool start = true;
    for (QChar c : name)
    {
        result += start ? c : c.toLower();
        start = !c.isLetter();
    }
    return result;
}

}

DataExporter::DataExporter(GBARom *rom, const RomAnalysis &analysis)
{
    this->rom = rom;
    this->analysis = analysis;
    OffsetFinder f;
    species = RomAnalysis::species_internal_names(rom, analysis.species_names, analysis.species_count);
    items = read_names(analysis.items, 0x2C, analysis.item_count, item_renames);
    int move_names = f.find_move_name_offset(rom);
    move_count = f.count_fixed_names(rom, move_names, 13, 2048) + 1; //MOVE_NONE is "-"
    moves = read_names(move_names, 13, move_count, move_renames);
    int ability_names = rom->read_offset(0x1C0); //GameFreak ROM header: abilityNames
    if (f.count_fixed_names(rom, ability_names, 13, 512) < 20) ability_names = -1;
    abilities = read_names(ability_names, 13, f.count_fixed_names(rom, ability_names, 13, 512), no_renames);
    int classes = analysis.trainer_class_count;
    QStringList class_names;
    for (int i = 0; i < classes; i++)
        class_names << rom->readFixedText(analysis.trainer_class_names + 13*i, 13).trimmed();
    trainer_types = EssentialsNames::internal_names(class_names);
    trainer_type_names = class_names;
}

QStringList DataExporter::read_names(int offset, int field_len, int count, const QMap<QString,QString> &renames)
{
    QStringList names;
    if (offset < 0) return names;
    for (int i = 0; i < count; i++)
        names << rom->readFixedText(offset + field_len*i, qMin(field_len, 14)).trimmed();
    QStringList ids = EssentialsNames::internal_names(names);
    for (QString &id : ids)
        if (renames.contains(id)) id = renames.value(id);
    if (!ids.isEmpty()) ids[0] = ""; //index 0 is always "none"
    return ids;
}

QString DataExporter::type_id_rom(int type)
{
    if (type < 18) return type_id(type);
    if (rom_type_ids.isEmpty())
    {
        int table = find_type_names(qMax(19, type + 1));
        QStringList names;
        for (int i = 0; table >= 0 && i < 64; i++)
            names << rom->readFixedText(table + 7*i, 7).trimmed();
        rom_type_ids = EssentialsNames::internal_names(names);
        if (rom_type_ids.isEmpty()) rom_type_ids << "";
    }
    if (type < rom_type_ids.count() && !rom_type_ids.at(type).isEmpty()) return rom_type_ids.at(type);
    return type_id(type);
}

int DataExporter::find_type_names(int needed)
{
    // gTypeNames: u8[NUMBER_OF_MON_TYPES][7], the smallest table with enough names
    OffsetFinder f;
    int best = -1, best_n = 1 << 30;
    for (int p = 0; p + 7*needed < rom->size(); p += 4)
    {
        int n = f.count_fixed_names(rom, p, 7, 64);
        if (n >= needed && n < best_n && f.count_fixed_names(rom, p - 7, 7, 1) == 0) { best_n = n; best = p; }
        if (n > 0) p += 4*((7*n)/4);
    }
    return best;
}

int DataExporter::find_type_chart()
{
    // gTypeEffectiveness: {attacker, defender, multiplier (0, 5, 20)} ...,
    // TYPE_FORESIGHT (0xFE) separator, TYPE_ENDTABLE (0xFF)
    for (int p = 0; p + 300 < rom->size(); p += 4)
    {
        int n = 0;
        bool ok = true;
        while (ok && n < 1000)
        {
            int a = rom->read8bit(p + 3*n), d = rom->read8bit(p + 3*n + 1), m = rom->read8bit(p + 3*n + 2);
            if (a == 0xFF) break;
            if (a == 0xFE) { n++; continue; }
            if (a >= 64 || d >= 64 || (m != 0 && m != 5 && m != 20)) ok = false;
            else n++;
        }
        if (ok && n >= 50) return p;
    }
    return -1;
}

QString DataExporter::type_section(int type, int chart)
{
    QStringList weak, resist, immune;
    for (int n = 0; chart >= 0 && n < 1000; n++)
    {
        int a = rom->read8bit(chart + 3*n), d = rom->read8bit(chart + 3*n + 1), m = rom->read8bit(chart + 3*n + 2);
        if (a == 0xFF) break;
        if (a == 0xFE || d != type) continue;
        QString id = type_id_rom(a);
        if (m == 20) weak << id; else if (m == 5) resist << id; else if (m == 0) immune << id;
    }
    QStringList names;
    int table = find_type_names(qMax(19, type + 1));
    QString name = table >= 0 ? proper_case(rom->readFixedText(table + 7*type, 7).trimmed()) : type_id_rom(type);
    QStringList l;
    l << "#-------------------------------" << "[" + type_id_rom(type) + "]" << "Name = " + name
      << "IconPosition = " + QString::number(type) << QString("IsSpecialType = %1").arg(type > 9 ? "true" : "false");
    if (!weak.isEmpty()) l << "Weaknesses = " + weak.join(",");
    if (!resist.isEmpty()) l << "Resistances = " + resist.join(",");
    if (!immune.isEmpty()) l << "Immunities = " + immune.join(",");
    return l.join("\n") + "\n";
}

QString DataExporter::type_id(int type)
{
    // TYPE_* (include/constants/pokemon.h), same order as the Essentials types
    static const char *types[] = {"NORMAL", "FIGHTING", "FLYING", "POISON", "GROUND", "ROCK", "BUG", "GHOST",
                                  "STEEL", "QMARKS", "FIRE", "WATER", "GRASS", "ELECTRIC", "PSYCHIC", "ICE",
                                  "DRAGON", "DARK"};
    if (type >= 0 && type < 18) return types[type];
    return QString("TYPE%1").arg(type);
}

// =====================================================================
// tables
// =====================================================================

bool DataExporter::valid_species_info(int e)
{
    // struct SpeciesInfo (0x1C bytes), SPECIES_NONE / unused entries are zero
    bool zero = true;
    for (int i = 0; i < 0x1C && zero; i++)
        if (rom->read8bit(e+i) != 0) zero = false;
    if (zero) return true;
    if (rom->read8bit(e) == 0) return false;                        //base hp
    if (rom->read8bit(e+6) > 31 || rom->read8bit(e+7) > 31) return false; //types
    if (rom->read8bit(e+0x13) > 5) return false;                    //growth rate
    if (rom->read8bit(e+0x14) > 15 || rom->read8bit(e+0x15) > 15) return false; //egg groups
    if ((rom->read8bit(e+0x19) & 0x7F) > 15) return false;          //body color
    return true;
}

int DataExporter::count_species_info(int offset)
{
    // entry 0 (SPECIES_NONE) is not used, some hacks store something there
    int n = 1;
    if (offset < 0) return 0;
    while (n < 4096 && valid_species_info(offset + 0x1C*n))
        n++;
    return n;
}

int DataExporter::find_species_info()
{
    int species_count = analysis.species_count;
    int offset = rom->read_offset(0x1BC); //GameFreak ROM header: speciesInfo
    if (count_species_info(offset) >= species_count * 9 / 10)
        return offset;
    // structural: entry 1 is a valid species
    int best = -1, best_n = 0;
    for (int p = 0; p + 0x1C*3 < rom->size(); p += 4)
    {
        if (rom->read8bit(p+0x1C) == 0 || !valid_species_info(p+0x1C) || !valid_species_info(p+0x38)) continue;
        int n = count_species_info(p);
        if (n > best_n) { best_n = n; best = p; }
    }
    return best_n >= species_count * 9 / 10 ? best : -1;
}

bool DataExporter::valid_learnset(int offset, int format)
{
    if (offset < 0) return false;
    if (format == 0)
    {
        // u16 (level << 9 | move), terminated by 0xFFFF
        if (offset & 1) return false;
        for (int i = 0; i < 64; i++)
        {
            int v = rom->read16bit(offset + 2*i);
            if (v == 0xFFFF) return true; //empty learnsets exist (placeholder species)
            int level = v >> 9, move = v & 0x1FF;
            if (level == 0 || level > 100 || move == 0 || move >= move_count) return false;
        }
        return false;
    }
    // {u8 level; u16 move}, terminated by level 0xFE / 0xFF
    for (int i = 0; i < 64; i++)
    {
        int level = rom->read8bit(offset + 3*i);
        if (level == 0xFE || level == 0xFF) return true;
        int move = rom->read16bit(offset + 3*i + 1);
        if (level > 100 || move == 0 || move >= move_count) return false;
    }
    return false;
}

QList<QPair<int,int>> DataExporter::learnset(int offset)
{
    return learnset_at(offset, learnset_format);
}

QList<QPair<int,int>> DataExporter::learnset_at(int offset, int format)
{
    QList<QPair<int,int>> list; //level, move
    for (int i = 0; offset >= 0 && i < 64; i++)
    {
        if (format == 0)
        {
            int v = rom->read16bit(offset + 2*i);
            if (v == 0xFFFF) break;
            list << QPair<int,int>(v >> 9, v & 0x1FF);
        }
        else
        {
            int level = rom->read8bit(offset + 3*i);
            if (level == 0xFE || level == 0xFF) break;
            list << QPair<int,int>(level, rom->read16bit(offset + 3*i + 1));
        }
    }
    return list;
}

int DataExporter::find_learnsets()
{
    // gLevelUpLearnsets: one pointer per species to a valid learnset.
    // Placeholder species may have empty learnsets, species 1 never has one.
    int species_count = analysis.species_count;
    int needed = species_count * 9 / 10;
    for (int format = 0; format < 2; format++)
    {
        QHash<int,int> cache; //0 invalid, 1 empty, 2 moves
        auto state = [&](int pos) {
            int t = rom->read_offset(pos);
            if (t < 0) return 0;
            auto it = cache.find(t);
            if (it != cache.end()) return it.value();
            int v = !valid_learnset(t, format) ? 0 : (learnset_at(t, format).isEmpty() ? 1 : 2);
            cache.insert(t, v);
            return v;
        };
        for (int p = 0; p + 4*needed < rom->size(); p += 4)
        {
            if (state(p) == 0 || (p >= 4 && state(p-4) != 0)) continue;
            int n = 0, filled = 0, first_filled = -1;
            int v;
            while (n < 4096 && (v = state(p + 4*n)) != 0)
            {
                if (v == 2) { filled++; if (first_filled < 0) first_filled = n; }
                n++;
            }
            if (n >= needed && filled >= species_count / 2)
            {
                learnset_format = format;
                // the table starts at species 0 (empty or not), species 1 has moves
                int start = first_filled <= 1 ? 0 : first_filled - 1;
                if (first_filled == 1 && n > species_count) start = 1; //an empty pointer before the table
                return p + 4*start;
            }
            p += 4*qMax(0, n-1);
        }
    }
    return -1;
}

int DataExporter::find_evolutions(int *stride)
{
    // gEvolutionTable[species][EVOS_PER_MON = 5] of struct Evolution
    // { u16 method; u16 param; u16 targetSpecies; } (padded to 8 bytes)
    int species_count = analysis.species_count;
    for (int s : {8, 6})
    {
        int row = 5*s;
        auto valid_evo = [&](int e, bool *used) {
            int method = rom->read16bit(e), target = rom->read16bit(e+4);
            *used = method != 0;
            if (method == 0) return rom->read16bit(e+2) == 0 && target == 0;
            return method <= 31 && target > 0 && target < species_count;
        };
        for (int p = 0; p + row*species_count < rom->size(); p += 2)
        {
            // species 0 has no evolution, some of the first species evolve
            bool zero = true;
            for (int i = 0; i < row && zero; i += 2)
                if (rom->read16bit(p+i) != 0) zero = false;
            if (!zero) continue;
            int early = 0;
            bool used;
            for (int sp = 1; sp <= 10; sp++)
                if (valid_evo(p + row*sp, &used) && used) early++;
            if (early < 3) continue;
            bool ok = true;
            int used_count = 0;
            for (int i = 0; i < species_count*5 && ok; i++)
            {
                if (!valid_evo(p + s*i, &used)) ok = false;
                if (used) used_count++;
            }
            if (ok && used_count >= 50)
            {
                if (stride) *stride = s;
                return p;
            }
        }
    }
    return -1;
}

int DataExporter::find_national_dex_table()
{
    // sSpeciesToNationalPokedexNum[species - 1]: starts with 1, 2, 3 ...
    for (int p = 0; p + 64 < rom->size(); p += 2)
    {
        bool identity = true;
        for (int i = 0; i < 30 && identity; i++)
            if (rom->read16bit(p + 2*i) != i + 1) identity = false;
        if (identity) return p;
    }
    return -1;
}

int DataExporter::count_dex_entries(int offset, int stride)
{
    // struct PokedexEntry: categoryName[12], height, weight, description ...
    // FRLG 0x24 bytes (with unusedDescription), RSE 0x20 bytes
    int n = 0;
    if (offset < 0) return 0;
    while (n < 2048)
    {
        int e = offset + stride*n;
        if (!rom->isText(e, 1, 11)) break;
        int desc = rom->read_offset(e + 0x10);
        if (desc < 0 || !rom->isText(desc, 1, 400, true)) break;
        if (rom->read16bit(e + 0x0C) > 2000) break;
        n++;
    }
    return n;
}

int DataExporter::find_dex_entries(int *stride)
{
    int best = -1, best_n = 0, best_stride = 0x24;
    for (int st : {0x24, 0x20})
    {
        for (int p = 0; p + st*4 < rom->size(); p += 4)
        {
            if (!rom->isText(p, 1, 11) || rom->read_offset(p + 0x10) < 0) continue;
            if (p >= st && count_dex_entries(p - st, st) > 0) continue;
            int n = count_dex_entries(p, st);
            if (n > best_n) { best_n = n; best = p; best_stride = st; }
            if (n > 0) p += st*(n-1);
        }
    }
    if (stride) *stride = best_stride;
    return best_n >= 100 ? best : -1;
}

bool DataExporter::valid_trainer(int e, bool *has_party)
{
    // struct Trainer (0x28 bytes)
    *has_party = false;
    int flags = rom->read8bit(e);
    if (flags > 3) return false;
    if (rom->read8bit(e+1) >= qMax(1, analysis.trainer_class_count) + 8) return false;
    if (rom->read8bit(e+3) >= qMax(1, analysis.trainer_pic_count) + 8) return false;
    if (rom->read8bit(e+0x18) > 1) return false;               //doubleBattle
    int size = rom->read8bit(e+0x20);
    if (size > 6) return false;
    if (size == 0) return rom->is_null(e+0x24) || rom->read_offset(e+0x24) >= 0;
    int party = rom->read_offset(e+0x24);
    if (party < 0) return false;
    int species = rom->read16bit(party+4), level = rom->read8bit(party+2);
    if (species == 0 || species >= analysis.species_count || level == 0) return false; //hacks use levels > 100
    *has_party = true;
    return true;
}

int DataExporter::count_trainers(int offset, int *with_party)
{
    int n = 0, parties = 0;
    bool party;
    if (offset < 0) return 0;
    while (n < 4096 && valid_trainer(offset + 0x28*n, &party))
    {
        if (party) parties++;
        n++;
    }
    if (with_party) *with_party = parties;
    return n;
}

QList<TrainerBattleId> DataExporter::trainer_battle_ids()
{
    int table = find_trainers();
    int count = count_trainers(table);
    QList<TrainerBattleId> ids;
    for (int i = 0; i < count; i++)
        ids << TrainerBattleId();
    QMap<QString,int> versions;
    for (int i = 1; table >= 0 && i < count; i++)
    {
        int e = table + 0x28*i;
        int c = rom->read8bit(e+1);
        if (rom->read8bit(e+0x20) == 0 || rom->read_offset(e+0x24) < 0 || c >= trainer_types.count() || trainer_types.at(c).isEmpty())
            continue;
        QString name = proper_case(rom->readFixedText(e+4, 12).trimmed());
        if (name.isEmpty()) name = "Trainer";
        name.replace(",", " ");
        QString key = trainer_types.at(c) + "," + name;
        int version = versions.value(key, 0);
        versions.insert(key, version + 1);
        ids[i].type = trainer_types.at(c);
        ids[i].name = name;
        ids[i].version = version;
    }
    return ids;
}

int DataExporter::find_trainers()
{
    int best = -1, best_parties = 0;
    bool party;
    for (int p = 0; p + 0x28*4 < rom->size(); p += 4)
    {
        // start of the table: TRAINER_NONE (no party) or a trainer after something invalid
        if (!valid_trainer(p + 0x28, &party) || !party) continue;
        if (!valid_trainer(p, &party)) continue;
        if (party && p >= 0x28 && valid_trainer(p - 0x28, &party)) continue;
        int parties = 0;
        int n = count_trainers(p, &parties);
        if (parties > best_parties) { best_parties = parties; best = p; }
        if (n > 1) p += 0x28*(n-1);
    }
    return best_parties >= 30 ? best : -1;
}

int DataExporter::find_trainer_money()
{
    // gTrainerMoneyTable: { u8 classId; u8 value; } padded to 4 bytes,
    // distinct classes, terminated by class 0xFF
    int best = -1, best_n = 0;
    for (int p = 0; p + 64 < rom->size(); p += 4)
    {
        int n = 0;
        QSet<int> seen;
        while (n < 256)
        {
            int e = p + 4*n;
            int c = rom->read8bit(e), v = rom->read8bit(e+1);
            if (c == 0xFF) break;
            if (v == 0 || rom->read16bit(e+2) != 0 || c >= analysis.trainer_class_count + 8 || seen.contains(c)) { n = -1; break; }
            seen.insert(c);
            n++;
        }
        if (n > best_n) { best_n = n; best = p; }
        if (n > 0) p += 4*n;
    }
    return best_n >= 10 ? best : -1;
}

QMap<QString,int> DataExporter::trainer_type_pics()
{
    QMap<QString,int> result;
    int table = find_trainers();
    int count = count_trainers(table);
    QMap<int, QMap<int,int>> votes; //class -> pic -> count
    for (int i = 1; i < count; i++)
        votes[rom->read8bit(table + 0x28*i + 1)][rom->read8bit(table + 0x28*i + 3)]++;
    for (auto it = votes.begin(); it != votes.end(); ++it)
    {
        if (it.key() >= trainer_types.count() || trainer_types.at(it.key()).isEmpty()) continue;
        int best = -1, best_n = 0;
        for (auto p = it.value().begin(); p != it.value().end(); ++p)
            if (p.value() > best_n) { best_n = p.value(); best = p.key(); }
        result.insert(trainer_types.at(it.key()), best);
    }
    return result;
}

// =====================================================================
// export
// =====================================================================

// ---------------- machines, tutors, egg moves, habitats, berries, item icons ----------------

const QVector<int> &DataExporter::pointer_targets()
{
    if (!targets_done)
    {
        targets = OffsetFinder::pointer_targets(rom);
        targets_done = true;
    }
    return targets;
}

int DataExporter::tm_item_count() const
{
    static const QRegularExpression re("^(TM|HM)\\d+$");
    int n = 0;
    for (const QString &name : items)
        if (re.match(name).hasMatch()) n++;
    return n;
}

QList<int> DataExporter::find_tm_moves()
{
    if (tm_moves_done) return tm_moves_cache;
    tm_moves_done = true;
    int n = tm_item_count();
    if (n < 2) return tm_moves_cache;
    int words = rom->size() / 2;
    const unsigned char *d = (const unsigned char*)rom->rom_data.constData();
    auto word = [&](int i) { return d[2*i] | d[2*i+1] << 8; };
    // maximal runs of valid moves with exactly n distinct moves
    QList<int> candidates;
    int run = 0;
    for (int i = 0; i <= words; i++)
    {
        int v = i < words ? word(i) : 0;
        if (v > 0 && v < move_count) { run++; continue; }
        if (run == n)
        {
            int s = i - n;
            QSet<int> distinct;
            for (int k = 0; k < n; k++) distinct.insert(word(s + k));
            if (distinct.count() == n) candidates << s;
        }
        run = 0;
    }
    QList<int> best;
    for (int c : candidates)
    {
        QList<int> group;
        for (int o : candidates)
        {
            int same = 0;
            for (int k = 0; k < n; k++)
                if (word(c + k) == word(o + k)) same++;
            if (5*same >= 4*n) group << o;
        }
        if (group.count() > best.count()) best = group;
    }
    if (best.isEmpty()) return tm_moves_cache;
    for (int k = 0; k < n; k++)
        tm_moves_cache << word(best.last() + k);
    return tm_moves_cache;
}

quint64 DataExporter::tm_learnset(int table, int sp)
{
    return (quint64)(quint32)rom->read32bit(table + 8*sp) | (quint64)(quint32)rom->read32bit(table + 8*sp + 4) << 32;
}

int DataExporter::find_tm_learnsets()
{
    if (tm_learnsets_cache != -2) return tm_learnsets_cache;
    tm_learnsets_cache = -1;
    int n = find_tm_moves().count();
    int count = analysis.species_count;
    if (n < 2 || n > 64 || count < 2) return -1;
    quint64 full = n == 64 ? ~(quint64)0 : ((quint64)1 << n) - 1;
    int best = -1, best_score = 0;
    for (int t : pointer_targets())
    {
        if (t % 4 || t + 8*count > rom->size() || rom->read32bit(t) != 0 || rom->read32bit(t+4) != 0) continue;
        quint64 all_bits = 0;
        QSet<quint64> values;
        bool ok = true;
        for (int sp = 1; sp < count; sp++)
        {
            quint64 v = tm_learnset(t, sp);
            if (v & ~full) { ok = false; break; }
            all_bits |= v;
            values.insert(v);
        }
        if (ok && all_bits == full && values.count() > best_score)
        {
            best = t;
            best_score = values.count();
        }
    }
    tm_learnsets_cache = best;
    return best;
}

int DataExporter::find_tutors(QList<int> *moves, int *entry_size)
{
    moves->clear();
    *entry_size = 0;
    int count = analysis.species_count;
    int tm = find_tm_learnsets();
    if (tm < 0) return -1;
    const QVector<int> &list = pointer_targets();
    QSet<int> target_set(list.begin(), list.end());
    QVector<bool> has_tm(count);
    for (int sp = 0; sp < count; sp++) has_tm[sp] = tm_learnset(tm, sp) != 0;
    int best = -1, best_score = 0;
    for (int t : list)
        for (int size : {4, 2})
        {
            if (t % size || t + size*count > rom->size()) continue;
            auto rd = [&](int p) { return size == 4 ? (quint32)rom->read32bit(p) : (quint32)rom->read16bit(p); };
            if (rd(t) != 0) continue;
            quint32 bits = 0;
            int agree = 0;
            for (int sp = 1; sp < count; sp++)
            {
                quint32 v = rd(t + size*sp);
                bits |= v;
                if ((v != 0) == has_tm[sp]) agree++;
            }
            int k = 0;
            while (k < 32 && (bits >> k)) k++;
            if (k < 4 || (quint64)bits != ((quint64)1 << k) - 1 || agree <= best_score) continue;
            for (int pad : {0, 2})
            {
                int start = t - pad - 2*k;
                if (!target_set.contains(start) || (pad && rom->read16bit(t - 2) != 0)) continue;
                QList<int> m;
                QSet<int> distinct;
                bool ok = true;
                for (int i = 0; i < k; i++)
                {
                    int v = rom->read16bit(start + 2*i);
                    if (v <= 0 || v >= move_count) ok = false;
                    m << v;
                    distinct.insert(v);
                }
                if (ok && distinct.count() == k)
                {
                    best = t;
                    best_score = agree;
                    *moves = m;
                    *entry_size = size;
                    break;
                }
            }
        }
    return best;
}

QMap<int, QList<int>> DataExporter::find_egg_moves()
{
    int count = analysis.species_count;
    QMap<int, QList<int>> best;
    for (int t : pointer_targets())
    {
        if (t % 2) continue;
        int first = rom->read16bit(t);
        if (!(first > 20000 && first < 20000 + count)) continue;
        QMap<int, QList<int>> result;
        int current = -1;
        bool ok = true;
        for (int p = t; p + 2 <= rom->size(); p += 2)
        {
            int v = rom->read16bit(p);
            if (v == 0xFFFF) break;
            if (v > 20000 && v < 20000 + count)
            {
                current = v - 20000;
                result[current];
            }
            else if (v > 0 && v < move_count)
                result[current] << v;
            else
            {
                ok = false;
                break;
            }
        }
        if (ok && result.count() >= 20 && result.count() > best.count())
            best = result;
    }
    return best;
}

QMap<int, QString> DataExporter::find_habitats()
{
    // FRLG Pokedex categories in the order of gDexCategories = Essentials habitats
    static const QStringList habitats = {"Grassland", "Forest", "WatersEdge", "Sea", "Cave", "Mountain",
                                         "RoughTerrain", "Urban", "Rare"};
    int count = analysis.species_count;
    auto page_species = [&](int p, QList<int> *species) {
        int list = rom->read_offset(p);
        int n = rom->read8bit(p+4);
        if (list < 0 || n < 1 || n > 4 || rom->read8bit(p+5) || rom->read16bit(p+6)) return false;
        for (int i = 0; i < n; i++)
        {
            int s = rom->read16bit(list + 2*i);
            if (s <= 0 || s >= count) return false;
            *species << s;
        }
        return true;
    };
    auto category = [&](int e, QList<int> *species) {
        int pages = rom->read_offset(e);
        int n = rom->read8bit(e+4);
        if (pages < 0 || n == 0 || rom->read8bit(e+5) || rom->read16bit(e+6)) return false;
        for (int i = 0; i < n; i++)
            if (!page_species(pages + 8*i, species)) return false;
        return true;
    };
    for (int t : pointer_targets())
    {
        if (t % 4 || t + 8*habitats.count() > rom->size()) continue;
        QMap<int, QString> result;
        bool ok = true;
        for (int i = 0; i < habitats.count() && ok; i++)
        {
            QList<int> species;
            ok = category(t + 8*i, &species);
            if (ok)
                for (int s : species)
                    if (!result.contains(s)) result.insert(s, habitats.at(i));
        }
        if (ok && result.count() >= 100) return result;
    }
    return QMap<int, QString>();
}

bool DataExporter::valid_berry(int e)
{
    QByteArray name = rom->read_bytes(e, 7);
    int end = name.indexOf((char)0xFF);
    if (end < 1) return false;
    for (int i = 0; i < end; i++)
        if (name.at(i) == 0) return false;
    return rom->read8bit(e+7) >= 1 && rom->read8bit(e+7) <= 5 && rom->read8bit(e+0xB) > 0
           && rom->read8bit(e+0xB) <= rom->read8bit(e+0xA)
           && rom->read_offset(e+0xC) >= 0 && rom->read_offset(e+0x10) >= 0 && rom->read8bit(e+0x14) > 0;
}

QList<DataExporter::Berry> DataExporter::find_berries()
{
    int best = -1, best_n = 0;
    for (int t : pointer_targets())
    {
        if (t % 4) continue;
        int n = 0;
        while (t + 0x1C*(n + 1) <= rom->size() && valid_berry(t + 0x1C*n)) n++;
        if (n > best_n) { best = t; best_n = n; }
    }
    QList<Berry> result;
    if (best_n < 10) return result;
    for (int i = 0; i < best_n; i++)
    {
        int e = best + 0x1C*i;
        result << Berry{rom->readFixedText(e, 7).trimmed(), rom->read8bit(e+0x14), rom->read8bit(e+0xB), rom->read8bit(e+0xA)};
    }
    return result;
}

int DataExporter::find_item_icons(int *count)
{
    auto lz_size = [&](int p) { return p >= 0 && rom->read8bit(p) == 0x10 ? rom->read24bit(p+1) : -1; };
    auto counter = [&](int p) {
        int n = 0;
        while (n < 4096 && lz_size(rom->read_offset(p + 8*n)) == 0x120 && lz_size(rom->read_offset(p + 8*n + 4)) == 0x20)
            n++;
        return n;
    };
    QList<int> tables = OffsetFinder().find_longest_tables(rom, counter, 20, 1);
    *count = tables.isEmpty() ? 0 : counter(tables.first());
    return tables.isEmpty() ? -1 : tables.first();
}

int DataExporter::export_item_icons(const QString &folder, bool scale)
{
    int n = 0;
    int table = find_item_icons(&n);
    if (table < 0) return 0;
    QDir().mkpath(folder);
    int written = 0;
    for (int i = 0; i < n; i++)
    {
        QString name;
        if (i == 0) name = "000";
        else if (i < items.count()) name = items.at(i);
        else if (i == items.count()) name = "back";
        else break;
        if (name.isEmpty()) continue;
        GBAPalette pal(rom, rom->read_offset(table + 8*i + 4), true);
        QImage img = GBAImage(rom, &pal, rom->read_offset(table + 8*i)).toImage(24, 24);
        if (scale) img = img.scaled(48, 48);
        img.save(folder + name + ".png");
        written++;
    }
    return written;
}

DataExporter::Result DataExporter::export_pbs(const QString &pbs_dir, const QString &essentials_pbs,
                                              bool pokemon, bool trainers, bool merge,
                                              std::function<void(const QString&,int,int)> progress,
                                              const QMap<int,QString> &lose_texts)
{
    Result result;
    QString out = pbs_dir;
    if (!out.endsWith('/')) out += '/';
    QDir().mkpath(out);
    QString ess = essentials_pbs;
    if (!ess.isEmpty() && !ess.endsWith('/')) ess += '/';

    // known IDs of the Essentials project (to report missing ones)
    QSet<QString> known_moves, known_items, known_abilities, known_species, known_types;
    if (!ess.isEmpty())
    {
        known_moves = pbs_ids(ess + "moves.txt");
        known_items = pbs_ids(ess + "items.txt");
        known_abilities = pbs_ids(ess + "abilities.txt");
        known_species = pbs_ids(ess + "pokemon.txt");
        known_types = pbs_ids(ess + "types.txt");
    }
    QSet<QString> missing;
    auto check = [&](const QSet<QString> &known, const QString &kind, const QString &id) {
        if (!known.isEmpty() && !id.isEmpty() && !known.contains(id)) missing.insert(kind + " " + id);
        return id;
    };
    auto item = [&](int i) { return i > 0 && i < items.count() ? check(known_items, "item", items.at(i)) : QString(); };
    auto move = [&](int i) { return i > 0 && i < moves.count() ? check(known_moves, "move", moves.at(i)) : QString(); };
    auto ability = [&](int i) { return i > 0 && i < abilities.count() ? check(known_abilities, "ability", abilities.at(i)) : QString(); };
    auto mon = [&](int i) { return i > 0 && i < species.count() ? species.at(i) : QString(); };

    // ---------------- pokemon.txt ----------------
    if (pokemon)
    {
        if (progress) progress("Reading species data", 0, 2);
        int info = find_species_info();
        int learnsets = find_learnsets();
        int evo_stride = 8;
        int evolutions = find_evolutions(&evo_stride);
        int natdex = find_national_dex_table();
        int dex_stride = 0x24;
        int dex = find_dex_entries(&dex_stride);
        int dex_count = count_dex_entries(dex, dex_stride);
        QList<int> tm_moves = find_tm_moves();
        int tm_learnsets = find_tm_learnsets();
        QList<int> tutor_moves;
        int tutor_size = 0;
        int tutor_learnsets = find_tutors(&tutor_moves, &tutor_size);
        QMap<int, QList<int>> egg_moves = find_egg_moves();
        QMap<int, QString> habitats = find_habitats();
        // last national dex number of each generation
        static const QList<int> generation_ends = {151, 251, 386, 493, 649, 721, 809, 905};

        QString content;
        if (info >= 0)
        {
            QTextStream s(&content);
            s << "# See the documentation on the wiki to learn how to edit this file.\n";
            static const char *genders[] = {"AlwaysMale", "FemaleOneEighth", "Female25Percent", "Female50Percent", "Female75Percent", "AlwaysFemale", "Genderless"};
            static const char *growth[] = {"Medium", "Erratic", "Fluctuating", "Parabolic", "Fast", "Slow"};
            static const char *eggs[] = {"Undiscovered", "Monster", "Water1", "Bug", "Flying", "Field", "Fairy", "Grass", "Humanlike",
                                         "Water3", "Mineral", "Amorphous", "Water2", "Ditto", "Dragon", "Undiscovered"};
            static const char *colors[] = {"Red", "Blue", "Yellow", "Green", "Black", "Brown", "Purple", "Gray", "White", "Pink"};
            static const char *stats[] = {"HP", "ATTACK", "DEFENSE", "SPEED", "SPECIAL_ATTACK", "SPECIAL_DEFENSE"};
            // EVO_* (include/constants/pokemon.h) -> Essentials evolution methods, true = has a parameter
            static const QList<QPair<QString,int>> evo_methods = {
                {"", 0}, {"Happiness", 0}, {"HappinessDay", 0}, {"HappinessNight", 0}, {"Level", 1}, {"Trade", 0},
                {"TradeItem", 2}, {"Item", 2}, {"AttackGreater", 1}, {"AtkDefEqual", 1}, {"DefenseGreater", 1},
                {"Silcoon", 1}, {"Cascoon", 1}, {"Ninjask", 1}, {"Shedinja", 1}, {"Beauty", 1}};

            for (int sp = 1; sp < species.count(); sp++)
            {
                if (species.at(sp).isEmpty()) continue;
                int e = info + 0x1C*sp;
                if (rom->read8bit(e) == 0) continue;
                QString name = proper_case(rom->readFixedText(analysis.species_names + 11*sp, 11).trimmed());
                s << "#-------------------------------\n";
                s << "[" << species.at(sp) << "]\n";
                s << "Name = " << name << "\n";
                int t1 = rom->read8bit(e+6), t2 = rom->read8bit(e+7);
                QString type1 = check(known_types, "type", type_id_rom(t1)), type2 = check(known_types, "type", type_id_rom(t2));
                s << "Types = " << type1 << (t2 != t1 ? "," + type2 : QString()) << "\n";
                s << QString("BaseStats = %1,%2,%3,%4,%5,%6\n").arg(rom->read8bit(e)).arg(rom->read8bit(e+1))
                     .arg(rom->read8bit(e+2)).arg(rom->read8bit(e+3)).arg(rom->read8bit(e+4)).arg(rom->read8bit(e+5));
                int g = rom->read8bit(e+0x10);
                int gi = g == 0 ? 0 : g == 254 ? 5 : g == 255 ? 6 : g < 47 ? 1 : g < 95 ? 2 : g < 159 ? 3 : 4;
                s << "GenderRatio = " << genders[gi] << "\n";
                s << "GrowthRate = " << growth[qMin(5, rom->read8bit(e+0x13))] << "\n";
                s << "BaseExp = " << rom->read8bit(e+9) << "\n";
                int ev = rom->read16bit(e+0x0A);
                QStringList evs;
                for (int i = 0; i < 6; i++)
                    if ((ev >> (2*i)) & 3) evs << stats[i] << QString::number((ev >> (2*i)) & 3);
                if (!evs.isEmpty()) s << "EVs = " << evs.join(",") << "\n";
                s << "CatchRate = " << rom->read8bit(e+8) << "\n";
                s << "Happiness = " << rom->read8bit(e+0x12) << "\n";
                QStringList abil;
                for (int i = 0; i < 2; i++)
                {
                    QString a = ability(rom->read8bit(e+0x16+i));
                    if (!a.isEmpty() && !abil.contains(a)) abil << a;
                }
                if (!abil.isEmpty()) s << "Abilities = " << abil.join(",") << "\n";

                if (learnsets >= 0)
                {
                    QStringList list;
                    for (const QPair<int,int> &lm : learnset(rom->read_offset(learnsets + 4*sp)))
                    {
                        QString m = move(lm.second);
                        if (!m.isEmpty()) list << QString::number(lm.first) << m;
                    }
                    if (!list.isEmpty()) s << "Moves = " << list.join(",") << "\n";
                }
                QSet<QString> tutor;
                if (tm_learnsets >= 0)
                {
                    quint64 bits = tm_learnset(tm_learnsets, sp);
                    for (int i = 0; i < tm_moves.count(); i++)
                        if ((bits >> i) & 1) tutor.insert(move(tm_moves.at(i)));
                }
                if (tutor_learnsets >= 0)
                {
                    quint32 bits = tutor_size == 4 ? (quint32)rom->read32bit(tutor_learnsets + 4*sp)
                                                   : (quint32)rom->read16bit(tutor_learnsets + 2*sp);
                    for (int i = 0; i < tutor_moves.count(); i++)
                        if ((bits >> i) & 1) tutor.insert(move(tutor_moves.at(i)));
                }
                tutor.remove(QString());
                if (!tutor.isEmpty())
                {
                    QStringList sorted(tutor.begin(), tutor.end());
                    sorted.sort();
                    s << "TutorMoves = " << sorted.join(",") << "\n";
                }
                QSet<QString> egg;
                for (int m : egg_moves.value(sp)) egg.insert(move(m));
                egg.remove(QString());
                if (!egg.isEmpty())
                {
                    QStringList sorted(egg.begin(), egg.end());
                    sorted.sort();
                    s << "EggMoves = " << sorted.join(",") << "\n";
                }
                QStringList egg_groups;
                for (int i = 0; i < 2; i++)
                {
                    QString eg = eggs[qMin(15, rom->read8bit(e+0x14+i))];
                    if (!egg_groups.contains(eg)) egg_groups << eg;
                }
                s << "EggGroups = " << egg_groups.join(",") << "\n";
                s << "HatchSteps = " << rom->read8bit(e+0x11) * 256 << "\n";

                // pokedex data (indexed by the national dex number)
                int dexnum = natdex >= 0 ? rom->read16bit(natdex + 2*(sp-1)) : -1;
                if (dex >= 0 && dexnum > 0 && dexnum < dex_count)
                {
                    int d = dex + dex_stride*dexnum;
                    s << "Height = " << QString::number(rom->read16bit(d+0x0C) / 10.0, 'f', 1) << "\n";
                    s << "Weight = " << QString::number(rom->read16bit(d+0x0E) / 10.0, 'f', 1) << "\n";
                    s << "Color = " << colors[qMin(9, rom->read8bit(e+0x19) & 0x7F)] << "\n";
                    if (habitats.contains(sp)) s << "Habitat = " << habitats.value(sp) << "\n";
                    s << "Category = " << proper_case(rom->readFixedText(d, 12).trimmed()) << "\n";
                    QStringList text;
                    for (const QStringList &para : rom->readMessage(rom->read_offset(d+0x10)))
                        text << para.join(" ");
                    s << "Pokedex = " << text.join(" ").simplified() << "\n";
                }
                else
                {
                    s << "Height = 1.0\nWeight = 10.0\n";
                    s << "Color = " << colors[qMin(9, rom->read8bit(e+0x19) & 0x7F)] << "\n";
                    if (habitats.contains(sp)) s << "Habitat = " << habitats.value(sp) << "\n";
                }
                if (dexnum > 0)
                    for (int g = 0; g < generation_ends.count(); g++)
                        if (dexnum <= generation_ends.at(g))
                        {
                            s << "Generation = " << g + 1 << "\n";
                            break;
                        }
                QString common = item(rom->read16bit(e+0x0C)), rare = item(rom->read16bit(e+0x0E));
                if (!common.isEmpty() && common == rare) s << "WildItemUncommon = " << common << "\n";
                else
                {
                    if (!common.isEmpty()) s << "WildItemCommon = " << common << "\n";
                    if (!rare.isEmpty()) s << "WildItemRare = " << rare << "\n";
                }

                if (evolutions >= 0)
                {
                    QStringList evos; //Essentials: TARGET,Method[,Param],...
                    for (int i = 0; i < 5; i++)
                    {
                        int ev_e = evolutions + evo_stride*(5*sp + i);
                        int method = rom->read16bit(ev_e), param = rom->read16bit(ev_e+2), target = rom->read16bit(ev_e+4);
                        if (method == 0 || mon(target).isEmpty()) continue;
                        QString part = mon(target) + ",";
                        if (method >= evo_methods.count())
                            part += QString("Method%1,%2").arg(method).arg(param);
                        else
                        {
                            part += evo_methods.at(method).first;
                            if (evo_methods.at(method).second == 1) part += "," + QString::number(param);
                            else if (evo_methods.at(method).second == 2) part += "," + item(param);
                        }
                        evos << part;
                    }
                    if (!evos.isEmpty()) s << "Evolutions = " << evos.join(",") << "\n";
                }
                result.species++;
            }
            s.flush();
            write_pbs(out + "pokemon.txt", content, merge);
        }

        // berry_plants.txt: growth time and yield of the berries that are items
        QString berries;
        QTextStream b(&berries);
        b << "# See the documentation on the wiki to learn how to edit this file.\n";
        QSet<QString> written;
        for (const Berry &berry : find_berries())
        {
            QString id = EssentialsNames::internal_names(QStringList() << berry.name + "BERRY").first();
            if (id.isEmpty() || !items.contains(id) || written.contains(id)) continue;
            check(known_items, "item", id);
            written.insert(id);
            b << "#-------------------------------\n";
            b << "[" << id << "]\n";
            b << "HoursPerStage = " << berry.hours << "\n";
            b << "DryingPerHour = 15\n";
            b << "Yield = " << berry.min_yield << "," << berry.max_yield << "\n";
            result.berries++;
        }
        b.flush();
        if (!written.isEmpty())
            write_pbs(out + "berry_plants.txt", berries, merge);
    }

    // ---------------- trainer_types.txt / trainers.txt ----------------
    if (trainers)
    {
        if (progress) progress("Reading trainers", 1, 2);
        int table = find_trainers();
        int count = count_trainers(table);
        int money = find_trainer_money();
        QMap<int,int> base_money;
        int money_entries = 0;
        for (; money >= 0 && money_entries < 256 && rom->read8bit(money + 4*money_entries) != 0xFF; money_entries++)
            base_money.insert(rom->read8bit(money + 4*money_entries), rom->read8bit(money + 4*money_entries + 1));
        //the terminator holds the default value
        int default_money = money >= 0 ? rom->read8bit(money + 4*money_entries + 1) : 30;

        // gender of the classes (encounterMusic_gender bit 7)
        QMap<int, QPair<int,int>> genders; //class -> (male, female)
        for (int i = 1; i < count; i++)
        {
            int e = table + 0x28*i;
            if (rom->read8bit(e+0x20) == 0) continue;
            int c = rom->read8bit(e+1);
            if (rom->read8bit(e+2) & 0x80) genders[c].second++; else genders[c].first++;
        }

        {
            QString content;
            QTextStream s(&content);
            s << "# See the documentation on the wiki to learn how to edit this file.\n";
            for (int c = 0; c < trainer_types.count(); c++)
            {
                if (trainer_types.at(c).isEmpty()) continue;
                QPair<int,int> g = genders.value(c);
                QString gender = g.first > 0 && g.second > 0 ? "Mixed" : (g.second > 0 ? "Female" : "Male");
                s << "#-------------------------------\n";
                s << "[" << trainer_types.at(c) << "]\n";
                s << "Name = " << proper_case(trainer_type_names.at(c)) << "\n";
                s << "Gender = " << gender << "\n";
                s << "BaseMoney = " << base_money.value(c, default_money) << "\n";
                result.trainer_types++;
            }
            s.flush();
            write_pbs(out + "trainer_types.txt", content, merge);
        }

        if (table >= 0)
        {
            QString content;
            QTextStream s(&content);
            s << "# See the documentation on the wiki to learn how to edit this file.\n";
            QMap<QString,int> versions;
            for (int i = 1; i < count; i++)
            {
                int e = table + 0x28*i;
                int size = rom->read8bit(e+0x20);
                int party = rom->read_offset(e+0x24);
                int c = rom->read8bit(e+1);
                if (size == 0 || party < 0 || c >= trainer_types.count() || trainer_types.at(c).isEmpty()) continue;
                QString name = proper_case(rom->readFixedText(e+4, 12).trimmed());
                if (name.isEmpty()) name = "Trainer";
                name.replace(",", " ");
                QString key = trainer_types.at(c) + "," + name;
                int version = versions.value(key, 0);
                versions.insert(key, version + 1);
                s << "#-------------------------------\n";
                s << "# gTrainers[" << i << "]" << (rom->read8bit(e+0x18) ? " (double battle)" : "") << "\n";
                s << "[" << key << (version > 0 ? "," + QString::number(version) : QString()) << "]\n";
                QStringList bag;
                for (int k = 0; k < 4; k++)
                {
                    QString it = item(rom->read16bit(e+0x10+2*k));
                    if (!it.isEmpty()) bag << it;
                }
                if (!bag.isEmpty()) s << "Items = " << bag.join(",") << "\n";
                if (lose_texts.contains(i)) s << "LoseText = " << pbs_text(lose_texts.value(i)) << "\n";

                int flags = rom->read8bit(e);
                int mon_size = (flags & 1) ? 16 : 8; //F_TRAINER_PARTY_CUSTOM_MOVESET
                for (int m = 0; m < size; m++)
                {
                    int pm = party + mon_size*m;
                    int iv = rom->read16bit(pm), level = rom->read8bit(pm+2), sp = rom->read16bit(pm+4);
                    if (mon(sp).isEmpty()) continue;
                    if (level > 100) s << "    # level " << level << " in the ROM, Essentials allows max. 100\n";
                    s << "Pokemon = " << mon(sp) << "," << qMin(level, 100) << "\n";
                    int moves_at = -1;
                    if (flags & 2) //F_TRAINER_PARTY_HELD_ITEM
                    {
                        QString held = item(rom->read16bit(pm+6));
                        if (!held.isEmpty()) s << "    Item = " << held << "\n";
                        moves_at = (flags & 1) ? pm + 8 : -1;
                    }
                    else if (flags & 1)
                        moves_at = pm + 6;
                    if (moves_at >= 0)
                    {
                        QStringList ms;
                        for (int k = 0; k < 4; k++)
                        {
                            QString mv = move(rom->read16bit(moves_at + 2*k));
                            if (!mv.isEmpty()) ms << mv;
                        }
                        if (!ms.isEmpty()) s << "    Moves = " << ms.join(",") << "\n";
                    }
                    if (iv > 0) s << "    IV = " << qMin(31, iv * 31 / 255) << "\n";
                }
                result.trainers++;
            }
            s.flush();
            write_pbs(out + "trainers.txt", content, merge);
        }
    }

    // define the missing moves / abilities / items from the ROM data, so the
    // Essentials project compiles
    int move_data = find_move_data();
    int move_descriptions = find_move_descriptions();
    QString moves_txt, abilities_txt, items_txt, types_txt;
    int type_chart = -1;
    for (const QString &m : missing)
    {
        QString kind = m.section(' ', 0, 0), id = m.section(' ', 1);
        if (kind == "move") moves_txt += move_section(moves.indexOf(id), move_data, move_descriptions);
        else if (kind == "ability") abilities_txt += ability_section(abilities.indexOf(id));
        else if (kind == "item") items_txt += item_section(items.indexOf(id));
        else if (kind == "type")
        {
            if (type_chart < 0) type_chart = find_type_chart();
            for (int t = 0; t < 64; t++)
                if (type_id_rom(t) == id) { types_txt += type_section(t, type_chart); break; }
        }
    }
    // the definitions are written next to the exported files (merged into existing ones)
    QString target = out;
    if (!target.isEmpty())
    {
        if (!moves_txt.isEmpty()) write_pbs(target + "moves.txt", moves_txt, merge);
        if (!abilities_txt.isEmpty()) write_pbs(target + "abilities.txt", abilities_txt, merge);
        if (!items_txt.isEmpty()) write_pbs(target + "items.txt", items_txt, merge);
        if (!types_txt.isEmpty()) write_pbs(target + "types.txt", types_txt, merge);
    }

    result.missing = missing.values();
    result.missing.sort();
    if (!result.missing.isEmpty())
    {
        QFile f(out + "missing_ids.txt");
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream s(&f);
            set_utf8(s);
            s << "# IDs used by the exported PBS files that are not defined in " << ess << "\n";
            s << (merge ? "# They were added to moves.txt / abilities.txt / items.txt (data from the ROM, FunctionCode = None).\n"
                        : "# Definitions (data from the ROM) are in moves.txt / abilities.txt / items.txt of this folder.\n");
            for (const QString &m : result.missing) s << m << "\n";
        }
    }
    if (progress) progress("Data done", 2, 2);
    return result;
}

// =====================================================================
// definitions of missing IDs
// =====================================================================

int DataExporter::find_move_data()
{
    // struct BattleMove (12 bytes): effect, power, type, accuracy, pp, secondaryEffectChance, target, priority, flags
    auto valid = [&](int e) {
        return rom->read8bit(e+2) < 32 && rom->read8bit(e+3) <= 100 && rom->read8bit(e+4) <= 64
               && rom->read8bit(e+5) <= 100 && rom->read8bit(e+6) <= 0x7F;
    };
    auto count = [&](int offset) {
        int n = 1; //MOVE_NONE
        while (n < move_count && valid(offset + 12*n) && rom->read8bit(offset + 12*n + 4) > 0) n++;
        return n;
    };
    int offset = rom->read_offset(0x1CC); //GameFreak ROM header: moves
    if (offset >= 0 && count(offset) >= move_count * 9 / 10) return offset;
    for (int p = 0; p + 12*move_count < rom->size(); p += 4)
    {
        if (rom->read32bit(p) != 0 || rom->read8bit(p+12+4) == 0) continue;
        if (count(p) >= move_count * 9 / 10) return p;
    }
    return -1;
}

int DataExporter::find_move_descriptions()
{
    // gMoveDescriptionPointers: one text per move (without MOVE_NONE)
    int wanted = move_count - 1;
    int best = -1, best_diff = 1 << 30;
    for (int p = 0; p + 4*wanted < rom->size(); p += 4)
    {
        int t = rom->read_offset(p);
        if (t < 0 || !rom->isText(t, 5, 200, true)) continue;
        if (p >= 4 && rom->read_offset(p-4) >= 0 && rom->isText(rom->read_offset(p-4), 5, 200, true)) continue;
        int n = 0;
        while (n < 4096 && rom->read_offset(p + 4*n) >= 0 && rom->isText(rom->read_offset(p + 4*n), 5, 200, true)) n++;
        int diff = qAbs(n - wanted);
        if (diff < best_diff && diff <= 5) { best_diff = diff; best = p; }
        p += 4*qMax(0, n-1);
    }
    return best;
}

QString DataExporter::move_section(int move, int move_data, int descriptions)
{
    if (move <= 0 || move >= moves.count()) return QString();
    QString name = proper_case(rom->readFixedText(OffsetFinder().find_move_name_offset(rom) + 13*move, 13).trimmed());
    QStringList l;
    l << "#-------------------------------" << "[" + moves.at(move) + "]" << "Name = " + name;
    int e = move_data >= 0 ? move_data + 12*move : -1;
    int type = e >= 0 ? rom->read8bit(e+2) : 0;
    int power = e >= 0 ? rom->read8bit(e+1) : 0;
    l << "Type = " + type_id_rom(type);
    // generation III: the category depends on the type
    QString category = power == 0 ? "Status" : (type < 9 ? "Physical" : "Special");
    l << "Category = " + category;
    if (power > 0) l << "Power = " + QString::number(power == 1 ? 1 : power);
    l << "Accuracy = " + QString::number(e >= 0 ? rom->read8bit(e+3) : 100);
    l << "TotalPP = " + QString::number(e >= 0 ? qMax(1, rom->read8bit(e+4)) : 10);
    int target = e >= 0 ? rom->read8bit(e+6) : 0;
    QString t = "NearOther";
    if (target & 0x40) t = "FoeSide";
    else if (target & 0x20) t = "AllNearOthers";
    else if (target & 0x10) t = "User";
    else if (target & 0x08) t = "AllNearFoes";
    else if (target & 0x04) t = "RandomNearFoe";
    else if (target & 0x02) t = "UserOrNearAlly";
    else if (target & 0x01) t = "None";
    l << "Target = " + t;
    int priority = e >= 0 ? qint8(rom->read8bit(e+7)) : 0;
    if (priority != 0) l << "Priority = " + QString::number(priority);
    l << "FunctionCode = None";
    QStringList flags;
    int f = e >= 0 ? rom->read8bit(e+8) : 0;
    if (f & 0x01) flags << "Contact";
    if (f & 0x02) flags << "CanProtect";
    if (f & 0x10) flags << "CanMirrorMove";
    if (!flags.isEmpty()) l << "Flags = " + flags.join(",");
    QString description;
    if (descriptions >= 0)
        for (const QStringList &p : rom->readMessage(rom->read_offset(descriptions + 4*(move-1))))
            description += p.join(" ") + " ";
    l << "Description = " + (description.simplified().isEmpty() ? name : description.simplified());
    return l.join("\n") + "\n";
}

QString DataExporter::ability_section(int ability)
{
    if (ability <= 0 || ability >= abilities.count()) return QString();
    QString name = proper_case(rom->readFixedText(rom->read_offset(0x1C0) + 13*ability, 13).trimmed());
    QString description;
    int table = rom->read_offset(0x1C4); //GameFreak ROM header: abilityDescriptions
    if (table >= 0)
        for (const QStringList &p : rom->readMessage(rom->read_offset(table + 4*ability)))
            description += p.join(" ") + " ";
    QStringList l;
    l << "#-------------------------------" << "[" + abilities.at(ability) + "]" << "Name = " + name
      << "Description = " + (description.simplified().isEmpty() ? name : description.simplified());
    return l.join("\n") + "\n";
}

QString DataExporter::item_section(int item)
{
    if (item <= 0 || item >= items.count() || analysis.items < 0) return QString();
    // struct Item: name[14], itemId, price (0x10), ..., description (0x14), ..., pocket (0x1A)
    int e = analysis.items + 0x2C*item;
    static const QRegularExpression machine_re("^(TM|HM)\\d+$");
    QString name = rom->readFixedText(e, 14).trimmed();
    if (!machine_re.match(name).hasMatch())
        name = proper_case(name);
    // POCKET_* -> Essentials pockets (RSE: items, balls, TMs/HMs, berries, key items;
    // FRLG: items, key items, balls, TM case, berry pouch)
    static const int pockets_rse[] = {1, 1, 3, 4, 5, 8};
    static const int pockets_frlg[] = {1, 1, 8, 3, 4, 5};
    const int *pockets = analysis.engine.engine == GameEngine::RSE ? pockets_rse : pockets_frlg;
    int pocket = rom->read8bit(e + 0x1A);
    QString description;
    for (const QStringList &p : rom->readMessage(rom->read_offset(e + 0x14)))
        description += p.join(" ") + " ";
    QStringList l;
    l << "#-------------------------------" << "[" + items.at(item) + "]" << "Name = " + name
      << "NamePlural = " + name + "s"
      << "Pocket = " + QString::number(pocket < 6 ? pockets[pocket] : 1)
      << "Price = " + QString::number(rom->read16bit(e + 0x10));
    QRegularExpressionMatch machine = machine_re.match(items.at(item));
    if (machine.hasMatch())
    {
        QList<int> tm_moves = find_tm_moves();
        int index = 0;
        for (int i = 1; i < item; i++)
            if (machine_re.match(items.at(i)).hasMatch()) index++;
        if (index < tm_moves.count() && tm_moves.at(index) > 0 && tm_moves.at(index) < moves.count())
            l << "FieldUse = " + machine.captured(1) << "Move = " + moves.at(tm_moves.at(index));
    }
    l << "Description = " + (description.simplified().isEmpty() ? name : description.simplified());
    return l.join("\n") + "\n";
}

// =====================================================================
// PBS files
// =====================================================================

QString DataExporter::proper_case_name(const QString &name)
{
    return proper_case(name);
}

QString DataExporter::pbs_text(const QString &text)
{
    QString t = text;
    t.remove('#'); //"#" starts a comment in PBS files
    return t.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts).join(' ').trimmed();
}

QList<DataExporter::Section> DataExporter::parse_pbs(const QString &content, QStringList *header)
{
    QList<Section> sections;
    QStringList pending; //separators / comments before the next section
    QRegularExpression re("^\\[(.+)\\]\\s*$");
    const QStringList lines = content.split('\n');
    for (const QString &raw : lines)
    {
        QString line = raw;
        if (line.endsWith('\r')) line.chop(1);
        QRegularExpressionMatch m = re.match(line);
        if (m.hasMatch())
        {
            if (sections.isEmpty())
            {
                //header: the comments before the first "#---" line
                int k = 0;
                while (k < pending.count() && !pending.at(k).startsWith("#---")) k++;
                if (header) *header = pending.mid(0, k);
                pending = pending.mid(k);
            }
            else if (!pending.isEmpty() && !pending.first().startsWith("#---"))
                sections.last().lines << pending.takeFirst(); //trailing comment of the previous section
            sections << Section{m.captured(1), pending};
            sections.last().lines << line;
            pending.clear();
        }
        else if (line.trimmed().startsWith('#') || line.trimmed().isEmpty())
            pending << line;
        else if (!sections.isEmpty())
        {
            sections.last().lines << pending << line;
            pending.clear();
        }
        else
            pending << line;
    }
    if (sections.isEmpty() && header) *header = pending;
    return sections;
}

void DataExporter::write_pbs(const QString &file, const QString &content, bool merge)
{
    QStringList header;
    QList<Section> sections = parse_pbs(content, &header);
    if (merge && QFile::exists(file))
    {
        QFile in(file);
        if (in.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            QString existing = QString::fromUtf8(in.readAll());
            in.close();
            if (existing.startsWith(QChar(0xFEFF))) existing.remove(0, 1);
            QList<Section> old = parse_pbs(existing, &header);
            QMap<QString,int> index;
            for (int i = 0; i < old.count(); i++) index.insert(old.at(i).id, i);
            for (const Section &s : sections)
            {
                if (index.contains(s.id)) old[index.value(s.id)] = s;
                else { index.insert(s.id, old.count()); old << s; }
            }
            sections = old;
        }
    }
    QFile out(file);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QTextStream s(&out);
    set_utf8(s);
    if (header.isEmpty() || header.join("").trimmed().isEmpty())
        header = QStringList{"# See the documentation on the wiki to learn how to edit this file."};
    for (const QString &h : header) if (!h.trimmed().isEmpty()) s << h << "\n";
    for (const Section &sec : sections)
    {
        bool separator = false;
        for (const QString &l : sec.lines) if (l.startsWith("#---")) separator = true;
        if (!separator) s << "#-------------------------------\n";
        for (const QString &l : sec.lines)
            if (!l.trimmed().isEmpty()) s << l << "\n";
    }
}
