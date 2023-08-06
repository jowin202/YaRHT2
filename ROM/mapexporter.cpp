#include "mapexporter.h"

#include "ROM/gbapalette.h"
#include "ROM/gbarom.h"
#include "ROM/tilesetexporter.h"

#include "ROM/gbaimage.h"

MapExporter::MapExporter(QString path)
{
    if (!path.endsWith(QDir::separator()))
        path += QDir::separator();
    this->tileset_exporter = new TilesetExporter(path);
    this->path = path;
}

MapExporter::~MapExporter()
{
    delete tileset_exporter;
}

QJsonArray MapExporter::export_names_FR_LG(GBARom *rom, int offset)
{
    QJsonArray names;
    int pos;
    int length;
    while ((pos=rom->read_offset(offset)) > 0)
    {
        names << rom->readText_until_FF(pos,&length);
        offset += 4;
    }
    return names;
}

QJsonArray MapExporter::export_names_RU_SA_EM(GBARom *rom, int offset)
{
    offset += 4; //4 bytes skipped
    QJsonArray names;
    int pos;
    int length;
    while ((pos=rom->read_offset(offset)) > 0)
    {
        names << rom->readText_until_FF(pos,&length);
        offset += 8; //skip 4 bytes
    }
    return names;
}

QJsonArray MapExporter::export_maps(GBARom *rom, int offset)
{
    //int cnt = 0;
    QJsonArray result;
    int current_offset = offset;
    if (current_offset > 0)
    {
        int map_group_addr;
        int next_group_addr;
        while ((map_group_addr = rom->read_offset(current_offset)) >= 0)
        {
            //qDebug() << "map bank" << cnt++ << QString::number(map_group_addr,16);
            next_group_addr = rom->read_offset(current_offset+4);
            next_group_addr = (next_group_addr > 0 ? next_group_addr : rom->rom_data.length());
            result.append(this->export_map_group(rom, map_group_addr, next_group_addr, offset)); //need start offset for termination
            current_offset += 4;
        }
    }
    return result;
}

QJsonArray MapExporter::export_map_group(GBARom *rom, int current_offset, int next_offset, int global_offset)
{
    //int cnt = 0;
    QJsonArray result;
    while (current_offset != global_offset
           && current_offset != next_offset
           && rom->read_offset(current_offset) != -1) //break if invalid offset
    {
        //qDebug() << "map" << cnt++ << QString::number(rom->read_offset(current_offset),16);
        result.append(this->export_map(rom, rom->read_offset(current_offset)));
        current_offset += 4;
    }

    return result;
}

