#include "maptorxio.h"
#include "ROM/townmap.h"
#include "RXIO2/factory.h"
#include "RXIO2/writer.h"

#include "ROM/scriptextractor.h"

#include <QTextStream>

namespace {

// Essentials v21 terrain tags (GameData::TerrainTag)
enum TerrainTag {
    TT_None = 0, TT_Ledge = 1, TT_Grass = 2, TT_Sand = 3, TT_Rock = 4, TT_DeepWater = 5,
    TT_StillWater = 6, TT_Water = 7, TT_Waterfall = 8, TT_WaterfallCrest = 9, TT_TallGrass = 10,
    TT_UnderwaterGrass = 11, TT_Ice = 12, TT_Neutral = 13, TT_SootGrass = 14, TT_Bridge = 15,
    TT_Puddle = 16, TT_NoEffect = 17
};

QString hex(int v) { return QString::number(v, 16); }

void set_utf8(QTextStream &out)
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    out.setCodec("UTF-8");
#else
    out.setEncoding(QStringConverter::Utf8);
#endif
}

QJsonObject make_table(int x, int y, int z, const QVector<int> &values)
{
    QJsonObject table;
    table.insert("RXClass", "Table");
    table.insert("shitty_num", (y > 1 || z > 1) ? 3 : 1);
    QJsonArray array;
    for (int v : values) array.append(v);
    table.insert("values", array);
    table.insert("x", x);
    table.insert("y", y);
    table.insert("z", z);
    return table;
}

}

MapToRXIO::MapToRXIO(GBARom *rom, QString path, QJsonArray map_data, QJsonObject tileset_pos_information, QJsonArray map_names, QObject *parent)
    : QObject{parent}
{
    this->rom = rom;
    if (!path.endsWith(QDir::separator()))
        this->path = path + QDir::separator();
    else this->path = path;

    this->map_data = map_data;
    this->tileset_pos_information = tileset_pos_information;
    this->map_names = map_names;
    QDir dir(this->path);
    dir.cdUp();
    this->pbs_path = dir.path() + QDir::separator() + "PBS" + QDir::separator();
}

int MapToRXIO::terrain_tag(int behavior) const
{
    if (engine.engine == GameEngine::FRLG)
    {
        // pokefirered include/constants/metatile_behaviors.h
        switch (behavior)
        {
        case 0x02: return TT_Grass;          //MB_TALL_GRASS
        case 0x10: return TT_StillWater;     //MB_POND_WATER
        case 0x11: case 0x12: case 0x15: case 0x1A: case 0x1B: return TT_Water;
        case 0x13: return TT_Waterfall;
        case 0x16: case 0x17: return TT_Puddle; //puddle, shallow water
        case 0x21: return TT_Sand;
        case 0x22: return TT_UnderwaterGrass; //seaweed
        case 0x23: case 0x26: case 0x27: return TT_Ice;
        case 0x38: case 0x39: case 0x3A: case 0x3B: return TT_Ledge;
        default: return TT_None;
        }
    }
    if (engine.engine == GameEngine::RSE)
    {
        // pokeruby / pokeemerald include/constants/metatile_behaviors.h
        switch (behavior)
        {
        case 0x02: case 0x09: return TT_Grass; //tall grass, long grass south edge
        case 0x03: return TT_TallGrass;        //long grass
        case 0x06: case 0x21: return TT_Sand;  //deep sand, sand
        case 0x10: return TT_StillWater;       //pond water
        case 0x11: case 0x12: case 0x14: return TT_DeepWater; //diveable
        case 0x15: case 0x1A: return TT_Water;
        case 0x13: return TT_Waterfall;
        case 0x16: case 0x17: return TT_Puddle;
        case 0x20: case 0x26: case 0x27: return TT_Ice;
        case 0x22: case 0x2A: return TT_UnderwaterGrass;
        case 0x24: return TT_SootGrass;        //ash grass
        case 0x38: case 0x39: case 0x3A: case 0x3B: return TT_Ledge;
        default: return TT_None;
        }
    }
    return TT_None;
}

bool MapToRXIO::is_water(int behavior) const
{
    int t = terrain_tag(behavior);
    return t == TT_StillWater || t == TT_Water || t == TT_DeepWater || t == TT_Waterfall;
}

bool MapToRXIO::is_ledge(int behavior) const
{
    return terrain_tag(behavior) == TT_Ledge;
}

