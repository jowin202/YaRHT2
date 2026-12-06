#include "scriptextractor.h"
#include "gbarom.h"

#include "RXIO2/factory.h"

using namespace ScriptIds;

namespace {

struct RawCommand { int opcode; const char *name; const char *args; };

const RawCommand base_commands[] = {
#include "scriptcommands.inc"
};

// Emerald replaced the FRLG commands >= 0xD3 (pokeemerald asm/macros/event.inc)
const RawCommand emerald_commands[] = {
    {0xD3, "moverotatingtileobjects", "h"},
    {0xD4, "turnrotatingtileobjects", ""},
    {0xD5, "initrotatingtilepuzzle", "h"},
    {0xD6, "freerotatingtilepuzzle", ""},
    {0xD7, "warpmossdeepgym", "W"},
    {0xD8, "selectapproachingtrainer", ""},
    {0xD9, "lockfortrainer", ""},
    {0xDA, "closebraillemessage", ""},
    {0xDB, "messageinstant", "t"},
    {0xDC, "fadescreenswapbuffers", "b"},
    {0xDD, "buffertrainerclassname", "sh"},
    {0xDE, "buffertrainername", "sh"},
    {0xDF, "pokenavcall", "t"},
    {0xE0, "warpwhitefade", "W"},
    {0xE1, "buffercontestname", "sh"},
    {0xE2, "bufferitemnameplural", "shh"},
};

QString h2(int v) { return QString("0x%1").arg(v & 0xFF, 2, 16, QChar('0')); }
QString h4(int v) { return QString("0x%1").arg(v & 0xFFFF, 4, 16, QChar('0')); }
QString h8(int v) { return QString("0x%1").arg((uint)v, 8, 16, QChar('0')); }

const int MAX_COMMANDS = 4000;
const int MAX_DEPTH = 24;

const char *trainer_type_names[] = {"single", "continue_script_no_music", "continue_script",
                                    "single_no_intro_text", "double", "rematch",
                                    "continue_script_double", "rematch_double",
                                    "continue_script_double_no_music", "earlyrival"};
const char *trainer_type_names_rse[] = {"single", "continue_script_no_music", "continue_script",
                                        "single_no_intro_text", "double", "rematch",
                                        "continue_script_double", "rematch_double",
                                        "continue_script_double_no_music", "pyramid", "set_trainer_a",
                                        "set_trainer_b", "hill"};
const char *cond_ops[] = {"<", "==", ">", "<=", ">=", "!="};

// GBA comparison (0 <, 1 ==, 2 >, 3 <=, 4 >=, 5 !=) -> RPG Maker variable operator (0 ==, 1 >=, 2 <=, 3 >, 4 <, 5 !=)
const int rm_ops[] = {4, 0, 3, 2, 1, 5};
// movement directions (0 down, 1 up, 2 left, 3 right) -> RPG Maker move / turn commands and jump offsets
const int rm_move[] = {1, 4, 2, 3};
const int rm_turn[] = {16, 19, 17, 18};
const int dir_x[] = {0, 0, -1, 1};
const int dir_y[] = {1, -1, 0, 0};
// diagonal directions (up left, up right, down left, down right) -> RPG Maker move commands
const int rm_diagonal[] = {7, 8, 5, 6};

// movement actions (pokefirered / pokeemerald include/constants/event_object_movement.h),
// directional kinds are ordered down, up, left, right
enum MoveKind { M_NONE, M_FACE, M_WALK, M_JUMP, M_JUMP2, M_JUMP0, M_DELAY, M_FACE_PLAYER, M_FACE_AWAY,
                M_LOCK, M_UNLOCK, M_INVISIBLE, M_VISIBLE, M_EXCLAIM, M_DIAGONAL, M_END };
struct MoveRange { int first, last; MoveKind kind; };
const MoveRange movements_frlg[] = {
    {0x00, 0x07, M_FACE}, {0x08, 0x13, M_WALK}, {0x14, 0x17, M_JUMP2}, {0x18, 0x1C, M_DELAY}, {0x1D, 0x20, M_WALK},
    {0x21, 0x30, M_FACE}, {0x31, 0x44, M_WALK}, {0x46, 0x49, M_JUMP2}, {0x4A, 0x4A, M_FACE_PLAYER},
    {0x4B, 0x4B, M_FACE_AWAY}, {0x4C, 0x4C, M_LOCK}, {0x4D, 0x4D, M_UNLOCK}, {0x4E, 0x51, M_JUMP},
    {0x52, 0x55, M_JUMP0}, {0x60, 0x60, M_INVISIBLE}, {0x61, 0x61, M_VISIBLE}, {0x62, 0x62, M_EXCLAIM},
    {0x9B, 0x9E, M_WALK}, {0xA0, 0xA3, M_WALK}, {0xA6, 0xA9, M_JUMP2}, {0xFE, 0xFF, M_END},
};
const MoveRange movements_rse[] = {
    {0x00, 0x03, M_FACE}, {0x04, 0x0B, M_WALK}, {0x0C, 0x0F, M_JUMP2}, {0x10, 0x14, M_DELAY}, {0x15, 0x18, M_WALK},
    {0x19, 0x28, M_FACE}, {0x29, 0x38, M_WALK}, {0x3A, 0x3D, M_JUMP2}, {0x3E, 0x3E, M_FACE_PLAYER},
    {0x3F, 0x3F, M_FACE_AWAY}, {0x40, 0x40, M_LOCK}, {0x41, 0x41, M_UNLOCK}, {0x42, 0x45, M_JUMP},
    {0x46, 0x49, M_JUMP0}, {0x54, 0x54, M_INVISIBLE}, {0x55, 0x55, M_VISIBLE}, {0x56, 0x56, M_EXCLAIM},
    {0x8C, 0x93, M_DIAGONAL}, {0xFE, 0xFF, M_END},
};
const int delay_frames[] = {1, 2, 4, 8, 16};

// GBA weather -> Essentials weather id number (-1: not possible)
const int weathers[] = {0, 0, 0, 1, 3, 2, 8, -1, 5, 8, -1, 0, 7, 6, -1};

QString ruby_string(QString text)
{
    text.replace("\\", "\\\\");
    text.replace("\"", "\\\"");
    return "\"" + text + "\"";
}

// GBA frames (60 per second) -> Essentials wait units (20 per second)
int frames_to_wait(int frames)
{
    return qMax(1, (frames + 2) / 3);
}

QJsonArray params(std::initializer_list<QJsonValue> values)
{
    QJsonArray a;
    for (const QJsonValue &v : values) a.append(v);
    return a;
}

}

