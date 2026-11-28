#ifndef SCRIPTEXTRACTOR_H
#define SCRIPTEXTRACTOR_H

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QMap>

#include "ROM/romengine.h"

class GBARom;

/*
 * Converts a GBA event script into an RPG Maker XP event command list.
 *
 * The command layout is taken from the decompilation projects
 * (asm/macros/event.inc), see scriptcommands.inc. Every command is converted
 * into a comment, messages become "Show Text" commands, conditional jumps
 * become conditional branches (with a "false" script condition that has to
 * be adapted), "end" inside a branch becomes "Exit Event Processing".
 */
class ScriptExtractor
{
public:
    ScriptExtractor();
    ScriptExtractor(const EngineInfo &engine);

    // internal item names (Essentials), index = item id
    void set_item_names(const QStringList &names) { this->item_names = names; }

    QJsonArray convert_script_to_rpgmaker_event_list(GBARom *rom, int offset, int map_id, int event_id);

    // human readable representation of an event list (for previews)
    static QStringList event_list_to_text(const QJsonArray &list);

    QList<int> goto_addresses;

private:
    struct Command
    {
        int opcode;
        QString name;
        QString args;
    };

    const Command *command(int opcode) const;
    // converts the script at offset, returns true if the script ended with
    // "end" (false for "return" / unknown / loops)
    bool convert(GBARom *rom, int offset, int indent, QJsonArray &list, int depth);

    void add_comment(QJsonArray &list, int indent, const QString &text);
    void add_message(GBARom *rom, QJsonArray &list, int indent, int text_offset);
    QString condition_text(int condition) const;

    EngineInfo engine;
    QMap<int, Command> commands;
    QSet<int> call_stack;
    int map_id = 0;
    int event_id = 0;
    int command_count = 0;

    //state for better comments
    QString last_compare;
    QMap<int,int> special_vars; //0x8000.. values set with setvar / setorcopyvar
    int last_loaded_text = -1;
    QStringList item_names;
};

#endif // SCRIPTEXTRACTOR_H
