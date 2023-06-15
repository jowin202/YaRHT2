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
