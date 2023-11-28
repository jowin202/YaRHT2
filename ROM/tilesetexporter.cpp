#include "tilesetexporter.h"
#include "gbarom.h"

TilesetExporter::TilesetExporter(QString path)
{
    this->path = path;
}

void TilesetExporter::get_tileset(GBARom *rom, int offset)
{
    bool compressed = rom->read8bit(offset) > 0;
    bool primary = (rom->read8bit(offset+1) == 0);
    //Skip 2 bytes
    int image_offset = rom->read_offset(offset+4);
    int palette_offset = rom->read_offset(offset+8);
    int blocks_offset = rom->read_offset(offset+12);
    int unknown_offset = rom->read_offset(offset+16);
    int block_metadata_offset = rom->read_offset(offset+20);

    QJsonObject tileset;
    tileset.insert("compressed", compressed);
    tileset.insert("image_offset", image_offset);
    tileset.insert("palette_offset", palette_offset);
    tileset.insert("blocks_offset", blocks_offset);
    tileset.insert("unknown_offset", unknown_offset);
    tileset.insert("block_metadata_offset", block_metadata_offset);

    if (primary && !this->primary_tilesets.contains(offset))
    {
        this->primary_tilesets.insert(offset,tileset);
    }
    else if (!this->secondary_tilesets.contains(offset))
        this->secondary_tilesets.insert(offset,tileset);
}