QString MapToRXIO::tileset_key(const QJsonObject &map) const
{
    QString mode = this->tileset_pos_information.value("@mode").toString();
    if (mode == "all-in-one")
        return hex(map.value("tileset1_offset").toInt());
    return hex(map.value("tileset1_offset").toInt()) + "_" + hex(map.value("tileset2_offset").toInt());
}

QString MapToRXIO::map_name(const QJsonObject &map) const
{
    int index = map.value("name_index").toInt() - names_offset;
    if (index >= 0 && index < map_names.count())
        return map_names.at(index).toString();
    return QString("MAP %1").arg(map.value("name_index").toInt());
}

void MapToRXIO::collect_passages()
{
    // GBA collision is stored per map cell, RPG Maker passability per tile.
    // Every metatile gets the passability that is used most of the time,
    // exceptions are written to layer 3 (see write_map).
    QJsonObject infos = tileset_pos_information.value("@info").toObject();
    foreach (const QString &key, infos.keys())
    {
        QJsonObject info = infos.value(key).toObject();
        TilesetTables t;
        t.slot_count = info.value("slot_count").toInt();
        t.primary_slots = info.value("primary_slots").toInt();
        t.passage_votes.fill(0, t.slot_count);
        QJsonArray attributes = info.value("attributes").toArray();
        QJsonArray top_empty = info.value("top_empty").toArray();
        for (int i = 0; i < t.slot_count; i++)
        {
            t.attributes << (quint32)attributes.at(i).toDouble();
            t.top_empty << top_empty.at(i).toBool(true);
        }
        tileset_tables.insert(key, t);
    }

    for (int i = 0; i < map_data.count(); i++)
    {
        for (int j = 0; j < map_data.at(i).toArray().count(); j++)
        {
            QJsonObject map = map_data.at(i).toArray().at(j).toObject();
            QString key = tileset_key(map);
            if (!tileset_tables.contains(key)) continue;
            TilesetTables &t = tileset_tables[key];
            QJsonArray data = map.value("map_data").toArray();
            for (int c = 0; c < data.count(); c++)
            {
                int v = data.at(c).toInt();
                int id = v & 0x3FF;
                if (id >= t.slot_count) continue;
                t.passage_votes[id] += (v & 0x0C00) ? 1 : -1;
            }
        }
    }
}

void MapToRXIO::write_data_to_rxio_files()
{
    //transform to numbers
    int cnt = map_id_offset();
    bool names_offset_given = names_offset != 999999;
    for (int i = 0; i < map_data.count(); i++)
    {
        for (int j = 0; j < map_data.at(i).toArray().count(); j++)
        {
            map_num_transformation.insert(QPair<int,int>(i,j), cnt++);
            if (!names_offset_given)
                names_offset = qMin(names_offset,map_data.at(i).toArray().at(j).toObject().value("name_index").toInt());
        }
    }

    context.item_names = item_names;
    context.species_names = species_names;
    context.maps = map_num_transformation;
    for (int i = 0; i < map_data.count(); i++)
    {
        for (int j = 0; j < map_data.at(i).toArray().count(); j++)
        {
            QList<QPair<int,int>> warps;
            for (const QJsonValue &w : map_data.at(i).toArray().at(j).toObject().value("warp_events").toArray())
                warps << qMakePair(w.toObject().value("x").toInt(), w.toObject().value("y").toInt());
            context.warps.insert(qMakePair(i, j), warps);
        }
    }

    this->collect_passages();
    this->write_tilesets();

    QJsonObject map_infos;
    map_infos.insert("RXClass", "dictionary"); //Writer only knows "dictionary" (was "dict" -> invalid Marshal class)

    for (int i = 0; i < map_data.count(); i++)
    {
        for (int j = 0; j < map_data.at(i).toArray().count(); j++)
        {
            int map_id = map_num_transformation.value(QPair<int,int>(i,j));
            QJsonObject current_map = map_data.at(i).toArray().at(j).toObject();

            context.map_key = qMakePair(i, j);
            this->write_map(map_id, current_map);
            if (progress) progress(map_id, cnt - map_id_offset());

            QString name = map_name(current_map);
            int parent = 0;
            if (!this->names_already_used.contains(name)) this->names_already_used.insert(name, map_id);
            else parent = this->names_already_used.value(name);

            QJsonObject mapinfo = Factory().create_map_info(false, name,map_id,parent,0,0);
            map_infos.insert(QString::number(map_id), mapinfo);
        }
    }
    map_info_file.setObject(map_infos);
    Writer writer(&map_info_file, path + "MapInfos.rxdata", false, false);
    QJsonDocument connections;
    connections.setArray(this->map_connections);
    Writer writer2(&connections, path + "map_connections.dat", false, false);

    this->write_pbs_files();
}

