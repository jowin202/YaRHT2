#ifndef GBAROM_H
#define GBAROM_H

#include <QString>
#include <QFile>
#include <QDebug>

class GBARom
{
public:
    GBARom(QString path);

    int read_offset(int pos);

    int read8bit(int pos);
    int read16bit(int pos);
    int read24bit(int pos);
    int read32bit(int pos);
    int read32bit_signed(int pos);

    QString readText(int pos, int len);
    QString readText_until_FF(int pos, int *expected_length);

    QByteArray decompress(int offset);
    QByteArray read_bytes(int offset, int size);

    QByteArray rom_data;
    bool valid = false;
};

#endif // GBAROM_H
