#include "mapexporter.h"

#include "ROM/gbapalette.h"
#include "ROM/gbarom.h"
#include "ROM/tilesetexporter.h"
#include "ROM/offsetfinder.h"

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

void MapExporter::set_engine(const EngineInfo &engine)
{
    this->engine = engine;
    this->tileset_exporter->set_engine(engine);
}

QJsonArray MapExporter::export_names_FR_LG(GBARom *rom, int offset)
{
    // const u8 *const gMapSecName[]
    QJsonArray names;
    int pos;
    int length;
    while ((pos=rom->read_offset(offset)) > 0 && names.count() < 1024)
    {
        names << rom->readText_until_FF(pos,&length);
        offset += 4;
    }
    return names;
}

QJsonArray MapExporter::export_names_RU_SA_EM(GBARom *rom, int offset)
{
    // struct RegionMapLocation { u8 x, y, width, height; const u8 *name; }
    offset += 4; //4 bytes skipped
    QJsonArray names;
    int pos;
    int length;
    while ((pos=rom->read_offset(offset)) > 0 && names.count() < 1024)
    {
        names << rom->readText_until_FF(pos,&length);
        offset += 8; //skip 4 bytes
    }
    return names;
}

QJsonArray MapExporter::export_maps(GBARom *rom, int offset)
{
    QJsonArray result;
    if (offset < 0)
        return result;

    // only groups whose first map is a valid map header (prevents garbage
    // groups behind the table)
    int groups = OffsetFinder().count_map_groups(rom, offset);
    int current_offset = offset;
    int map_group_addr;
    int next_group_addr;
    for (int g = 0; g < groups && (map_group_addr = rom->read_offset(current_offset)) >= 0; g++)
    {
        next_group_addr = (g+1 < groups) ? rom->read_offset(current_offset+4) : -1;
        next_group_addr = (next_group_addr > 0 ? next_group_addr : rom->rom_data.length());
        result.append(this->export_map_group(rom, map_group_addr, next_group_addr, offset)); //need start offset for termination
        current_offset += 4;
    }
    return result;
}

QJsonArray MapExporter::export_map_group(GBARom *rom, int current_offset, int next_offset, int global_offset)
{
    QJsonArray result;
    OffsetFinder finder;
    while (current_offset != global_offset
           && current_offset != next_offset
           && rom->read_offset(current_offset) != -1  //break if invalid offset
           && result.count() < 256)
    {
        int header = rom->read_offset(current_offset);
        // the last group has no next group: stop at the first entry that is
        // not a map header
        if (next_offset >= rom->rom_data.length() && !finder.validate_map_header(rom, header))
            break;
        result.append(this->export_map(rom, header));
        current_offset += 4;
    }

    return result;
}

