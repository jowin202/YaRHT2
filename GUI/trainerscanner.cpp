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
    this->ui->spin_trainer_front_pic_offset->setValue(OffsetFinder().find_trainer_front_pic_offset(rom));
    this->ui->spin_trainer_front_pic_palettes_offset->setValue(OffsetFinder().find_trainer_front_pic_palette_offset(rom));

}

TrainerScanner::~TrainerScanner()
{
    delete ui;
}

void TrainerScanner::on_button_next_clicked()
{
    QDir dir;
    dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Trainers" + QDir::separator());
    TrainerExporter(rom, this->output_dir).export_trainer_front_sprites(this->ui->spin_trainer_front_pic_offset->value(),
                                                                        this->ui->spin_trainer_front_pic_palettes_offset->value());
}

