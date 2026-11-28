#include "gbarom.h"

namespace {

// Western character set (see charmap.txt of the decompilation projects)
const QString &char_table(int c)
{
    static QString table[256];
    static bool init = false;
    if (!init)
    {
        init = true;
        struct { int code; const char *str; } low[] = {
            {0x00," "},{0x01,"À"},{0x02,"Á"},{0x03,"Â"},{0x04,"Ç"},{0x05,"È"},{0x06,"É"},
            {0x07,"Ê"},{0x08,"Ë"},{0x09,"Ì"},{0x0B,"Î"},{0x0C,"Ï"},{0x0D,"Ò"},{0x0E,"Ó"},
            {0x0F,"Ô"},{0x10,"Œ"},{0x11,"Ù"},{0x12,"Ú"},{0x13,"Û"},{0x14,"Ñ"},{0x15,"ß"},
            {0x16,"à"},{0x17,"á"},{0x19,"ç"},{0x1A,"è"},{0x1B,"é"},{0x1C,"ê"},{0x1D,"ë"},
            {0x1E,"ì"},{0x20,"î"},{0x21,"ï"},{0x22,"ò"},{0x23,"ó"},{0x24,"ô"},{0x25,"œ"},
            {0x26,"ù"},{0x27,"ú"},{0x28,"û"},{0x29,"ñ"},{0x2A,"º"},{0x2B,"ª"},{0x2C,"er"},
            {0x2D,"&"},{0x2E,"+"}};
        for (auto &e : low)
            table[e.code] = QString::fromUtf8(e.str);
        table[0x34] = "Lv"; table[0x35] = "="; table[0x36] = ";";
        table[0x51] = "¿"; table[0x52] = "¡";
        table[0x53] = "Pk"; table[0x54] = "Mn"; table[0x55] = "Po"; table[0x56] = "Ké";
        table[0x57] = "bl"; table[0x58] = "oc"; table[0x59] = "k";
        table[0x5A] = "Í"; table[0x5B] = "%"; table[0x5C] = "("; table[0x5D] = ")";
        table[0x68] = "â"; table[0x6F] = "í";
        table[0x79] = "↑"; table[0x7A] = "↓"; table[0x7B] = "←"; table[0x7C] = "→";
        table[0x84] = "e"; table[0x85] = "<"; table[0x86] = ">";
        table[0xA0] = "re";
        for (int i = 0; i < 10; i++) table[0xA1 + i] = QChar('0' + i);
        table[0xAB] = "!"; table[0xAC] = "?"; table[0xAD] = "."; table[0xAE] = "-";
        table[0xAF] = "·"; table[0xB0] = "…"; table[0xB1] = "“"; table[0xB2] = "”";
        table[0xB3] = "'"; table[0xB4] = "'"; //‘ ’ (kept as ' for compatibility)
        table[0xB5] = "♂"; table[0xB6] = "♀"; table[0xB7] = "¥"; table[0xB8] = ",";
        table[0xB9] = "×"; table[0xBA] = "/";
        for (int i = 0; i < 26; i++) table[0xBB + i] = QChar('A' + i);
        for (int i = 0; i < 26; i++) table[0xD5 + i] = QChar('a' + i);
        table[0xEF] = "▶"; table[0xF0] = ":";
        table[0xF1] = "Ä"; table[0xF2] = "Ö"; table[0xF3] = "Ü";
        table[0xF4] = "ä"; table[0xF5] = "ö"; table[0xF6] = "ü";
        table[0xFA] = "\n"; table[0xFB] = "\n"; table[0xFE] = "\n";
    }
    return table[c & 0xFF];
}

// number of argument bytes of the extended control codes (0xFC xx ...)
int ext_ctrl_code_args(int code)
{
    switch (code)
    {
    case 0x04: return 3;            //color highlight shadow
    case 0x0B: case 0x10: return 2; //play bgm / play se
    case 0x07: case 0x09: case 0x0A: case 0x0F:
    case 0x15: case 0x16: case 0x17: case 0x18: return 0;
    default: return 1;
    }
}

QString placeholder(int id)
{
    switch (id)
    {
    case 0x01: return "\\PN";           //player name (Essentials)
    case 0x02: return "[STR_VAR_1]";
    case 0x03: return "[STR_VAR_2]";
    case 0x04: return "[STR_VAR_3]";
    case 0x05: return "";               //KUN (japanese)
    case 0x06: return "[RIVAL]";
    case 0x07: return "[VERSION]";
    case 0x08: return "[MAGMA]";
    case 0x09: return "[AQUA]";
    case 0x0A: return "[MAXIE]";
    case 0x0B: return "[ARCHIE]";
    case 0x0C: return "[GROUDON]";
    case 0x0D: return "[KYOGRE]";
    default: return QString("[PLACEHOLDER_%1]").arg(id);
    }
}

}