void MapToRXIO::write_map(int id, QJsonObject map)
{
    int height = map.value("height").toInt();
    int width = map.value("width").toInt();

    QJsonDocument *map_doc = Factory().create_new_map();
    QJsonObject map_object = map_doc->object();

    QString mode = this->tileset_pos_information.value("@mode").toString();
    QString key = tileset_key(map);
    QJsonArray cells = map.value("map_data").toArray();

    QVector<int> values(3*width*height, 0);
    if (mode == "all-in-one")
    {
        QJsonObject pos_info = this->tileset_pos_information.value(hex(map.value("tileset1_offset").toInt())).toObject();
        int first_id = pos_info.value("min").toInt(); //value where tileset2 starts
        int pos = pos_info.value(hex(map.value("tileset2_offset").toInt())).toInt();
        for (int i = 0; i < height*width; i++)
            values[i] = transform_map_value(cells.at(i).toInt() & 0x3FF,first_id,pos);
    }
    else
    {
        // individual / layered: the primary metatiles are padded to
        // NUM_METATILES_IN_PRIMARY, so the metatile id is the slot
        TilesetTables t = tileset_tables.value(key);
        bool layered = is_layered();
        int top_base = 384 + t.slot_count;
        int special = 384 + (layered ? 2*t.slot_count : t.slot_count);
        int blocker = special, passer = special + 1;
        for (int i = 0; i < height*width; i++)
        {
            int v = cells.at(i).toInt();
            int slot = v & 0x3FF;
            values[i] = 384 + slot;
            if (slot >= t.slot_count) continue;
            if (layered && !t.top_empty.at(slot))
                values[width*height + i] = top_base + slot;

            //collision exceptions
            int behavior = engine.behavior(t.attributes.at(slot));
            bool blocked_tile = t.passage_votes.at(slot) > 0 || is_water(behavior) || is_ledge(behavior);
            bool blocked_cell = (v & 0x0C00) != 0;
            if (blocked_cell && !blocked_tile)
                values[2*width*height + i] = blocker;
            else if (!blocked_cell && blocked_tile && !is_water(behavior) && !is_ledge(behavior))
                values[2*width*height + i] = passer;
        }
    }
    map_object.insert("@data", make_table(width, height, 3, values));
    map_object.insert("@tileset_id",this->tileset_offset_to_id.value(key));

    map_object.insert("@height", height);
    map_object.insert("@width", width);

    int music = map.value("music_no").toInt();
    if (bgm_names.contains(music))
    {
        map_object.insert("@autoplay_bgm", true);
        map_object.insert("@bgm", Factory().create_audiofile(bgm_names.value(music), 100, 100));
    }

    QJsonObject events = map_object.value("@events").toObject();
    int event_id = 1;

    // GBA local ids of the persons -> RPG Maker event ids (events are numbered warps, signs, triggers, persons)
    int first_person = 1 + map.value("warp_events").toArray().count() + map.value("signposts").toArray().count()
                       + map.value("script_events").toArray().count();
    context.objects.clear();
    QJsonArray person_list = map.value("person_events").toArray();
    for (int i = 0; i < person_list.count(); i++)
    {
        QJsonObject person = person_list.at(i).toObject();
        context.objects.insert(person.value("no").toInt(), qMakePair(first_person + i, person.value("person_id").toInt()));
    }

    auto new_extractor = [&]() {
        return ScriptExtractor(engine, context);
    };

    QJsonArray teleporters = map.value("warp_events").toArray();
    for (int i = 0; i < teleporters.count(); i++)
    {
        while (events.contains(QString::number(event_id)))
            event_id++;

        QJsonObject warp = teleporters.at(i).toObject();
        QJsonObject event = Factory().create_event(event_id, warp.value("x").toInt(), warp.value("y").toInt());
        event.insert("@name", "Warp");

        int target_map = warp.value("target_map").toInt();
        int target_bank = warp.value("target_bank").toInt();
        int target_warp_no = warp.value("target_warp_no").toInt();
        QJsonObject target_warp_obj = map_data.at(target_bank).toArray().at(target_map).toObject().value("warp_events").toArray().at(target_warp_no).toObject();


        QJsonArray params;
        params.append(0);
        params.append(this->map_num_transformation.value(QPair<int,int>(target_bank,target_map)));
        params.append(target_warp_obj.value("x").toInt()); //x
        params.append(target_warp_obj.value("y").toInt()); //y
        params.append(0); //keep direction
        params.append(0); //fade
        QJsonObject teleport_event = Factory().create_event_command(201,0, params);

        QJsonArray p;
        p.append(QString("Warp Event: map %1.%2 warp %3").arg(target_bank).arg(target_map).arg(target_warp_no));
        QJsonObject comment_event = Factory().create_event_command(108,0,p);


        QJsonArray pages = event.value("@pages").toArray();
        QJsonObject first_page = pages.at(0).toObject();
        QJsonArray list = first_page.value("@list").toArray();

        list.insert(0,teleport_event);
        list.insert(0,comment_event);
        first_page.insert("@list", list);
        first_page.insert("@trigger", 1); //player touch
        pages.removeAt(0);
        pages.insert(0,first_page);
        event.insert("@pages", pages);
        events.insert(QString::number(event_id), event);
    }


    QJsonArray signposts = map.value("signposts").toArray();
    for (int i = 0; i < signposts.count(); i++)
    {
        while (events.contains(QString::number(event_id)))
            event_id++;

        QJsonObject signpost = signposts.at(i).toObject();
        QJsonObject event = Factory().create_event(event_id, signpost.value("x").toInt(), signpost.value("y").toInt());

        QJsonArray pages = event.value("@pages").toArray();
        QJsonObject first_page = pages.at(0).toObject();
        QJsonArray list = first_page.value("@list").toArray();

        int type = signpost.value("signpost_type").toInt();
        if (type >= 0 && type <= 4)
        {
            QJsonArray p;
            p.append(QString("Signpost Script Offset: %1").arg(signpost.value("script_offset").toInt(),0,16));
            QJsonObject comment_event = Factory().create_event_command(108,0,p);
            list = new_extractor().convert_script_to_rpgmaker_event_list(rom, signpost.value("script_offset").toInt(),id,event_id);
            list.insert(0,comment_event); //first line comment
            event.insert("@name", "Sign");
        }
        else if (type >= 5 && type <= 7)
        {
            int item = signpost.value("item_id").toInt();
            QJsonArray p;
            p.append(QString("Item found: item_id: %1, hidden_id: %2, amount: %3")
                     .arg(item)
                     .arg(signpost.value("hidden_id").toInt())
                     .arg(signpost.value("quantity").toInt(signpost.value("amount").toInt())));
            QJsonObject comment_event = Factory().create_event_command(108,0,p);
            list.insert(0,comment_event);
            if (item > 0 && item < item_names.count() && !item_names.at(item).isEmpty())
            {
                // Essentials hidden item event
                event.insert("@name", "HiddenItem");
                QJsonArray s;
                int quantity = qMax(1, signpost.value("quantity").toInt(1));
                s.append(quantity > 1 ? QString("pbItemBall(:%1, %2)").arg(item_names.at(item)).arg(quantity)
                                      : QString("pbItemBall(:%1)").arg(item_names.at(item)));
                list.insert(1, Factory().create_event_command(355, 0, s));
            }
        }
        first_page.insert("@list", list);
        pages.removeAt(0);
        pages.insert(0,first_page);
        event.insert("@pages", pages);
        events.insert(QString::number(event_id), event);
    }

    QJsonArray script_events = map.value("script_events").toArray();
    for (int i = 0; i < script_events.count(); i++)
    {
        while (events.contains(QString::number(event_id)))
            event_id++;

        QJsonObject script_event = script_events.at(i).toObject();
        QJsonObject event = Factory().create_event(event_id, script_event.value("x").toInt(), script_event.value("y").toInt());
        event.insert("@name", "Trigger");

        QJsonArray pages = event.value("@pages").toArray();
        QJsonObject first_page = pages.at(0).toObject();
        QJsonArray list = first_page.value("@list").toArray();


        QJsonArray p;
        p.append(QString("Script Event Offset: %1").arg(script_event.value("script_offset").toInt(),0,16));
        QJsonObject comment_event = Factory().create_event_command(108,0,p);
        QJsonArray p2;
        p2.append(QString("Runs if var 0x%1 == %2").arg(script_event.value("var_num").toInt(),4,16,QChar('0')).arg(script_event.value("var_value").toInt()));
        QJsonObject condition_comment = Factory().create_event_command(108,0,p2);
        list = new_extractor().convert_script_to_rpgmaker_event_list(rom, script_event.value("script_offset").toInt(),id,event_id);
        int var = ScriptIds::var_variable(script_event.value("var_num").toInt());
        if (var)
        {
            //exit if var != value
            QJsonArray c;
            c.append(1); c.append(var); c.append(0); c.append(script_event.value("var_value").toInt()); c.append(5);
            list.insert(0, Factory().create_event_command(412, 0, QJsonArray()));
            list.insert(0, Factory().create_event_command(0, 1, QJsonArray()));
            list.insert(0, Factory().create_event_command(115, 1, QJsonArray()));
            list.insert(0, Factory().create_event_command(111, 0, c));
        }
        list.insert(0,condition_comment);
        list.insert(0,comment_event); //first line comment

        first_page.insert("@list", list);
        first_page.insert("@trigger", 1); //player touch
        first_page.insert("@through", true);
        pages.removeAt(0);
        pages.insert(0,first_page);
        event.insert("@pages", pages);
        events.insert(QString::number(event_id), event);
    }




    QJsonArray persons = map.value("person_events").toArray();
    for (int i = 0; i < persons.count(); i++)
    {
        while (events.contains(QString::number(event_id)))
            event_id++;

        QJsonObject person = persons.at(i).toObject();
        QJsonObject event = Factory().create_event(event_id, person.value("x").toInt(), person.value("y").toInt());

        QJsonArray pages = event.value("@pages").toArray();
        QJsonObject first_page = pages.at(0).toObject();

        int movement_type = person.value("movement_type").toInt();
        int direction = 2; //look down
        if (movement_type == 0x09)
            direction = 4; //look left
        else if (movement_type == 0x0A)
            direction = 6; //look right
        else if (movement_type == 0x07)
            direction = 8; //look up
        QJsonObject graphic = Factory().create_page_graphic(QString("char%1").arg(person.value("pic_no").toInt(),3,10,QChar('0')),0,0,direction,255,0,0);
        first_page.insert("@graphic", graphic);
        if (movement_type >= 0x02 && movement_type <= 0x06) //wander around
            first_page.insert("@move_type", 1); //random

        ScriptExtractor extractor = new_extractor();
        QJsonArray list = extractor.convert_script_to_rpgmaker_event_list(rom, person.value("script_offset").toInt(),id, event_id);


        QJsonArray p;
        p.append(QString("Person Script Offset: %1").arg(person.value("script_offset").toInt(),0,16));
        QJsonObject comment_event = Factory().create_event_command(108,0,p);
        list.insert(0,comment_event);
        int line = 1;
        int flag = person.value("person_id").toInt();
        if (flag != 0)
        {
            QJsonArray f;
            f.append(QString("Hidden if flag 0x%1 (switch %2) is set").arg(flag,4,16,QChar('0')).arg(ScriptIds::flag_switch(flag)));
            list.insert(line++, Factory().create_event_command(108,0,f));
        }
        if (person.value("trainer").toInt() != 0)
        {
            QJsonArray f;
            f.append(QString("Trainer: sight range %1").arg(person.value("view_radius").toInt()));
            list.insert(line++, Factory().create_event_command(108,0,f));
            event.insert("@name", QString("Trainer(%1)").arg(person.value("view_radius").toInt()));
        }
        first_page.insert("@list", list);

        pages.removeAt(0);
        if (person.value("trainer").toInt() != 0 && extractor.trainer_switch)
        {
            // Essentials trainer: "Event Touch" while not defeated, "Action Button" afterwards
            first_page.insert("@trigger", 2);
            QJsonObject beaten = first_page;
            beaten.insert("@trigger", 0);
            beaten.insert("@condition", Factory().create_page_condition(false, true, false, false, 0, extractor.trainer_switch, 1, 1, 0));
            pages.insert(0, beaten);
        }
        pages.insert(0,first_page);
        if (flag != 0 && ScriptIds::flag_switch(flag))
        {
            QJsonArray hidden_list;
            hidden_list.append(Factory().create_empty_event_command());
            QJsonObject hidden = Factory().create_event_page(false, false, false, false, true, 0, 3, 3, 0,
                                                             Factory().create_page_condition(false, true, false, false, 0, ScriptIds::flag_switch(flag), 1, 1, 0),
                                                             hidden_list, Factory().create_page_graphic("", 0, 0, 2, 255, 0, 0),
                                                             Factory().create_move_route(true, false));
            pages.append(hidden);
        }
        event.insert("@pages", pages);
        events.insert(QString::number(event_id), event);
    }



    map_object.insert("@events", events);
    map_doc->setObject(map_object);
    Writer writer(map_doc, path + QString("Map%1.rxdata").arg(id, 3, 10, QChar('0')), false, false);



    //connections
    QJsonArray conn = map.value("map_connections").toArray();
    for (int i = 0; i < conn.count(); i++)
    {
        int map = conn.at(i).toObject().value("map").toInt();
        int bank = conn.at(i).toObject().value("bank").toInt();
        if (!this->map_num_transformation.contains(QPair<int,int>(bank,map)))
            continue;
        int target_map = this->map_num_transformation.value(QPair<int,int>(bank,map));
        if (this->already_connected_maps.contains(QPair<int,int>(id,target_map)) || this->already_connected_maps.contains(QPair<int,int>(target_map,id)))
            continue;

        QJsonArray result;

        QString dir;
        QString dir_op;
        switch (conn.at(i).toObject().value("direction").toInt())
        {
        case 1: dir = "S"; dir_op = "N"; break;
        case 2: dir = "N"; dir_op = "S"; break;
        case 3: dir = "W"; dir_op = "E"; break;
        case 4: dir = "E"; dir_op = "W"; break;
        default: continue; //dive / emerge
        }
        this->already_connected_maps.append(QPair<int,int>(id,target_map));

        result.append(id);
        result.append(dir);
        result.append(conn.at(i).toObject().value("offset").toInt());
        result.append(target_map);
        result.append(dir_op);
        result.append(0);
        this->map_connections.append(result);
    }

    delete map_doc;
}