QJsonObject MapExporter::export_map(GBARom *rom, int offset)
{
    QJsonObject result;

    // struct MapHeader
    int footer_offset = rom->read_offset(offset);
    int event_offset = rom->read_offset(offset+4);
    int script_offset = rom->read_offset(offset+8);
    int connection_offset = rom->read_offset(offset+12);
    result.insert("header_offset", offset);
    result.insert("map_script_offset", script_offset);

    int music_no = rom->read16bit(offset+16);
    int name_index = rom->read8bit(offset+20);
    result.insert("music_no", music_no);
    result.insert("layout_id", rom->read16bit(offset+18));
    result.insert("name_index", name_index); //regionMapSectionId
    result.insert("cave", rom->read8bit(offset+21));
    result.insert("weather", rom->read8bit(offset+22));
    result.insert("map_type", rom->read8bit(offset+23));
    result.insert("battle_type", rom->read8bit(offset+27));
    if (engine.engine == GameEngine::FRLG)
    {
        // bool8 bikingAllowed; u8 allowEscaping:1, allowRunning:1, showMapName:6
        result.insert("allow_cycling", rom->read8bit(offset+0x18) ? 1 : 0);
        result.insert("show_map_name", (rom->read8bit(offset+0x19) >> 2) & 1);
    }
    else
    {
        // u8 allowCycling:1, allowEscaping:1, allowRunning:1, showMapName:5
        result.insert("allow_cycling", rom->read8bit(offset+0x1A) & 1);
        result.insert("show_map_name", (rom->read8bit(offset+0x1A) >> 3) & 1);
    }

    // struct MapLayout
    int width = rom->read32bit(footer_offset);
    int height = rom->read32bit(footer_offset+4);
    if (width < 0 || width > 0x400) width = 0;
    if (height < 0 || height > 0x400) height = 0;
    result.insert("width", width);
    result.insert("height", height);

    int border_offset = rom->read_offset(footer_offset+8);
    int map_offset = rom->read_offset(footer_offset+12);
    result.insert("border_offset", border_offset);
    int border_width = 2, border_height = 2;
    if (engine.engine == GameEngine::FRLG)
    {
        border_width = rom->read8bit(footer_offset+0x18);
        border_height = rom->read8bit(footer_offset+0x19);
    }
    result.insert("border_width", border_width);
    result.insert("border_height", border_height);

    int tileset1_offset = rom->read_offset(footer_offset+16);
    int tileset2_offset = rom->read_offset(footer_offset+20);
    result.insert("tileset1_offset", tileset1_offset);
    result.insert("tileset2_offset", tileset2_offset);
    this->tileset_exporter->get_tileset(rom, tileset1_offset);
    this->tileset_exporter->get_tileset(rom, tileset2_offset);
    if (!this->tileset_exporter->secondaries_to_primary_tileset.values(tileset1_offset).contains(tileset2_offset))
        this->tileset_exporter->secondaries_to_primary_tileset.insert(tileset1_offset,tileset2_offset);

    // struct MapEvents
    int num_person_events = rom->read8bit(event_offset);
    int num_warps = rom->read8bit(event_offset+1);
    int num_scripts = rom->read8bit(event_offset+2);
    int num_sign_posts = rom->read8bit(event_offset+3);

    int event_person_offset = rom->read_offset(event_offset+4);
    int event_warp_offset = rom->read_offset(event_offset+8);
    int event_script_offset = rom->read_offset(event_offset+12);
    int event_signpost_offset = rom->read_offset(event_offset+16);

    //map content: bits 0-9 metatile, 10-11 collision, 12-15 elevation
    QJsonArray map_data;
    for (int i = 0; i < height*width; i++)
    {
        map_data.append(rom->read16bit(map_offset + 2*i));
    }
    result.insert("map_data", map_data);

    QJsonArray border_data;
    for (int i = 0; i < border_width*border_height && border_offset >= 0; i++)
        border_data.append(rom->read16bit(border_offset + 2*i));
    result.insert("border_data", border_data);


    // struct ObjectEventTemplate (0x18 bytes)
    QJsonArray person_events;
    for (int i = 0; i < num_person_events && event_person_offset >= 0; i++)
    {
        int e = event_person_offset + 0x18*i;
        QJsonObject person_event;
        person_event.insert("no", rom->read8bit(e));           //localId
        person_event.insert("pic_no", rom->read8bit(e+1));     //graphicsId
        person_event.insert("unkonwn_param1", rom->read16bit(e+2));
        person_event.insert("kind", rom->read8bit(e+2));       //FRLG: OBJ_KIND_NORMAL / CLONE
        person_event.insert("x", rom->read16bit(e+4));
        person_event.insert("y", rom->read16bit(e+6));
        person_event.insert("talking_level", rom->read8bit(e+8)); //elevation
        person_event.insert("movement_type", rom->read8bit(e+9));
        int range = rom->read8bit(e+10);
        person_event.insert("movement", range);
        person_event.insert("range_x", range & 0xF);
        person_event.insert("range_y", (range >> 4) & 0xF);
        person_event.insert("unkonwn_param2", rom->read8bit(e+11));
        person_event.insert("trainer", rom->read8bit(e+12));   //trainerType
        person_event.insert("unkonwn_param3", rom->read8bit(e+13));
        person_event.insert("view_radius", rom->read16bit(e+14)); //trainerRange_berryTreeId
        person_event.insert("script_offset", rom->read_offset(e+16));
        person_event.insert("person_id", rom->read16bit(e+20)); //flagId
        person_event.insert("unkonwn_param4", rom->read16bit(e+22));

        person_events.append(person_event);
    }
    result.insert("person_events", person_events);

    // struct WarpEvent (8 bytes)
    QJsonArray warp_events;
    for (int i = 0; i < num_warps && event_warp_offset >= 0; i++)
    {
        int e = event_warp_offset + 8*i;
        QJsonObject warp_event;
        warp_event.insert("x", rom->read16bit(e));
        warp_event.insert("y", rom->read16bit(e+2));
        warp_event.insert("talking_level", rom->read8bit(e+4));
        warp_event.insert("target_warp_no", rom->read8bit(e+5));
        warp_event.insert("target_map", rom->read8bit(e+6));
        warp_event.insert("target_bank", rom->read8bit(e+7));
        warp_events.append(warp_event);
    }
    result.insert("warp_events", warp_events);

    // struct CoordEvent (0x10 bytes)
    QJsonArray script_events;
    for (int i = 0; i < num_scripts && event_script_offset >= 0; i++)
    {
        int e = event_script_offset + 0x10*i;
        QJsonObject script_event;
        script_event.insert("x", rom->read16bit(e));
        script_event.insert("y", rom->read16bit(e+2));
        script_event.insert("talking_level", rom->read8bit(e+4));
        script_event.insert("unknown1", rom->read8bit(e+5));
        script_event.insert("var_num", rom->read16bit(e+6));
        script_event.insert("var_value", rom->read16bit(e+8));
        script_event.insert("unknown2", rom->read16bit(e+10));
        script_event.insert("script_offset", rom->read_offset(e+12));
        script_events.append(script_event);
    }
    result.insert("script_events", script_events);

    // struct BgEvent (0x0C bytes)
    QJsonArray signposts;
    for (int i = 0; i < num_sign_posts && event_signpost_offset >= 0; i++)
    {
        int e = event_signpost_offset + 0x0C*i;
        QJsonObject signpost;
        signpost.insert("x", rom->read16bit(e));
        signpost.insert("y", rom->read16bit(e+2));
        signpost.insert("talking_level", rom->read8bit(e+4));
        int signpost_type = rom->read8bit(e+5);
        signpost.insert("signpost_type", signpost_type);
        signpost.insert("unknown", rom->read16bit(e+6));

        if (signpost_type >= 0 && signpost_type <= 4) //script (BG_EVENT_PLAYER_FACING_*)
        {
            signpost.insert("script_offset", rom->read_offset(e+8));
        }
        else if (signpost_type >= 5 && signpost_type <= 7) //hidden item
        {
            signpost.insert("item_id", rom->read16bit(e+8));
            signpost.insert("hidden_id", rom->read8bit(e+10));
            signpost.insert("amount", rom->read8bit(e+11));
            if (engine.engine == GameEngine::FRLG)
            {
                // u32 item:16, flag:8, quantity:7, underfoot:1
                signpost.insert("quantity", rom->read8bit(e+11) & 0x7F);
                signpost.insert("underfoot", (rom->read8bit(e+11) & 0x80) != 0);
            }
            else
            {
                // u16 item, u16 hiddenItemId (flag)
                signpost.insert("hidden_id", rom->read16bit(e+10));
                signpost.insert("quantity", 1);
            }
        }
        else if (signpost_type == 8) //secret base (RSE)
            signpost.insert("secret_base_id", rom->read32bit(e+8));
        signposts.append(signpost);
    }
    result.insert("signposts", signposts);


    // struct MapConnections { s32 count; struct MapConnection *connections; }
    QJsonArray connections;
    int num_connections = connection_offset >= 0 ? rom->read32bit(connection_offset) : 0;
    int connection_addr = rom->read_offset(connection_offset+4);
    for (int i = 0; i < num_connections && i < 16 && connection_addr >= 0; i++)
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

QJsonArray MapExporter::export_encounters(GBARom *rom, int offset)
{
    QJsonArray result;
    if (offset < 0) return result;
    const char *types[4] = {"land", "water", "rock_smash", "fishing"};
    const int slot_count[4] = {12, 5, 5, 10};
    for (int i = 0; i < 4096; i++)
    {
        int e = offset + 20*i;
        if (rom->read8bit(e) == 0xFF) break;
        QJsonObject header;
        header.insert("bank", rom->read8bit(e));
        header.insert("map", rom->read8bit(e+1));
        for (int t = 0; t < 4; t++)
        {
            int info = rom->read_offset(e + 4 + 4*t);
            if (info < 0) continue;
            int mons = rom->read_offset(info + 4);
            if (mons < 0) continue;
            QJsonObject table;
            table.insert("rate", rom->read8bit(info));
            QJsonArray list;
            for (int s = 0; s < slot_count[t]; s++)
            {
                QJsonArray mon;
                mon.append(rom->read8bit(mons + 4*s));
                mon.append(rom->read8bit(mons + 4*s + 1));
                mon.append(rom->read16bit(mons + 4*s + 2));
                list.append(mon);
            }
            table.insert("mons", list);
            header.insert(types[t], table);
        }
        result.append(header);
    }
    return result;
}

QMap<int,int> MapExporter::person_palettes(GBARom *rom, int palette_offset)
{
    // struct SpritePalette { const u16 *data; u16 tag; u16 padding; }
    QMap<int, int> pal_map;
    for (int i = 0; i < 1024; i++)
    {
        int current_pal_offset = rom->read_offset(palette_offset);
        if (current_pal_offset < 0) break;
        palette_offset += 4;
        int pal_tag = rom->read16bit(palette_offset);
        palette_offset += 2;

        if (rom->read16bit(palette_offset) != 0) break;
        palette_offset += 2;

        if (!pal_map.contains(pal_tag))
            pal_map.insert(pal_tag, current_pal_offset);
    }
    return pal_map;
}

int MapExporter::count_person_sprites(GBARom *rom, int sprite_offset)
{
    int n = 0;
    while (n < 1024 && rom->read_offset(sprite_offset + 4*n) >= 0)
        n++;
    return n;
}

QImage MapExporter::person_sprite(GBARom *rom, int sprite_offset, int palette_offset, int index, bool scale)
{
    static QMap<QPair<int,int>, QMap<int,int>> palette_cache;
    QPair<int,int> key(palette_offset, rom->size());
    if (!palette_cache.contains(key))
        palette_cache.insert(key, person_palettes(rom, palette_offset));
    QMap<int,int> pal_map = palette_cache.value(key);

    // struct ObjectEventGraphicsInfo
    int info = rom->read_offset(sprite_offset + 4*index);
    if (info < 0) return QImage();
    int palette_tag = rom->read16bit(info+2);
    int width = rom->read16bit(info+8);
    int height = rom->read16bit(info+10);
    int images = rom->read_offset(info+0x1C); //const struct SpriteFrameImage *images
    if (images < 0 || width <= 0 || height <= 0 || width > 128 || height > 128) return QImage();
    if (!pal_map.contains(palette_tag)) return QImage();

    GBAPalette pal = GBAPalette(rom, pal_map.value(palette_tag), false);

    // every frame has its own pointer (struct SpriteFrameImage { const void *data; u16 size; })
    // standard walking sprites have 9 frames:
    // 0 south, 1 north, 2 west, 3/4 south walking, 5/6 north walking, 7/8 west walking
    int frame_size = width*height/2;
    QList<QImage> frames;
    for (int f = 0; f < 9; f++)
    {
        int data = rom->read_offset(images + 8*f);
        if (data < 0 || rom->read16bit(images + 8*f + 4) != frame_size) break;
        GBAImage gba_img(rom, &pal, data, false);
        frames << gba_img.toImage(width, height);
    }
    if (frames.isEmpty()) return QImage();
    auto frame = [&](int f) { return f < frames.count() ? frames.at(f) : frames.at(0); };

    QImage final_img(4*width,4*height, QImage::Format_ARGB32_Premultiplied);
    final_img.fill(Qt::transparent);
    QPainter painter;
    painter.begin(&final_img);

    const int order[4][4] = {
        {0,3,0,4}, //down
        {2,7,2,8}, //left
        {2,7,2,8}, //right (mirrored left)
        {1,5,1,6}  //up
    };
    for (int row = 0; row < 4; row++)
        for (int col = 0; col < 4; col++)
        {
            QImage img = frame(order[row][col]);
            if (row == 2) img = img.mirrored(true, false);
            painter.drawImage(col*width, row*height, img);
        }
    painter.end();
    if (scale)
        return final_img.scaled(final_img.width()*2, final_img.height()*2);
    return final_img;
}

void MapExporter::export_map_person_sprites(GBARom *rom, int sprite_offset, int palette_offset)
{
    int count = count_person_sprites(rom, sprite_offset);
    for (int i = 0; i < count && i < 1000; i++)
    {
        QImage img = person_sprite(rom, sprite_offset, palette_offset, i, true);
        if (!img.isNull())
            img.save(this->path + QString("char%1.png").arg(i,3,10,QChar('0')));
    }
}
