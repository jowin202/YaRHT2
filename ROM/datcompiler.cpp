#include "datcompiler.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QRegularExpression>
#include <algorithm>

// ---------------------------------------------------------------------------
// RValue / Marshal
// ---------------------------------------------------------------------------

bool RValue::operator==(const RValue &o) const
{
    return type == o.type && i == o.i && s == o.s && items == o.items && names == o.names;
}

int RValue::index_of(const RValue &key) const
{
    for (int k = 0; k + 1 < items.count(); k += 2)
        if (items.at(k) == key)
            return k / 2;
    return -1;
}

RValue RValue::value(const RValue &key) const
{
    int k = index_of(key);
    return k >= 0 ? items.at(2 * k + 1) : RValue();
}

void RValue::set(const RValue &key, const RValue &value)
{
    int k = index_of(key);
    if (k >= 0)
        items[2 * k + 1] = value;
    else
    {
        items.append(key);
        items.append(value);
    }
}

namespace {

class MarshalDumper
{
public:
    QByteArray buf = QByteArray("\x04\x08", 2);
    QHash<QString, int> symbols;

    void byte(int b) { buf.append(char(b & 0xFF)); }

    void w_long(qint64 n)
    {
        if (n == 0)
            byte(0);
        else if (n > 0 && n < 123)
            byte(int(n + 5));
        else if (n < 0 && n > -124)
            byte(int((n - 5) & 0xFF));
        else
        {
            QByteArray out;
            for (int i = 1; i < 5; i++)
            {
                out.append(char(n & 0xFF));
                n >>= 8;
                if (n == 0) { byte(i); break; }
                if (n == -1) { byte(256 - i); break; }
            }
            buf.append(out);
        }
    }

    void symbol(const QString &s)
    {
        auto it = symbols.find(s);
        if (it != symbols.end())
        {
            byte(';');
            w_long(it.value());
        }
        else
        {
            int index = symbols.count();
            symbols.insert(s, index);
            QByteArray b = s.toUtf8();
            byte(':');
            w_long(b.size());
            buf.append(b);
        }
    }

    void dump(const RValue &v)
    {
        switch (v.type)
        {
        case RValue::Nil: byte('0'); break;
        case RValue::True: byte('T'); break;
        case RValue::False: byte('F'); break;
        case RValue::Int: byte('i'); w_long(v.i); break;
        case RValue::Sym: symbol(v.s); break;
        case RValue::Str:
        {
            QByteArray b = v.s.toUtf8();
            byte('I');
            byte('"');
            w_long(b.size());
            buf.append(b);
            w_long(1);
            symbol("E");
            byte('T');
            break;
        }
        case RValue::Array:
            byte('[');
            w_long(v.items.count());
            for (const RValue &x : v.items)
                dump(x);
            break;
        case RValue::Hash:
            byte('{');
            w_long(v.items.count() / 2);
            for (const RValue &x : v.items)
                dump(x);
            break;
        case RValue::Object:
            byte('o');
            symbol(v.s);
            w_long(v.items.count());
            for (int k = 0; k < v.items.count(); k++)
            {
                symbol("@" + v.names.at(k));
                dump(v.items.at(k));
            }
            break;
        }
    }
};

} // namespace

QByteArray marshal_dump(const RValue &value)
{
    MarshalDumper d;
    d.dump(value);
    return d.buf;
}

// ---------------------------------------------------------------------------
// PBS reading like the Essentials compiler
// ---------------------------------------------------------------------------

