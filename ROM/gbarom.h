#ifndef GBAROM_H
#define GBAROM_H

#include <QString>
#include <QStringList>
#include <QFile>
#include <QDebug>

/*
 * Raw access to a GBA ROM image.
 *
 * All offsets used inside YaRHT2 are file offsets (0x08000000 already removed).
 * Pointers into the ROM are stored as 0x08xxxxxx or 0x09xxxxxx (mirror for
 * ROMs > 16MB), see read_offset().
 */
class GBARom
{
public:
    GBARom(QString path);

    // returns the file offset of a ROM pointer stored at pos, -1 if the value
    // at pos is not a pointer into the ROM (NULL, RAM pointer, garbage ...)
    int read_offset(int pos);
    // true if value (as stored in the ROM) points into this ROM
    bool is_rom_pointer(quint32 value) const;
    // true if the value at pos is NULL (0x00000000)
    bool is_null(int pos);

    int read8bit(int pos);
    int read16bit(int pos);
    int read16bit_signed(int pos);
    int read24bit(int pos);
    int read32bit(int pos);
    int read32bit_signed(int pos);

    // Text decoding (international charset of the western releases)
    QString readText(int pos, int len);
    QString readText_until_FF(int pos, int *expected_length);
    // Reads a fixed size string field (e.g. 11 bytes species names)
    QString readFixedText(int pos, int field_len);
    // Decodes a message for RPG Maker / Essentials: returns the paragraphs of
    // the message, every paragraph is split into its lines.
    // Placeholders are replaced with Essentials codes (\PN ...).
    QList<QStringList> readMessage(int pos, int max_len = 1024);
    // true if pos holds a 0xFF terminated string of printable characters
    // with a length of min_len .. max_len
    bool isText(int pos, int min_len, int max_len, bool allow_control = false);
    static bool isPrintableChar(int c);

    // LZ77 (BIOS 0x10) decompression, returns empty array on error
    QByteArray decompress(int offset);
    // true if offset looks like the start of LZ77 data, optionally with the
    // given decompressed size
    bool is_lz77(int offset, int expected_size = -1);
    int lz77_size(int offset);

    QByteArray read_bytes(int offset, int size);

    QString game_code();
    QString game_title();

    int size() const { return rom_data.length(); }

    QByteArray rom_data;
    bool valid = false;
    QString path;
};

#endif // GBAROM_H
