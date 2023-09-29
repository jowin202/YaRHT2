#include "trainerscanner.h"
#include "ui_trainerscanner.h"
#include "ROM/gbarom.h"

#include "ROM/trainerexporter.h"
#include "ROM/offsetfinder.h"


TrainerScanner::TrainerScanner(GBARom *rom, QString path, QWidget *parent) :
    QWidget(parent),
    ui(new Ui::TrainerScanner)
{
    ui->setupUi(this);

    this->rom = rom;
    this->output_dir = path;
    this->ui->stackedWidget->setCurrentIndex(0);
    int pic_offset = OffsetFinder().find_trainer_front_pic_offset_FR_LG(rom);
    int pal_offset = OffsetFinder().find_trainer_front_pic_palette_offset_FR_LG(rom);
    if (pic_offset <= 0)
        pic_offset = OffsetFinder().find_trainer_front_pic_offset_EM(rom);
    if (pal_offset <= 0)
        pal_offset = OffsetFinder().find_trainer_front_pic_palette_offset_EM(rom);
    if (pic_offset <= 0)
        pic_offset = OffsetFinder().find_trainer_front_pic_offset_RU_SA(rom);
    if (pal_offset <= 0)
        pal_offset = OffsetFinder().find_trainer_front_pic_palette_offset_RU_SA(rom);


    int trainer_class_name_offset = OffsetFinder().find_trainer_class_names_FR_LG(rom);
    if (trainer_class_name_offset <= 0)
        trainer_class_name_offset = OffsetFinder().find_trainer_class_names_EM(rom);
    if (trainer_class_name_offset <= 0)
        trainer_class_name_offset = OffsetFinder().find_trainer_class_names_RU_SA(rom);

    this->ui->spin_trainer_front_pic_offset->setValue(pic_offset);
    this->ui->spin_trainer_front_pic_palettes_offset->setValue(pal_offset);
    this->ui->spin_trainer_class_name_offset->setValue(trainer_class_name_offset);
}

TrainerScanner::~TrainerScanner()
{
    delete ui;
}

void TrainerScanner::on_button_next_clicked()
{
    QDir dir;
    dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Trainers" + QDir::separator());
    TrainerExporter exporter(rom, this->output_dir);
    exporter.export_trainer_front_sprites(this->ui->spin_trainer_front_pic_offset->value(),
                                          this->ui->spin_trainer_front_pic_palettes_offset->value());
    QJsonArray trainer_class_names = exporter.find_trainer_class_names(this->ui->spin_trainer_class_name_offset->value());
}

