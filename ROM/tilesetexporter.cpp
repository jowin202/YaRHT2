#include "tilesetexporter.h"
#include "gbarom.h"

namespace {
QString hex(int v) { return QString::number(v, 16); }
}

TilesetExporter::TilesetExporter(QString path)
{
    this->path = path;
}

void TilesetExporter::get_tileset(GBARom *rom, int offset)
{
    if (offset < 0) return;
    if (this->primary_tilesets.contains(offset) || this->secondary_tilesets.contains(offset))
        return;

    bool compressed = rom->read8bit(offset) > 0;
    bool primary = (rom->read8bit(offset+1) == 0);
    //Skip 2 bytes
    int image_offset = rom->read_offset(offset+4);
    int palette_offset = rom->read_offset(offset+8);
    int blocks_offset = rom->read_offset(offset+12);
    int unknown_offset = rom->read_offset(offset+16);
    int block_metadata_offset = rom->read_offset(offset+20);

    QJsonObject tileset;
    tileset.insert("offset", offset);
    tileset.insert("compressed", compressed);
    tileset.insert("primary", primary);
    tileset.insert("image_offset", image_offset);
    tileset.insert("palette_offset", palette_offset);
    tileset.insert("blocks_offset", blocks_offset);
    tileset.insert("unknown_offset", unknown_offset);
    tileset.insert("block_metadata_offset", block_metadata_offset);

    //metatile attributes, depends on the engine
    int attributes_offset = -1;
    if (engine.engine != GameEngine::Unknown)
        attributes_offset = rom->read_offset(offset + engine.attributes_field);
    tileset.insert("attributes_offset", attributes_offset);

    if (primary)
        this->primary_tilesets.insert(offset,tileset);
    else
        this->secondary_tilesets.insert(offset,tileset);
}

QJsonObject TilesetExporter::tileset_info(int offset)
{
    if (primary_tilesets.contains(offset)) return primary_tilesets.value(offset);
    return secondary_tilesets.value(offset);
}

int TilesetExporter::metatile_count(const QJsonObject &tileset, bool primary)
{
    int max = 2048;
    if (engine.engine != GameEngine::Unknown)
        max = primary ? engine.primary_metatiles : engine.total_metatiles - engine.primary_metatiles;

    int blocks = tileset.value("blocks_offset").toInt();
    if (engine.engine != GameEngine::Unknown)
    {
        //the attributes are stored directly after the metatiles in all vanilla games
        int attr = tileset.value("attributes_offset").toInt();
        int count = (attr - blocks)/16;
        if (count > 0 && count <= max) return count;
    }

    //empirical: one of the two pointers behind the metatiles is the attribute table
    int tileset_tiles_a = (tileset.value("block_metadata_offset").toInt() - blocks)/16;
    int tileset_tiles_b = (tileset.value("unknown_offset").toInt() - blocks)/16;

    int tileset_tiles;
    if ( tileset_tiles_a <= 0 && tileset_tiles_b > 0 ) tileset_tiles = tileset_tiles_b;
    else if ( tileset_tiles_b <= 0 && tileset_tiles_a > 0 ) tileset_tiles = tileset_tiles_a;
    else if ( tileset_tiles_a <= 0 && tileset_tiles_b <= 0 )
        tileset_tiles = max;
    else tileset_tiles = qMin(tileset_tiles_a,tileset_tiles_b);

    return qMin(tileset_tiles, max);
}

QByteArray TilesetExporter::tile_data(GBARom *rom, const QJsonObject &tileset, int max_tiles)
{
    QByteArray data;
    if (tileset.value("compressed").toBool())
        data = rom->decompress(tileset.value("image_offset").toInt());
    else
        data = rom->read_bytes(tileset.value("image_offset").toInt(), max_tiles > 0 ? 32*max_tiles : 0xFFFF>>1);
    if (max_tiles > 0 && data.length() > 32*max_tiles)
        data.truncate(32*max_tiles);
    return data;
}