void MapToRXIO::write_tilesets()
{
    QJsonArray tilesets;
    tilesets.append(QJsonValue::Null);

    QString mode = tileset_pos_information.value("@mode").toString();
    QStringList keys;
    if (mode == "individual" || mode == "layered")
    {
        QJsonArray list = tileset_pos_information.value("@list").toArray();
        for (int i = 0; i < list.count(); i++)
            keys << list.at(i).toString();
    }
    else if (mode == "all-in-one")
    {
        foreach (const QString &k, tileset_pos_information.keys())
            if (!k.startsWith("@")) keys << k;
    }

    for (int i = 0; i < keys.count(); i++)
    {
        QJsonObject tileset = Factory().create_new_tileset(i+1);
        tileset.insert("@name", keys.at(i));
        tileset.insert("@tileset_name", "tileset_" + keys.at(i));
        tileset_offset_to_id.insert(keys.at(i),i+1);

        // tables need one entry per tile (384 autotile ids + tileset tiles)
        int tiles = 0;
        TilesetTables t = tileset_tables.value(keys.at(i));
        if (mode == "layered") tiles = 2*t.slot_count + 8;
        else if (mode == "individual") tiles = t.slot_count + 8;
        else
        {
            QJsonObject pos = tileset_pos_information.value(keys.at(i)).toObject();
            int max = pos.value("min").toInt();
            foreach (const QString &k, pos.keys())
                if (k != "min") max = qMax(max, pos.value(k).toInt() + 512);
            tiles = max;
        }
        int size = 384 + tiles;
        QVector<int> passages(size, 0), priorities(size, 0), terrain(size, 0);
        priorities[0] = 5;

        if (mode != "all-in-one")
        {
            bool layered = mode == "layered";
            for (int s = 0; s < t.slot_count; s++)
            {
                quint32 attr = t.attributes.at(s);
                int behavior = engine.behavior(attr);
                bool blocked = t.passage_votes.at(s) > 0 || is_water(behavior) || is_ledge(behavior);
                int tag = terrain_tag(behavior);
                passages[384+s] = blocked ? 0x0F : 0;
                terrain[384+s] = tag;
                if (layered)
                {
                    int top = 384 + t.slot_count + s;
                    passages[top] = passages[384+s];
                    terrain[top] = tag;
                    // METATILE_LAYER_TYPE_COVERED: top layer below the player
                    priorities[top] = (engine.layer_type(attr) == 1) ? 0 : 1;
                }
            }
            int special = 384 + (layered ? 2*t.slot_count : t.slot_count);
            passages[special] = 0x0F;  //invisible blocker
            passages[special+1] = 0;   //invisible passer
        }
        tileset.insert("@passages", make_table(size, 1, 1, passages));
        tileset.insert("@priorities", make_table(size, 1, 1, priorities));
        tileset.insert("@terrain_tags", make_table(size, 1, 1, terrain));
        tilesets.append(tileset);
    }

    QJsonDocument tileset_file;
    tileset_file.setArray(tilesets);

    Writer writer(&tileset_file, path + "Tilesets.rxdata");
}