int ScriptIds::flag_switch(int flag)
{
    return flag >= 0 && flag < 0x1000 ? SWITCH_BASE + flag : 0;
}

int ScriptIds::var_variable(int var)
{
    if (var >= 0x4000 && var <= 0x40FF) return VARIABLE_BASE + var - 0x4000;
    if (var >= 0x8000 && var <= 0x80FF) return SPECIAL_VARIABLE_BASE + var - 0x8000;
    return 0;
}

ScriptExtractor::ScriptExtractor() : ScriptExtractor(EngineInfo::create(GameEngine::FRLG))
{
}

ScriptExtractor::ScriptExtractor(const EngineInfo &engine) : ScriptExtractor(engine, ScriptContext())
{
}

ScriptExtractor::ScriptExtractor(const EngineInfo &engine, const ScriptContext &context)
{
    this->engine = engine;
    this->context = context;
    this->rse = engine.engine == GameEngine::RSE;
    for (const RawCommand &c : base_commands)
        commands.insert(c.opcode, Command{c.opcode, c.name, c.args});
    if (rse)
    {
        for (const RawCommand &c : emerald_commands)
            commands.insert(c.opcode, Command{c.opcode, c.name, c.args});
    }
}

const ScriptExtractor::Command *ScriptExtractor::command(int opcode) const
{
    auto it = commands.find(opcode);
    if (it == commands.end()) return nullptr;
    return &it.value();
}

// ---------------- output helpers ----------------

void ScriptExtractor::cmd(int code, int indent, const QJsonArray &parameters)
{
    list.append(Factory().create_event_command(code, indent, parameters));
}

void ScriptExtractor::add_comment(int indent, const QString &text)
{
    cmd(108, indent, params({text}));
}

void ScriptExtractor::add_script(int indent, const QString &text)
{
    cmd(355, indent, params({text}));
}

void ScriptExtractor::set_result(int indent, const QString &expression, int var)
{
    add_script(indent, QString("pbSet(%1, %2)").arg(var_variable(var)).arg(expression));
}

void ScriptExtractor::add_message(GBARom *rom, int indent, int text_offset)
{
    // every paragraph becomes one "Show Text" (101) with continuation lines (401)
    QList<QStringList> paragraphs = rom->readMessage(text_offset);
    if (paragraphs.isEmpty())
    {
        cmd(101, indent, params({""}));
        return;
    }
    foreach (const QStringList &lines, paragraphs)
    {
        for (int i = 0; i < lines.count(); i++)
        {
            QString line = lines.at(i);
            for (int k = 0; k < 3; k++)
                line.replace(QString("[STR_VAR_%1]").arg(k + 1), QString("\\v[%1]").arg(STR_VARIABLE_BASE + k));
            //RPG Maker shows max. 4 lines per message
            cmd(i % 4 == 0 ? 101 : 401, indent, params({line}));
        }
    }
}

QString ScriptExtractor::message_text(GBARom *rom, int text_offset)
{
    QStringList parts;
    foreach (const QStringList &lines, rom->readMessage(text_offset))
        parts << lines.join(" ");
    return parts.join(" ");
}

void ScriptExtractor::add_choices(int indent, int var)
{
    // Yes / No choice that sets var to 1 (yes) or 0 (no)
    int v = var_variable(var);
    cmd(102, indent, params({params({"Yes", "No"}), 2}));
    const char *texts[] = {"Yes", "No"};
    for (int i = 0; i < 2; i++)
    {
        cmd(402, indent, params({i, texts[i]}));
        cmd(122, indent + 1, params({v, v, 0, 0, 1 - i}));
        cmd(0, indent + 1, QJsonArray());
    }
    cmd(404, indent, QJsonArray());
}

bool ScriptExtractor::add_switch(int indent, int flag, bool on)
{
    int s = flag_switch(flag);
    if (s)
        cmd(121, indent, params({s, s, on ? 0 : 1}));
    return s != 0;
}

QString ScriptExtractor::symbol(const QStringList &names, int index) const
{
    if (index > 0 && index < names.count() && !names.at(index).isEmpty())
        return ":" + names.at(index);
    return QString();
}

QString ScriptExtractor::value_expression(int value) const
{
    // script expression of a "var or value" argument
    int v = var_variable(value);
    return v ? QString("$game_variables[%1]").arg(v) : QString::number(value);
}

int ScriptExtractor::event_flag() const
{
    // flag of the converted person event (0: none)
    for (auto it = context.objects.begin(); it != context.objects.end(); ++it)
        if (it.value().first == event_id)
            return it.value().second;
    return 0;
}

bool ScriptExtractor::is_std_item_parameter(GBARom *rom, int offset) const
{
    // true if the setorcopyvar commands at offset are followed by a callstd that uses them
    // (giveitem, finditem, givedecoration, FRLG: putitemaway, msgreceiveditem, RSE: register_matchcall)
    while (rom->read8bit(offset) == 0x1A)
        offset += 5;
    int std = rom->read8bit(offset + 1);
    return rom->read8bit(offset) == 0x09 && (std == 0 || std == 1 || std == 7 || std == 8 || (std == 9 && !rse));
}

bool ScriptExtractor::character(int local_id, int *character) const
{
    // RPG Maker character id of a GBA object (-1 player, 0 this event)
    if (local_id == 0xFF) { *character = -1; return true; }
    if (local_id == VAR_LAST_TALKED) { *character = 0; return true; }
    auto it = context.objects.find(local_id);
    if (it == context.objects.end()) return false;
    *character = it.value().first;
    return true;
}

QString ScriptExtractor::character_expression(int local_id) const
{
    int c;
    if (!character(local_id, &c)) return QString();
    if (c == 0) return "get_character(0)";
    return c < 0 ? QString("$game_player") : QString("$game_map.events[%1]").arg(c);
}

// ---------------- conditions ----------------