QJsonObject MapExporter::export_map(GBARom *rom, int offset)
{
    QJsonObject result;

    int footer_offset = rom->read_offset(offset);
    int event_offset = rom->read_offset(offset+4);
    //int script_offset = rom->read_offset(offset+8);
    int connection_offset = rom->read_offset(offset+12);

    int music_no = rom->read16bit(offset+16);
    int name_index = rom->read8bit(offset+20);
    result.insert("music_no", music_no);
    result.insert("name_index", name_index);

    int width = rom->read32bit(footer_offset);
    int height = rom->read32bit(footer_offset+4);
    result.insert("width", width);
    result.insert("height", height);

    int border_offset = rom->read_offset(footer_offset+8);
    int map_offset = rom->read_offset(footer_offset+12);
    result.insert("border_offset", border_offset);
    //result.insert("map_offset", map_offset);

    int tileset1_offset = rom->read_offset(footer_offset+16);
    int tileset2_offset = rom->read_offset(footer_offset+20);
    result.insert("tileset1_offset", tileset1_offset);
    result.insert("tileset2_offset", tileset2_offset);
    this->tileset_exporter->get_tileset(rom, tileset1_offset);
    this->tileset_exporter->get_tileset(rom, tileset2_offset);
    if (!this->tileset_exporter->secondaries_to_primary_tileset.values(tileset1_offset).contains(tileset2_offset))
        this->tileset_exporter->secondaries_to_primary_tileset.insert(tileset1_offset,tileset2_offset);


    int num_person_events = rom->read8bit(event_offset);
    int num_warps = rom->read8bit(event_offset+1);
    int num_scripts = rom->read8bit(event_offset+2);
    int num_sign_posts = rom->read8bit(event_offset+3);

    int event_person_offset = rom->read_offset(event_offset+4);
    int event_warp_offset = rom->read_offset(event_offset+8);
    int event_script_offset = rom->read_offset(event_offset+12);
    int event_signpost_offset = rom->read_offset(event_offset+16);

    //map content
    QJsonArray map_data;
    for (int i = 0; i < height*width; i++)
    {
        map_data.append(rom->read16bit(map_offset + 2*i));
    }
    result.insert("map_data", map_data);



    QJsonArray person_events;
    for (int i = 0; i < num_person_events; i++)
    {
        QJsonObject person_event;
        person_event.insert("no", rom->read8bit(event_person_offset++));
        person_event.insert("pic_no", rom->read8bit(event_person_offset++));
        person_event.insert("unkonwn_param1", rom->read16bit(event_person_offset));
        event_person_offset += 2;

        person_event.insert("x", rom->read16bit(event_person_offset));
        event_person_offset += 2;
        person_event.insert("y", rom->read16bit(event_person_offset));
        event_person_offset += 2;

        person_event.insert("talking_level", rom->read8bit(event_person_offset++));
        person_event.insert("movement_type", rom->read8bit(event_person_offset++));
        person_event.insert("movement", rom->read8bit(event_person_offset++));
        person_event.insert("unkonwn_param2", rom->read8bit(event_person_offset++));
        person_event.insert("trainer", rom->read8bit(event_person_offset++));
        person_event.insert("unkonwn_param3", rom->read8bit(event_person_offset++));

        person_event.insert("view_radius", rom->read16bit(event_person_offset));
        event_person_offset += 2;

        person_event.insert("script_offset", rom->read_offset(event_person_offset));
        event_person_offset += 4;

        person_event.insert("person_id", rom->read16bit(event_person_offset));
        event_person_offset += 2;

        person_event.insert("unkonwn_param4", rom->read16bit(event_person_offset));
        event_person_offset += 2;

        person_events.append(person_event);
    }
    result.insert("person_events", person_events);

    QJsonArray warp_events;
    for (int i = 0; i < num_warps; i++)
    {
        QJsonObject warp_event;
        warp_event.insert("x", rom->read16bit(event_warp_offset));
        event_warp_offset += 2;

        warp_event.insert("y", rom->read16bit(event_warp_offset));
        event_warp_offset += 2;

        warp_event.insert("talking_level", rom->read8bit(event_warp_offset++));

        warp_event.insert("target_warp_no", rom->read8bit(event_warp_offset++));
        warp_event.insert("target_map", rom->read8bit(event_warp_offset++));
        warp_event.insert("target_bank", rom->read8bit(event_warp_offset++));

        warp_events.append(warp_event);
    }
    result.insert("warp_events", warp_events);

    QJsonArray script_events;
    for (int i = 0; i < num_scripts; i++)
    {
        QJsonObject script_event;
        script_event.insert("x", rom->read16bit(event_script_offset));
        event_script_offset += 2;

        script_event.insert("y", rom->read16bit(event_script_offset));
        event_script_offset += 2;

        script_event.insert("talking_level", rom->read8bit(event_script_offset++));
        script_event.insert("unknown1", rom->read8bit(event_script_offset++));

        script_event.insert("var_num", rom->read16bit(event_script_offset));
        event_script_offset += 2;
        script_event.insert("var_value", rom->read16bit(event_script_offset));
        event_script_offset += 2;
        script_event.insert("unknown2", rom->read16bit(event_script_offset));
        event_script_offset += 2;

        script_event.insert("script_offset", rom->read_offset(event_script_offset));
        event_script_offset += 4;

        script_events.append(script_event);
    }
    result.insert("script_events", script_events);

    int signpost_type;
    QJsonArray signposts;
    for (int i = 0; i < num_sign_posts; i++)
    {
        QJsonObject signpost;
        signpost.insert("x", rom->read16bit(event_signpost_offset));
        event_signpost_offset += 2;
        signpost.insert("y", rom->read16bit(event_signpost_offset));
        event_signpost_offset += 2;

        signpost.insert("talking_level", rom->read8bit(event_signpost_offset++));
        signpost.insert("signpost_type", (signpost_type=rom->read8bit(event_signpost_offset++)));
        signpost.insert("unknown", rom->read16bit(event_signpost_offset));
        event_signpost_offset += 2;

        if (signpost_type >= 0 && signpost_type <= 4) //script
        {
            signpost.insert("script_offset", rom->read_offset(event_signpost_offset));
            event_signpost_offset += 4;
        }
        else if (signpost_type >= 5 && signpost_type <= 7) //hidden item
        {
            signpost.insert("item_id", rom->read16bit(event_signpost_offset));
            event_signpost_offset += 2;
            signpost.insert("hidden_id", rom->read8bit(event_signpost_offset++));
            signpost.insert("amount", rom->read8bit(event_signpost_offset++));
        }
        signposts.append(signpost);
    }
    result.insert("signposts", signposts);


    QJsonArray connections;
    int num_connections = rom->read8bit(connection_offset);
    int connection_addr = rom->read_offset(connection_offset+4);
    for (int i = 0; i < num_connections; i++)
    {
        QJsonObject conn;
        conn.insert("direction", rom->read8bit(connection_addr));
        conn.insert("offset", rom->read32bit_signed(connection_addr+4));
        conn.insert("bank", rom->read8bit(connection_addr+8));
        conn.insert("map", rom->read8bit(connection_addr+9));

        connection_addr += 12;
        connections.append(conn);
    }
    result.insert("map_connections", connections);

    return result;
}

