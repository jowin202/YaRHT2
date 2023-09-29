#include "mapscanner.h"
#include "ui_mapscanner.h"

#include "ROM/gbarom.h"
#include "ROM/offsetfinder.h"
#include "ROM/mapexporter.h"
#include "ROM/tilesetexporter.h"
#include "ROM/maptorxio.h"

#include "RXIO2/writer.h"


MapScanner::MapScanner(GBARom *rom, QString out_dir) :
    QWidget(),
    ui(new Ui::MapScanner)
{
    ui->setupUi(this);
    this->rom = rom;
    this->ui->stackedWidget->setCurrentIndex(0);
    this->output_dir = out_dir;
}

MapScanner::~MapScanner()
{
    delete ui;
}

void MapScanner::create_project_files()
{
    QFile f(output_dir + "Game.rxproj");
    f.open(QIODevice::ReadWrite);
    f.write("");
    f.close();

    QJsonArray array;
    array.append(QJsonValue::Null);
    QJsonDocument doc;
    doc.setArray(array);

    QStringList filenames = { "Actors", "Animations", "Armors",
                               "Classes", "CommonEvents",
                               "Enemies", "Items", "Skills", "States", "System",
                               "Scripts", "Troops", "Weapons"};

    foreach (QString name, filenames)
    {
        Writer writer(&doc, output_dir + "Data" + QDir::separator() + name + ".rxdata");
    }
}


void MapScanner::on_button_next_clicked()
{
    if (this->ui->stackedWidget->currentIndex() == 0)
    {
        int offset1 = OffsetFinder().find_map_header_offset(rom);
        this->ui->spin_map_bank_header_offset->setValue(offset1);

        int offset2 = OffsetFinder().find_map_name_offset_FR_LG(rom);
        if (offset2 < 0)
            offset2 = OffsetFinder().find_map_name_offset_EM(rom);
        if (offset2 < 0)
            offset2 = OffsetFinder().find_map_name_offset_RU_SA(rom);
        this->ui->spin_map_names_offset->setValue(offset2);

        //person events
        int person_event_pic_offset = OffsetFinder().find_event_pic_offset_FR_LG(rom);
        if (person_event_pic_offset <= 0)
            person_event_pic_offset = OffsetFinder().find_event_pic_offset_EM(rom);
        if (person_event_pic_offset <= 0)
            person_event_pic_offset = OffsetFinder().find_event_pic_offset_RU_SA(rom);
        this->ui->spin_event_pic_offset->setValue(person_event_pic_offset);
        this->ui->spin_event_pic_palette_offset->setValue(OffsetFinder().find_event_palettes_offset(rom));


        /*
        int offset3 = OffsetFinder().find_map_encounter_offset_FR_LG(rom);
        if (offset3 <= 0)
            offset3 = OffsetFinder().find_map_encounter_offset_EM(rom);
        if (offset3 <= 0)
            offset3 = OffsetFinder().find_map_encounter_offset_RU_SA(rom);
       this->ui->spin_encounter_offset->setValue(offset3);
       */

        this->ui->stackedWidget->setCurrentIndex(1);
    }
    else if (this->ui->stackedWidget->currentIndex() == 1)
    {
        this->ui->stackedWidget->setCurrentIndex(2);
    }
    else if (this->ui->stackedWidget->currentIndex() == 2)
    {
        this->ui->stackedWidget->setCurrentIndex(3);
        QDir dir(output_dir);
        if (dir.exists())
            dir.removeRecursively(); //TODO delete this ... just for debugging
        dir.mkpath(output_dir + "Graphics/Tilesets");
        dir.mkpath(output_dir + "Graphics/Characters");

        MapExporter exporter(output_dir + "Graphics/Tilesets");
        map_data = exporter.export_maps(rom, this->ui->spin_map_bank_header_offset->value());

        //all tilesets in a different file
        tileset_pos_information = exporter.tileset_exporter->generate_tilesets_individually(rom);

        //all-in-one-export
        //tileset_pos_information = exporter.tileset_exporter->generate_tilesets(rom);

        this->ui->textEdit_tilesets->append(QString("Found %1 primary and %2 secondary tilesets")
                                            .arg(exporter.tileset_exporter->primary_tilesets.count())
                                            .arg(exporter.tileset_exporter->secondary_tilesets.count()));
    }
    else if (this->ui->stackedWidget->currentIndex() == 3)
    {
        this->ui->stackedWidget->setCurrentIndex(4);
        QDir dir(output_dir);
        dir.mkpath(output_dir + "Data");
        this->create_project_files();
        MapToRXIO rpgmaker_converter(rom, output_dir + "Data", map_data, tileset_pos_information, map_names);
        rpgmaker_converter.write_data_to_rxio_files();
    }
    else if (this->ui->stackedWidget->currentIndex() == 4)
    {
        //TODO: make this better
        MapExporter exporter(output_dir + "Graphics/Characters");
        exporter.export_map_person_sprites(rom, this->ui->spin_event_pic_offset->value(), this->ui->spin_event_pic_palette_offset->value());
        this->ui->stackedWidget->setCurrentIndex(5);
    }
}

void MapScanner::on_spin_map_names_offset_valueChanged(int arg1)
{
    Q_UNUSED(arg1);
    map_names = MapExporter(this->output_dir + "tmp/").export_names_FR_LG(rom, this->ui->spin_map_names_offset->value());

    if (map_names.count() <= 1) //if only 0 or 1, try other version
        map_names = MapExporter(this->output_dir + "tmp").export_names_RU_SA_EM(rom, this->ui->spin_map_names_offset->value());

    this->ui->plaintext_map_names->setPlainText("");
    for (int i = 0; i < map_names.count(); i++)
        this->ui->plaintext_map_names->appendPlainText(map_names.at(i).toString());
}


void MapScanner::on_spin_map_bank_header_offset_valueChanged(int arg1)
{
    Q_UNUSED(arg1);
    QJsonArray map_data = MapExporter(this->output_dir + "tmp/").export_maps(rom, this->ui->spin_map_bank_header_offset->value());
    this->ui->plaintext_map_information->setPlainText("Map Groups: " + QString::number(map_data.count()));
    for (int i = 0; i < map_data.count(); i++)
    {
        this->ui->plaintext_map_information->appendPlainText("Groups " + QString::number(i)
                                                             + " has " + QString::number(map_data.at(i).toArray().count()) + " subgroups");
    }
}

