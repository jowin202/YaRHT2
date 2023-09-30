#include "maptorxio.h"
#include "RXIO2/factory.h"
#include "RXIO2/writer.h"

#include "ROM/scriptextractor.h"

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
}

void MapToRXIO::write_data_to_rxio_files()
{
    //transform to numbers
    int cnt = 0;
    for (int i = 0; i < map_data.count(); i++)
    {
        for (int j = 0; j < map_data.at(i).toArray().count(); j++)
        {
            map_num_transformation.insert(QPair<int,int>(i,j), cnt++);
            names_offset = qMin(names_offset,map_data.at(i).toArray().at(j).toObject().value("name_index").toInt());
        }
    }

    this->write_tilesets();

    QJsonObject map_infos;
    map_infos.insert("RXClass", "dict");

    for (int i = 0; i < map_data.count(); i++)
    {
        for (int j = 0; j < map_data.at(i).toArray().count(); j++)
        {
            int map_id = map_num_transformation.value(QPair<int,int>(i,j));
            QJsonObject current_map = map_data.at(i).toArray().at(j).toObject();

            this->write_map(map_id, current_map);

            QString name = map_names.at(current_map.value("name_index").toInt()-names_offset).toString();
            int parent = 0;
            if (!this->names_already_used.contains(name)) this->names_already_used.insert(name, map_id);
            else parent = this->names_already_used.value(name);

            QJsonObject mapinfo = Factory().create_map_info(false, name,0,parent,0,0);
            map_infos.insert(QString::number(map_id), mapinfo);
        }
    }
    map_info_file.setObject(map_infos);
    Writer writer(&map_info_file, path + "MapInfos.rxdata", false, false);
    QJsonDocument connections;
    connections.setArray(this->map_connections);
    Writer writer2(&connections, path + "map_connections.dat", false, false);

}