QString ScriptExtractor::condition_text(int condition) const
{
    QString op = condition >= 0 && condition < 6 ? cond_ops[condition] : QString("cond_%1").arg(condition);
    switch (compare_kind)
    {
    case C_FLAG:
        if (condition == 1 || condition == 4) return QString("flag %1 is set").arg(h4(compare_a));
        if (condition == 0 || condition == 5) return QString("flag %1 is not set").arg(h4(compare_a));
        return QString("flag %1 %2").arg(h4(compare_a), op);
    case C_VAR_VALUE: return QString("var %1 %2 %3").arg(h4(compare_a), op, h4(compare_b));
    case C_VAR_VAR: return QString("var %1 %2 var %3").arg(h4(compare_a), op, h4(compare_b));
    case C_OTHER: return compare_text + " " + op;
    default: return "result " + op;
    }
}

QJsonArray ScriptExtractor::branch_parameters(int condition, const QString &description) const
{
    // parameters of the conditional branch (111) for goto_if / call_if
    if (condition >= 0 && condition < 6)
    {
        if (compare_kind == C_FLAG)
        {
            int s = flag_switch(compare_a);
            if (s && (condition == 1 || condition == 4)) return params({0, s, 0});
            if (s && (condition == 0 || condition == 5)) return params({0, s, 1});
        }
        else if (compare_kind == C_VAR_VALUE)
        {
            int v = var_variable(compare_a);
            if (v) return params({1, v, 0, compare_b, rm_ops[condition]});
        }
        else if (compare_kind == C_VAR_VAR)
        {
            int v1 = var_variable(compare_a), v2 = var_variable(compare_b);
            if (v1 && v2) return params({1, v1, 1, v2, rm_ops[condition]});
            if (v1) return params({1, v1, 0, compare_b, rm_ops[condition]});
        }
    }
    return params({12, QString("false # %1 if %2").arg(description, condition_text(condition))});
}

// ---------------- labels ----------------

QString ScriptExtractor::label(int offset) const
{
    QString name = h8(offset + 0x08000000);
    return ctx == 0 ? name : QString("%1/%2").arg(name).arg(ctx);
}

bool ScriptExtractor::enter(int offset, int indent)
{
    // marks the script position as converted (label), returns false and adds a jump if it was converted before
    QPair<int,int> key(ctx, offset);
    if (visited.contains(key))
    {
        cmd(119, indent, params({label(offset)}));
        return false;
    }
    visited.insert(key);
    cmd(118, indent, params({label(offset)}));
    return true;
}

void ScriptExtractor::remove_unused_labels()
{
    QSet<QString> used;
    for (const QJsonValue &v : list)
    {
        QJsonObject c = v.toObject();
        if (c.value("@code").toInt() == 119)
            used.insert(c.value("@parameters").toArray().at(0).toString());
    }
    QJsonArray result;
    for (const QJsonValue &v : list)
    {
        QJsonObject c = v.toObject();
        if (c.value("@code").toInt() != 118 || used.contains(c.value("@parameters").toArray().at(0).toString()))
            result.append(v);
    }
    list = result;
}

// ---------------- conversion ----------------

QJsonArray ScriptExtractor::convert_script_to_rpgmaker_event_list(GBARom *rom, int offset, int map_id, int event_id)
{
    list = QJsonArray();
    this->map_id = map_id;
    this->event_id = event_id;
    this->command_count = 0;
    this->call_stack.clear();
    this->visited.clear();
    this->ctx = 0;

    if (offset <= 0)
        add_comment(0, "empty script offset given");
    else
        this->convert(rom, offset, 0, 0);
    remove_unused_labels();

    list.append(Factory().create_empty_event_command()); //last
    return list;
}

ScriptExtractor::Result ScriptExtractor::end_script(int indent)
{
    if (indent > 0 || ctx != 0)
        cmd(115, indent, QJsonArray()); //exit event processing
    return R_END;
}

ScriptExtractor::Result ScriptExtractor::call(GBARom *rom, int target, int indent, int depth)
{
    // inlines the script at target like a "call", returns the result of the called script
    if (target < 0 || call_stack.contains(target))
    {
        add_comment(indent, QString("recursive call %1 -- skipped").arg(h8(target + 0x08000000)));
        return R_RETURN;
    }
    int saved = ctx;
    int c = ++ctx_count;
    ctx = c;
    call_indent.insert(c, indent);
    call_stack.insert(target);
    Result r = convert(rom, target, indent, depth + 1);
    call_stack.remove(target);
    ctx = saved;
    if (used_return_labels.contains(c))
    {
        cmd(118, indent, params({QString("return/%1").arg(c)}));
        return R_RETURN;
    }
    return r;
}

void ScriptExtractor::std_script(GBARom *rom, int std, int indent)
{
    Q_UNUSED(rom);
    // callstd / gotostd
    if (std == 0 || std == 1) //STD_OBTAIN_ITEM (giveitem), STD_FIND_ITEM (finditem)
    {
        int item = special_vars.value(0x8000, 0);
        int amount = special_vars.value(0x8001, 1);
        QString s = this->item(item);
        if (s.isEmpty())
        {
            add_comment(indent, QString("%1 item %2 amount %3").arg(std == 1 ? "finditem" : "giveitem", h4(item), h4(amount)));
            return;
        }
        QString function = std == 1 ? "pbItemBall" : "pbReceiveItem";
        QString call = amount > 1 ? QString("%1(%2, %3)").arg(function, s).arg(amount) : QString("%1(%2)").arg(function, s);
        int flag = event_flag();
        if (std == 1 && flag_switch(flag))
        {
            // item ball: hidden after it was picked up
            cmd(111, indent, params({12, call}));
            add_switch(indent + 1, flag, true);
            cmd(0, indent + 1, QJsonArray());
            cmd(412, indent, QJsonArray());
        }
        else
            set_result(indent, call + " ? 1 : 0");
    }
    else if (std == 2 || std == 3 || std == 4 || std == 6) //MSGBOX_NPC, MSGBOX_SIGN, MSGBOX_DEFAULT, MSGBOX_AUTOCLOSE
        ;
    else if (std == 5) //MSGBOX_YESNO
        add_choices(indent, VAR_RESULT);
    else if (std == 7)
        add_comment(indent, QString("givedecoration %1").arg(h4(special_vars.value(0x8000, 0))));
    else if (std == 9 && !rse) //STD_RECEIVED_ITEM: the item was added before (additem)
        ;
    else if ((std == 9 || std == 10) && rse) //MSGBOX_GETPOINTS, MSGBOX_POKENAV
        ;
    else if (std == 8 && rse)
        add_comment(indent, QString("register_matchcall %1").arg(h4(special_vars.value(0x8000, 0))));
    else
        add_comment(indent, QString("callstd %1").arg(std));
}

