#include "trainerscanner.h"
#include "ui_trainerscanner.h"
#include "ROM/gbarom.h"

#include "ROM/trainerexporter.h"
#include "ROM/projectexporter.h"

#include <QVBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QSplitter>
#include <QMessageBox>
#include <QApplication>
#include <QSettings>

using namespace GuiHelpers;

TrainerScanner::TrainerScanner(QSharedPointer<GBARom> rom, const RomAnalysis &analysis, QString path, QWidget *parent) :
    QWidget(parent)
{
    ui = new Ui::TrainerScanner;
    ui->setupUi(this);
    this->rom = rom;
    this->analysis = analysis;
    this->output_dir = path;

    row_pics = {ui->spin_pics, ui->status_pics};
    row_palettes = {ui->spin_palettes, ui->status_palettes};
    row_classes = {ui->spin_classes, ui->status_classes};
    row_pics.spin->setValue(qMax(0, analysis.trainer_pics));
    row_palettes.spin->setValue(qMax(0, analysis.trainer_palettes));
    row_classes.spin->setValue(qMax(0, analysis.trainer_class_names));

    for (HexSpin *s : {row_pics.spin, row_palettes.spin, row_classes.spin})
        connect(s, QOverload<int>::of(&QSpinBox::valueChanged), this, &TrainerScanner::reload);
    connect(ui->list_pics, &QListWidget::currentRowChanged, this, &TrainerScanner::update_preview);
    connect(ui->button_export, &QPushButton::clicked, this, &TrainerScanner::export_trainers);
    reload();
}

TrainerScanner::~TrainerScanner()
{
    delete ui;
}

void TrainerScanner::reload()
{
    TrainerExporter exporter(rom.data(), output_dir);
    int count = exporter.count_trainer_pics(row_pics.spin->value());
    set_status(row_pics.status, count > 0, QString("%1 pics").arg(count));
    int row = qMax(0, ui->list_pics->currentRow());
    ui->list_pics->blockSignals(true);
    ui->list_pics->clear();
    for (int i = 0; i < count; i++)
        ui->list_pics->addItem(QString("trainer_%1").arg(i));
    ui->list_pics->blockSignals(false);
    ui->list_pics->setCurrentRow(qMin(row, count-1));

    QJsonArray classes = exporter.find_trainer_class_names(row_classes.spin->value());
    set_status(row_classes.status, classes.count() > 0, QString("%1 classes").arg(classes.count()));
    QStringList lines;
    for (int i = 0; i < classes.count(); i++)
        lines << QString("%1  %2").arg(i, 3).arg(classes.at(i).toString());
    ui->text_classes->setPlainText(lines.join("\n"));
    update_preview();
}

void TrainerScanner::update_preview()
{
    TrainerExporter exporter(rom.data(), output_dir);
    exporter.scale_sprites = false;
    QImage img = exporter.trainer_pic(row_pics.spin->value(), row_palettes.spin->value(), ui->list_pics->currentRow());
    set_status(row_palettes.status, !img.isNull(), img.isNull() ? "not found" : "ok");
    ui->label_preview->setPixmap(checkerboard(img, 4));
}

void TrainerScanner::export_trainers()
{
    RomAnalysis a = analysis;
    a.trainer_pics = row_pics.spin->value();
    a.trainer_palettes = row_palettes.spin->value();
    a.trainer_class_names = row_classes.spin->value();
    ProjectExporter::Options options;
    options.scale_sprites = ui->check_scale->isChecked();
    options.trainer_type_graphics = ui->check_type_graphics->isChecked();
    options.pbs_trainers = ui->check_pbs_trainers->isChecked();
    options.pbs_pokemon = false;
    options.replace_pbs = QSettings().value("replace_pbs", false).toBool();
    ProjectExporter exporter(rom.data(), a, output_dir);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    exporter.export_trainers(options);
    QString report = exporter.export_data(options);
    QApplication::restoreOverrideCursor();
    QMessageBox::information(this, "YaRHT2", "Trainer graphics exported to\n" + output_dir + "Graphics/Trainers\n\n" + report);
}