void MapToRXIO::write_map(int id, QJsonObject map)
{
    int height = map.value("height").toInt();
    int width = map.value("width").toInt();

    QJsonDocument *map_doc = Factory().create_new_map();
    QJsonObject map_object = map_doc->object();

    QJsonObject data;
    data.insert("RXClass", "Table");
    data.insert("shitty_num", 3);

    QJsonObject pos_info = this->tileset_pos_information.value(QString::number(map.value("tileset1_offset").toInt(),16)).toObject();
    int first_id = pos_info.value("min").toInt(); //value where tileset2 starts
    int pos = pos_info.value(QString::number(map.value("tileset2_offset").toInt(),16)).toInt();

    QJsonArray values;
    for (int i = 0; i < height*width; i++)
        values.append(transform_map_value(map.value("map_data").toArray().at(i).toInt() & 0x3FF,first_id,pos));

    for (int i = 0; i < height*width*2; i++) //upper layer
        values.append(0);

    data.insert("values", values);
    data.insert("x", width);
    data.insert("y", height);
    data.insert("z", 3);
    map_object.insert("@data", data);

    if (this->tileset_pos_information.value("@mode").toString() == "all-in-one")
        map_object.insert("@tileset_id",this->tileset_offset_to_id.value(QString::number(map.value("tileset1_offset").toInt(),16)));
    else if (this->tileset_pos_information.value("@mode").toString() == "individual")
        map_object.insert("@tileset_id",this->tileset_offset_to_id.value(QString::number(map.value("tileset1_offset").toInt(),16) + "_" + QString::number(map.value("tileset2_offset").toInt(),16)));

    map_object.insert("@height", height);
    map_object.insert("@width", width);

    QJsonObject events = map_object.value("@events").toObject();
    int event_id = 1;



    QJsonArray teleporters = map.value("warp_events").toArray();
    for (int i = 0; i < teleporters.count(); i++)
    {
        while (events.contains(QString::number(event_id)))
            event_id++;

        QJsonObject event = Factory().create_event(event_id, teleporters.at(i).toObject().value("x").toInt(), teleporters.at(i).toObject().value("y").toInt());

        int target_map = teleporters.at(i).toObject().value("target_map").toInt();
        int target_bank = teleporters.at(i).toObject().value("target_bank").toInt();
        int target_warp_no = teleporters.at(i).toObject().value("target_warp_no").toInt();
        QJsonObject target_warp_obj = map_data.at(target_bank).toArray().at(target_map).toObject().value("warp_events").toArray().at(target_warp_no).toObject();


        QJsonArray params;
        params.append(0);
        params.append(this->map_num_transformation.value(QPair<int,int>(target_bank,target_map)));
        params.append(target_warp_obj.value("x").toInt()); //x
        params.append(target_warp_obj.value("y").toInt()); //y
        params.append(0);
        QJsonObject teleport_event = Factory().create_event_command(201,0, params);

        QJsonArray p;
        p.append("Warp Event");
        QJsonObject comment_event = Factory().create_event_command(108,0,p);


        QJsonArray pages = event.value("@pages").toArray();
        QJsonObject first_page = pages.at(0).toObject();
        QJsonArray list = first_page.value("@list").toArray();

        list.insert(0,teleport_event);
        list.insert(0,comment_event);
        first_page.insert("@list", list);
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

        QJsonObject event = Factory().create_event(event_id, signposts.at(i).toObject().value("x").toInt(), signposts.at(i).toObject().value("y").toInt());

        QJsonArray pages = event.value("@pages").toArray();
        QJsonObject first_page = pages.at(0).toObject();
        QJsonArray list = first_page.value("@list").toArray();

        if (signposts.at(i).toObject().value("signpost_type").toInt() >= 0 && signposts.at(i).toObject().value("signpost_type").toInt() <= 4)
        {
            QJsonArray p;
            p.append(QString("Signpost Script Offset: %1").arg(signposts.at(i).toObject().value("script_offset").toInt(),0,16));
            QJsonObject comment_event = Factory().create_event_command(108,0,p);
            list = ScriptExtractor().convert_script_to_rpgmaker_event_list(rom, signposts.at(i).toObject().value("script_offset").toInt(),id,event_id);
            list.insert(0,comment_event); //first line comment

        }
        else if (signposts.at(i).toObject().value("signpost_type").toInt() >= 5 && signposts.at(i).toObject().value("signpost_type").toInt() <= 7)
        {
            QJsonArray p;
            p.append(QString("Item found: item_id: %1, hidden_id: %2, amount: %3")
                     .arg(signposts.at(i).toObject().value("item_id").toInt())
                     .arg(signposts.at(i).toObject().value("hidden_id").toInt())
                     .arg(signposts.at(i).toObject().value("amount").toInt()));
            QJsonObject comment_event = Factory().create_event_command(108,0,p);
            list.insert(0,comment_event);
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

        QJsonObject event = Factory().create_event(event_id, script_events.at(i).toObject().value("x").toInt(), script_events.at(i).toObject().value("y").toInt());

        QJsonArray pages = event.value("@pages").toArray();
        QJsonObject first_page = pages.at(0).toObject();
        QJsonArray list = first_page.value("@list").toArray();


        QJsonArray p;
        p.append(QString("Script Event Offset: %1").arg(script_events.at(i).toObject().value("script_offset").toInt(),0,16));
        QJsonObject comment_event = Factory().create_event_command(108,0,p);
        list = ScriptExtractor().convert_script_to_rpgmaker_event_list(rom, script_events.at(i).toObject().value("script_offset").toInt(),id,event_id);
        list.insert(0,comment_event); //first line comment

        first_page.insert("@list", list);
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

        QJsonObject event = Factory().create_event(event_id, persons.at(i).toObject().value("x").toInt(), persons.at(i).toObject().value("y").toInt());

        QJsonArray pages = event.value("@pages").toArray();
        QJsonObject first_page = pages.at(0).toObject();

        int movement_type = persons.at(i).toObject().value("movement_type").toInt();
        int direction = 2; //look down
        if (movement_type == 0x09)
            direction = 4; //look left
        else if (movement_type == 0x0A)
            direction = 6; //look right
        else if (movement_type == 0x07)
            direction = 8; //look up
        QJsonObject graphic = Factory().create_page_graphic(QString("char%1").arg(persons.at(i).toObject().value("pic_no").toInt(),3,10,QChar('0')),0,0,direction,255,0,0);
        first_page.insert("@graphic", graphic);

        QJsonArray list = ScriptExtractor().convert_script_to_rpgmaker_event_list(rom, persons.at(i).toObject().value("script_offset").toInt(),id, event_id);


        QJsonArray p;
        p.append(QString("Person Script Offset: %1").arg(persons.at(i).toObject().value("script_offset").toInt(),0,16));
        QJsonObject comment_event = Factory().create_event_command(108,0,p);
        list.insert(0,comment_event);
        first_page.insert("@list", list);

        pages.removeAt(0);
        pages.insert(0,first_page);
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
        int target_map = this->map_num_transformation.value(QPair<int,int>(bank,map));
        if (this->already_connected_maps.contains(QPair<int,int>(id,target_map)) || this->already_connected_maps.contains(QPair<int,int>(target_map,id)))
            continue;
        this->already_connected_maps.append(QPair<int,int>(id,target_map));

        QJsonArray result;

        QString dir;
        QString dir_op;
        switch (conn.at(i).toObject().value("direction").toInt())
        {
        case 1: dir = "S"; dir_op = "N"; break;
        case 2: dir = "N"; dir_op = "S"; break;
        case 3: dir = "W"; dir_op = "E"; break;
        case 4: dir = "E"; dir_op = "W"; break;
        default: continue;
        }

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

    QStringList keys = tileset_pos_information.keys();
    if (tileset_pos_information.value("@mode").toString() == "individual")
    {
        //all tilesets in an own file
        QJsonArray list = tileset_pos_information.value("@list").toArray();
        for (int i = 0; i < list.count(); i++)
        {
            QJsonObject tileset = Factory().create_new_tileset(i+1);
            tileset.insert("@name", list.at(i).toString());
            tileset.insert("@tileset_name", "tileset_" + list.at(i).toString());
            tileset_offset_to_id.insert(list.at(i).toString(),i+1);
            tilesets.append(tileset);
        }
    }
    else if (tileset_pos_information.value("@mode").toString() == "all-in-one")
    {
        //secondary tilesets compiled to primary tileset
        for (int i = 0; i < keys.count(); i++)
        {
            QJsonObject tileset = Factory().create_new_tileset(i+1);
            tileset.insert("@name", keys.at(i));
            tileset.insert("@tileset_name", "tileset_" + keys.at(i));
            tileset_offset_to_id.insert(keys.at(i),i+1);
            tilesets.append(tileset);
        }
    }

    QJsonDocument tileset_file;
    tileset_file.setArray(tilesets);

    Writer writer(&tileset_file, path + "Tilesets.rxdata");
}

int MapToRXIO::transform_map_value(int value, int first_id, int pos)
{
    if (value >= first_id)
        return 384+value-first_id+pos;

    return 384+value;
}