void MapExporter::export_map_person_sprites(GBARom *rom, int sprite_offset, int palette_offset)
{
    QMap<int, int> pal_map;

    while(true)
    {
        int current_pal_offset = rom->read_offset(palette_offset);
        if (current_pal_offset < 0) break;
        palette_offset += 4;
        int pal_tag = rom->read16bit(palette_offset);
        palette_offset += 2;

        if (rom->read16bit(palette_offset) != 0) break;
        palette_offset += 2;

        pal_map.insert(pal_tag, current_pal_offset);
    }



    for (int i = 0; i < 150; i++)
    {
        int current_offset = rom->read_offset(sprite_offset);
        sprite_offset += 4;
        if (current_offset < 0)
            break;

        current_offset += 2;
        int palette_tag = rom->read16bit(current_offset);
        current_offset += 2;
        current_offset += 2;


        int size = rom->read16bit(current_offset);
        current_offset += 2;
        int width = rom->read16bit(current_offset);
        current_offset += 2;
        int height = rom->read16bit(current_offset);
        current_offset += 2;

        current_offset += 16;

        //qDebug() << i << width << height << size;
        //Q_ASSERT(height*width*2 == size); //1 byte == 2 pixels
        int img_obj_offset = rom->read_offset(current_offset);
        if (img_obj_offset < 0)
            break;

        int img_offset = rom->read_offset(img_obj_offset);
        //int size_again = rom->read16bit(img_obj_offset+4);

        //Q_ASSERT(size == size_again);

        if (pal_map.contains(palette_tag))
        {
            GBAPalette pal = GBAPalette(rom, pal_map.value(palette_tag), false);
            GBAImage gba_img(rom, &pal, img_offset, false);
            QImage img = gba_img.toImage(4*width,4*height);

            if (height == 16 && width == 16)
            {
                QImage img = gba_img.toImage(4*width,4*height);

                QImage final_img(64,64, QImage::Format_ARGB32_Premultiplied);
                final_img.fill(Qt::transparent);
                QPainter painter;
                painter.begin(&final_img);

                //row1
                painter.drawImage(0,0,img.copy(0,0,16,8));
                painter.drawImage(0,8,img.copy(16,0,16,8));

                painter.drawImage(16,0,img.copy(32,8,16,8));
                painter.drawImage(16,8,img.copy(48,8,16,8));

                painter.drawImage(32,0,img.copy(0,0,16,8));
                painter.drawImage(32,8,img.copy(16,0,16,8));

                painter.drawImage(48,0,img.copy(0,16,16,8));
                painter.drawImage(48,8,img.copy(16,16,16,8));


                //row2
                painter.drawImage(0,16,img.copy(0,8,16,8));
                painter.drawImage(0,24,img.copy(16,8,16,8));

                painter.drawImage(16,16,img.copy(32,24,16,8));
                painter.drawImage(16,24,img.copy(48,24,16,8));

                painter.drawImage(32,16,img.copy(0,8,16,8));
                painter.drawImage(32,24,img.copy(16,8,16,8));

                painter.drawImage(48,16,img.copy(0,32,16,8));
                painter.drawImage(48,24,img.copy(16,32,16,8));


                //row3
                painter.drawImage(0,32,img.copy(0,8,16,8).mirrored(true, false));
                painter.drawImage(0,40,img.copy(16,8,16,8).mirrored(true, false));

                painter.drawImage(16,32,img.copy(0,32,16,8).mirrored(true, false));
                painter.drawImage(16,40,img.copy(16,32,16,8).mirrored(true, false));

                painter.drawImage(32,32,img.copy(0,8,16,8).mirrored(true, false));
                painter.drawImage(32,40,img.copy(16,8,16,8).mirrored(true, false));

                painter.drawImage(48,32,img.copy(32,24,16,8).mirrored(true, false));
                painter.drawImage(48,40,img.copy(48,24,16,8).mirrored(true, false));



                //row4
                painter.drawImage(0,48,img.copy(32,0,16,8).mirrored(true, false));
                painter.drawImage(0,56,img.copy(48,0,16,8).mirrored(true, false));

                painter.drawImage(16,48,img.copy(0,24,16,8).mirrored(true, false));
                painter.drawImage(16,56,img.copy(16,24,16,8).mirrored(true, false));

                painter.drawImage(32,48,img.copy(32,0,16,8).mirrored(true, false));
                painter.drawImage(32,56,img.copy(48,0,16,8).mirrored(true, false));

                painter.drawImage(48,48,img.copy(32,16,16,8).mirrored(true, false));
                painter.drawImage(48,56,img.copy(48,16,16,8).mirrored(true, false));

                painter.end();
                final_img.scaled(final_img.width()*2, final_img.height()*2).save(this->path + QString("char%1.png").arg(i,3,10,QChar('0')));
            }
            else if (height == 32 && width == 16)
            {
                QImage img = gba_img.toImage(4*width,4*height);

                QImage final_img(64,128, QImage::Format_ARGB32_Premultiplied);
                final_img.fill(Qt::transparent);
                QPainter painter;
                painter.begin(&final_img);


                //row1
                painter.drawImage(0,0,img.copy(0,0,16,8));
                painter.drawImage(0,8,img.copy(16,0,16,8));
                painter.drawImage(0,16,img.copy(32,0,16,8));
                painter.drawImage(0,24,img.copy(48,0,16,8));

                painter.drawImage(16,0,img.copy(0,24,16,8));
                painter.drawImage(16,8,img.copy(16,24,16,8));
                painter.drawImage(16,16,img.copy(32,24,16,8));
                painter.drawImage(16,24,img.copy(48,24,16,8));

                painter.drawImage(32,0,img.copy(0,0,16,8));
                painter.drawImage(32,8,img.copy(16,0,16,8));
                painter.drawImage(32,16,img.copy(32,0,16,8));
                painter.drawImage(32,24,img.copy(48,0,16,8));

                painter.drawImage(48,0,img.copy(0,32,16,8));
                painter.drawImage(48,8,img.copy(16,32,16,8));
                painter.drawImage(48,16,img.copy(32,32,16,8));
                painter.drawImage(48,24,img.copy(48,32,16,8));



                //row2
                painter.drawImage(0,32,img.copy(0,16,16,8));
                painter.drawImage(0,40,img.copy(16,16,16,8));
                painter.drawImage(0,48,img.copy(32,16,16,8));
                painter.drawImage(0,56,img.copy(48,16,16,8));

                painter.drawImage(16,32,img.copy(0,56,16,8));
                painter.drawImage(16,40,img.copy(16,56,16,8));
                painter.drawImage(16,48,img.copy(32,56,16,8));
                painter.drawImage(16,56,img.copy(48,56,16,8));

                painter.drawImage(32,32,img.copy(0,16,16,8));
                painter.drawImage(32,40,img.copy(16,16,16,8));
                painter.drawImage(32,48,img.copy(32,16,16,8));
                painter.drawImage(32,56,img.copy(48,16,16,8));

                painter.drawImage(48,32,img.copy(0,64,16,8));
                painter.drawImage(48,40,img.copy(16,64,16,8));
                painter.drawImage(48,48,img.copy(32,64,16,8));
                painter.drawImage(48,56,img.copy(48,64,16,8));


                //row3
                painter.drawImage(0,64,img.copy(0,16,16,8).mirrored(true,false));
                painter.drawImage(0,72,img.copy(16,16,16,8).mirrored(true,false));
                painter.drawImage(0,80,img.copy(32,16,16,8).mirrored(true,false));
                painter.drawImage(0,88,img.copy(48,16,16,8).mirrored(true,false));

                painter.drawImage(16,64,img.copy(0,64,16,8).mirrored(true,false));
                painter.drawImage(16,72,img.copy(16,64,16,8).mirrored(true,false));
                painter.drawImage(16,80,img.copy(32,64,16,8).mirrored(true,false));
                painter.drawImage(16,88,img.copy(48,64,16,8).mirrored(true,false));

                painter.drawImage(32,64,img.copy(0,16,16,8).mirrored(true,false));
                painter.drawImage(32,72,img.copy(16,16,16,8).mirrored(true,false));
                painter.drawImage(32,80,img.copy(32,16,16,8).mirrored(true,false));
                painter.drawImage(32,88,img.copy(48,16,16,8).mirrored(true,false));

                painter.drawImage(48,64,img.copy(0,56,16,8).mirrored(true,false));
                painter.drawImage(48,72,img.copy(16,56,16,8).mirrored(true,false));
                painter.drawImage(48,80,img.copy(32,56,16,8).mirrored(true,false));
                painter.drawImage(48,88,img.copy(48,56,16,8).mirrored(true,false));


                //row4
                painter.drawImage(0,96,img.copy(0,8,16,8));
                painter.drawImage(0,104,img.copy(16,8,16,8));
                painter.drawImage(0,112,img.copy(32,8,16,8));
                painter.drawImage(0,120,img.copy(48,8,16,8));

                painter.drawImage(16,96,img.copy(0,40,16,8));
                painter.drawImage(16,104,img.copy(16,40,16,8));
                painter.drawImage(16,112,img.copy(32,40,16,8));
                painter.drawImage(16,120,img.copy(48,40,16,8));

                painter.drawImage(32,96,img.copy(0,8,16,8));
                painter.drawImage(32,104,img.copy(16,8,16,8));
                painter.drawImage(32,112,img.copy(32,8,16,8));
                painter.drawImage(32,120,img.copy(48,8,16,8));

                painter.drawImage(48,96,img.copy(0,48,16,8));
                painter.drawImage(48,104,img.copy(16,48,16,8));
                painter.drawImage(48,112,img.copy(32,48,16,8));
                painter.drawImage(48,120,img.copy(48,48,16,8));


                painter.end();
                final_img.scaled(final_img.width()*2, final_img.height()*2).save(this->path + QString("char%1.png").arg(i,3,10,QChar('0')));
            }
            else
            {
                img.save(this->path + QString("char%1.png").arg(i,3,10,QChar('0')));
            }
            //qDebug() << this->path + QString("char%1.png").arg(i,3,10,QChar('0'));
        }



    }
}