QJsonArray ScriptExtractor::warp(int group, int num, int warp, int x, int y, bool fade)
{
    QPair<int,int> key(group, num);
    if (!context.maps.contains(key))
        return QJsonArray();
    QList<QPair<int,int>> warps = context.warps.value(key);
    if (warp != 0xFF && warp >= 0 && warp < warps.count())
    {
        x = warps.at(warp).first;
        y = warps.at(warp).second;
    }
    if (x < 0 || y < 0)
        return QJsonArray();
    return params({0, context.maps.value(key), x, y, 0, fade ? 0 : 1});
}

void ScriptExtractor::add_move_route(GBARom *rom, int indent, int local_id, int movement, const QString &description)
{
    int c;
    if (!character(local_id, &c) || movement < 0)
    {
        add_comment(indent, description);
        return;
    }
    Factory f;
    QJsonObject route = f.create_move_route(false, false);
    QJsonArray commands;
    int pos = movement;
    const MoveRange *table = rse ? movements_rse : movements_frlg;
    int table_count = rse ? int(sizeof(movements_rse) / sizeof(MoveRange)) : int(sizeof(movements_frlg) / sizeof(MoveRange));
    while (pos < rom->size() && commands.count() < 256)
    {
        int b = rom->read8bit(pos++);
        MoveKind kind = M_NONE;
        int d = 0;
        for (int i = 0; i < table_count; i++)
        {
            if (b >= table[i].first && b <= table[i].last)
            {
                kind = table[i].kind;
                d = kind == M_DELAY ? b - table[i].first : (b - table[i].first) % 4;
                break;
            }
        }
        if (kind == M_END)
            break;
        switch (kind)
        {
        case M_FACE: commands.append(f.create_move_command(rm_turn[d], QJsonArray())); break;
        case M_WALK: commands.append(f.create_move_command(rm_move[d], QJsonArray())); break;
        case M_DIAGONAL: commands.append(f.create_move_command(rm_diagonal[d], QJsonArray())); break;
        case M_JUMP: case M_JUMP2:
        {
            int n = kind == M_JUMP2 ? 2 : 1;
            commands.append(f.create_move_command(14, params({dir_x[d] * n, dir_y[d] * n})));
            break;
        }
        case M_JUMP0:
            commands.append(f.create_move_command(rm_turn[d], QJsonArray()));
            commands.append(f.create_move_command(14, params({0, 0})));
            break;
        case M_DELAY: commands.append(f.create_move_command(15, params({frames_to_wait(delay_frames[d])}))); break;
        case M_FACE_PLAYER: commands.append(f.create_move_command(25, QJsonArray())); break;
        case M_FACE_AWAY: commands.append(f.create_move_command(26, QJsonArray())); break;
        case M_LOCK: commands.append(f.create_move_command(35, QJsonArray())); break;
        case M_UNLOCK: commands.append(f.create_move_command(36, QJsonArray())); break;
        case M_INVISIBLE: commands.append(f.create_move_command(42, params({0}))); break;
        case M_VISIBLE: commands.append(f.create_move_command(42, params({255}))); break;
        case M_EXCLAIM: commands.append(f.create_move_command(45, params({"pbExclaim(self)"}))); break;
        default: commands.append(f.create_move_command(45, params({QString("# movement action %1").arg(h2(b))}))); break;
        }
    }
    QJsonArray route_list = commands;
    for (const QJsonValue &v : route.value("@list").toArray())
        route_list.append(v);
    route.insert("@list", route_list);
    cmd(209, indent, params({c, route}));
    for (const QJsonValue &m : commands)
        cmd(509, indent, params({m}));
}

void ScriptExtractor::add_turn(int indent, int character, int turn_code)
{
    Factory f;
    QJsonObject route = f.create_move_route(false, false);
    QJsonObject m = f.create_move_command(turn_code, QJsonArray());
    QJsonArray route_list = route.value("@list").toArray();
    route_list.insert(0, m);
    route.insert("@list", route_list);
    cmd(209, indent, params({character, route}));
    cmd(509, indent, params({m}));
}

void ScriptExtractor::add_audio(int indent, int song, const QString &kind, const QString &description)
{
    // kind: bgm, se, me
    QPair<QString,QString> file = context.audio.value(song);
    if (file.first == "BGM" && kind == "bgm")
        cmd(241, indent, params({Factory().create_audiofile(file.second, 100, 100)}));
    else if (file.first == "SE" && kind != "bgm")
        cmd(250, indent, params({Factory().create_audiofile(file.second, 100, 100)}));
    else if (file.first == "BGM")
        add_script(indent, QString("Audio.%1_play(\"Audio/BGM/%2\", 100, 100)").arg(kind, file.second));
    else
        add_comment(indent, description);
}

void ScriptExtractor::add_fade(int indent, int mode)
{
    // FADE_FROM_BLACK 0, FADE_TO_BLACK 1, FADE_FROM_WHITE 2, FADE_TO_WHITE 3
    static const int tones[] = {0, -255, 0, 255};
    int v = mode >= 0 && mode <= 3 ? tones[mode] : 0;
    cmd(223, indent, params({Factory().create_color_tone(v, v, v, 0, true), 6}));
    cmd(106, indent, params({6}));
}

