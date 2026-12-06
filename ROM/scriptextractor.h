#ifndef SCRIPTEXTRACTOR_H
#define SCRIPTEXTRACTOR_H

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QMap>
#include <QPair>
#include <QSharedPointer>
#include <QStringList>

#include "ROM/romengine.h"

class GBARom;

// RPG Maker ids of the GBA flags and variables (see README)
namespace ScriptIds {
const int SWITCH_BASE = 1000;            // flag f (< 0x1000) -> switch 1000 + f
const int VARIABLE_BASE = 1000;          // var 0x4000 + k -> variable 1000 + k
const int SPECIAL_VARIABLE_BASE = 1300;  // var 0x8000 + k -> variable 1300 + k (VAR_RESULT 0x800D -> 1313)
const int STR_VARIABLE_BASE = 1400;      // STR_VAR_1..3 -> variables 1400..1402 (\v[1400] in texts)
const int TRAINER_FLAGS_START = 0x500;
const int VAR_RESULT = 0x800D;
const int VAR_LAST_TALKED = 0x800F;

int flag_switch(int flag);   // 0: no switch
int var_variable(int var);   // 0: not a variable
}

// trainer battle as in trainers.txt
struct TrainerBattleId
{
    QString type; // empty: no battle
    QString name;
    int version = 0;
};

// data of the project and the current map used by the script conversion
struct ScriptContext
{
    QStringList item_names; // item id -> Essentials ID
    QStringList species_names;
    QStringList move_names;
    QList<TrainerBattleId> trainers; // trainer id -> battle
    QMap<QPair<int,int>, int> maps; // (group, num) -> RPG Maker map id
    QMap<QPair<int,int>, QList<QPair<int,int>>> warps; // (group, num) -> warp positions
    QMap<int, QPair<QString,QString>> audio; // song id -> (folder in Audio/, file name)
    QPair<int,int> map_key = qMakePair(-1, -1); // current map
    QMap<int, QPair<int,int>> objects; // local id -> (event id, flag)
    // trainer id -> text of the first trainerbattle (collected, shared by all copies of the context)
    QSharedPointer<QMap<int, QString>> lose_texts = QSharedPointer<QMap<int, QString>>::create();
};

/*
 * Converts a GBA event script into an RPG Maker XP event command list.
 *
 * The command layout is taken from the decompilation projects
 * (asm/macros/event.inc), see scriptcommands.inc. Commands that have an
 * RPG Maker XP / Essentials equivalent are converted (messages, flags ->
 * switches, vars -> variables, conditions -> conditional branches,
 * movements -> move routes, warps, items, Pokemon, trainer and wild battles,
 * marts, audio, weather, ...), everything else becomes a comment.
 * "goto" loops and jumps to already converted code become labels.
 */
class ScriptExtractor
{
public:
    ScriptExtractor();
    ScriptExtractor(const EngineInfo &engine);
    ScriptExtractor(const EngineInfo &engine, const ScriptContext &context);

    QJsonArray convert_script_to_rpgmaker_event_list(GBARom *rom, int offset, int map_id, int event_id);

    // human readable representation of an event list (for previews)
    static QStringList event_list_to_text(const QJsonArray &list);

    int trainer_switch = 0; // switch of the first trainer battle

private:
    struct Command
    {
        int opcode;
        QString name;
        QString args;
    };
    enum Result { R_END, R_RETURN, R_JUMP, R_STOP };
    enum CompareKind { C_NONE, C_FLAG, C_VAR_VALUE, C_VAR_VAR, C_OTHER };

    const Command *command(int opcode) const;
    // converts the script at offset
    Result convert(GBARom *rom, int offset, int indent, int depth);
    Result call(GBARom *rom, int target, int indent, int depth);
    Result end_script(int indent);

    void cmd(int code, int indent, const QJsonArray &params);
    void add_comment(int indent, const QString &text);
    void add_script(int indent, const QString &text);
    void set_result(int indent, const QString &expression, int var = ScriptIds::VAR_RESULT);
    void add_message(GBARom *rom, int indent, int text_offset);
    QString message_text(GBARom *rom, int text_offset);
    void add_choices(int indent, int var);
    bool add_switch(int indent, int flag, bool on);
    void std_script(GBARom *rom, int std, int indent);
    void add_move_route(GBARom *rom, int indent, int local_id, int movement, const QString &description);
    void add_turn(int indent, int character, int turn_code);
    void add_audio(int indent, int song, const QString &kind, const QString &description);
    void add_fade(int indent, int mode);
    int trainer_battle(GBARom *rom, int offset, int indent, int depth);
    QJsonArray warp(int group, int num, int warp, int x, int y, bool fade);

    QString symbol(const QStringList &names, int index) const;
    QString item(int item) const { return symbol(context.item_names, item); }
    QString species(int species) const { return symbol(context.species_names, species); }
    QString move(int move) const { return symbol(context.move_names, move); }
    QString value_expression(int value) const;
    bool character(int local_id, int *character) const;
    QString character_expression(int local_id) const;
    int event_flag() const;
    bool is_std_item_parameter(GBARom *rom, int offset) const;

    QString condition_text(int condition) const;
    QJsonArray branch_parameters(int condition, const QString &description) const;

    QString label(int offset) const;
    bool enter(int offset, int indent);
    void remove_unused_labels();

    EngineInfo engine;
    ScriptContext context;
    QMap<int, Command> commands;
    bool rse = false;

    QJsonArray list;
    QSet<int> call_stack;
    QSet<QPair<int,int>> visited; // (call context, offset)
    QMap<int,int> call_indent;
    QSet<int> used_return_labels;
    int ctx = 0;
    int ctx_count = 0;
    int map_id = 0;
    int event_id = 0;
    int command_count = 0;

    CompareKind compare_kind = C_NONE;
    int compare_a = 0, compare_b = 0;
    QString compare_text;
    QMap<int,int> special_vars; //0x8000.. values set with setvar / setorcopyvar
    bool has_wild_battle = false;
    int wild_species = 0, wild_level = 0;
};

#endif // SCRIPTEXTRACTOR_H
