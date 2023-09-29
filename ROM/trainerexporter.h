#ifndef TRAINEREXPORTER_H
#define TRAINEREXPORTER_H

#include <QJsonValue>
#include <QJsonArray>
#include <QDir>

class GBARom;

class TrainerExporter
{
public:
    TrainerExporter(GBARom *rom, QString output);
    void export_trainer_front_sprites(int pic_offset, int pal_offset);

    QJsonArray find_trainer_class_names(int offset);

private:
    GBARom *rom;
    QString output_dir;

};

#endif // TRAINEREXPORTER_H