int ScriptExtractor::trainer_battle(GBARom *rom, int offset, int indent, int depth)
{
    int type = rom->read8bit(offset);
    int trainer = rom->read16bit(offset+1);
    int local_id = rom->read16bit(offset+3);
    offset += 5;
    QString layout; //t text, p script
    switch (type)
    {
    case 1: case 2: layout = "ttp"; break;
    case 3: layout = "t"; break;
    case 4: case 7: layout = "ttt"; break;
    case 6: case 8: layout = "tttp"; break;
    default: layout = "tt"; break;
    }
    QList<int> ptrs;
    for (int i = 0; i < layout.length(); i++)
    {
        ptrs << rom->read_offset(offset);
        offset += 4;
    }
    int name_count = rse ? 13 : 10;
    QString name = type >= 0 && type < name_count ? (rse ? trainer_type_names_rse[type] : trainer_type_names[type])
                                                  : QString("type_%1").arg(type);
    QString text = QString("trainerbattle_%1 %2 %3").arg(name, h4(trainer), h4(local_id));
    for (int i = 0; i < ptrs.count(); i++)
        text += " " + h8(ptrs.at(i) + 0x08000000);
    if (type > 9 || (type == 9 && rse)) //Battle Pyramid / Trainer Hill
    {
        add_comment(indent, text);
        return offset;
    }

    TrainerBattleId t;
    if (trainer >= 0 && trainer < context.trainers.count())
        t = context.trainers.at(trainer);
    int flag = TRAINER_FLAGS_START + trainer;
    int switch_id = flag_switch(flag);
    bool no_check = type == 5 || type == 7 || type == 9;
    bool check = !no_check && switch_id != 0;
    if (switch_id && !trainer_switch && !no_check)
        trainer_switch = switch_id;
    int b = indent;
    if (check)
    {
        cmd(111, indent, params({0, switch_id, 1})); //not defeated yet
        b = indent + 1;
    }
    bool double_battle = type == 4 || type == 6 || type == 7 || type == 8;
    if (type != 3 && type != 9)
    {
        if (!t.type.isEmpty())
            add_script(b, QString("pbTrainerIntro(:%1)").arg(t.type));
        add_message(rom, b, ptrs.at(0));
    }
    int lose = (type == 3 || type == 9) ? ptrs.at(0) : ptrs.at(1);
    QString lose_text = message_text(rom, lose);
    add_comment(b, "LoseText = " + lose_text);
    if (!t.type.isEmpty() && context.lose_texts && !context.lose_texts->contains(trainer))
        context.lose_texts->insert(trainer, lose_text);
    if (type == 9)
        add_comment(b, "Victory text: " + message_text(rom, ptrs.at(1)));
    if (double_battle)
    {
        add_comment(b, "Not enough Pokemon text: " + message_text(rom, ptrs.at(2)));
        add_script(b, "setBattleRule(\"double\")");
    }
    bool has_script = layout.endsWith('p') && ptrs.last() > 0;
    if (t.type.isEmpty())
        add_comment(b, text + " -- trainer not found");
    else
    {
        QString battle = QString("TrainerBattle.start(:%1, %2%3)").arg(t.type, ruby_string(t.name),
                                                                        t.version > 0 ? QString(", %1").arg(t.version) : QString());
        cmd(111, b, params({12, battle}));
        if (switch_id)
            cmd(121, b + 1, params({switch_id, switch_id, 0}));
        if (has_script)
            convert(rom, ptrs.last(), b + 1, depth + 1);
        cmd(0, b + 1, QJsonArray());
        cmd(412, b, QJsonArray());
        if (type != 3 && type != 9 && !has_script)
            add_script(b, "pbTrainerEnd");
    }
    if (check)
    {
        cmd(115, b, QJsonArray());
        cmd(0, b, QJsonArray());
        cmd(412, indent, QJsonArray());
    }
    return offset;
}

