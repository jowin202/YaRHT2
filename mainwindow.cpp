#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "GUI/trainerscanner.h"
#include "GUI/pokemonscanner.h"
#include "GUI/mapscanner.h"
#include "GUI/audioscanner.h"
#include "GUI/guihelpers.h"
#include "ROM/gbarom.h"
#include "ROM/mapexporter.h"
#include "ROM/tilesetexporter.h"
#include "ROM/pokemonexporter.h"
#include "ROM/trainerexporter.h"
#include "ROM/projectexporter.h"

#include <QVBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QSettings>
#include <QStatusBar>
#include <QMessageBox>
#include <QFileInfo>
#include <QTimer>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);

    QSettings settings;
    ui->line_path->setText(settings.value("rom_path").toString());
    ui->line_output->setText(settings.value("output_path", QDir::homePath() + "/output/").toString());
    ui->check_layered->setChecked(settings.value("layered", true).toBool());
    ui->check_scale->setChecked(settings.value("scale", true).toBool());
    ui->check_replace_pbs->setChecked(settings.value("replace_pbs", false).toBool());
    ui->check_map_preview->setChecked(settings.value("map_preview", false).toBool());

    connect(ui->button_browse, &QPushButton::clicked, this, &MainWindow::browse_rom);
    connect(ui->button_output, &QPushButton::clicked, this, &MainWindow::browse_output);
    connect(ui->button_maps, &QPushButton::clicked, this, &MainWindow::open_maps);
    connect(ui->button_pokemon, &QPushButton::clicked, this, &MainWindow::open_pokemon);
    connect(ui->button_trainers, &QPushButton::clicked, this, &MainWindow::open_trainers);
    connect(ui->button_audio, &QPushButton::clicked, this, &MainWindow::open_audio);
    connect(ui->button_all, &QPushButton::clicked, this, &MainWindow::export_all);
    connect(ui->line_path, &QLineEdit::editingFinished, this, &MainWindow::load_rom);
    connect(ui->line_output, &QLineEdit::editingFinished, this, [this]() { QSettings().setValue("output_path", ui->line_output->text()); });
    connect(ui->check_layered, &QCheckBox::toggled, this, [](bool b) { QSettings().setValue("layered", b); });
    connect(ui->check_scale, &QCheckBox::toggled, this, [](bool b) { QSettings().setValue("scale", b); });
    connect(ui->check_replace_pbs, &QCheckBox::toggled, this, [](bool b) { QSettings().setValue("replace_pbs", b); });
    connect(ui->check_map_preview, &QCheckBox::toggled, this, [](bool b) { QSettings().setValue("map_preview", b); });

    update_info();
    if (QFileInfo::exists(ui->line_path->text()))
        QTimer::singleShot(0, this, &MainWindow::load_rom);
}

MainWindow::~MainWindow()
{
    delete ui;
}

QString MainWindow::output_dir() const
{
    QString out = ui->line_output->text();
    if (!out.endsWith('/') && !out.endsWith(QDir::separator()))
        out += QDir::separator();
    return out;
}

void MainWindow::dropEvent(QDropEvent *event)
{
    if (event->mimeData()->hasUrls() && event->mimeData()->urls().count() > 0){
        ui->line_path->setText(event->mimeData()->urls().at(0).toLocalFile());
        load_rom();
    }
    event->acceptProposedAction();
}

void MainWindow::load_rom()
{
    QString path = ui->line_path->text();
    if (rom && rom->path == path) return;
    if (!QFileInfo::exists(path))
    {
        rom.reset();
        update_info();
        return;
    }
    QSettings().setValue("rom_path", path);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    statusBar()->showMessage("Analysing ROM…");
    QApplication::processEvents();
    rom = QSharedPointer<GBARom>(new GBARom(path));
    analysis = RomAnalysis::analyze(rom.data());
    update_info();
    statusBar()->showMessage("ROM analysed", 3000);
    QApplication::restoreOverrideCursor();
}

