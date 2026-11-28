#include "scriptextractor.h"
#include "gbarom.h"

#include "RXIO2/factory.h"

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

}

ScriptExtractor::ScriptExtractor() : ScriptExtractor(EngineInfo::create(GameEngine::FRLG))
{
}

ScriptExtractor::ScriptExtractor(const EngineInfo &engine)
{
    this->engine = engine;
    for (const RawCommand &c : base_commands)
        commands.insert(c.opcode, Command{c.opcode, c.name, c.args});
    if (engine.engine == GameEngine::RSE)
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

void ScriptExtractor::add_comment(QJsonArray &list, int indent, const QString &text)
{
    QJsonArray p;
    p.append(text);
    list.append(Factory().create_event_command(108, indent, p));
}

void ScriptExtractor::add_message(GBARom *rom, QJsonArray &list, int indent, int text_offset)
{
    // every paragraph becomes one "Show Text" (101) with continuation lines (401)
    QList<QStringList> paragraphs = rom->readMessage(text_offset);
    if (paragraphs.isEmpty())
    {
        QJsonArray p;
        p.append("");
        list.append(Factory().create_event_command(101, indent, p));
        return;
    }
    foreach (const QStringList &lines, paragraphs)
    {
        for (int i = 0; i < lines.count(); i++)
        {
            QJsonArray p;
            p.append(lines.at(i));
            //RPG Maker shows max. 4 lines per message
            list.append(Factory().create_event_command(i % 4 == 0 ? 101 : 401, indent, p));
        }
    }
}

QString ScriptExtractor::condition_text(int condition) const
{
    static const char *ops[] = {"<", "==", ">", "<=", ">=", "!="};
    QString op = condition >= 0 && condition < 6 ? ops[condition] : QString("cond_%1").arg(condition);
    if (last_compare.startsWith("flag "))
    {
        if (condition == 1) return last_compare + " is set";
        if (condition == 0 || condition == 5) return last_compare + " is not set";
    }
    if (last_compare.isEmpty())
        return "result " + op;
    return last_compare + " " + op;
}

QJsonArray ScriptExtractor::convert_script_to_rpgmaker_event_list(GBARom *rom, int offset, int map_id, int event_id)
{
    QJsonArray list;
    this->map_id = map_id;
    this->event_id = event_id;
    this->command_count = 0;
    this->call_stack.clear();

    if (offset <= 0)
        add_comment(list, 0, "empty script offset given");
    else
        this->convert(rom, offset, 0, list, 0);

    list.append(Factory().create_empty_event_command()); //last
    return list;
}

bool ScriptExtractor::convert(GBARom *rom, int offset, int indent, QJsonArray &list, int depth)
{
    if (depth > MAX_DEPTH)
    {
        add_comment(list, indent, "script nesting too deep -- stopping here");
        return false;
    }

    while (true)
    {
        if (++command_count > MAX_COMMANDS)
        {
            add_comment(list, indent, "script too long -- stopping here");
            return false;
        }
        int command_offset = offset;
        int opcode = rom->read8bit(offset++);
        const Command *cmd = command(opcode);
        if (cmd == nullptr || offset >= rom->size())
        {
            QString text = "unexpected end with byte " + h2(opcode) + " at " + h8(command_offset + 0x08000000);
            qDebug() << text << "map id: " << map_id << "event id: " << event_id;
            add_comment(list, indent, text);
            return false;
        }

        // ---------- special commands ----------
        if (cmd->args == "*") //trainerbattle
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
            static const char *type_names[] = {"single", "continue_script_no_music", "continue_script",
                                               "single_no_intro_text", "double", "rematch",
                                               "continue_script_double", "rematch_double",
                                               "continue_script_double_no_music"};
            QString name = type >= 0 && type <= 8 ? type_names[type] : QString("type_%1").arg(type);
            QString text = QString("trainerbattle_%1 %2 %3").arg(name).arg(h4(trainer)).arg(h4(local_id));
            for (int i = 0; i < ptrs.count(); i++)
                text += " " + h8(ptrs.at(i) + 0x08000000);

            int text_index = 0;
            if (layout.at(0) == 't' && type != 3)
                add_message(rom, list, indent, ptrs.at(text_index)); //intro text
            add_comment(list, indent, text);
            text_index = (type == 3) ? 0 : 1;
            if (text_index < ptrs.count() && layout.at(text_index) == 't')
                add_message(rom, list, indent, ptrs.at(text_index)); //defeat text
            if (layout.endsWith('p') && ptrs.last() > 0 && !goto_addresses.contains(ptrs.last()))
            {
                goto_addresses.append(ptrs.last());
                QJsonArray p;
                p.append(12);
                p.append("false # script after the first battle: " + h8(ptrs.last() + 0x08000000));
                list.append(Factory().create_event_command(111, indent, p));
                this->convert(rom, ptrs.last(), indent+1, list, depth+1);
                list.append(Factory().create_event_command(0, indent+1, QJsonArray()));
                list.append(Factory().create_event_command(412, indent, QJsonArray()));
            }
            continue;
        }

        // ---------- read arguments ----------
        QList<int> values;
        QStringList text_args;
        for (int i = 0; i < cmd->args.length(); i++)
        {
            QChar a = cmd->args.at(i);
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
        QString description = cmd->name + (text_args.isEmpty() ? "" : " " + text_args.join(" "));

        // ---------- control flow ----------
        switch (opcode)
        {
        case 0x02: //end
            add_comment(list, indent, "end");
            if (indent > 0)
                list.append(Factory().create_event_command(115, indent, QJsonArray())); //exit event processing
            return true;
        case 0x03: //return
            add_comment(list, indent, "return");
            return false;
        case 0x0C: case 0x0D: //returnram, endram
            add_comment(list, indent, description);
            return opcode == 0x0D;
        case 0x04: //call
        {
            int target = values.at(0);
            add_comment(list, indent, description);
            if (target < 0 || call_stack.contains(target))
            {
                add_comment(list, indent, "recursive call -- skipped");
                continue;
            }
            call_stack.insert(target);
            bool ended = this->convert(rom, target, indent, list, depth+1);
            call_stack.remove(target);
            if (ended) return true; //the called script ended with "end"
            continue;
        }
        case 0x05: //goto
        {
            int target = values.at(0);
            add_comment(list, indent, description);
            if (target < 0 || goto_addresses.contains(target)) //do not jump again to prevent infinite loops
            {
                add_comment(list, indent, "GOTO INFINITE LOOP -- stopping here");
                return false;
            }
            goto_addresses.append(target);
            offset = target; //do jump
            continue;
        }
        case 0x06: case 0x07: //goto_if, call_if
        {
            int condition = values.at(0);
            int target = values.at(1);
            QString cond = condition_text(condition);
            add_comment(list, indent, description);
            bool is_goto = opcode == 0x06;
            if (target < 0 || (is_goto && goto_addresses.contains(target)) || call_stack.contains(target))
            {
                add_comment(list, indent, "Branch exists -- skipping");
                continue;
            }
            if (is_goto) goto_addresses.append(target);
            QJsonArray p;
            p.append(12); //script condition
            p.append(QString("false # %1 %2 %3").arg(is_goto ? "goto" : "call").arg(h8(target + 0x08000000)).arg("if " + cond));
            list.append(Factory().create_event_command(111, indent, p));
            if (!is_goto) call_stack.insert(target);
            this->convert(rom, target, indent+1, list, depth+1);
            if (!is_goto) call_stack.remove(target);
            list.append(Factory().create_event_command(0, indent+1, QJsonArray()));
            list.append(Factory().create_event_command(412, indent, QJsonArray()));
            continue;
        }
        case 0x08: //gotostd
            add_comment(list, indent, description);
            return true;
        case 0xB9: //vgoto (relative to the mystery event script, can not be followed)
            add_comment(list, indent, description + " -- relative jump, stopping here");
            return false;
        default:
            break;
        }

        // ---------- messages and comments ----------
        switch (opcode)
        {
        case 0x0F: //loadword
            if (values.at(0) == 0 && rom->is_rom_pointer((quint32)values.at(1))) //msgbox: loadword 0, text
            {
                int text = (int)((quint32)values.at(1) - 0x08000000u);
                last_loaded_text = text;
                add_message(rom, list, indent, text);
            }
            else
                add_comment(list, indent, description);
            break;
        case 0x67: case 0x9B: //message, messageautoscroll
        case 0xDB: //messageinstant (Emerald)
            if (opcode == 0xDB && engine.engine != GameEngine::RSE)
            {
                add_comment(list, indent, description);
                break;
            }
            add_message(rom, list, indent, values.at(0));
            break;
        case 0x09: //callstd
        {
            int std = values.at(0);
            add_comment(list, indent, description);
            if (std == 5)
                add_comment(list, indent, "[Last Text was a YES-NO question]");
            else if (std == 0 || std == 1 || std == 9) //obtain / find / received item
            {
                int item = special_vars.value(0x8000);
                int amount = special_vars.value(0x8001, 1);
                add_comment(list, indent, QString("%1 item %2 amount %3")
                            .arg(std == 1 ? "finditem" : "giveitem")
                            .arg(h4(item)).arg(h4(amount)));
                if (item > 0 && item < item_names.count() && !item_names.at(item).isEmpty())
                {
                    QString function = std == 1 ? "pbItemBall" : "pbReceiveItem";
                    QJsonArray p;
                    p.append(amount > 1 ? QString("%1(:%2, %3)").arg(function).arg(item_names.at(item)).arg(amount)
                                        : QString("%1(:%2)").arg(function).arg(item_names.at(item)));
                    list.append(Factory().create_event_command(355, indent, p));
                }
            }
            else if (std == 7)
                add_comment(list, indent, QString("givedecoration %1").arg(h4(special_vars.value(0x8000))));
            break;
        }
        case 0x16: case 0x1A: //setvar, setorcopyvar
            special_vars.insert(values.at(0), values.at(1));
            add_comment(list, indent, description);
            break;
        case 0x21: //compare_var_to_value
            last_compare = QString("var %1 ? %2").arg(h4(values.at(0))).arg(h4(values.at(1)));
            add_comment(list, indent, description);
            break;
        case 0x22: //compare_var_to_var
            last_compare = QString("var %1 ? var %2").arg(h4(values.at(0))).arg(h4(values.at(1)));
            add_comment(list, indent, description);
            break;
        case 0x2B: //checkflag
            last_compare = QString("flag %1").arg(h4(values.at(0)));
            add_comment(list, indent, description);
            break;
        case 0x60: //checktrainerflag
            last_compare = QString("flag trainer %1").arg(h4(values.at(0)));
            add_comment(list, indent, description);
            break;
        case 0x44: //additem
            add_comment(list, indent, description);
            if (values.at(0) > 0 && values.at(0) < item_names.count() && !item_names.at(values.at(0)).isEmpty())
            {
                QJsonArray p;
                p.append(QString("$bag.add(:%1, %2)").arg(item_names.at(values.at(0))).arg(qMax(1, values.at(1))));
                list.append(Factory().create_event_command(355, indent, p));
            }
            break;
        case 0x6E: //yesnobox
            last_compare = "YES/NO answer (1 = yes)";
            add_comment(list, indent, description);
            break;
        case 0x6F: case 0x70: case 0x71: //multichoice
            last_compare = "multichoice answer";
            add_comment(list, indent, description);
            break;
        case 0x47: case 0x46: case 0x92: case 0x7C: case 0xA0: case 0x43: case 0x8F: case 0x26:
        case 0xB3: case 0x4D: case 0x4E: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: case 0x20:
            last_compare = "result of " + description;
            add_comment(list, indent, description);
            break;
        default:
            add_comment(list, indent, description);
            break;
        }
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
        case 108: result << pad + "# " + p.at(0).toString(); break;
        case 111: result << pad + "if (" + p.at(1).toString() + ")"; break;
        case 412: result << pad + "end if"; break;
        case 115: result << pad + "Exit Event Processing"; break;
        case 355: result << pad + "Script: " + p.at(0).toString(); break;
        case 201: result << pad + QString("Transfer Player: map %1 x %2 y %3").arg(p.at(1).toInt()).arg(p.at(2).toInt()).arg(p.at(3).toInt()); break;
        case 0: break;
        default: result << pad + QString("@%1").arg(code); break;
        }
    }
    return result;
}