ScriptExtractor::Result ScriptExtractor::convert(GBARom *rom, int offset, int indent, int depth)
{
    if (depth > MAX_DEPTH)
    {
        add_comment(indent, "script nesting too deep -- stopping here");
        return R_STOP;
    }
    if (!enter(offset, indent))
        return R_JUMP;

    while (true)
    {
        if (++command_count > MAX_COMMANDS)
        {
            add_comment(indent, "script too long -- stopping here");
            return R_STOP;
        }
        int command_offset = offset;
        int opcode = rom->read8bit(offset++);
        const Command *cmd_info = command(opcode);
        if (cmd_info == nullptr || offset >= rom->size())
        {
            QString text = "unexpected end with byte " + h2(opcode) + " at " + h8(command_offset + 0x08000000);
            qDebug() << text << "map id: " << map_id << "event id: " << event_id;
            add_comment(indent, text);
            return R_STOP;
        }

        if (cmd_info->args == "*") //trainerbattle
        {
            offset = trainer_battle(rom, offset, indent, depth);
            continue;
        }

        // ---------- read arguments ----------
        QList<int> values;
        QStringList text_args;
        for (int i = 0; i < cmd_info->args.length(); i++)
        {
            QChar a = cmd_info->args.at(i);
            if (a == 'b' || a == 'c' || a == 's')
            {
                int v = rom->read8bit(offset); offset += 1;
                values << v;
                text_args << (a == 's' ? QString("STR_VAR_%1").arg(v+1) : h2(v));
            }
            else if (a == 'h')
            {
                int v = rom->read16bit(offset); offset += 2;
                values << v;
                text_args << h4(v);
            }
            else if (a == 'w')
            {
                int v = rom->read32bit(offset); offset += 4;
                values << v;
                text_args << h8(v);
            }
            else if (a == 'p' || a == 't' || a == 'm' || a == 'P')
            {
                int v = rom->read_offset(offset);
                values << v;
                text_args << (v >= 0 ? h8(v + 0x08000000) : h8(rom->read32bit(offset)));
                offset += 4;
            }
            else if (a == 'M')
            {
                int group = rom->read8bit(offset), num = rom->read8bit(offset+1);
                offset += 2;
                values << group << num;
                text_args << QString("map %1.%2").arg(group).arg(num);
            }
            else if (a == 'W')
            {
                int group = rom->read8bit(offset), num = rom->read8bit(offset+1);
                int warp = rom->read8bit(offset+2);
                int x = rom->read16bit_signed(offset+3), y = rom->read16bit_signed(offset+5);
                offset += 7;
                values << group << num << warp << x << y;
                text_args << QString("map %1.%2 warp %3 x %4 y %5").arg(group).arg(num).arg(warp).arg(x).arg(y);
            }
        }
        QString description = cmd_info->name + (text_args.isEmpty() ? "" : " " + text_args.join(" "));
        int v0 = values.value(0, 0);
        int v1 = values.value(1, 0);

        // ---------- control flow ----------
        if (opcode == 0x02 || opcode == 0x0D) //end, endram
            return end_script(indent);
        if (opcode == 0x03 || opcode == 0x0C) //return, returnram
        {
            if (ctx == 0)
                return end_script(indent);
            if (indent > call_indent.value(ctx))
            {
                cmd(119, indent, params({QString("return/%1").arg(ctx)}));
                used_return_labels.insert(ctx);
            }
            return R_RETURN;
        }
        if (opcode == 0x04) //call
        {
            Result r = call(rom, v0, indent, depth);
            if (r != R_RETURN) return r;
            continue;
        }
        if (opcode == 0x05) //goto
        {
            if (v0 < 0)
            {
                add_comment(indent, description);
                return R_STOP;
            }
            if (!enter(v0, indent))
                return R_JUMP;
            offset = v0;
            continue;
        }
        if (opcode == 0x06 || opcode == 0x07) //goto_if, call_if
        {
            if (v1 < 0)
            {
                add_comment(indent, description);
                continue;
            }
            cmd(111, indent, branch_parameters(v0, description));
            if (opcode == 0x06)
                convert(rom, v1, indent + 1, depth + 1);
            else
                call(rom, v1, indent + 1, depth);
            cmd(0, indent + 1, QJsonArray());
            cmd(412, indent, QJsonArray());
            continue;
        }
        if (opcode == 0x08 || opcode == 0x09) //gotostd, callstd
        {
            std_script(rom, v0, indent);
            if (opcode == 0x08)
                return end_script(indent);
            continue;
        }
        if (opcode == 0x0A || opcode == 0x0B) //gotostd_if, callstd_if
        {
            cmd(111, indent, branch_parameters(v0, description));
            std_script(rom, v1, indent + 1);
            if (opcode == 0x0A)
                cmd(115, indent + 1, QJsonArray());
            cmd(0, indent + 1, QJsonArray());
            cmd(412, indent, QJsonArray());
            continue;
        }
        if (opcode == 0xB9) //vgoto (relative to the mystery event script, can not be followed)
        {
            add_comment(indent, description + " -- relative jump, stopping here");
            return R_STOP;
        }

        int buffer_plural = rse ? 0xE2 : 0xD4;
        int c;

        // ---------- messages ----------
        if (opcode == 0x0F) //loadword
        {
            if (v0 == 0 && rom->is_rom_pointer((quint32)v1)) //msgbox: loadword 0, text
                add_message(rom, indent, (int)((quint32)v1 - 0x08000000u));
            else
                add_comment(indent, description);
        }
        else if (opcode == 0x67 || opcode == 0x9B || ((opcode == 0xDB || opcode == 0xDF) && rse))
            add_message(rom, indent, v0); //message, messageautoscroll, messageinstant, pokenavcall
        else if (opcode >= 0x66 && opcode <= 0x6D && opcode != 0x67)
            ; //waitmessage, closemessage, lockall, lock, releaseall, release, waitbuttonpress: done by RPG Maker
        else if (opcode == 0x6E) //yesnobox
            add_choices(indent, VAR_RESULT);

        // ---------- flags and variables ----------
        else if (opcode == 0x29 || opcode == 0x2A || opcode == 0x61 || opcode == 0x62)
        {
            //setflag, clearflag, settrainerflag, cleartrainerflag
            int flag = opcode <= 0x2A ? v0 : TRAINER_FLAGS_START + v0;
            if (!add_switch(indent, flag, opcode == 0x29 || opcode == 0x61))
                add_comment(indent, description);
        }
        else if (opcode == 0x2B) //checkflag
        {
            compare_kind = C_FLAG;
            compare_a = v0;
        }
        else if (opcode == 0x60) //checktrainerflag
        {
            compare_kind = C_FLAG;
            compare_a = TRAINER_FLAGS_START + v0;
        }
        else if (opcode == 0x21 || opcode == 0x22) //compare_var_to_value, compare_var_to_var
        {
            compare_kind = opcode == 0x21 ? C_VAR_VALUE : C_VAR_VAR;
            compare_a = v0;
            compare_b = v1;
        }
        else if (opcode >= 0x1B && opcode <= 0x20) //compare local / pointer
        {
            compare_kind = C_OTHER;
            compare_text = description;
            add_comment(indent, description);
        }
        else if (opcode >= 0x16 && opcode <= 0x1A) //setvar, addvar, subvar, copyvar, setorcopyvar
        {
            int dest = var_variable(v0);
            int src = (opcode == 0x19 || opcode == 0x1A) ? var_variable(v1) : 0;
            if (opcode == 0x16 || opcode == 0x1A)
            {
                if (src) special_vars.remove(v0);
                else special_vars.insert(v0, v1);
            }
            if (opcode == 0x1A && v0 >= 0x8000 && v0 <= 0x8002 && is_std_item_parameter(rom, offset))
                ; //giveitem / finditem parameters, used by the callstd
            else if (!dest || (opcode == 0x19 && !src))
                add_comment(indent, description);
            else
            {
                int op = opcode == 0x17 ? 1 : (opcode == 0x18 ? 2 : 0);
                cmd(122, indent, params({dest, dest, op, src ? 1 : 0, src ? src : v1}));
            }
        }
        else if (opcode == 0x8F) //random
        {
            int v = var_variable(VAR_RESULT);
            if (var_variable(v0) || v0 == 0)
                add_comment(indent, description);
            else
                cmd(122, indent, params({v, v, 0, 2, 0, v0 - 1}));
        }
        else if (opcode == 0x42) //getplayerxy
        {
            if (var_variable(v0) && var_variable(v1))
            {
                cmd(122, indent, params({var_variable(v0), var_variable(v0), 0, 6, -1, 0}));
                cmd(122, indent, params({var_variable(v1), var_variable(v1), 0, 6, -1, 1}));
            }
            else
                add_comment(indent, description);
        }
        else if (opcode == 0x28) //delay
            cmd(106, indent, params({frames_to_wait(v0)}));
        else if (opcode == 0x25 && v0 == 0x187 && engine.engine == GameEngine::FRLG && rom->read8bit(offset) == 0x21
                 && rom->read16bit(offset + 1) == VAR_RESULT && rom->read16bit(offset + 3) == 2
                 && rom->read8bit(offset + 5) == 0x06 && rom->read8bit(offset + 6) == 1)
            offset += 11; //goto_if_questlog: the quest log is not replayed in Essentials
        else if (opcode == 0x25 && v0 == 0) //special HealPlayerParty
            add_script(indent, "$player.heal_party");

        // ---------- items, money, Pokemon ----------
        else if (opcode >= 0x44 && opcode <= 0x47) //additem, removeitem, checkitemspace, checkitem
        {
            QString s = item(v0);
            if (s.isEmpty() || var_variable(v1))
                add_comment(indent, description);
            else
            {
                static const char *functions[] = {"$bag.add", "$bag.remove", "$bag.can_add?", "$bag.has?"};
                set_result(indent, QString("%1(%2, %3) ? 1 : 0").arg(functions[opcode - 0x44], s).arg(qMax(1, v1)));
            }
        }
        else if (opcode == 0x90 || opcode == 0x91) //addmoney, removemoney
            cmd(125, indent, params({opcode == 0x90 ? 0 : 1, 0, v0}));
        else if (opcode == 0x92) //checkmoney
            set_result(indent, QString("$player.money >= %1 ? 1 : 0").arg(v0));
        else if (opcode == 0xB4 || opcode == 0xB5) //addcoins, removecoins
            add_script(indent, QString("$player.coins %1 %2").arg(opcode == 0xB4 ? "+=" : "-=", value_expression(v0)));
        else if (opcode == 0xB3 && var_variable(v0)) //checkcoins
            set_result(indent, "$player.coins", v0);
        else if (opcode == 0x86) //pokemart
        {
            QStringList items;
            int pos = v0;
            while (pos >= 0 && pos < rom->size() && items.count() < 100 && rom->read16bit(pos) != 0)
            {
                QString s = item(rom->read16bit(pos));
                if (!s.isEmpty()) items << s;
                pos += 2;
            }
            add_script(indent, QString("pbPokemonMart([%1])").arg(items.join(", ")));
        }
        else if (opcode == 0x79 && !species(v0).isEmpty()) //givemon
        {
            QString s = species(v0);
            QString held = item(values.at(2));
            if (!held.isEmpty())
                add_script(indent, QString("pkmn = Pokemon.new(%1, %2); pkmn.item = %3; pbSet(%4, pbAddPokemon(pkmn) ? 0 : 2)")
                           .arg(s).arg(v1).arg(held).arg(var_variable(VAR_RESULT)));
            else
                set_result(indent, QString("pbAddPokemon(%1, %2) ? 0 : 2").arg(s).arg(v1));
        }
        else if (opcode == 0x7A && !species(v0).isEmpty()) //giveegg
            set_result(indent, QString("pbGenerateEgg(%1) ? 0 : 2").arg(species(v0)));
        else if (opcode == 0x7B && !move(values.at(2)).isEmpty()) //setmonmove
            add_script(indent, QString("$player.party[%1].moves[%2] = Pokemon::Move.new(%3)").arg(v0).arg(v1).arg(move(values.at(2))));
        else if (opcode == 0x7C && !move(v0).isEmpty()) //checkpartymove
            set_result(indent, QString("$player.party.index { |p| p.hasMove?(%1) } || 6").arg(move(v0)));
        else if (opcode == 0x43) //getpartysize
            set_result(indent, "$player.party_count");
        else if (opcode == 0xA0) //checkplayergender
            set_result(indent, "$player.female? ? 1 : 0");
        else if (opcode == 0xB6) //setwildbattle
        {
            has_wild_battle = true;
            wild_species = v0;
            wild_level = v1;
        }
        else if (opcode == 0xB7) //dowildbattle
        {
            QString s = has_wild_battle ? species(wild_species) : QString();
            if (s.isEmpty())
                add_comment(indent, description);
            else
                add_script(indent, QString("WildBattle.start(%1, %2)").arg(s).arg(wild_level));
        }
        else if (opcode == 0xA1 && !species(v0).isEmpty()) //playmoncry
            add_script(indent, QString("Pokemon.play_cry(%1)").arg(species(v0)));

        // ---------- string buffers ----------
        else if ((opcode == 0x7D || opcode == 0x7E || opcode == 0x7F || opcode == 0x80 || opcode == 0x82
                  || opcode == 0x83 || opcode == 0x85 || opcode == buffer_plural) && v0 < 3)
        {
            QString expression;
            if (opcode == 0x7D && !species(v1).isEmpty())
                expression = QString("GameData::Species.get(%1).name").arg(species(v1));
            else if (opcode == 0x7E)
                expression = "$player.first_pokemon.speciesName";
            else if (opcode == 0x7F)
                expression = QString("$player.party[%1].name").arg(value_expression(v1));
            else if (opcode == 0x80 && !item(v1).isEmpty())
                expression = QString("GameData::Item.get(%1).name").arg(item(v1));
            else if (opcode == 0x82 && !move(v1).isEmpty())
                expression = QString("GameData::Move.get(%1).name").arg(move(v1));
            else if (opcode == 0x83)
                expression = value_expression(v1) + ".to_s";
            else if (opcode == 0x85)
                expression = ruby_string(message_text(rom, v1));
            else if ((opcode == 0xD4 || opcode == 0xE2) && !item(v1).isEmpty())
                expression = QString("GameData::Item.get(%1).%2").arg(item(v1), values.at(2) == 1 ? "name" : "name_plural");
            if (expression.isEmpty())
                add_comment(indent, description);
            else
                add_script(indent, QString("pbSet(%1, %2)").arg(STR_VARIABLE_BASE + v0).arg(expression));
        }

        // ---------- objects and movements ----------
        else if (opcode == 0x4F || (opcode == 0x50 && qMakePair(values.at(2), values.at(3)) == context.map_key))
            add_move_route(rom, indent, v0, v1, description); //applymovement
        else if (opcode == 0x51 || opcode == 0x52) //waitmovement
            cmd(210, indent, QJsonArray());
        else if (opcode == 0x5A) //faceplayer
            add_turn(indent, 0, 25);
        else if (opcode == 0x5B && character(v0, &c) && v1 >= 1 && v1 <= 4) //turnobject
        {
            static const int gba_dir[] = {0, 0, 1, 2, 3}; //1 south, 2 north, 3 west, 4 east
            add_turn(indent, c, rm_turn[gba_dir[v1]]);
        }
        else if (opcode == 0x57 && !character_expression(v0).isEmpty()) //setobjectxy
            add_script(indent, QString("%1.moveto(%2, %3)").arg(character_expression(v0), value_expression(v1),
                                                                value_expression(values.at(2))));
        else if (opcode == 0x53 || (opcode == 0x54 && qMakePair(v1, values.at(2)) == context.map_key)) //removeobject
        {
            bool known = context.objects.contains(v0);
            QPair<int,int> obj = context.objects.value(v0);
            if (v0 == VAR_LAST_TALKED)
            {
                known = true;
                obj = qMakePair(0, event_flag());
            }
            if (known && obj.second != 0 && flag_switch(obj.second))
                add_switch(indent, obj.second, true); //the hidden page of the event
            else if (known && obj.first == 0)
                cmd(116, indent, QJsonArray()); //erase event
            else if (known)
                add_script(indent, QString("$game_map.events[%1].erase").arg(obj.first));
            else
                add_comment(indent, description);
        }

        // ---------- warps ----------
        else if (opcode == 0x39 || opcode == 0x3A || opcode == 0x3B || opcode == 0x3D || opcode == 0xD1
                 || ((opcode == 0xD7 || opcode == 0xE0) && rse))
        {
            QJsonArray p = warp(values.at(0), values.at(1), values.at(2), values.at(3), values.at(4), opcode != 0x3A);
            if (p.isEmpty())
                add_comment(indent, description);
            else
                cmd(201, indent, p);
        }

        // ---------- audio ----------
        else if (opcode == 0x33 || opcode == 0x36) //playbgm, fadenewbgm
            add_audio(indent, v0, "bgm", description);
        else if (opcode == 0x2F) //playse
            add_audio(indent, v0, "se", description);
        else if (opcode == 0x31) //playfanfare
            add_audio(indent, v0, "me", description);
        else if (opcode == 0x35) //fadedefaultbgm
            add_script(indent, "$game_map.autoplay");
        else if (opcode == 0x37) //fadeoutbgm
            cmd(242, indent, params({1}));

        // ---------- screen ----------
        else if (opcode == 0x97 || opcode == 0x98 || (opcode == 0xDC && rse)) //fadescreen
            add_fade(indent, v0);
        else if (opcode == 0xA4 && v0 < int(sizeof(weathers) / sizeof(int)) && weathers[v0] >= 0) //setweather
            cmd(236, indent, params({weathers[v0], 5, 20}));
        else if (opcode == 0xA5) //doweather (setweather changes the weather directly)
            ;
        else
            add_comment(indent, description);
    }
}