void MainWindow::update_info()
{
    bool ok = rom && rom->valid;
    ui->button_maps->setEnabled(ok);
    ui->button_pokemon->setEnabled(ok);
    ui->button_trainers->setEnabled(ok);
    ui->button_audio->setEnabled(ok);
    ui->button_all->setEnabled(ok);
    ui->label_preview_map->clear();
    ui->label_preview_pokemon->clear();
    ui->label_preview_trainer->clear();
    ui->label_preview_person->clear();
    if (!ok)
    {
        ui->label_info->setText("No ROM loaded.");
        return;
    }
    ui->label_info->setText(QString("%1  (%2 MB)\n\n%3").arg(QFileInfo(rom->path).fileName())
                        .arg(rom->size() / (1024.0*1024.0), 0, 'f', 1).arg(analysis.summary()));

    // previews: first outdoor map, first pokemon, a trainer and a person
    if (analysis.map_groups >= 0)
    {
        MapExporter exporter(QDir::tempPath());
        exporter.set_engine(analysis.engine);
        QJsonArray maps = exporter.export_maps(rom.data(), analysis.map_groups);
        for (int g = 0; g < maps.count(); g++)
        {
            bool found = false;
            QJsonArray group = maps.at(g).toArray();
            for (int m = 0; m < group.count(); m++)
            {
                QJsonObject map = group.at(m).toObject();
                int type = map.value("map_type").toInt();
                if ((type == 1 || type == 2) && map.value("width").toInt() <= 64)
                {
                    QImage img = exporter.tileset_exporter->render_map(rom.data(), map.value("tileset1_offset").toInt(),
                                       map.value("tileset2_offset").toInt(), map.value("width").toInt(),
                                       map.value("height").toInt(), map.value("map_data").toArray());
                    ui->label_preview_map->setPixmap(QPixmap::fromImage(img.scaled(320, 240, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
                    found = true;
                    break;
                }
            }
            if (found) break;
        }
    }
    PokemonExporter pkmn(rom.data(), "");
    pkmn.scale_sprites = false;
    ui->label_preview_pokemon->setPixmap(GuiHelpers::checkerboard(pkmn.sprite(analysis.front_pics, analysis.palettes, 1)));
    TrainerExporter trainer(rom.data(), "");
    trainer.scale_sprites = false;
    ui->label_preview_trainer->setPixmap(GuiHelpers::checkerboard(trainer.trainer_pic(analysis.trainer_pics, analysis.trainer_palettes, 1)));
    MapExporter persons("");
    QImage sheet = persons.person_sprite(rom.data(), analysis.event_pics, analysis.event_palettes, 0, false);
    if (!sheet.isNull())
        ui->label_preview_person->setPixmap(GuiHelpers::checkerboard(sheet.copy(0, 0, sheet.width()/4, sheet.height()/4), 2));
}

void MainWindow::open_maps()
{
    if (!rom) return;
    MapScanner *mapscanner = new MapScanner(rom, analysis, output_dir());
    mapscanner->setAttribute(Qt::WA_DeleteOnClose);
    mapscanner->show();
}


void MainWindow::browse_rom()
{
    QString path = QFileDialog::getOpenFileName(this, "Choose ROM", ui->line_path->text(), "GBA ROM (*.gba *.bin);;All files (*)");
    if (path != "")
    {
        ui->line_path->setText(path);
        load_rom();
    }
}

void MainWindow::browse_output()
{
    QString path = QFileDialog::getExistingDirectory(this, "Choose output folder", ui->line_output->text());
    if (path != "")
    {
        ui->line_output->setText(path);
        QSettings().setValue("output_path", path);
    }
}


void MainWindow::open_pokemon()
{
    if (!rom) return;
    PokemonScanner *pkmnscanner = new PokemonScanner(rom, analysis, output_dir());
    pkmnscanner->setAttribute(Qt::WA_DeleteOnClose);
    pkmnscanner->show();
}


void MainWindow::open_trainers()
{
    if (!rom) return;
    TrainerScanner *trainerscanner = new TrainerScanner(rom, analysis, output_dir());
    trainerscanner->setAttribute(Qt::WA_DeleteOnClose);
    trainerscanner->show();
}

void MainWindow::open_audio()
{
    if (!rom) return;
    AudioScanner *scanner = new AudioScanner(rom, analysis, output_dir());
    scanner->setAttribute(Qt::WA_DeleteOnClose);
    scanner->show();
}

void MainWindow::export_all()
{
    if (!rom) return;
    ProjectExporter exporter(rom.data(), analysis, output_dir());
    ProjectExporter::Options options;
    options.layered_tilesets = ui->check_layered->isChecked();
    options.scale_sprites = ui->check_scale->isChecked();
    options.replace_pbs = ui->check_replace_pbs->isChecked();
    options.map_previews = ui->check_map_preview->isChecked();

    setEnabled(false);
    ui->progress->setVisible(true);
    auto report = [this](const QString &message, int done, int total) {
        ui->progress->setMaximum(qMax(1, total));
        ui->progress->setValue(done);
        ui->progress->setFormat(message + "  %p%");
        statusBar()->showMessage(message);
        QApplication::processEvents();
    };
    exporter.export_maps(options, report);
    exporter.export_pokemon(options, report);
    exporter.export_trainers(options, report);
    exporter.export_audio(options, report);
    QString data_report = exporter.export_data(options, report);
    ui->progress->setVisible(false);
    setEnabled(true);
    statusBar()->showMessage("Export finished: " + output_dir(), 10000);
    QMessageBox::information(this, "YaRHT2", "Export finished: " + output_dir() + "\n\n" + data_report);
}
