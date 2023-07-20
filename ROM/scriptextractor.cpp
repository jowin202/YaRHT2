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

QJsonArray ScriptExtractor::convert_script_to_rpgmaker_event_list(int map_id)
{
    Q_UNUSED(map_id);

    //if (offset == 0x16851D)
    //    qDebug() << "map id" << map_id;

    QJsonArray list;
    int start_offset = offset;

    bool last_was_goto = false;

    while (true)
    {
        int byte = this->rom->read8bit(offset++);

        if (byte == 0x0F) //msgbox with type
        {
            offset++; //skip on byte (zero)
            int len; //not used
            QJsonArray p;
            int text_offset = this->rom->read_offset(offset);
            offset += 4;
            p.append(this->rom->readText_until_FF(text_offset,&len));
            list.append(Factory().create_event_command(101,0,p));

            int flag1 = this->rom->read8bit(offset);
            offset += 1;

            if (flag1 == 9) //empirical
            {
                int flag2 = this->rom->read8bit(offset++);
                if (flag2 == 5)
                {
                    QJsonArray p;
                    p.append("[Last Text was a YES-NO question]");
                    list.append(Factory().create_event_command(108,0,p));
                }
            }
            else if (flag1 == 0x1A)
            {
                //giveitem2 is followed the text message (e.g. mount moon, fossils)
                offset += 2; //skip 2 bytes

                QJsonArray p;
                int v1 = rom->read16bit(offset); //item
                offset += 2;

                offset += 3; //skip 3 bytes

                int v2 = rom->read16bit(offset); //amount
                offset += 2;

                offset += 3; //skip 3 bytes

                int v3 = rom->read16bit(offset); //sound effect
                offset += 2;

                offset += 2; //skipping 2 more


                p.append("giveitem2 " + QString("0x%1 0x%2 0x%3").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')).arg(v3,4,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
            }
            else
            {
                qDebug() << "TODO: msgbox plus some unknown flag" << flag1;
            }


        }

        else if (byte == 0x31) //fanfare
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("fanfare " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x32) //wait fanfare
        {
            QJsonArray p;

            p.append("wait fanfare");
            list.append(Factory().create_event_command(108,0,p));
        }


        else if (byte == 0x60) //check trainerflag
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("check trainerflag " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x64) //move offscreen
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("move offscreen " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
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
        else if (byte == 0x83) //buffernumber
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("buffernumber " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x84) //bufferstd
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("bufferstd " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,4,16,QChar('0')));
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
        else if (byte == 0xCF) //executeram
        {
            QJsonArray p;
            p.append("executeram");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x05) //goto
        {
            int goto_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("goto " + QString("0x%1").arg(goto_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));

            last_was_goto = true;
            continue; //dont to to the end of the while loop as last_was_goto is set to false
        }

        else if (byte == 0x75) //showpokepic
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read8bit(offset);
            offset += 1;
            int v3 = rom->read8bit(offset);
            offset += 1;

            p.append("showpokepic " + QString("0x%1 0x%2 0x%3").arg(v1,4,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x76) //hidepokepic
        {
            QJsonArray p;
            p.append("hidepokepic");
            list.append(Factory().create_event_command(108,0,p));
        }


        else if (byte == 0x78) //braille
        {
            int braille_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("braille " + QString("0x%1").arg(braille_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xD3) //braille2
        {
            int braille_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("braille2 " + QString("0x%1").arg(braille_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x79) //givepokemon
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read8bit(offset);
            offset += 1;
            int v3 = rom->read16bit(offset);
            offset += 2;
            int v4 = rom->read32bit(offset);
            offset += 4;
            int v5 = rom->read32bit(offset);
            offset += 4;
            int v6 = rom->read8bit(offset);
            offset += 1;

            p.append("givepokemon " + QString("0x%1 0x%2 0x%3 0x%4 0x%5 0x%6").arg(v1,4,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,4,16,QChar('0')).arg(v4,8,16,QChar('0')).arg(v5,8,16,QChar('0')).arg(v6,2,16,QChar('0')));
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
        else if (byte == 0x22) //comparevars
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("comparevars " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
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
        else if (byte == 0x44) //additem
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset); //item
            offset += 2;
            int v2 = rom->read16bit(offset); //amount
            offset += 2;

            p.append("additem " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x46) //checkitemsroom
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset); //item
            offset += 2;
            int v2 = rom->read16bit(offset); //amount
            offset += 2;

            p.append("checkitemsroom " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x47) //checkitem
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset); //item
            offset += 2;
            int v2 = rom->read16bit(offset); //amount
            offset += 2;

            p.append("checkitem " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }



        else if (byte == 0x7E) //bufferfirstpokemon
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;

            p.append("bufferfirstpokemon " + QString("0x%1").arg(v1,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x7F) //bufferpartypokemon
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("bufferpartypokemon " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x80) //bufferitem
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("bufferitem " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,4,16,QChar('0')));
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

                int len;
                QJsonArray p;

                p.append(this->rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_single " + QString("0x%1 0x%2 0x%3 0x%4").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(this->rom->readText_until_FF(tmp_offset2,&len));
                list.append(Factory().create_event_command(101,0,p));
            }
            else if (type == 1) // TRAINER_BATTLE_CONTINUE_SCRIPT_NO_MUSIC
            {
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset2 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset3 = rom->read_offset(offset); //event script
                offset += 4;

                int len;
                QJsonArray p;

                p.append(this->rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_with_script_no_music " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')).arg(tmp_offset3,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(this->rom->readText_until_FF(tmp_offset2,&len));
                list.append(Factory().create_event_command(101,0,p));
            }
            else if (type == 2) //TRAINER_BATTLE_CONTINUE_SCRIPT
            {
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset2 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset3 = rom->read_offset(offset); //event script
                offset += 4;


                int len;
                QJsonArray p;

                p.append(this->rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_with_continue_script " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')).arg(tmp_offset3,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(this->rom->readText_until_FF(tmp_offset2,&len));
                list.append(Factory().create_event_command(101,0,p));
            }
            else if (type == 3) //TRAINER_BATTLE_SINGLE_NO_INTRO_TEXT
            {
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;

                int len;
                QJsonArray p;
                p.append("trainerbattle_single_no_intro_text " + QString("0x%1 0x%2 0x%3").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(this->rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
            }
            else if (type == 4) //TRAINER_BATTLE_DOUBLE
            {
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset2 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset3 = rom->read_offset(offset); //text
                offset += 4;

                int len;
                QJsonArray p;


                p.append(this->rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_double " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')).arg(tmp_offset3,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(QString("If you have 1 pkmn:\n") +this->rom->readText_until_FF(tmp_offset3,&len));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(this->rom->readText_until_FF(tmp_offset2,&len));
                list.append(Factory().create_event_command(101,0,p));

            }
            else
            {
                qDebug() << "trainerbattle fail at map " << map_id;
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


        else if (byte == 0x91) //paymoney
        {
            int v1 = rom->read32bit(offset);
            offset += 4;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("paymoney " + QString("0x%1 0x%2").arg(v1,8,16,QChar('0')).arg(v2,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x92) //checkmoney
        {
            int v1 = rom->read32bit(offset);
            offset += 4;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("checkmoney " + QString("0x%1 0x%2").arg(v1,8,16,QChar('0')).arg(v2,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x93) //showmoney
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read8bit(offset);
            offset += 1;
            int v3 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("showmoney " + QString("0x%1 0x%2 0x%3").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x95) //updatemoney
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read8bit(offset);
            offset += 1;
            int v3 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("updatemoney " + QString("0x%1 0x%2 0x%3").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x97) //fadescreen
        {
            int v1 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("fadescreen " + QString("0x%1").arg(v1,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xC0) //showcoins
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("showcoins " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0xB3) //checkcoins
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("checkcoins " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0xB4) //givecoins
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("givecoins " + QString("0x%1").arg(v1,4,16,QChar('0')));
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
        else if (byte == 0x34) //playsong2
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("playsong2 " + QString("0x%1").arg(v1,4,16,QChar('0')));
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

        else if (byte == 0xA2) //setmaptile
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;
            int v3 = rom->read16bit(offset);
            offset += 2;
            int v4 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("setmaptile " + QString("0x%1 0x%2 0x%3 0x%4").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')).arg(v3,4,16,QChar('0')).arg(v4,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0xA4) //setweather
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("setweather " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0xA5) //doweather
        {
            QJsonArray p;
            p.append("setweather");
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
        else if (byte == 0x55) //showsprite
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("showsprite " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x63) //movesprite2
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;
            int v3 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("movesprite2 " + QString("0x%1 0x%2 0x%3").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')).arg(v3,4,16,QChar('0')));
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
        else if (byte == 0xA0) //checkgender
        {
            QJsonArray p;
            p.append("checkgender");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x35) //fadedefault
        {
            QJsonArray p;
            p.append("fadedefault");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x37) //fadeout
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;

            p.append("fadeout "  + QString("0x%1").arg(v1,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x39) //warp
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read8bit(offset);
            offset += 1;
            int v3 = rom->read8bit(offset);
            offset += 1;
            int v4 = rom->read16bit(offset);
            offset += 2;
            int v5 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("warp " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')).arg(v4,4,16,QChar('0')).arg(v5,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }


        else if (byte == 0x6C) //release
        {
            QJsonArray p;
            p.append("release");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x6D) //waitkeypress
        {
            QJsonArray p;
            p.append("waitkeypress");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x6F) //showmultichoice
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read8bit(offset);
            offset += 1;
            int v3 = rom->read8bit(offset);
            offset += 1;
            int v4 = rom->read8bit(offset);
            offset += 1;
            p.append("showmultichoice " + QString("0x%1 0x%2 0x%3 0x%4").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')).arg(v4,2,16,QChar('0')));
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
            if (start_offset <= 0)
            {
                p.append("empty script offset given");
            }
            else if (!last_was_goto)
            {
                p.append("unexpected end with byte " + QString("0x%1").arg(byte,2,16,QChar('0')));
                qDebug() << p << QString::number(start_offset,16) << "map id: " << map_id;
            }
            list.append(Factory().create_event_command(108,0,p));
            break;
        }



        last_was_goto = false; //reached when its not goto and not break
    }


    list.append(Factory().create_empty_event_command()); //last
    return list;
}
