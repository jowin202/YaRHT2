#include "scriptextractor.h"
#include "gbarom.h"

#include "RXIO2/factory.h"

ScriptExtractor::ScriptExtractor()
{
}

QJsonArray ScriptExtractor::convert_script_to_rpgmaker_event_list(GBARom *rom, int offset, int map_id, int event_id)
{
    QJsonArray list;
    int start_offset = offset;

    while (true)
    {
        int byte = rom->read8bit(offset++);

        if (byte == 0x0F) //msgbox with type
        {
            offset++; //skip on byte (zero)
            int len; //not used
            QJsonArray p;
            int text_offset = rom->read_offset(offset);
            offset += 4;
            p.append(rom->readText_until_FF(text_offset,&len));
            list.append(Factory().create_event_command(101,0,p));

            int flag1 = rom->read8bit(offset);
            offset += 1;

            if (flag1 == 9) //callstd param = 5 --> yes no
            {
                int flag2 = rom->read8bit(offset++);
                if (flag2 == 5)
                {
                    QJsonArray p;
                    p.append("[Last Text was a YES-NO question]");
                    list.append(Factory().create_event_command(108,0,p));
                }
            }
            else if (flag1 == 0x1A) //giveitem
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
                offset--; //if there is no flag, the command ends here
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
        else if (byte == 0x61) //clear trainerflag
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("clear trainerflag " + QString("0x%1").arg(v1,4,16,QChar('0')));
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
            int text_offset = rom->read_offset(offset);
            offset += 4;
            p.append(rom->readText_until_FF(text_offset,&len));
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
        else if (byte == 0x11) //writebytetooffset
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int target_offset = rom->read_offset(offset);
            offset += 4;

            p.append("writebytetooffset " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(target_offset,8,16,QChar('0')));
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
        else if (byte == 0x17) //addvar
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("addvar " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x18) //subvar
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("subvar " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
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

        else if (byte == 0x1f) //comparefarbytetobyte
        {
            int byte_offset = rom->read_offset(offset);
            offset += 4;
            int v1 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("comparefarbytetobyte " + QString("0x%1 %2").arg(byte_offset,8,16,QChar('0')).arg(v1,2,16,QChar('0')));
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
        else if (byte == 0x85) //bufferstring
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int text_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("bufferstring " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(text_offset,8,16,QChar('0')));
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
            int call_offset = rom->read_offset(offset);
            offset += 4;

            p.append("call " + QString("0x%1").arg(call_offset,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));

            QJsonArray sublist = this->convert_script_to_rpgmaker_event_list(rom, call_offset, map_id, event_id);
            for (int i = 0; i < sublist.count(); i++)
            {
                QJsonObject elem = sublist.at(i).toObject();
                elem.insert("@indent", elem.value("@indent").toInt()+1);
                list.append(elem);
            }
            //I dont know why this is here, but it causes a problem in clover, map 188, event 13
            //if (sublist.count() > 1 && sublist.at(sublist.count()-2).toObject().value("@parameters").toArray().first().toString() == "end")
                //break;
        }
        else if (byte == 0x2B) //checkflag
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;

            p.append("checkflag " + QString("special 0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x2D) //checkdailyflag
        {
            QJsonArray p;
            p.append("checkdailyflag");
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
        else if (byte == 0xC6) //bufferboxname
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("bufferboxname " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,4,16,QChar('0')));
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

            if (goto_addresses.contains(goto_offset)) //do not jump again to prevent infinite loops
            {
                QJsonArray p;
                p.append("GOTO INFINITE LOOP -- stopping here");
                list.append(Factory().create_event_command(108,0,p));
                break;
            }
            else //first time jump
            {
                goto_addresses.append(goto_offset);
                offset = goto_offset; //do jump
            }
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

        else if (byte == 0x77) //showcontestwinner
        {
            int v1 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("showcontestwinner " + QString("0x%1").arg(v1,2,16,QChar('0')));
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

            //TODO test this
            if (braille_offset < 0)
            {
                offset -= 2;
                braille_offset = 0;
            }

            QJsonArray p;
            p.append("braille2 " + QString("0x%1").arg(braille_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xD5) //CMD D5 -- unknown (emerald)
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("CMD D5 " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xD7) //warp7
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
            p.append("warp7 " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')).arg(v4,4,16,QChar('0')).arg(v5,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xDA) //hidebox2
        {
            QJsonArray p;
            p.append("hidebox2");
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xDC) //fadescreen3 (emerald only)
        {
            int v1 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("fadescreen3 " + QString("0x%1").arg(v1,2,16,QChar('0')));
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

            if (goto_addresses.contains(jump_to_offset))
            {
                QJsonArray p;
                p.append("Branch exists -- skipping");
                list.append(Factory().create_event_command(108,0,p));
                //break;
            }
            else
            {
                goto_addresses.append(jump_to_offset);
                QJsonArray sublist = this->convert_script_to_rpgmaker_event_list(rom, jump_to_offset, map_id, event_id);
                for (int i = 0; i < sublist.count(); i++)
                {
                    QJsonObject elem = sublist.at(i).toObject();
                    elem.insert("@indent", elem.value("@indent").toInt()+1);
                    list.append(elem);
                }
            }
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

            QJsonArray sublist = this->convert_script_to_rpgmaker_event_list(rom, call_offset, map_id, event_id);
            for (int i = 0; i < sublist.count(); i++)
            {
                QJsonObject elem = sublist.at(i).toObject();
                elem.insert("@indent", elem.value("@indent").toInt()+1);
                list.append(elem);
            }
        }

        else if (byte == 0x09) //callstd
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;

            p.append("callstd " + QString("0x%1").arg(v1,2,16,QChar('0')));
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


        else if (byte == 0x23) //callasm
        {
            int braille_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("callasm " + QString("0x%1").arg(braille_offset,8,16,QChar('0')));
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
        else if (byte == 0x43) //countpokemon
        {
            QJsonArray p;
            p.append("countpokemon");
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
        else if (byte == 0x45) //removeitem
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset); //item
            offset += 2;
            int v2 = rom->read16bit(offset); //amount
            offset += 2;

            p.append("removeitem " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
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

        else if (byte == 0x81) //bufferdecoration
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("bufferdecoration " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x82) //bufferattack
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            p.append("bufferattack " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,4,16,QChar('0')));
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

                p.append(rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_single " + QString("0x%1 0x%2 0x%3 0x%4").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(rom->readText_until_FF(tmp_offset2,&len));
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

                p.append(rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_with_script_no_music " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')).arg(tmp_offset3,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(rom->readText_until_FF(tmp_offset2,&len));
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

                p.append(rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_with_continue_script " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')).arg(tmp_offset3,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(rom->readText_until_FF(tmp_offset2,&len));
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
                p.append(rom->readText_until_FF(tmp_offset1,&len));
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


                p.append(rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_double " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')).arg(tmp_offset3,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(QString("If you have 1 pkmn:\n") +rom->readText_until_FF(tmp_offset3,&len));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(rom->readText_until_FF(tmp_offset2,&len));
                list.append(Factory().create_event_command(101,0,p));

            }
            else if (type == 5) //TRAINER_BATTLE_REMATCH
            {
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset2 = rom->read_offset(offset); //text
                offset += 4;

                int len;
                QJsonArray p;

                p.append(rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_rematch " + QString("0x%1 0x%2 0x%3 0x%4").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(rom->readText_until_FF(tmp_offset2,&len));
                list.append(Factory().create_event_command(101,0,p));
            }
            else if (type == 6) //TRAINER_BATTLE_CONTINUE_SCRIPT_DOUBLE
            {
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset2 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset3 = rom->read_offset(offset); //text
                offset += 4;
                int script_offset = rom->read_offset(offset); //offset
                offset += 4;

                int len;
                QJsonArray p;


                p.append(rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_script_double " + QString("0x%1 0x%2 0x%3 0x%4 0x%5 0x%6").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')).arg(tmp_offset3,8,16,QChar('0')).arg(script_offset,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(QString("If you have 1 pkmn:\n") +rom->readText_until_FF(tmp_offset3,&len));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(rom->readText_until_FF(tmp_offset2,&len));
                list.append(Factory().create_event_command(101,0,p));
            }
            else if (type == 7) //TRAINER_BATTLE_REMATCH_DOUBLE
            {
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset2 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset3 = rom->read_offset(offset); //text
                offset += 4;

                int len;
                QJsonArray p;


                p.append(rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_double_rematch " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')).arg(tmp_offset3,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(QString("If you have 1 pkmn:\n") +rom->readText_until_FF(tmp_offset3,&len));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(rom->readText_until_FF(tmp_offset2,&len));
                list.append(Factory().create_event_command(101,0,p));
            }
            else if (type == 8) //TRAINER_BATTLE_CONTINUE_SCRIPT_DOUBLE_NO_MUSIC
            {
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset2 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset3 = rom->read_offset(offset); //text
                offset += 4;
                int script_offset = rom->read_offset(offset); //offset
                offset += 4;

                int len;
                QJsonArray p;


                p.append(rom->readText_until_FF(tmp_offset1,&len));
                list.append(Factory().create_event_command(101,0,p));
                p = QJsonArray();
                p.append("trainerbattle_script_double_no_music " + QString("0x%1 0x%2 0x%3 0x%4 0x%5 0x%6").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')).arg(tmp_offset3,8,16,QChar('0')).arg(script_offset,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(QString("If you have 1 pkmn:\n") +rom->readText_until_FF(tmp_offset3,&len));
                list.append(Factory().create_event_command(108,0,p));
                p = QJsonArray();
                p.append(rom->readText_until_FF(tmp_offset2,&len));
                list.append(Factory().create_event_command(101,0,p));
            }
            else if (type == 9) //TRAINER_BATTLE_PYRAMID (emerald)
            {
                //TODO: what is this
                int tmp_offset1 = rom->read_offset(offset); //text
                offset += 4;
                int tmp_offset2 = rom->read_offset(offset); //text
                offset += 4;

                QJsonArray p;

                p.append("trainerbattle_pyramid " + QString("0x%1 0x%2 0x%3 0x%4").arg(trainer,4,16,QChar('0')).arg(local_id,4,16,QChar('0')).arg(tmp_offset1,8,16,QChar('0')).arg(tmp_offset2,8,16,QChar('0')));
                list.append(Factory().create_event_command(108,0,p));
            }
            else
            {
                qDebug() << "trainerbattle fail at map " << map_id << "with type" << type;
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
        else if (byte == 0x87) //pokemart2
        {
            int mart_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("pokemart2 " + QString("0x%1").arg(mart_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x88) //pokemart3
        {
            int mart_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("pokemart3 " + QString("0x%1").arg(mart_offset,8,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x89) //pokecasino
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("pokecasino " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x7A) //give egg
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("give egg " + QString("0x%1").arg(v1,4,16,QChar('0')));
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
        else if (byte == 0x7D) //bufferpokemon
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("bufferpokemon " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }


        else if (byte == 0x90) //givemoney
        {
            int v1 = rom->read32bit(offset);
            offset += 4;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("givemoney " + QString("0x%1 0x%2").arg(v1,8,16,QChar('0')).arg(v2,2,16,QChar('0')));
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
        else if (byte == 0x94) //hidemoney
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("hidemoney " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')));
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
        else if (byte == 0x96) //CMD96 -- unknown (emerald)
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("CMD96 " + QString("0x%1").arg(v1,2,16,QChar('0')));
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
        else if (byte == 0x98) //fadescreen delay
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("fadescreen delay " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')));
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
        else if (byte == 0xC1) //hidecoins
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("hidecoins " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')));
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
        else if (byte == 0xB5) //removecoins
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("removecoins " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x9B) //preparemsg2
        {
            int msg_offset = rom->read_offset(offset);
            offset += 4;

            QJsonArray p;
            p.append("preparemsg2 " + QString("0x%1").arg(msg_offset,8,16,QChar('0')));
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
        else if (byte == 0x9E) //checkanimation
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("checkanimation " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x9F) //sethealingplace
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("sethealingplace " + QString("0x%1").arg(v1,4,16,QChar('0')));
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

        else if (byte == 0xAC) //setdooropened
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("setdooropened " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0xAD) //setdoorclosed
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("setdoorclosed " + QString("0x%1 0x%2 ").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xAE) //doorchange
        {
            QJsonArray p;
            p.append("doorchange");
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xC2) //updatecoins
        {
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("updatecoins " + QString("0x%1 0x%2 ").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xC3) //CMDC3
        {
            int v1 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("cmd_c3 " + QString("0x%1").arg(v1,2,16,QChar('0')));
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

        else if (byte == 0x4B) //add decoration
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("add decoration " + QString("0x%1").arg(v1,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x4E) //checkdecoration
        {
            int v1 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("checkdecoration " + QString("0x%1").arg(v1,4,16,QChar('0')));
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
        else if (byte == 0x57) //movesprite
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;
            int v3 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("movesprite " + QString("0x%1 0x%2 0x%3").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')).arg(v3,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x58) //spritevisible
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read8bit(offset);
            offset += 1;
            int v3 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("spritevisible " + QString("0x%1 0x%2 0x%3").arg(v1,4,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x59) //sprite invisible
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read8bit(offset);
            offset += 1;
            int v3 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("sprite invisible " + QString("0x%1 0x%2 0x%3").arg(v1,4,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0x5B) //sprite face
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("sprite face " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,2,16,QChar('0')));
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
        else if (byte == 0x65) //spritebehave
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read8bit(offset);
            offset += 1;

            QJsonArray p;
            p.append("spritebehave " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,2,16,QChar('0')));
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
        else if (byte == 0x36) //fadesong
        {
            QJsonArray p;
            int v1 = rom->read16bit(offset);
            offset += 2;
            p.append("fadesong " + QString("0x%1").arg(v1,4,16,QChar('0')));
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
        else if (byte == 0x38) //fadein
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;

            p.append("fadein "  + QString("0x%1").arg(v1,2,16,QChar('0')));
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
        else if (byte == 0x3A) //warp muted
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
            p.append("warp muted" + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')).arg(v4,4,16,QChar('0')).arg(v5,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x3B) //warp walk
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
            p.append("warp walk" + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')).arg(v4,4,16,QChar('0')).arg(v5,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x3F) //setwarpplace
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
            p.append("setwarpplace " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')).arg(v4,4,16,QChar('0')).arg(v5,4,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x42) //getplayerpos
        {
            int v1 = rom->read16bit(offset);
            offset += 2;
            int v2 = rom->read16bit(offset);
            offset += 2;

            QJsonArray p;
            p.append("getplayerpos " + QString("0x%1 0x%2").arg(v1,4,16,QChar('0')).arg(v2,4,16,QChar('0')));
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
        else if (byte == 0x6E) //yesnobox
        {
            QJsonArray p;
            int v1 = rom->read8bit(offset);
            offset += 1;
            int v2 = rom->read8bit(offset);
            offset += 1;
            p.append("yesnobox " + QString("0x%1 0x%2").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')));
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
        else if (byte == 0x70) //showmultichoice2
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
            int v5 = rom->read8bit(offset);
            offset += 1;
            p.append("showmultichoice2 " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')).arg(v4,2,16,QChar('0')).arg(v5,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0x71) //showmultichoice3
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
            int v5 = rom->read8bit(offset);
            offset += 1;
            p.append("showmultichoice3 " + QString("0x%1 0x%2 0x%3 0x%4 0x%5").arg(v1,2,16,QChar('0')).arg(v2,2,16,QChar('0')).arg(v3,2,16,QChar('0')).arg(v4,2,16,QChar('0')).arg(v5,2,16,QChar('0')));
            list.append(Factory().create_event_command(108,0,p));
        }

        else if (byte == 0xCA) //signmsg
        {
            QJsonArray p;
            p.append("signmsg");
            list.append(Factory().create_event_command(108,0,p));
        }
        else if (byte == 0xCB) //normalmsg
        {
            QJsonArray p;
            p.append("normalmsg");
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
        else if (byte == 0x02) //return
        {
            QJsonArray p;
            p.append("return");
            list.append(Factory().create_event_command(108,0,p));
            break; //
        }
        else if (byte == 0x03) //end properly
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
                list.append(Factory().create_event_command(108,0,p));
                break;
            }

            p.append("unexpected end with byte " + QString("0x%1").arg(byte,2,16,QChar('0')));
            qDebug() << p << QString::number(start_offset,16) << "map id: " << map_id << "event id: " << event_id;

            list.append(Factory().create_event_command(108,0,p));
            break;
        }
    }


    list.append(Factory().create_empty_event_command()); //last
    return list;
}