QStringList ScriptExtractor::event_list_to_text(const QJsonArray &list)
{
    QStringList result;
    for (int i = 0; i < list.count(); i++)
    {
        QJsonObject cmd = list.at(i).toObject();
        int code = cmd.value("@code").toInt();
        int indent = cmd.value("@indent").toInt();
        QJsonArray p = cmd.value("@parameters").toArray();
        QString pad = QString(2*indent, ' ');
        switch (code)
        {
        case 101: result << pad + "Text: " + p.at(0).toString(); break;
        case 401: result << pad + "      " + p.at(0).toString(); break;
        case 102: result << pad + "Choices: " + p.at(0).toVariant().toStringList().join(", "); break;
        case 402: result << pad + "When [" + p.at(1).toString() + "]"; break;
        case 404: result << pad + "end choices"; break;
        case 106: result << pad + QString("Wait: %1").arg(p.at(0).toInt()); break;
        case 108: result << pad + "# " + p.at(0).toString(); break;
        case 111:
        {
            QString condition;
            switch (p.at(0).toInt())
            {
            case 0: condition = QString("switch %1 is %2").arg(p.at(1).toInt()).arg(p.at(2).toInt() == 0 ? "ON" : "OFF"); break;
            case 1:
            {
                static const char *ops[] = {"==", ">=", "<=", ">", "<", "!="};
                int op = p.at(4).toInt();
                condition = QString("variable %1 %2 %3%4").arg(p.at(1).toInt()).arg(op >= 0 && op < 6 ? ops[op] : "?")
                                .arg(p.at(2).toInt() == 1 ? "variable " : "").arg(p.at(3).toInt());
                break;
            }
            default: condition = p.at(1).toString(); break;
            }
            result << pad + "if (" + condition + ")";
            break;
        }
        case 412: result << pad + "end if"; break;
        case 115: result << pad + "Exit Event Processing"; break;
        case 116: result << pad + "Erase Event"; break;
        case 118: result << pad + "Label: " + p.at(0).toString(); break;
        case 119: result << pad + "Jump to Label: " + p.at(0).toString(); break;
        case 121: result << pad + QString("Switch %1 = %2").arg(p.at(0).toInt()).arg(p.at(2).toInt() == 0 ? "ON" : "OFF"); break;
        case 122:
        {
            static const char *ops[] = {"=", "+=", "-=", "*=", "/=", "%="};
            int op = p.at(2).toInt();
            QString operand;
            switch (p.at(3).toInt())
            {
            case 0: operand = QString::number(p.at(4).toInt()); break;
            case 1: operand = QString("variable %1").arg(p.at(4).toInt()); break;
            case 2: operand = QString("random %1..%2").arg(p.at(4).toInt()).arg(p.at(5).toInt()); break;
            case 6: operand = QString("character %1 %2").arg(p.at(4).toInt()).arg(p.at(5).toInt() == 0 ? "x" : "y"); break;
            default: operand = "?"; break;
            }
            result << pad + QString("Variable %1 %2 %3").arg(p.at(0).toInt()).arg(op >= 0 && op < 6 ? ops[op] : "?", operand);
            break;
        }
        case 125: result << pad + QString("Money %1 %2").arg(p.at(0).toInt() == 0 ? "+=" : "-=").arg(p.at(2).toInt()); break;
        case 201: result << pad + QString("Transfer Player: map %1 x %2 y %3").arg(p.at(1).toInt()).arg(p.at(2).toInt()).arg(p.at(3).toInt()); break;
        case 209:
        {
            QStringList moves;
            for (const QJsonValue &m : p.at(1).toObject().value("@list").toArray())
            {
                int move_code = m.toObject().value("@code").toInt();
                if (move_code != 0) moves << QString::number(move_code);
            }
            int character = p.at(0).toInt();
            QString who = character < 0 ? "player" : (character == 0 ? "this event" : QString("event %1").arg(character));
            result << pad + QString("Move Route (%1): %2").arg(who, moves.join(" "));
            break;
        }
        case 210: result << pad + "Wait for Move's Completion"; break;
        case 223: result << pad + "Change Screen Color Tone"; break;
        case 236: result << pad + QString("Set Weather: %1").arg(p.at(0).toInt()); break;
        case 241: result << pad + "Play BGM: " + p.at(0).toObject().value("@name").toString(); break;
        case 242: result << pad + "Fade Out BGM"; break;
        case 250: result << pad + "Play SE: " + p.at(0).toObject().value("@name").toString(); break;
        case 355: result << pad + "Script: " + p.at(0).toString(); break;
        case 0: case 509: break;
        default: result << pad + QString("@%1").arg(code); break;
        }
    }
    return result;
}