namespace DatCompiler {

namespace {

using Enum = QMap<QString, int>;

const QString RB_SPACE = " \t\r\n\f\v";

bool is_rb_space(QChar c, bool null = false)
{
    return RB_SPACE.contains(c) || (null && c == QChar(0));
}

QString rb_strip(const QString &s, const QString &chars = RB_SPACE + QChar(0))
{
    int b = 0, e = s.length();
    while (b < e && chars.contains(s.at(b))) b++;
    while (e > b && chars.contains(s.at(e - 1))) e--;
    return s.mid(b, e - b);
}

qint64 rb_to_i(const QString &s)
{
    static const QRegularExpression re("^[ \\t\\r\\n\\f\\v]*([-+]?\\d+)");
    QRegularExpressionMatch m = re.match(s);
    return m.hasMatch() ? m.captured(1).toLongLong() : 0;
}

// Ruby String#split(","): trailing empty fields are removed
QStringList rb_split_comma(const QString &s)
{
    QStringList values = s.split(',');
    while (!values.isEmpty() && values.last().isEmpty())
        values.removeLast();
    return values;
}

[[noreturn]] void fail(const QString &message)
{
    throw Error{message};
}

QString prepline(const QString &line)
{
    static const QRegularExpression re("[ \\t\\r\\n\\f\\v]*#.*");
    QString l = line;
    QRegularExpressionMatch m = re.match(l);
    if (m.hasMatch())
        l.remove(m.capturedStart(), m.capturedLength());
    return rb_strip(l, RB_SPACE);
}

// lines like IO#each_line (BOM removed)
QStringList file_lines(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        fail("cannot read " + path);
    QByteArray data = f.readAll();
    if (data.startsWith("\xef\xbb\xbf"))
        data = data.mid(3);
    QStringList lines = QString::fromUtf8(data).split('\n');
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    for (QString &l : lines)
        l += '\n';
    return lines;
}

// Compiler.pbCompilerEachPreppedLine
QStringList prepped_lines(const QString &path)
{
    QStringList result;
    for (const QString &raw : file_lines(path))
    {
        QString line = prepline(raw);
        if (!line.startsWith('#') && !rb_strip(line, RB_SPACE).isEmpty())
            result.append(line);
    }
    return result;
}

const QRegularExpression &property_re()
{
    static const QRegularExpression re("^[ \\t\\r\\n\\f\\v]*([A-Za-z0-9_]+)[ \\t\\r\\n\\f\\v]*=[ \\t\\r\\n\\f\\v]*(.*)$");
    return re;
}

RValue cast_csv_value(const QString &value, bool present, QChar sche, const Enum *enumer)
{
    QChar t = sche.toLower();
    if (t == 'i' || t == 'u' || t == 'v')
    {
        static const QRegularExpression re_i("^-?\\d+$"), re_u("^\\d+$");
        if (!present || !(t == 'i' ? re_i : re_u).match(value).hasMatch())
            fail(QString("Field %1 is not an integer").arg(value));
        if (t == 'v' && value.toLongLong() == 0)
            fail(QString("Field '%1' must be greater than 0").arg(value));
        return RValue::integer(value.toLongLong());
    }
    if (t == 'b')
    {
        static const QRegularExpression re_true("^(?:1|TRUE|YES|Y)$", QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression re_false("^(?:0|FALSE|NO|N)$", QRegularExpression::CaseInsensitiveOption);
        if (present && re_true.match(value).hasMatch()) return RValue::boolean(true);
        if (present && re_false.match(value).hasMatch()) return RValue::boolean(false);
        fail(QString("Field %1 is not a Boolean value").arg(value));
    }
    if (t == 'm')
    {
        static const QRegularExpression re("^(?![0-9])[A-Za-z0-9_]+$");
        if (!present || !re.match(value).hasMatch())
            fail(QString("Field '%1' must contain only letters, digits and underscores").arg(value));
        return RValue::symbol(value);
    }
    if (t == 'e')
    {
        if (enumer)
        {
            if (!present || !enumer->contains(value))
                fail(QString("Undefined value %1").arg(value));
            return RValue::integer(enumer->value(value));
        }
        if (!present || value.isEmpty())
            fail("Undefined value");
        return RValue::symbol(value);
    }
    return present ? RValue::string(value) : RValue(); // s, q
}

} // namespace

// Compiler.split_csv_line
QStringList split_csv_line(const QString &string)
{
    QStringList split = rb_split_comma(string);
    QList<QString> values;
    QList<bool> exists;
    for (const QString &v : split)
    {
        values.append(v);
        exists.append(true);
    }
    for (int i = 0; i < values.count(); i++)
    {
        if (!exists.at(i))
            continue;
        QString value = values.at(i);
        if (value.isEmpty())
            continue;
        int quote_count = value.count('"');
        if (quote_count != 0)
        {
            for (int j = i; j < values.count() - 1; j++)
            {
                quote_count = values.at(i).count('"');
                if (quote_count == 2 && value.startsWith("\\\"") && values.at(i).endsWith("\\\""))
                {
                    values[i] = values.at(i).mid(2, values.at(i).length() - 4);
                    break;
                }
                else if (quote_count % 2 == 0)
                    break;
                values[i] += "," + (exists.at(j + 1) ? values.at(j + 1) : QString());
                exists[j + 1] = false;
            }
            if (quote_count != 2)
            {
                if (value.count('"') == 2 && value.startsWith("\\\"") && value.endsWith("\\\""))
                    values[i] = values.at(i).mid(2, values.at(i).length() - 4);
            }
        }
        values[i] = rb_strip(values.at(i));
    }
    QStringList result;
    for (int i = 0; i < values.count(); i++)
        if (exists.at(i))
            result.append(values.at(i));
    return result;
}

namespace {

// Compiler.get_csv_record, schema like "esU" or "*e", enumer is used for every field
RValue get_csv_record(const QString &rec, const QString &schema, const Enum *enumer = nullptr)
{
    QList<RValue> ret;
    bool repeat = schema.startsWith('*');
    int start = repeat || schema.startsWith('^') ? 1 : 0;
    int schema_length = schema.startsWith('^') ? schema.length() - 1 : schema.length();
    bool subarrays = repeat && schema.length() - start > 1;
    QStringList values = split_csv_line(rec);
    int idx = -1;
    while (true)
    {
        QList<RValue> record;
        for (int i = start; i < schema.length(); i++)
        {
            idx++;
            QChar sche = schema.at(i);
            bool present = idx < values.count();
            QString v = present ? values.at(idx) : QString();
            if (sche.isUpper() && v.isEmpty())
            {
                record.append(RValue());
                continue;
            }
            if (sche.toLower() == 'q')
            {
                record.append(RValue::string(rec));
                idx = values.count();
                break;
            }
            record.append(cast_csv_value(v, present, sche, enumer));
        }
        if (!record.isEmpty())
        {
            if (subarrays)
                ret.append(RValue::array(record));
            else
                ret.append(record);
        }
        if (!repeat || idx >= values.count() - 1)
            break;
    }
    if (!repeat && schema_length == 1)
        return ret.isEmpty() ? RValue() : ret.first();
    return RValue::array(ret);
}

struct Section
{
    QString name;
    QMap<QString, QString> props;
    QMap<QString, QStringList> multi; //properties that can be repeated (schema "^...")
};

// Compiler.pbEachFileSection
QList<Section> file_sections(const QString &path, const QStringList &multi = QStringList())
{
    static const QRegularExpression section_re("^[ \\t\\r\\n\\f\\v]*\\[[ \\t\\r\\n\\f\\v]*(.*)[ \\t\\r\\n\\f\\v]*\\][ \\t\\r\\n\\f\\v]*$");
    QList<Section> result;
    bool have = false;
    Section current;
    for (const QString &raw : file_lines(path))
    {
        if (raw.startsWith('#') || rb_strip(raw, RB_SPACE).isEmpty())
            continue;
        QString line = prepline(raw);
        QRegularExpressionMatch m = section_re.match(line);
        if (m.hasMatch())
        {
            if (!current.name.isEmpty())
                result.append(current);
            current = Section();
            current.name = m.captured(1);
            have = true;
        }
        else
        {
            if (!have)
                fail("Expected a section at the beginning of the file");
            QRegularExpressionMatch p = property_re().match(line);
            if (!p.hasMatch())
                fail("Bad line syntax (expected syntax like XXX=YYY): " + line);
            QString v = p.captured(2);
            int e = v.length();
            while (e > 0 && is_rb_space(v.at(e - 1))) e--;
            if (multi.contains(p.captured(1)))
                current.multi[p.captured(1)] << v.left(e);
            else
                current.props.insert(p.captured(1), v.left(e));
        }
    }
    if (!current.name.isEmpty())
        result.append(current);
    return result;
}

QString suffix(const QString &path, const QString &base)
{
    QString name = QFileInfo(path).fileName();
    name.chop(4);
    return name.mid(base.length() + 1);
}

struct Field
{
    const char *key;
    const char *name;
    const char *schema;
    const Enum *enumer;
};

const Enum GENDER_TRAINER_TYPE = {
    {"Male", 0}, {"male", 0}, {"M", 0}, {"m", 0}, {"0", 0}, {"Female", 1}, {"female", 1}, {"F", 1}, {"f", 1},
    {"1", 1}, {"Unknown", 2}, {"unknown", 2}, {"Other", 2}, {"other", 2}, {"Mixed", 2}, {"mixed", 2},
    {"X", 2}, {"x", 2}, {"2", 2}};
const Enum GENDER_POKEMON = {
    {"M", 0}, {"m", 0}, {"Male", 0}, {"male", 0}, {"0", 0}, {"F", 1}, {"f", 1}, {"Female", 1}, {"female", 1}, {"1", 1}};

const QList<Field> TRAINER_TYPE_SCHEMA = {
    {"SectionName", "id", "m", nullptr}, {"Name", "real_name", "s", nullptr},
    {"Gender", "gender", "e", &GENDER_TRAINER_TYPE}, {"BaseMoney", "base_money", "u", nullptr},
    {"SkillLevel", "skill_level", "u", nullptr}, {"Flags", "flags", "*s", nullptr},
    {"IntroBGM", "intro_BGM", "s", nullptr}, {"BattleBGM", "battle_BGM", "s", nullptr},
    {"VictoryBGM", "victory_BGM", "s", nullptr}};

const QList<Field> TRAINER_SCHEMA = {
    {"SectionName", "id", "esU", nullptr}, {"Items", "items", "*e", nullptr},
    {"LoseText", "real_lose_text", "q", nullptr}, {"Pokemon", "pokemon", "ev", nullptr}};

const QList<Field> TRAINER_SUB_SCHEMA = {
    {"Form", "form", "u", nullptr}, {"Name", "real_name", "s", nullptr}, {"Moves", "moves", "*e", nullptr},
    {"Ability", "ability", "e", nullptr}, {"AbilityIndex", "ability_index", "u", nullptr},
    {"Item", "item", "e", nullptr}, {"Gender", "gender", "e", &GENDER_POKEMON}, {"Nature", "nature", "e", nullptr},
    {"IV", "iv", "uUUUUU", nullptr}, {"EV", "ev", "uUUUUU", nullptr}, {"Happiness", "happiness", "u", nullptr},
    {"Shiny", "shininess", "b", nullptr}, {"SuperShiny", "super_shininess", "b", nullptr},
    {"Shadow", "shadowness", "b", nullptr}, {"Ball", "poke_ball", "e", nullptr}};

const QList<Field> MAP_METADATA_SCHEMA = {
    {"SectionName", "id", "u", nullptr}, {"Name", "real_name", "s", nullptr}, {"Outdoor", "outdoor_map", "b", nullptr},
    {"ShowArea", "announce_location", "b", nullptr}, {"Bicycle", "can_bicycle", "b", nullptr},
    {"BicycleAlways", "always_bicycle", "b", nullptr}, {"HealingSpot", "teleport_destination", "vuu", nullptr},
    {"Weather", "weather", "eu", nullptr}, {"MapPosition", "town_map_position", "uuu", nullptr},
    {"DiveMap", "dive_map_id", "v", nullptr}, {"DarkMap", "dark_map", "b", nullptr},
    {"SafariMap", "safari_map", "b", nullptr}, {"SnapEdges", "snap_edges", "b", nullptr},
    {"StillReflections", "still_reflections", "b", nullptr}, {"Dungeon", "random_dungeon", "b", nullptr},
    {"BattleBack", "battle_background", "s", nullptr}, {"WildBattleBGM", "wild_battle_BGM", "s", nullptr},
    {"TrainerBattleBGM", "trainer_battle_BGM", "s", nullptr}, {"WildVictoryBGM", "wild_victory_BGM", "s", nullptr},
    {"TrainerVictoryBGM", "trainer_victory_BGM", "s", nullptr}, {"WildCaptureME", "wild_capture_ME", "s", nullptr},
    {"MapSize", "town_map_size", "us", nullptr}, {"Environment", "battle_environment", "e", nullptr},
    {"Flags", "flags", "*s", nullptr}};

const Field *find_field(const QList<Field> &schema, const QString &key)
{
    for (const Field &f : schema)
        if (key == f.key)
            return &f;
    return nullptr;
}

// GameData::Stat.each_main with pbs_order
const QList<QPair<QString, int>> STAT_IDS = {
    {"HP", 0}, {"ATTACK", 1}, {"DEFENSE", 2}, {"SPECIAL_ATTACK", 4}, {"SPECIAL_DEFENSE", 5}, {"SPEED", 3}};

int encounter_trigger_chance(const QString &type)
{
    static QMap<QString, int> chances;
    if (chances.isEmpty())
    {
        const QStringList times = {"", "Day", "Night", "Morning", "Afternoon", "Evening"};
        for (const QString &t : times)
        {
            chances.insert("Land" + t, 21);
            chances.insert("Cave" + t, 5);
            chances.insert("Water" + t, 2);
        }
        chances.insert("PokeRadar", 20);
        chances.insert("OldRod", 0);
        chances.insert("GoodRod", 0);
        chances.insert("SuperRod", 0);
        chances.insert("RockSmash", 50);
        chances.insert("HeadbuttLow", 0);
        chances.insert("HeadbuttHigh", 0);
        chances.insert("BugContest", 21);
    }
    return chances.value(type, -1);
}

// Compiler.compile_PBS_file_generic; defaults: values of the nil instance variables
RValue compile_generic(const QStringList &paths, const QString &base, const QList<Field> &schema,
                       const QString &cls, const QList<QPair<QString, RValue>> &ivars)
{
    RValue data = RValue::hash();
    QStringList multi;
    for (const Field &f : schema)
        if (f.schema[0] == '^') multi << f.key;
    for (const QString &path : paths)
    {
        for (const Section &section : file_sections(path, multi))
        {
            QMap<QString, RValue> h;
            h.insert("id", RValue::symbol(section.name));
            h.insert("pbs_file_suffix", RValue::string(suffix(path, base)));
            for (const Field &f : schema)
            {
                if (QString(f.key) == "SectionName")
                {
                    h.insert(f.name, get_csv_record(section.name, f.schema, f.enumer));
                    continue;
                }
                if (multi.contains(f.key))
                {
                    if (!section.multi.contains(f.key))
                        continue;
                    RValue list = RValue::array();
                    for (const QString &v : section.multi.value(f.key))
                    {
                        RValue value = get_csv_record(v, f.schema, f.enumer);
                        if (!value.is_nil() && !(value.type == RValue::Array && value.items.isEmpty()))
                            list.items.append(value);
                    }
                    h.insert(f.name, list);
                    continue;
                }
                if (!section.props.contains(f.key))
                    continue;
                RValue value = get_csv_record(section.props.value(f.key), f.schema, f.enumer);
                if (value.type == RValue::Array && value.items.isEmpty())
                    value = RValue();
                h.insert(f.name, value);
            }
            RValue id = h.value("id");
            if (data.contains(id))
                fail("Section name is used twice: " + section.name);
            RValue obj = RValue::object(cls);
            for (const auto &iv : ivars)
            {
                RValue v = h.value(iv.first);
                if (v.is_nil())
                    v = iv.second;
                if (iv.first == "skill_level" && v.is_nil())
                    v = obj.items.at(3); // @skill_level = hash[:skill_level] || @base_money
                obj.ivar(iv.first, v);
            }
            data.set(id, obj);
        }
    }
    return data;
}

RValue compile_trainer_types(const QStringList &paths)
{
    return compile_generic(paths, "trainer_types", TRAINER_TYPE_SCHEMA, "GameData::TrainerType", {
        {"id", RValue()}, {"real_name", RValue::string("Unnamed")}, {"gender", RValue::integer(2)},
        {"base_money", RValue::integer(30)}, {"skill_level", RValue()}, {"flags", RValue::array()},
        {"intro_BGM", RValue()}, {"battle_BGM", RValue()}, {"victory_BGM", RValue()},
        {"pbs_file_suffix", RValue::string("")}});
}

const QList<Field> TOWN_MAP_SCHEMA = {
    {"SectionName", "id", "u", nullptr}, {"Name", "real_name", "s", nullptr},
    {"Filename", "filename", "s", nullptr}, {"Point", "point", "^uusSUUUU", nullptr},
    {"Flags", "flags", "*s", nullptr}};

RValue compile_town_map(const QStringList &paths)
{
    return compile_generic(paths, "town_map", TOWN_MAP_SCHEMA, "GameData::TownMap", {
        {"id", RValue()}, {"real_name", RValue::string("???")}, {"filename", RValue()},
        {"point", RValue::array()}, {"flags", RValue::array()}, {"pbs_file_suffix", RValue::string("")}});
}

const QList<Field> BERRY_PLANT_SCHEMA = {
    {"SectionName", "id", "m", nullptr}, {"HoursPerStage", "hours_per_stage", "v", nullptr},
    {"DryingPerHour", "drying_per_hour", "u", nullptr}, {"Yield", "yield", "uv", nullptr}};

RValue compile_berry_plants(const QStringList &paths)
{
    RValue data = compile_generic(paths, "berry_plants", BERRY_PLANT_SCHEMA, "GameData::BerryPlant", {
        {"id", RValue()}, {"hours_per_stage", RValue::integer(3)}, {"drying_per_hour", RValue::integer(15)},
        {"yield", RValue::array({RValue::integer(2), RValue::integer(5)})}, {"pbs_file_suffix", RValue::string("")}});
    for (int k = 1; k < data.items.count(); k += 2)
    {
        RValue &y = data.items[k].items[3];
        // @yield.reverse! if @yield[1] < @yield[0]
        if (y.items.count() >= 2 && y.items.at(1).i < y.items.at(0).i)
            std::reverse(y.items.begin(), y.items.end());
    }
    return data;
}

RValue compile_map_metadata(const QStringList &paths)
{
    QList<QPair<QString, RValue>> ivars;
    for (const Field &f : MAP_METADATA_SCHEMA)
        ivars.append(qMakePair(QString(f.name), QString(f.name) == "flags" ? RValue::array() : RValue()));
    ivars.append(qMakePair(QString("pbs_file_suffix"), RValue::string("")));
    RValue data = compile_generic(paths, "map_metadata", MAP_METADATA_SCHEMA, "GameData::MapMetadata", ivars);
    for (int k = 1; k < data.items.count(); k += 2)
    {
        RValue &obj = data.items[k];
        // Essentials takes the name from MapInfos.rxdata, it is empty as well (same names as map_metadata.txt)
        if (obj.items.at(1).is_nil() || obj.items.at(1).s.isEmpty())
            obj.items[1] = RValue::string("");
    }
    return data;
}

struct Encounter
{
    RValue id;
    qint64 map = 0, version = 0;
    RValue step_chances = RValue::hash();
    QStringList type_order;
    QMap<QString, QList<RValue>> types;
    QString suffix;
};

void finish_encounter(RValue &data, Encounter &enc)
{
    RValue types = RValue::hash();
    for (const QString &type : enc.type_order)
    {
        QList<RValue> &slot_list = enc.types[type];
        QList<bool> exists;
        for (int i = 0; i < slot_list.count(); i++)
            exists.append(true);
        for (int i = 0; i < slot_list.count(); i++)
        {
            if (!exists.at(i))
                continue;
            for (int j = 0; j < slot_list.count(); j++)
            {
                if (i == j || !exists.at(j) || !exists.at(i))
                    continue;
                const RValue &a = slot_list.at(i), &o = slot_list.at(j);
                if (a.items.at(1) != o.items.at(1) || a.items.at(2) != o.items.at(2) || a.items.at(3) != o.items.at(3))
                    continue;
                slot_list[i].items[0].i += o.items.at(0).i;
                exists[j] = false;
            }
        }
        QList<RValue> merged;
        for (int i = 0; i < slot_list.count(); i++)
            if (exists.at(i))
                merged.append(slot_list.at(i));
        std::stable_sort(merged.begin(), merged.end(), [](const RValue &a, const RValue &b) {
            if (a.items.at(0).i != b.items.at(0).i)
                return a.items.at(0).i > b.items.at(0).i;
            return a.items.at(1).s < b.items.at(1).s;
        });
        types.set(RValue::symbol(type), RValue::array(merged));
    }
    RValue obj = RValue::object("GameData::Encounter");
    obj.ivar("id", enc.id);
    obj.ivar("map", RValue::integer(enc.map));
    obj.ivar("version", RValue::integer(enc.version));
    obj.ivar("step_chances", enc.step_chances);
    obj.ivar("types", types);
    obj.ivar("pbs_file_suffix", RValue::string(enc.suffix));
    data.set(enc.id, obj);
}

// Compiler.compile_encounters
RValue compile_encounters(const QStringList &paths)
{
    static const QRegularExpression map_re("^\\[[ \\t\\r\\n\\f\\v]*(.+)[ \\t\\r\\n\\f\\v]*\\]$");
    static const QRegularExpression species_re("^\\d+,");
    RValue data = RValue::hash();
    for (const QString &path : paths)
    {
        bool have = false;
        Encounter enc;
        QString current;
        for (const QString &line : prepped_lines(path))
        {
            QRegularExpressionMatch m = map_re.match(line);
            if (!current.isEmpty() && species_re.match(line).hasMatch())
            {
                if (rb_split_comma(line).count() < 3)
                    fail("Expected a species entry line, got " + line);
                RValue values = get_csv_record(line, "vevV");
                if (values.items.at(3).is_nil())
                    values.items[3] = values.items.at(2);
                qint64 min = values.items.at(2).i, max = values.items.at(3).i;
                if (min > 100 || max > 100 || min > max)
                    fail("Invalid levels: " + line);
                enc.types[current].append(values);
            }
            else if (m.hasMatch())
            {
                if (have)
                    finish_encounter(data, enc);
                QList<qint64> values;
                for (const QString &v : rb_split_comma(m.captured(1)))
                    values.append(rb_to_i(rb_strip(v)));
                if (values.count() < 2)
                    values.append(0);
                RValue key = RValue::symbol(QString("%1_%2").arg(values.at(0)).arg(values.at(1)));
                if (data.contains(key))
                    fail(QString("Encounters for map '%1' are defined twice").arg(values.at(0)));
                enc = Encounter();
                enc.id = key;
                enc.map = values.at(0);
                enc.version = values.at(1);
                enc.suffix = suffix(path, "encounters");
                have = true;
                current.clear();
            }
            else if (!have)
                fail("Expected a map number, got " + line);
            else
            {
                QStringList values = rb_split_comma(line);
                for (QString &v : values)
                    v = rb_strip(v);
                current = !values.isEmpty() ? values.first() : QString();
                if (current.isEmpty() || encounter_trigger_chance(current) < 0)
                    fail("Undefined encounter type " + line);
                RValue type = RValue::symbol(current);
                if (values.count() > 1 && !values.at(1).isEmpty())
                    enc.step_chances.set(type, RValue::integer(rb_to_i(values.at(1))));
                else if (!enc.step_chances.contains(type))
                    enc.step_chances.set(type, RValue::integer(encounter_trigger_chance(current)));
                if (!enc.type_order.contains(current))
                    enc.type_order.append(current);
                enc.types[current] = QList<RValue>();
            }
        }
        if (have)
            finish_encounter(data, enc);
    }
    return data;
}

struct Trainer
{
    RValue id;
    RValue items;
    RValue lose_text;
    QList<RValue> pokemon; // hashes with symbol keys
    QString suffix;
};

void finish_trainer(RValue &data, Trainer &t)
{
    if (t.id.items.at(2).is_nil())
        t.id.items[2] = RValue::integer(0);
    if (t.pokemon.isEmpty())
        fail(QString("Trainer with ID [%1, %2] has no Pokemon").arg(t.id.items.at(0).s, t.id.items.at(1).s));
    QList<RValue> pokemon;
    for (RValue pkmn : t.pokemon)
    {
        if (pkmn.value(RValue::symbol("level")).i > 100)
            fail(QString("Invalid Pokemon level %1").arg(pkmn.value(RValue::symbol("level")).i));
        RValue name = pkmn.value(RValue::symbol("real_name"));
        if (name.type == RValue::Str && name.s.length() > 10)
            fail("Invalid Pokemon nickname " + name.s);
        RValue moves = pkmn.value(RValue::symbol("moves"));
        if (moves.type == RValue::Array && !moves.items.isEmpty())
        {
            QList<RValue> unique;
            for (const RValue &mv : moves.items)
                if (!unique.contains(mv))
                    unique.append(mv);
            pkmn.set(RValue::symbol("moves"), RValue::array(unique));
        }
        for (const QString &key : {QString("iv"), QString("ev")})
        {
            int limit = key == "iv" ? 31 : 252;
            RValue values = pkmn.value(RValue::symbol(key));
            if (values.type != RValue::Array || values.items.isEmpty())
                continue;
            RValue stats = RValue::hash();
            qint64 total = 0;
            for (const auto &stat : STAT_IDS)
            {
                RValue v = values.items.at(stat.second);
                if (v.is_nil())
                    v = values.items.at(0);
                if (v.i > limit)
                    fail(QString("Invalid %1: %2").arg(key.toUpper()).arg(v.i));
                total += v.i;
                stats.set(RValue::symbol(stat.first), v);
            }
            if (key == "ev" && total > 510)
                fail("Invalid EV set");
            pkmn.set(RValue::symbol(key), stats);
        }
        RValue happiness = pkmn.value(RValue::symbol("happiness"));
        if (happiness.type == RValue::Int && happiness.i > 255)
            fail(QString("Bad happiness: %1").arg(happiness.i));
        pokemon.append(pkmn);
    }
    RValue obj = RValue::object("GameData::Trainer");
    obj.ivar("id", t.id);
    obj.ivar("trainer_type", t.id.items.at(0));
    obj.ivar("real_name", t.id.items.at(1));
    obj.ivar("version", t.id.items.at(2));
    obj.ivar("items", t.items.truthy() ? t.items : RValue::array());
    obj.ivar("real_lose_text", t.lose_text.type == RValue::Str && !t.lose_text.s.isEmpty() ? t.lose_text
                                                                                        : RValue::string("..."));
    obj.ivar("pokemon", RValue::array(pokemon));
    obj.ivar("pbs_file_suffix", RValue::string(t.suffix));
    data.set(t.id, obj);
}

// Compiler.compile_trainers
RValue compile_trainers(const QStringList &paths)
{
    static const QRegularExpression section_re("^[ \\t\\r\\n\\f\\v]*\\[[ \\t\\r\\n\\f\\v]*(.+)[ \\t\\r\\n\\f\\v]*\\][ \\t\\r\\n\\f\\v]*$");
    RValue data = RValue::hash();
    for (const QString &path : paths)
    {
        bool have = false;
        Trainer t;
        int pkmn = -1;
        for (const QString &line : prepped_lines(path))
        {
            QRegularExpressionMatch m = section_re.match(line);
            if (m.hasMatch())
            {
                if (have)
                    finish_trainer(data, t);
                t = Trainer();
                t.suffix = suffix(path, "trainers");
                t.id = get_csv_record(m.captured(1), "esU");
                have = true;
                pkmn = -1;
                continue;
            }
            QRegularExpressionMatch p = property_re().match(line);
            if (!p.hasMatch())
                continue;
            if (!have)
                fail("Expected a section at the beginning of the file");
            QString key = p.captured(1);
            if (const Field *f = find_field(TRAINER_SCHEMA, key))
            {
                RValue value = get_csv_record(p.captured(2), f->schema, f->enumer);
                if (key == "Pokemon")
                {
                    RValue h = RValue::hash();
                    h.set(RValue::symbol("species"), value.items.at(0));
                    h.set(RValue::symbol("level"), value.items.at(1));
                    t.pokemon.append(h);
                    pkmn = t.pokemon.count() - 1;
                }
                else if (key == "Items")
                    t.items = value;
                else if (key == "LoseText")
                    t.lose_text = value;
            }
            else if (const Field *f = find_field(TRAINER_SUB_SCHEMA, key))
            {
                if (pkmn < 0)
                    fail("Pokemon hasn't been defined yet");
                t.pokemon[pkmn].set(RValue::symbol(f->name), get_csv_record(p.captured(2), f->schema, f->enumer));
            }
        }
        if (have)
            finish_trainer(data, t);
    }
    return data;
}

} // namespace

RValue compile_files(const QString &base, const QStringList &paths)
{
    if (base == "encounters") return compile_encounters(paths);
    if (base == "trainer_types") return compile_trainer_types(paths);
    if (base == "trainers") return compile_trainers(paths);
    if (base == "map_metadata") return compile_map_metadata(paths);
    if (base == "town_map") return compile_town_map(paths);
    if (base == "berry_plants") return compile_berry_plants(paths);
    fail("unknown PBS file " + base);
}

QStringList pbs_files(const QString &pbs_dir, const QString &base)
{
    QStringList names = QDir(pbs_dir).entryList(QDir::Files, QDir::NoSort);
    std::sort(names.begin(), names.end());
    QStringList result;
    for (const QString &n : names)
        if (n.endsWith(".txt") && (n.left(n.length() - 4) == base || n.startsWith(base + "_")))
            result.append(QDir(pbs_dir).filePath(n));
    return result;
}

int compile(const QString &pbs_dir, const QString &data_dir, const QString &base, QString *error)
{
    QStringList paths = pbs_files(pbs_dir, base);
    if (paths.isEmpty())
        return 0;
    RValue data;
    try
    {
        data = compile_files(base, paths);
    }
    catch (const Error &e)
    {
        if (error) *error = QString("%1.dat not written: %2").arg(base, e.message);
        return -1;
    }
    QDir().mkpath(data_dir);
    QFile f(QDir(data_dir).filePath(base + ".dat"));
    if (!f.open(QIODevice::WriteOnly))
    {
        if (error) *error = QString("%1.dat not written").arg(base);
        return -1;
    }
    f.write(marshal_dump(data));
    QDateTime newest;
    for (const QString &p : paths)
    {
        QDateTime t = QFileInfo(p).lastModified();
        if (!newest.isValid() || t > newest)
            newest = t;
    }
    f.setFileTime(newest, QFileDevice::FileModificationTime);
    f.close();
    return data.size();
}

} // namespace DatCompiler
