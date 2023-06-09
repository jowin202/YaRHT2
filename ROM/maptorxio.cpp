#include "maptorxio.h"
#include "RXIO2/factory.h"
#include "RXIO2/writer.h"

MapToRXIO::MapToRXIO(QString path, QJsonArray map_data, QJsonObject tileset_pos_information, QJsonArray map_names, QObject *parent)
    : QObject{parent}
{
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

            qDebug() << i << j << QString::number(current_map.value("tileset1_offset").toInt(),16) << QString::number(current_map.value("tileset2_offset").toInt(),16);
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

    map_object.insert("@tileset_id",this->tileset_offset_to_id.value(QString::number(map.value("tileset1_offset").toInt(),16)));

    map_object.insert("@height", height);
    map_object.insert("@width", width);

    map_doc->setObject(map_object);
    Writer writer(map_doc, path + QString("Map%1.rxdata").arg(id, 3, 10, QChar('0')), false, false);
    delete map_doc;
}

void MapToRXIO::write_tilesets()
{
    QJsonArray tilesets;
    tilesets.append(QJsonValue::Null);

    QStringList keys = tileset_pos_information.keys();
    for (int i = 0; i < keys.count(); i++)
    {
        QJsonObject tileset = Factory().create_new_tileset(i+1);
        tileset.insert("@name", keys.at(i));
        tileset.insert("@tileset_name", "tileset_" + keys.at(i));
        tileset_offset_to_id.insert(keys.at(i),i+1);
        tilesets.append(tileset);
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
