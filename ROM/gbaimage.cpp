#include "gbaimage.h"
#include "gbarom.h"
#include "gbapalette.h"

GBAImage::GBAImage(GBARom *rom, GBAPalette *palette, int offset, bool compressed)
{
    this->rom = rom;
    this->offset = offset;
    this->pal = palette;

    this->compressed = compressed;
    this->image_offset = offset;
}


QImage GBAImage::toImage(int w, int h)
{
    // 4bpp, 8x8 tiles, tiles stored row by row
    QImage img(w,h, QImage::Format_ARGB32);
    img.fill(Qt::transparent);

    int by_max = h>>3;
    int bx_max = w>>3;
    int needed = 32*by_max*bx_max;

    if (compressed)
        this->image_data = rom->decompress(offset);
    else // not compressed
        this->image_data = rom->read_bytes(offset, needed);

    if (pal == 0 || pal->colors.count() < 16)
        return img;

    int c = 0;
    const char *d = image_data.constData();
    int len = image_data.length();

    for (int by = 0; by < by_max; by++)
    {
        for (int bx = 0; bx < bx_max; bx++)
        {
            for (int y = 0; y < 8; y++)
            {
                for (int x = 0; x < 4; x++)
                {
                    if (c >= len) return img;
                    int col1 = (d[c] & 0xF);
                    int col2 = (0xF & (d[c] >> 4));

                    img.setPixelColor(8*bx + 2*x  ,8*by + y, pal->colors.at(col1));
                    img.setPixelColor(8*bx + 2*x+1,8*by + y, pal->colors.at(col2));
                    c++;
                }
            }
        }
    }

    return img;
}
