#include "gbapalette.h"
#include "gbarom.h"

GBAPalette::GBAPalette(GBARom *rom, int offset, bool compressed)
{
    QByteArray data;
    if (compressed)
        data = rom->decompress(offset);
    else
        data = rom->read_bytes(offset, 32);

    //first color is always transparent
    colors.append(QColor(0,0,0,0));

    for (int i = 1; i < 16; i++)
    {
        int v = 0;
        if (2*i+1 < data.length())
            v = (0xFF & data.at(2*i)) | ((0xFF & data.at(2*i+1)) << 8);
        colors.append(QColor(this->get_red(v),
                              this->get_green(v),
                              this->get_blue(v)));
    }
}