QJsonObject TilesetExporter::generate_tilesets(GBARom *rom)
{
    QList<int> primaries = this->primary_tilesets.keys();
    QJsonObject tilesets_position_offsets;
    tilesets_position_offsets.insert("@mode", "all-in-one");

    for (int i = 0; i < primaries.count(); i++)
    {
        int tileset_pos = 0;
        QJsonObject current_tileset_position_offsets;

        QList<QImage> images;
        QJsonObject tileset1 = this->primary_tilesets.value(primaries.at(i));
        for (int j = 0; j < secondaries_to_primary_tileset.values(primaries.at(i)).count(); j++)
        {
            QJsonObject tileset2 = this->secondary_tilesets.value(secondaries_to_primary_tileset.values(primaries.at(i)).at(j));
            QImage block = this->generate_block_image(rom, tileset1,tileset2);
            if (j==0) //create primary tileset at first run
            {
                images.append(this->generate_tileset_image(rom, tileset1, &block));
                tileset_pos += images.last().height()/16*8;
                current_tileset_position_offsets.insert("min", images.last().height()/16*8);
                //images.last().save("/tmp/test/" + QString("%1.png").arg(primaries.at(i),7,16));
            }
            images.append(this->generate_tileset_image(rom, tileset2, &block));
            current_tileset_position_offsets.insert(QString::number(secondaries_to_primary_tileset.values(primaries.at(i)).at(j),16), tileset_pos);
            //images.last().save("/tmp/test/" + QString("%1.png").arg(secondaries_to_primary_tileset.values(primaries.at(i)).at(j),7,16));
            tileset_pos += images.last().height()/16*8;
        }
        tilesets_position_offsets.insert(QString::number(primaries.at(i),16), current_tileset_position_offsets);

        int height = 0;
        for (int p = 0; p < images.length(); p++)
            height += images.at(p).height();

        QImage img(128,height, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter painter(&img);
        int y_offset = 0;
        for (int p = 0; p < images.length(); p++){
            painter.drawImage(0,y_offset,images.at(p));
            y_offset += images.at(p).height();
        }
        painter.end();
        img = img.scaledToWidth(256);
        img.save(this->path + "tileset_" + QString::number(primaries.at(i),16) + ".png");
    }
    return tilesets_position_offsets;
}

QJsonObject TilesetExporter::generate_tilesets_individually(GBARom *rom)
{
    QList<int> primaries = this->primary_tilesets.keys();
    QJsonObject result;
    result.insert("@mode", "individual");
    QJsonArray list;


    int tileset1_height = 0;

    for (int i = 0; i < primaries.count(); i++)
    {
        QJsonObject tileset1 = this->primary_tilesets.value(primaries.at(i));
        for (int j = 0; j < secondaries_to_primary_tileset.values(primaries.at(i)).count(); j++)
        {
            QJsonObject tileset2 = this->secondary_tilesets.value(secondaries_to_primary_tileset.values(primaries.at(i)).at(j));
            QImage block = this->generate_block_image(rom, tileset1,tileset2);
            QImage tileset1_img = this->generate_tileset_image(rom, tileset1, &block);
            QImage tileset2_img = this->generate_tileset_image(rom, tileset2, &block);
            tileset1_height = qMax(tileset1_img.height(), tileset1_height); //do this for emerald


            QImage img(128,tileset1_height + tileset2_img.height(), QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            QPainter painter(&img);
            painter.drawImage(0,0,tileset1_img);
            painter.drawImage(0,tileset1_height,tileset2_img);
            painter.end();
            list.append(QString::number(primaries.at(i),16) + "_" + QString::number(secondaries_to_primary_tileset.values(primaries.at(i)).at(j),16));
            img = img.scaledToWidth(256);
            img.save(this->path + "tileset_" + QString::number(primaries.at(i),16) + "_" + QString::number(secondaries_to_primary_tileset.values(primaries.at(i)).at(j),16) + ".png");
            //block.save(this->path + "block_" + QString::number(primaries.at(i),16) + "_" + QString::number(secondaries_to_primary_tileset.values(primaries.at(i)).at(j),16) + ".png");
        }
    }
    result.insert("@list", list);
    return result;
}



QByteArray TilesetExporter::decompress(GBARom *rom, int offset)
{
    int length = rom->read24bit(offset+1);
    QByteArray result(length, '\0');
    int dest_pos = 0;
    offset += 4;

    while (true)
    {
        int flags = rom->read8bit(offset); offset++;

        for (int i = 0; i < 8; i++)
        {
            if ((flags & 0x80) != 0)
            {
                int v1 = rom->read8bit(offset); offset++;
                int v2 = rom->read8bit(offset); offset++;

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
                    //qDebug() << "TODO: compression error";
                    return QByteArray();
                    //exit(1);
                }

                for (int j = 0; j < size; j++)
                {
                    result[dest_pos] = result[pos+j];
                    dest_pos++;
                }
            }
            else
            {
                result[dest_pos] = rom->read8bit(offset); offset++;
                dest_pos++;
            }
            flags <<= 1;
            if (dest_pos == length)
                return result;
        }
    }
}

QJsonArray TilesetExporter::get_palette(GBARom *rom, int offset, bool compressed)
{
    QJsonArray colors;
    QByteArray data;
    if (compressed)
    {
        data = this->decompress(rom, offset);
    }

    //first color is always transparent
    QJsonArray col;
    for (int i = 0; i < 4; i++)
        col.append(0); //rgb,alpha = 0
    colors.append(col);


    for (int i = 1; i < 16; i++)
    {
        int v = (compressed ? (0xFF & data[2*i]) | (data[2*i+1] << 8) : rom->read16bit(offset + 2*i));
        QJsonArray color;
        color.append(this->get_red(v));
        color.append(this->get_green(v));
        color.append(this->get_blue(v));
        color.append(255); //alpha_channel
        colors.append(color);
    }

    return colors;
}

QImage TilesetExporter::generate_block_image(GBARom *rom, QJsonObject tileset1, QJsonObject tileset2)
{
    int i;
    QJsonArray palettes;
    for (i = 0; i < 7; i++)
    {
        QJsonArray pal = this->get_palette(rom, tileset1.value("palette_offset").toInt() + 32*i);
        if (pal.at(1) == pal.at(2) && pal.at(2) == pal.at(3) && pal.at(3) == pal.at(4))
            break; //skip if invalid and get palette from secondary
        palettes.append(pal);
    }
    for ( ; i < 16; i++)
        palettes.append(this->get_palette(rom, tileset2.value("palette_offset").toInt() + 32*i));

    QByteArray image_data1, image_data2;
    if (tileset1.value("compressed").toBool())
        image_data1 = this->decompress(rom, tileset1.value("image_offset").toInt());
    else
        image_data1 = rom->rom_data.mid(tileset1.value("image_offset").toInt(), 0xFFFF>>1);
    if (tileset2.value("compressed").toBool())
        image_data2 = this->decompress(rom, tileset2.value("image_offset").toInt());
    else
        image_data2 = rom->rom_data.mid(tileset2.value("image_offset").toInt(), 0xFFFF>>1);

    int rows = ((image_data1.length()-1)/(16*32)+1); //ceiling
    int rows2 = ((image_data2.length()-1)/(16*32)+1);
    QImage img(16*16*8, 8*(rows+rows2), QImage::Format_ARGB32);

    for (int pal = 0; pal < 16; pal++)
    {
        int rows = ((image_data1.length()-1)/(16*32)+1); //ceiling
        int rows2 = ((image_data2.length()-1)/(16*32)+1);

        for (int y = 0; y < rows+rows2; y++)
        {
            for (int x = 0; x < 16; x++)
            {
                QByteArray block;
                if (y < rows)
                    block = image_data1.mid(32*(16*y+x), 32);
                else
                    block = image_data2.mid(32*(16*(y-rows)+x), 32);
                if (block.length() != 32) continue;

                for (int yb = 0; yb < 8; yb++)
                {
                    for (int xb = 0; xb < 4; xb++)
                    {
                        QColor c1;
                        QColor c2;
                        QJsonArray array1 = palettes.at(pal).toArray().at(((block[4*yb+xb] >> 4) & 0xF)).toArray();
                        QJsonArray array2 = palettes.at(pal).toArray().at( (block[4*yb+xb] & 0xF)).toArray();
                        c1 = QColor(array1.at(0).toInt(),array1.at(1).toInt(),array1.at(2).toInt(),array1.at(3).toInt());
                        c2 = QColor(array2.at(0).toInt(),array2.at(1).toInt(),array2.at(2).toInt(),array2.at(3).toInt());

                        img.setPixelColor(16*8*pal + 8*x + 2*xb+1,8*y + yb, c1);
                        img.setPixelColor(16*8*pal + 8*x + 2*xb  ,8*y + yb, c2);
                    }
                }
            }
        }
    }
    return img;
}

QImage TilesetExporter::generate_tileset_image(GBARom *rom, QJsonObject tileset, QImage *block_image)
{
    int tileset_tiles_a = (tileset.value("block_metadata_offset").toInt() - tileset.value("blocks_offset").toInt())/16;
    int tileset_tiles_b = (tileset.value("unknown_offset").toInt() - tileset.value("blocks_offset").toInt())/16;

    int tileset_tiles;
    if ( tileset_tiles_a < 0 && tileset_tiles_b > 0 ) tileset_tiles = tileset_tiles_b;
    else if ( tileset_tiles_b < 0 && tileset_tiles_a > 0 ) tileset_tiles = tileset_tiles_a;
    else if ( tileset_tiles_a < 0 && tileset_tiles_b < 0 )
        tileset_tiles = 2048;
    else tileset_tiles = qMin(tileset_tiles_a,tileset_tiles_b);

    int tileset_rows = (tileset_tiles-1)/8+1;

    int b1,b2,b3,b4;
    int offset = tileset.value("blocks_offset").toInt();

    QImage img = QImage(128, 16*tileset_rows , QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    QPainter painter(&img);
    for (int y = 0; y < tileset_rows; y++)
    {
        for (int x = 0; x < 8; x++)
        {
            b1 = rom->read16bit(offset+16*(8*y+x) + 0);
            b2 = rom->read16bit(offset+16*(8*y+x) + 2);
            b3 = rom->read16bit(offset+16*(8*y+x) + 4);
            b4 = rom->read16bit(offset+16*(8*y+x) + 6);
            painter.drawImage(QRect(16*x+0,16*y+0,8,8), this->get_block_by_num(block_image,b1));
            painter.drawImage(QRect(16*x+8,16*y+0,8,8), this->get_block_by_num(block_image,b2));
            painter.drawImage(QRect(16*x+0,16*y+8,8,8), this->get_block_by_num(block_image,b3));
            painter.drawImage(QRect(16*x+8,16*y+8,8,8), this->get_block_by_num(block_image,b4));
            b1 = rom->read16bit(offset+16*(8*y+x) + 8);
            b2 = rom->read16bit(offset+16*(8*y+x) + 10);
            b3 = rom->read16bit(offset+16*(8*y+x) + 12);
            b4 = rom->read16bit(offset+16*(8*y+x) + 14);
            painter.drawImage(QRect(16*x+0,16*y+0,8,8), this->get_block_by_num(block_image,b1));
            painter.drawImage(QRect(16*x+8,16*y+0,8,8), this->get_block_by_num(block_image,b2));
            painter.drawImage(QRect(16*x+0,16*y+8,8,8), this->get_block_by_num(block_image,b3));
            painter.drawImage(QRect(16*x+8,16*y+8,8,8), this->get_block_by_num(block_image,b4));
        }
    }

    painter.end();
    return img;
}

QImage TilesetExporter::get_block_by_num(QImage *block_image, int n)
{
    int palette = n>>12;
    bool xflip = (n & 0x400) > 0;
    bool yflip = (n & 0x800) > 0;

    n = n & 0x3FF;

    int x = n % 16;
    int y = n / 16;

    QImage block = block_image->copy(16*8*palette + 8*x,8*y,8,8);

    block = block.mirrored(xflip,yflip);

    return block;
}
