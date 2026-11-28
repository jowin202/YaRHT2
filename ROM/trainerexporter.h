#ifndef TRAINEREXPORTER_H
#define TRAINEREXPORTER_H

#include <QJsonValue>
#include <QJsonArray>
#include <QDir>
#include <QImage>

class GBARom;

class TrainerExporter
{
public:
    TrainerExporter(GBARom *rom, QString output);
    void export_trainer_front_sprites(int pic_offset, int pal_offset);
    int count_trainer_pics(int pic_offset);
    QImage trainer_pic(int pic_offset, int pal_offset, int index);

    QJsonArray find_trainer_class_names(int offset);

    bool scale_sprites = true; //2x like the Essentials graphics

private:
    GBARom *rom;
    QString output_dir;

};

#endif // TRAINEREXPORTER_H