QVector<QRgb> TilesetExporter::get_palettes(GBARom *rom, const QJsonObject &tileset1, const QJsonObject &tileset2)
{
    // 16 palettes x 16 colors, color 0 is transparent
    QVector<QRgb> colors(256, qRgba(0,0,0,0));
    int pal1 = tileset1.value("palette_offset").toInt();
    int pal2 = tileset2.value("palette_offset").toInt();

    int primary_palettes;
    if (engine.engine != GameEngine::Unknown)
        primary_palettes = engine.primary_palettes;
    else
    {
        //empirical: the unused primary palettes are empty
        for (primary_palettes = 0; primary_palettes < 7; primary_palettes++)
        {
            int o = pal1 + 32*primary_palettes;
            int c1 = rom->read16bit(o+2), c2 = rom->read16bit(o+4), c3 = rom->read16bit(o+6), c4 = rom->read16bit(o+8);
            if (c1 == c2 && c2 == c3 && c3 == c4)
                break;
        }
    }

    for (int p = 0; p < 16; p++)
    {
        int base = (p < primary_palettes ? pal1 : pal2) + 32*p;
        for (int c = 1; c < 16; c++)
        {
            int v = rom->read16bit(base + 2*c);
            colors[16*p+c] = qRgba(get_red(v), get_green(v), get_blue(v), 255);
        }
    }
    return colors;
}

TilesetExporter::RenderedPair TilesetExporter::render_pair(GBARom *rom, int primary_offset, int secondary_offset)
{
    QPair<int,int> key(primary_offset, secondary_offset);
    if (render_cache.contains(key))
        return render_cache.value(key);

    if (!primary_tilesets.contains(primary_offset) && !secondary_tilesets.contains(primary_offset))
        get_tileset(rom, primary_offset);
    if (!primary_tilesets.contains(secondary_offset) && !secondary_tilesets.contains(secondary_offset))
        get_tileset(rom, secondary_offset);
    QJsonObject t1 = tileset_info(primary_offset);
    QJsonObject t2 = tileset_info(secondary_offset);

    RenderedPair r;
    r.primary = primary_offset;
    r.secondary = secondary_offset;

    // ---- tiles ----
    bool known = engine.engine != GameEngine::Unknown;
    QByteArray tiles1 = tile_data(rom, t1, known ? engine.primary_tiles : 0);
    QByteArray tiles2 = tile_data(rom, t2, known ? engine.total_tiles - engine.primary_tiles : 0);
    int primary_tiles = known ? engine.primary_tiles : 16*((tiles1.length()-1)/(16*32)+1);

    // ---- metatiles ----
    int count1 = metatile_count(t1, true);
    int count2 = metatile_count(t2, false);
    int primary_slots = known ? engine.primary_metatiles : 8*((count1+7)/8);
    r.primary_slots = primary_slots;
    r.slot_count = 8*((primary_slots + count2 + 7)/8);

    QVector<QRgb> pal = get_palettes(rom, t1, t2);

    r.bottom = QImage(128, 2*r.slot_count, QImage::Format_ARGB32);
    r.top = QImage(128, 2*r.slot_count, QImage::Format_ARGB32);
    r.bottom.fill(Qt::transparent);
    r.top.fill(Qt::transparent);
    r.attributes.fill(0, r.slot_count);
    r.top_empty.fill(true, r.slot_count);

    auto draw_tile = [&](QImage &img, int px, int py, int entry, bool &drawn) {
        int n = entry & 0x3FF;
        bool xflip = entry & 0x400;
        bool yflip = entry & 0x800;
        int p = (entry >> 12) & 0xF;
        const QByteArray *src;
        int idx;
        if (n < primary_tiles) { src = &tiles1; idx = n; }
        else { src = &tiles2; idx = n - primary_tiles; }
        if (32*idx + 32 > src->length()) return;
        const char *d = src->constData() + 32*idx;
        for (int y = 0; y < 8; y++)
        {
            QRgb *line = (QRgb*)img.scanLine(py + (yflip ? 7-y : y));
            for (int x = 0; x < 8; x++)
            {
                int byte = 0xFF & d[4*y + x/2];
                int c = (x & 1) ? (byte >> 4) : (byte & 0xF);
                if (c == 0) continue;
                line[px + (xflip ? 7-x : x)] = pal[16*p + c];
                drawn = true;
            }
        }
    };

    for (int slot = 0; slot < r.slot_count; slot++)
    {
        int metatiles_offset;
        int index;
        int attr_offset;
        if (slot < primary_slots)
        {
            if (slot >= count1) continue;
            index = slot;
            metatiles_offset = t1.value("blocks_offset").toInt();
            attr_offset = t1.value("attributes_offset").toInt();
        }
        else
        {
            index = slot - primary_slots;
            if (index >= count2) continue;
            metatiles_offset = t2.value("blocks_offset").toInt();
            attr_offset = t2.value("attributes_offset").toInt();
        }

        if (attr_offset >= 0)
            r.attributes[slot] = engine.attribute_size == 4 ? (quint32)rom->read32bit(attr_offset + 4*index)
                                                            : (quint32)rom->read16bit(attr_offset + 2*index);

        int x = 16*(slot % 8);
        int y = 16*(slot / 8);
        bool dummy = false, top_drawn = false;
        int base = metatiles_offset + 16*index;
        for (int i = 0; i < 4; i++)
            draw_tile(r.bottom, x + 8*(i&1), y + 8*(i>>1), rom->read16bit(base + 2*i), dummy);
        for (int i = 0; i < 4; i++)
            draw_tile(r.top, x + 8*(i&1), y + 8*(i>>1), rom->read16bit(base + 8 + 2*i), top_drawn);
        r.top_empty[slot] = !top_drawn;
    }

    r.combined = r.bottom.copy();
    QPainter painter(&r.combined);
    painter.drawImage(0, 0, r.top);
    painter.end();

    render_cache.insert(key, r);
    return r;
}

