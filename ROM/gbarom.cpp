#include "gbarom.h"

GBARom::GBARom(QString path)
{
    QFile file(path);
    if (file.exists() && file.open(QIODevice::ReadOnly))
    {
        this->rom_data = file.readAll();
        this->valid = true;
    }
    if (file.isOpen())
        file.close();
}

int GBARom::read_offset(int pos)
{
    if (rom_data.length() < pos+4) return -1;
    if (pos < 0) return pos;
    int num = 0xFF & rom_data.at(pos);
    num |= ((0xFF & rom_data.at(pos+1)) << 8);
    num |= ((0xFF & rom_data.at(pos+2)) << 16);

    if (rom_data.at(pos+3) != 0x08 && rom_data.at(pos+3) != 0x09)
        return -1;

    return num;
}

int GBARom::read8bit(int pos)
{
    if (pos < 0 || pos >= rom_data.length()) return 0;
    int num = 0xFF & rom_data.at(pos);
    return num;
}

int GBARom::read16bit(int pos)
{
    if (pos < 0 || pos+1 >= rom_data.length()) return 0;
    int num = 0xFF & rom_data.at(pos);
    num |= ((0xFF & rom_data.at(pos+1)) << 8);

    return num;
}

int GBARom::read24bit(int pos)
{
    if (pos < 0 || pos+2 >= rom_data.length()) return 0;
    int num = 0xFF & rom_data.at(pos);
    num |= ((0xFF & rom_data.at(pos+1)) << 8);
    num |= ((0xFF &rom_data.at(pos+2)) << 16);

    return num;
}

int GBARom::read32bit(int pos)
{
    if (pos < 0 || pos+3 >= rom_data.length()) return 0;
    int num = 0xFF & rom_data.at(pos);
    num |= ((0xFF & rom_data.at(pos+1)) << 8);
    num |= ((0xFF &rom_data.at(pos+2)) << 16);
    num |= ((0xFF &rom_data.at(pos+3)) << 24);

    return num;
}

int GBARom::read32bit_signed(int pos)
{
    if (pos < 0 || pos+3 >= rom_data.length()) return 0;
    int num = 0xFF & rom_data.at(pos);
    num |= ((0xFF & rom_data.at(pos+1)) << 8);
    num |= ((0xFF &rom_data.at(pos+2)) << 16);
    num |= ((0xFF &rom_data.at(pos+3)) << 24);

    if ((0xFF &rom_data.at(pos+3) >> 3) > 0)
    {
        num ^= 0xFFFFFFFF;
        num += 1;
        num = -num;
    }
    return num;
}

QString GBARom::readText(int pos, int len)
{
    QString result = "";
    for (int i = 0; i < len; i++)
    {
        int c = this->read8bit(pos++);
        if (c >= 0xbb && c <= 0xd4)
            result += QChar(c - 0xbb + 'A');
        else if (c >= 0xd5 && c <= 0xef)
            result += QChar(c - 0xd5 + 'a');
        else if (c >= 0xa1 && c <= 0xaa)
            result += QChar(c - 0xa1 + '0');
        else if (c == 0xfe)
            result += "\n";
        else if (c == 0xb8)
            result += ",";
        else if (c == 0x1b)
            result += "é"; //pokemon e
        else if (c == 0xad)
            result += ".";
        else if (c == 0xae)
            result += "-";
        else if (c == 0xb3 || c == 0xb4)
            result += "\'";
        else if (c == 0xB6)
            result += "♀";
        else if (c == 0xB5)
            result += "♂";
        else if (c == 0xFB)
            result += ": ";
        else if (c == 0x00)
            result += " ";
        else if (c == 0xFF)
            result += "\n-----------\n"; //TODO: readArray where 0xFF is separator
    }

    return result;
}

QString GBARom::readText_until_FF(int pos, int *expected_length)
{
    int i = 0;
    while (this->read8bit(pos+i) != 0xFF)
        i++;

    *expected_length = i;
    return this->readText(pos,i);
}
