#include "trainerexporter.h"
#include "ROM/gbarom.h"
#include "ROM/gbaimage.h"
#include "ROM/gbapalette.h"

TrainerExporter::TrainerExporter(GBARom *rom, QString output)
{
    this->rom = rom;
    this->output_dir = output;

}

void TrainerExporter::export_trainer_front_sprites(int pic_offset, int pal_offset)
{
    QString path = output_dir + "Graphics" + QDir::separator() + "Trainers" + QDir::separator();

    int trainer_nr = 0;
    while(true)
    {
        int current_pic_offset = rom->read_offset(pic_offset);
        if (current_pic_offset < 0)
            break;
        pic_offset +=8;

        int current_pal_offset = rom->read_offset(pal_offset);
        if (current_pal_offset < 0)
            break;
        pal_offset +=8;

        GBAPalette pal(rom, current_pal_offset, true);
        GBAImage(rom, &pal, current_pic_offset).toImage(64,64).save(path + "trainer_" + QString::number(trainer_nr++) + ".png");


        //qDebug() << QString::number(current_pic_offset,16) << QString::number(current_pal_offset,16);
    }
}

QJsonArray TrainerExporter::find_trainer_class_names(int offset)
{
    QJsonArray result;
    if (offset <= 0) return result;


    int start_offset = offset;
    while (this->rom->read8bit(start_offset) == 0xFF)
        start_offset++;

    for (int i = 0; i < 412; i++) //TODO
    {
        int expected_length;
        QString name = this->rom->readText_until_FF(start_offset + 13*i, &expected_length);
        if (name.trimmed().length() <= 2) break;
        result.append(name.trimmed());
    }
    return result;
}