QImage TilesetExporter::render_map(GBARom *rom, int primary_offset, int secondary_offset, int width, int height, const QJsonArray &map_data)
{
    RenderedPair pair = render_pair(rom, primary_offset, secondary_offset);
    QImage img(16*width, 16*height, QImage::Format_ARGB32);
    // transparent pixels show the backdrop color of the GBA: color 0 of BG palette 0
    // (the first color of the primary tileset palettes)
    int v = rom->read16bit(tileset_info(primary_offset).value("palette_offset").toInt());
    img.fill(qRgba(get_red(v), get_green(v), get_blue(v), 255));
    QPainter painter(&img);
    for (int i = 0; i < width*height && i < map_data.count(); i++)
    {
        int id = map_data.at(i).toInt() & 0x3FF;
        if (id >= pair.slot_count) continue;
        painter.drawImage(16*(i % width), 16*(i / width), pair.combined, 16*(id % 8), 16*(id / 8), 16, 16);
    }
    painter.end();
    return img;
}

QJsonObject TilesetExporter::generate_tilesets(GBARom *rom)
{
    // all-in-one mode: the primary tileset and all its secondaries in one image
    QList<int> primaries = this->primary_tilesets.keys();
    QJsonObject tilesets_position_offsets;
    tilesets_position_offsets.insert("@mode", "all-in-one");

    for (int i = 0; i < primaries.count(); i++)
    {
        QJsonObject current_tileset_position_offsets;
        QList<int> secondaries = secondaries_to_primary_tileset.values(primaries.at(i));
        QList<QImage> images;
        int tileset_pos = 0;
        for (int j = 0; j < secondaries.count(); j++)
        {
            RenderedPair pair = render_pair(rom, primaries.at(i), secondaries.at(j));
            if (j == 0)
            {
                images.append(pair.combined.copy(0, 0, 128, 2*pair.primary_slots));
                tileset_pos = pair.primary_slots;
                current_tileset_position_offsets.insert("min", pair.primary_slots);
            }
            images.append(pair.combined.copy(0, 2*pair.primary_slots, 128, 2*(pair.slot_count - pair.primary_slots)));
            current_tileset_position_offsets.insert(hex(secondaries.at(j)), tileset_pos);
            tileset_pos += pair.slot_count - pair.primary_slots;
        }
        tilesets_position_offsets.insert(hex(primaries.at(i)), current_tileset_position_offsets);

        int height = 0;
        for (int p = 0; p < images.length(); p++)
            height += images.at(p).height();
        if (height == 0) continue;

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
        img.save(this->path + "tileset_" + hex(primaries.at(i)) + ".png");
    }
    return tilesets_position_offsets;
}