GBARom::GBARom(QString path)
{
    this->path = path;
    QFile file(path);
    if (file.exists() && file.open(QIODevice::ReadOnly))
    {
        this->rom_data = file.readAll();
        this->valid = this->rom_data.length() >= 0x200;
    }
    if (file.isOpen())
        file.close();
}

bool GBARom::is_rom_pointer(quint32 value) const
{
    if (value < 0x08000000u || value >= 0x0A000000u) return false;
    return (int)(value - 0x08000000u) < rom_data.length();
}

int GBARom::read_offset(int pos)
{
    if (pos < 0) return pos;
    if (rom_data.length() < pos+4) return -1;
    quint32 value = (quint32)read32bit(pos);
    if (!is_rom_pointer(value))
        return -1;
    //0x09xxxxxx is the upper half of a 32MB ROM
    return (int)(value - 0x08000000u);
}

bool GBARom::is_null(int pos)
{
    if (pos < 0 || pos+3 >= rom_data.length()) return false;
    return read32bit(pos) == 0;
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

int GBARom::read16bit_signed(int pos)
{
    return (qint16)this->read16bit(pos);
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
    quint32 num = 0xFF & rom_data.at(pos);
    num |= ((0xFF & rom_data.at(pos+1)) << 8);
    num |= ((0xFF &rom_data.at(pos+2)) << 16);
    num |= ((quint32)(0xFF &rom_data.at(pos+3)) << 24);

    return (int)num;
}

int GBARom::read32bit_signed(int pos)
{
    //two's complement, int is 32 bit
    return (qint32)this->read32bit(pos);
}

bool GBARom::isPrintableChar(int c)
{
    if (c == 0x00) return true; //space
    if (c >= 0xFA && c != 0xFF) return false;
    return !char_table(c).isEmpty() && c != 0xFE;
}

QString GBARom::readText(int pos, int len)
{
    QString result = "";
    for (int i = 0; i < len; i++)
    {
        int c = this->read8bit(pos++);
        if (c == 0xFF)
            result += "\n-----------\n"; //TODO: readArray where 0xFF is separator
        else if (c == 0xFC) //extended control code: skip arguments
        {
            int code = this->read8bit(pos++); i++;
            int args = ext_ctrl_code_args(code);
            pos += args; i += args;
        }
        else if (c == 0xFD) //placeholder
        {
            result += placeholder(this->read8bit(pos++)); i++;
        }
        else if (c == 0xF7 || c == 0xF8 || c == 0xF9) //one argument
        {
            pos++; i++;
        }
        else
            result += char_table(c);
    }

    return result;
}

QString GBARom::readText_until_FF(int pos, int *expected_length)
{
    int i = 0;
    while (pos+i < rom_data.length() && this->read8bit(pos+i) != 0xFF && i < 0x10000)
        i++;

    *expected_length = i;
    return this->readText(pos,i);
}

QString GBARom::readFixedText(int pos, int field_len)
{
    int i = 0;
    while (i < field_len && this->read8bit(pos+i) != 0xFF)
        i++;
    return this->readText(pos, i);
}

QList<QStringList> GBARom::readMessage(int pos, int max_len)
{
    QList<QStringList> paragraphs;
    QStringList lines;
    QString line;
    if (pos < 0)
        return paragraphs;

    for (int i = 0; i < max_len; i++)
    {
        if (pos >= rom_data.length())
            break;
        int c = this->read8bit(pos++);
        if (c == 0xFF)
            break;
        else if (c == 0xFE) //newline
        {
            lines << line;
            line = "";
        }
        else if (c == 0xFA || c == 0xFB) //scroll / new paragraph
        {
            lines << line;
            paragraphs << lines;
            lines = QStringList();
            line = "";
        }
        else if (c == 0xFC)
        {
            int code = this->read8bit(pos++); i++;
            int args = ext_ctrl_code_args(code);
            pos += args; i += args;
        }
        else if (c == 0xFD)
        {
            line += placeholder(this->read8bit(pos++)); i++;
        }
        else if (c == 0xF7 || c == 0xF8 || c == 0xF9)
        {
            pos++; i++;
        }
        else
            line += char_table(c);
    }
    if (!line.isEmpty() || !lines.isEmpty())
    {
        lines << line;
        paragraphs << lines;
    }
    return paragraphs;
}

bool GBARom::isText(int pos, int min_len, int max_len, bool allow_control)
{
    if (pos < 0 || pos >= rom_data.length()) return false;
    for (int i = 0; i <= max_len; i++)
    {
        int c = this->read8bit(pos+i);
        if (c == 0xFF)
            return i >= min_len;
        if (allow_control && (c == 0xFE || c == 0xFA || c == 0xFB))
            continue;
        if (allow_control && (c == 0xFC || c == 0xFD))
        {
            i++;
            continue;
        }
        if (!isPrintableChar(c))
            return false;
    }
    return false;
}

int GBARom::lz77_size(int offset)
{
    if (this->read8bit(offset) != 0x10) return -1;
    return this->read24bit(offset+1);
}

bool GBARom::is_lz77(int offset, int expected_size)
{
    if (offset < 0 || offset+4 >= rom_data.length()) return false;
    int size = lz77_size(offset);
    if (size <= 0 || size > 0x40000) return false;
    if (expected_size >= 0 && size != expected_size) return false;
    // the first block is always a literal (nothing to copy from yet)
    return (this->read8bit(offset+4) & 0x80) == 0;
}

QByteArray GBARom::decompress(int offset)
{
    if (offset < 0 || offset+4 >= rom_data.length())
        return QByteArray();
    if (this->read8bit(offset) != 0x10)
    {
        //not LZ77 compressed (some hacks use broken headers, try anyway)
        //qDebug() << "no lz77 header at" << QString::number(offset,16);
    }
    int length = this->read24bit(offset+1);
    if (length <= 0 || length > 0x100000) return QByteArray();
    QByteArray result(length, '\0');
    int dest_pos = 0;
    offset += 4;

    while (true)
    {
        if (offset >= rom_data.length())
            return QByteArray();
        int flags = this->read8bit(offset); offset++;
        for (int i = 0; i < 8; i++)
        {
            if ((flags & 0x80) != 0)
            {
                int v1 = this->read8bit(offset); offset++;
                int v2 = this->read8bit(offset); offset++;

                int size = (v1 >> 4) + 3;
                int dist = ((v1 & 0xF) << 8 | v2) + 1;

                int pos = dest_pos - dist;

                if (dest_pos + size > length)
                {
                    //should not happen
                    size = length - dest_pos;
                }

                if (pos < 0)
                {
                    qDebug() << "compression error";
                    return QByteArray();
                }

                for (int j = 0; j < size; j++)
                {
                    result[dest_pos] = result[pos+j];
                    dest_pos++;
                }
            }
            else
            {
                result[dest_pos] = this->read8bit(offset); offset++;
                dest_pos++;
            }
            flags <<= 1;
            if (dest_pos == length)
                return result;
        }
    }
}

QByteArray GBARom::read_bytes(int offset, int size)
{
    if (offset < 0) return QByteArray();
    return this->rom_data.mid(offset, size);
}

QString GBARom::game_code()
{
    return QString::fromLatin1(rom_data.mid(0xAC, 4));
}

QString GBARom::game_title()
{
    return QString::fromLatin1(rom_data.mid(0xA0, 12)).trimmed();
}
