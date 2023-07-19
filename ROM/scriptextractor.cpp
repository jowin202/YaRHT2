#include "scriptextractor.h"
#include "gbarom.h"

#include "RXIO2/factory.h"

ScriptExtractor::ScriptExtractor(GBARom *rom, int offset)
{
    this->rom = rom;
    this->offset = offset;
}


QJsonObject ScriptExtractor::get_messages_from_msgbox()
{
    QJsonObject result;

    int byte;

    while ((byte = this->rom->read8bit(offset)))
    {
        if (byte == 0x0F)
        {
            int text_offset = this->rom->read_offset(offset+2);
            if (text_offset <= 0) return result;

            int x;
            QJsonArray p;
            p.append(this->rom->readText_until_FF(text_offset,&x));
            result = Factory().create_event_command(101,0,p);
            return result;
        }
        offset++;
    }


    return result;
}

QJsonArray ScriptExtractor::convert_script_to_rpgmaker_event_list()
{
    QJsonArray list;
    int start_offset = offset;

    while (true)
    {
        int byte = this->rom->read8bit(offset++);

        if (byte == 0x0F) //msgbox with type
        {
            offset++; //skip on byte
            int len; //not used
            QJsonArray p;
            int text_offset = this->rom->read_offset(offset);
            offset += 4;
            p.append(this->rom->readText_until_FF(text_offset,&len));
            list.append(Factory().create_event_command(101,0,p));

            offset += 1; //TODO: skipping 1 bytes and do not know why

            int flag = this->rom->read8bit(offset++);
            if (flag == 5)
            {
                QJsonArray p;
                p.append("[Last Text was a YES-NO question]");
                list.append(Factory().create_event_command(108,0,p));
            }

        }
        else if (byte == 0x67) //preparemsg --> message, but simple
        {
            int len; //not used
            QJsonArray p;
            int text_offset = this->rom->read_offset(offset);
            offset += 4;
            p.append(this->rom->readText_until_FF(text_offset,&len));
            list.append(Factory().create_event_command(101,0,p));
        }
        else if (byte == 0x66) //waitmsg
        {
            QJsonArray p;
            p.append("waitmsg");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x6A) //lock
        {
            QJsonArray p;
            p.append("lock");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x69) //lockall
        {
            QJsonArray p;
            p.append("lockall");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x5A) //faceplayer
        {
            QJsonArray p;
            p.append("faceplayer");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x16) //setvar
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("setvar " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x19) //copyvar
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("copyvar " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x2F) //sound
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("sound " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }


        else if (byte == 0x28) //pause
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("pause " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x8F) //random
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("random " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x25) //special
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("special " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x26) //special2
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("special2 " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x04) //call
        {
            QJsonArray p;
            int v1 = rom->read_offset(offset);
            offset += 4;

            p.append("call " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x2B) //checkflag
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("checkflag " + QString("special 0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x29) //setflag
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("setflag " + QString("special 0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xC7) //textcolor
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;

            p.append("textcolor " + QString("special 0x%1").arg(v1,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x05) //goto
        {
            int goto_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("goto " + QString("0x%1").arg(goto_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x06) //if with jump
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int jump_to_offset = rom->read_offset(offset);
            offset += 4;

            p.append("if " + QString("0x%1 goto 0x%2").arg(v1,2,16,QChar('0')).arg(jump_to_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x07) //if with call
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int call_offset = rom->read_offset(offset);
            offset += 4;

            p.append("if " + QString("0x%1 call 0x%2").arg(v1,2,16,QChar('0')).arg(call_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x21) //compare
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("compare " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x1a) //giveitem
        {
            offset += 2; //skip 2 bytes

            QJsonArray p;
            int v1 = rom->read16bit(offset); //item
            offset += 2;

            offset += 3; //skip 3 bytes

            int v2 = rom->read16bit(offset); //amount
            offset += 2;

            offset += 2; //skip 2 bytes

            p.append("giveitem " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }


        else if (byte == 0x7F) //bufferpartypokemon
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("bufferpartypokemon " + QString("0x%1 0x%2").arg(v1,1,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x82) //bufferattack
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("bufferattack " + QString("0x%1 0x%2").arg(v1,1,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }



        else if (byte == 0x5C) //Trainer battle
        {
            int type = rom->read8bit(offset); //type
            offset += 1;
            int trainer = rom->read16bit(offset);
            offset += 2;
            int local_id = rom->read16bit(offset);
            offset += 2;

            if (type == 0) //single
            {
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset2 = rom->read_offset(offset); //text
                offset += 4;

                QJsonArray p;
                p.append("trainerbattle_single " + QString("0x%1 0x%2 0x%3 0x%4").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
            }
            else if (type == 1) // TRAINER_BATTLE_CONTINUE_SCRIPT_NO_MUSIC
            {
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset2 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset3 = rom->read_offset(offset); //event script
                offset += 4;

                QJsonArray p;
                p.append("trainerbattle_with_script_no_music " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')).arg(tmp_offset3,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
            }

        }

        else if (byte == 0x86) //pokemart
        {
            int mart_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("pokemart " + QString("0x%1").arg(mart_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x7C) //checkattack
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("checkattack " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x9C) //doanimation
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("doanimation " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x9D) //setanimation
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("setanimation " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }


        else if (byte == 0x30) //checksound
        {
            QJsonArray p;
            p.append("checksound");
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x33) //playsong
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("playsong " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0xA1) //cry
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("cry " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0xC5) //waitcry
        {
            QJsonArray p;
            p.append("waitcry");
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xb7) //dowildbattle
        {
            QJsonArray p;
            p.append("dowildbattle");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0xB6) //setwildbattle
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read8bit(offset);
            offset += 1;
            int v3 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("setwildbattle " + QString("0x%1 0x%2 0x%3").arg(v1,4,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }


        else if (byte == 0x4F) //applymovement
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int move_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("applymovement " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(move_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x51) //waitmovement
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("waitmovement " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x53) //hidesprite
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("hidesprite " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x2A) //clearflag
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("clearflag " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }




        else if (byte == 0x27) //waitstate
        {
            QJsonArray p;
            p.append("waitstate");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x35) //fadedefault
        {
            QJsonArray p;
            p.append("fadedefault");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x6C) //release
        {
            QJsonArray p;
            p.append("release");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x6B) //releaseall
        {
            QJsonArray p;
            p.append("releaseall");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x68) //close on keypress
        {
            QJsonArray p;
            p.append("close on keypress");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x02) //end properly
        {
            QJsonArray p;
            p.append("end");
            list.append(Factory().create_event_command(108,0,p));
            break; //end properly
        }
        else
        {
            QJsonArray p;

            p.append("unexpected end with byte " + QString("0x%1").arg(byte,2,16,QChar('0')));
            qDebug() << p << QString::number(start_offset,16);
            list.append(Factory().create_event_command(108,0,p));
            break;
        }
    }


    list.append(Factory().create_empty_event_command()); //last
    return list;
}