int MapToRXIO::dive_map(const QJsonObject &map) const
{
    QJsonArray connections = map.value("map_connections").toArray();
    for (int i = 0; i < connections.count(); i++)
    {
        QJsonObject c = connections.at(i).toObject();
        QPair<int,int> target(c.value("bank").toInt(), c.value("map").toInt());
        int direction = c.value("direction").toInt();
        if ((direction == 5 || direction == 6) && map_num_transformation.contains(target))
            return map_num_transformation.value(target);
    }
    return 0;
}

void MapToRXIO::write_pbs_files()
{
    // Essentials weather of the GBA weather (constants/weather.h), the cycles of Route 119/123 rain half the time
    static const QMap<int,QString> map_weather = {
        {3, "Rain,100"}, {4, "Snow,100"}, {5, "Storm,100"}, {6, "Fog,100"}, {8, "Sandstorm,100"}, {9, "Fog,100"},
        {12, "Sun,100"}, {13, "HeavyRain,100"}, {15, "Storm,50"}, {20, "Rain,50"}, {21, "Rain,50"}};

    QDir().mkpath(pbs_path);

    // ---- map_connections.txt ----
    {
        QFile f(pbs_path + "map_connections.txt");
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream out(&f);
            set_utf8(out);
            out << "# See the documentation on the wiki to learn how to edit this file.\n";
            for (int i = 0; i < map_connections.count(); i++)
            {
                QJsonArray c = map_connections.at(i).toArray();
                out << QString("%1,%2,%3,%4,%5,%6\n")
                       .arg(c.at(0).toInt(),3,10,QChar('0')).arg(c.at(1).toString()).arg(c.at(2).toInt())
                       .arg(c.at(3).toInt(),3,10,QChar('0')).arg(c.at(4).toString()).arg(c.at(5).toInt());
            }
        }
    }

    // ---- map_metadata.txt ----
    {
        QFile f(pbs_path + "map_metadata.txt");
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream out(&f);
            set_utf8(out);
            out << "# See the documentation on the wiki to learn how to edit this file.\n";
            for (int i = 0; i < map_data.count(); i++)
                for (int j = 0; j < map_data.at(i).toArray().count(); j++)
                {
                    QJsonObject map = map_data.at(i).toArray().at(j).toObject();
                    int id = map_num_transformation.value(QPair<int,int>(i,j));
                    int type = map.value("map_type").toInt();
                    // MAP_TYPE_TOWN 1, CITY 2, ROUTE 3, OCEAN_ROUTE 6
                    bool outdoor = type == 1 || type == 2 || type == 3 || type == 6;
                    out << "#-------------------------------\n";
                    out << QString("[%1]   # %2.%3\n").arg(id,3,10,QChar('0')).arg(i).arg(j);
                    out << "Name = " << map_name(map) << "\n";
                    if (outdoor) out << "Outdoor = true\n";
                    if (map.value("show_map_name").toInt()) out << "ShowArea = true\n";
                    if (map.value("allow_cycling").toInt() && !outdoor) out << "Bicycle = true\n";
                    QMap<QString,QString> town;
                    if (town_map) town = town_map->metadata_lines(i, j);
                    if (town.contains("HealingSpot")) out << "HealingSpot = " << town.value("HealingSpot") << "\n";
                    QString weather = map_weather.value(map.value("weather").toInt());
                    if (!weather.isEmpty()) out << "Weather = " << weather << "\n";
                    if (town.contains("MapPosition")) out << "MapPosition = " << town.value("MapPosition") << "\n";
                    int dive = dive_map(map);
                    if (dive) out << "DiveMap = " << dive << "\n";
                    if (map.value("cave").toInt() == 1) out << "DarkMap = true\n";
                    if (town.contains("MapSize")) out << "MapSize = " << town.value("MapSize") << "\n";
                    // battle environment of MAP_TYPE_UNDERGROUND and MAP_TYPE_UNDERWATER
                    if (type == 4) out << "Environment = Cave\n";
                    if (type == 5) out << "Environment = Underwater\n";
                }
        }
    }

    // ---- town_map.txt ----
    if (town_map && !town_map->regions.isEmpty())
    {
        QFile f(pbs_path + "town_map.txt");
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream out(&f);
            set_utf8(out);
            out << town_map->pbs();
        }
    }

    // ---- encounters.txt ----
    if (!encounters.isEmpty() && !species_names.isEmpty())
    {
        QFile f(pbs_path + "encounters.txt");
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream out(&f);
            set_utf8(out);
            out << "# See the documentation on the wiki to learn how to edit this file.\n";

            // slot probabilities of the GBA games (src/wild_encounter.c)
            const QList<int> land = {20,20,10,10,10,10,5,5,4,4,1,1};
            const QList<int> water = {60,30,5,4,1};
            const QList<int> old_rod = {70,30}, good_rod = {60,20,20}, super_rod = {40,40,15,4,1};

            QMap<int, QJsonObject> by_map;
            for (int i = 0; i < encounters.count(); i++)
            {
                QJsonObject e = encounters.at(i).toObject();
                QPair<int,int> key(e.value("bank").toInt(), e.value("map").toInt());
                if (!map_num_transformation.contains(key)) continue;
                int id = map_num_transformation.value(key);
                if (!by_map.contains(id)) by_map.insert(id, e); //first header wins (FRLG: FR/LG versions)
            }

            auto write_type = [&](const QString &type, int rate, const QJsonArray &mons, int first, const QList<int> &probs) {
                // merge equal slot_count
                QList<QPair<QString,int>> entries; //"SPECIES,min,max", probability
                for (int s = 0; s < probs.count(); s++)
                {
                    QJsonArray m = mons.at(first + s).toArray();
                    int species = m.at(2).toInt();
                    if (species <= 0 || species >= species_names.count() || species_names.at(species).isEmpty()) continue;
                    QString text = QString("%1,%2").arg(species_names.at(species)).arg(m.at(0).toInt());
                    if (m.at(1).toInt() != m.at(0).toInt()) text += QString(",%1").arg(m.at(1).toInt());
                    bool merged = false;
                    for (auto &en : entries)
                        if (en.first == text) { en.second += probs.at(s); merged = true; }
                    if (!merged) entries << QPair<QString,int>(text, probs.at(s));
                }
                if (entries.isEmpty()) return;
                out << type << "," << rate << "\n";
                for (auto &en : entries)
                    out << "    " << en.second << "," << en.first << "\n";
            };

            for (auto it = by_map.begin(); it != by_map.end(); ++it)
            {
                QJsonObject e = it.value();
                QPair<int,int> bm(e.value("bank").toInt(), e.value("map").toInt());
                QJsonObject map = map_data.at(bm.first).toArray().at(bm.second).toObject();
                int type = map.value("map_type").toInt();
                bool cave = type == 4 || map.value("cave").toInt() != 0; //MAP_TYPE_UNDERGROUND
                bool indoor = type == 8;
                out << "#-------------------------------\n";
                out << QString("[%1] # %2\n").arg(it.key(),3,10,QChar('0')).arg(map_name(map));
                if (e.contains("land"))
                {
                    QJsonObject t = e.value("land").toObject();
                    write_type(cave ? "Cave" : (indoor ? "Cave" : "Land"), t.value("rate").toInt(), t.value("mons").toArray(), 0, land);
                }
                if (e.contains("water"))
                {
                    QJsonObject t = e.value("water").toObject();
                    write_type("Water", t.value("rate").toInt(), t.value("mons").toArray(), 0, water);
                }
                if (e.contains("rock_smash"))
                {
                    QJsonObject t = e.value("rock_smash").toObject();
                    write_type("RockSmash", t.value("rate").toInt(), t.value("mons").toArray(), 0, water);
                }
                if (e.contains("fishing"))
                {
                    QJsonObject t = e.value("fishing").toObject();
                    int rate = t.value("rate").toInt();
                    QJsonArray mons = t.value("mons").toArray();
                    write_type("OldRod", rate, mons, 0, old_rod);
                    write_type("GoodRod", rate, mons, 2, good_rod);
                    write_type("SuperRod", rate, mons, 5, super_rod);
                }
            }
        }
    }
}

int MapToRXIO::transform_map_value(int value, int first_id, int pos)
{
    if (value >= first_id)
        return 384+value-first_id+pos;

    return 384+value;
}