QJsonObject TilesetExporter::generate_tilesets_individually(GBARom *rom, bool layered)
{
    QList<int> primaries = this->primary_tilesets.keys();
    QJsonObject result;
    result.insert("@mode", layered ? "layered" : "individual");
    QJsonArray list;
    QJsonObject infos;

    for (int i = 0; i < primaries.count(); i++)
    {
        QList<int> secondaries = secondaries_to_primary_tileset.values(primaries.at(i));
        for (int j = 0; j < secondaries.count(); j++)
        {
            RenderedPair pair = render_pair(rom, primaries.at(i), secondaries.at(j));
            QString name = hex(primaries.at(i)) + "_" + hex(secondaries.at(j));
            list.append(name);

            QImage img;
            if (layered)
            {
                // [bottom layers][top layers][1 row with transparent special tiles]
                img = QImage(128, 2*pair.slot_count*2 + 16, QImage::Format_ARGB32);
                img.fill(Qt::transparent);
                QPainter painter(&img);
                painter.drawImage(0, 0, pair.bottom);
                painter.drawImage(0, 2*pair.slot_count, pair.top);
                painter.end();
            }
            else
                img = pair.combined;

            QJsonObject info;
            info.insert("primary_slots", pair.primary_slots);
            info.insert("slot_count", pair.slot_count);
            QJsonArray attributes, top_empty;
            for (int s = 0; s < pair.slot_count; s++)
            {
                attributes.append((double)pair.attributes.at(s));
                top_empty.append(pair.top_empty.at(s));
            }
            info.insert("attributes", attributes);
            info.insert("top_empty", top_empty);
            infos.insert(name, info);

            img = img.scaledToWidth(256);
            img.save(this->path + "tileset_" + name + ".png");
        }
    }
    result.insert("@list", list);
    result.insert("@info", infos);
    return result;
}



QByteArray TilesetExporter::decompress(GBARom *rom, int offset)
{
    return rom->decompress(offset);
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
        int v = (compressed ? ((0xFF & data.at(2*i)) | ((0xFF & data.at(2*i+1)) << 8)) : rom->read16bit(offset + 2*i));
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
    // tile sheet of the combination: 16 copies (one per palette) of all tiles
    bool known = engine.engine != GameEngine::Unknown;
    QByteArray image_data1 = tile_data(rom, tileset1, known ? engine.primary_tiles : 0);
    QByteArray image_data2 = tile_data(rom, tileset2, known ? engine.total_tiles - engine.primary_tiles : 0);
    QVector<QRgb> pal = get_palettes(rom, tileset1, tileset2);

    int rows = known ? engine.primary_tiles/16 : ((image_data1.length()-1)/(16*32)+1); //ceiling
    int rows2 = ((image_data2.length()-1)/(16*32)+1);
    QImage img(16*16*8, 8*(rows+rows2), QImage::Format_ARGB32);
    img.fill(Qt::transparent);

    for (int p = 0; p < 16; p++)
    {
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
                        int b = 0xFF & block.at(4*yb+xb);
                        img.setPixel(16*8*p + 8*x + 2*xb+1,8*y + yb, pal[16*p + (b >> 4)]);
                        img.setPixel(16*8*p + 8*x + 2*xb  ,8*y + yb, pal[16*p + (b & 0xF)]);
                    }
                }
            }
        }
    }
    return img;
}

QImage TilesetExporter::generate_tileset_image(GBARom *rom, QJsonObject tileset, QImage *block_image)
{
    int tileset_tiles = metatile_count(tileset, tileset.value("primary").toBool(true));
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
            for (int layer = 0; layer < 2; layer++)
            {
                b1 = rom->read16bit(offset+16*(8*y+x) + 8*layer + 0);
                b2 = rom->read16bit(offset+16*(8*y+x) + 8*layer + 2);
                b3 = rom->read16bit(offset+16*(8*y+x) + 8*layer + 4);
                b4 = rom->read16bit(offset+16*(8*y+x) + 8*layer + 6);
                painter.drawImage(QRect(16*x+0,16*y+0,8,8), this->get_block_by_num(block_image,b1));
                painter.drawImage(QRect(16*x+8,16*y+0,8,8), this->get_block_by_num(block_image,b2));
                painter.drawImage(QRect(16*x+0,16*y+8,8,8), this->get_block_by_num(block_image,b3));
                painter.drawImage(QRect(16*x+8,16*y+8,8,8), this->get_block_by_num(block_image,b4));
            }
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
