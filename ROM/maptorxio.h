#ifndef MAPTORXIO_H
#define MAPTORXIO_H

#include <QObject>
#include <QDir>
#include <QList>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QJsonDocument>

class GBARom;

class MapToRXIO : public QObject
{
    Q_OBJECT
public:
    explicit MapToRXIO(GBARom *rom, QString path, QJsonArray map_data, QJsonObject tileset_pos_information, QJsonArray map_names, QObject *parent = nullptr);

    void write_data_to_rxio_files();

    void write_map(int id, QJsonObject map);
    void write_tilesets();


    int transform_map_value(int value, int first_id, int pos);


private:
    GBARom *rom;
    QString path;
    QJsonArray map_data;
    QJsonObject tileset_pos_information;
    QJsonArray map_names;
    int names_offset = 999999;

    QMap< QPair<int,int>, int> map_num_transformation;

    QJsonDocument map_info_file;
    QMap<QString,int> names_already_used;
    QMap<QString,int> tileset_offset_to_id;

    QJsonArray map_connections;
    QList< QPair<int,int> > already_connected_maps;


signals:

};

#endif // MAPTORXIO_H
