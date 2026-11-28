#include "trainerexporter.h"
#include "ROM/gbarom.h"
#include "ROM/gbaimage.h"
#include "ROM/gbapalette.h"
#include "ROM/offsetfinder.h"

TrainerExporter::TrainerExporter(GBARom *rom, QString output)
{
    this->rom = rom;
    this->output_dir = output;
}

int TrainerExporter::count_trainer_pics(int pic_offset)
{
    return OffsetFinder().count_compressed_sheets(rom, pic_offset, 0x800);
}

QImage TrainerExporter::trainer_pic(int pic_offset, int pal_offset, int index)
{
    int current_pic_offset = rom->read_offset(pic_offset + 8*index);
    int current_pal_offset = rom->read_offset(pal_offset + 8*index);
    if (current_pic_offset < 0 || current_pal_offset < 0)
        return QImage();
    GBAPalette pal(rom, current_pal_offset, true);
    QImage img = GBAImage(rom, &pal, current_pic_offset).toImage(64,64);
    if (scale_sprites)
        img = img.scaled(128, 128);
    return img;
}

void TrainerExporter::export_trainer_front_sprites(int pic_offset, int pal_offset)
{
    QString path = output_dir + "Graphics" + QDir::separator() + "Trainers" + QDir::separator();

    int count = count_trainer_pics(pic_offset);
    for (int trainer_nr = 0; trainer_nr < count; trainer_nr++)
    {
        QImage img = trainer_pic(pic_offset, pal_offset, trainer_nr);
        if (img.isNull()) break;
        img.save(path + "trainer_" + QString::number(trainer_nr) + ".png");
    }
}

QJsonArray TrainerExporter::find_trainer_class_names(int offset)
{
    QJsonArray result;
    if (offset <= 0) return result;

    int count = OffsetFinder().count_fixed_names(rom, offset, 13, 256);
    for (int i = 0; i < count; i++)
        result.append(this->rom->readFixedText(offset + 13*i, 13).trimmed());
    return result;
}
