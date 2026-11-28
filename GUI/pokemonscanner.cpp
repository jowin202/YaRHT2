#include "pokemonscanner.h"
#include "ui_pokemonscanner.h"

#include "ROM/gbarom.h"
#include "ROM/offsetfinder.h"
#include "ROM/pokemonexporter.h"
#include "ROM/projectexporter.h"

#include <QVBoxLayout>
#include <QGridLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QSplitter>
#include <QApplication>
#include <QMessageBox>
#include <QSettings>

using namespace GuiHelpers;

PokemonScanner::PokemonScanner(QSharedPointer<GBARom> rom, const RomAnalysis &analysis, QString path, QWidget *parent) :
    QWidget(parent)
{
    ui = new Ui::PokemonScanner;
    ui->setupUi(this);
    this->rom = rom;
    this->analysis = analysis;
    this->output_dir = path;

    row_names = {ui->spin_names, ui->status_names};
    row_front = {ui->spin_front, ui->status_front};
    row_back = {ui->spin_back, ui->status_back};
    row_palette = {ui->spin_palette, ui->status_palette};
    row_shiny = {ui->spin_shiny, ui->status_shiny};
    row_icons = {ui->spin_icons, ui->status_icons};
    row_icon_index = {ui->spin_icon_index, ui->status_icon_index};
    row_icon_palettes = {ui->spin_icon_palettes, ui->status_icon_palettes};
    row_names.spin->setValue(qMax(0, analysis.species_names));
    row_front.spin->setValue(qMax(0, analysis.front_pics));
    row_back.spin->setValue(qMax(0, analysis.back_pics));
    row_palette.spin->setValue(qMax(0, analysis.palettes));
    row_shiny.spin->setValue(qMax(0, analysis.shiny_palettes));
    row_icons.spin->setValue(qMax(0, analysis.icons));
    row_icon_index.spin->setValue(qMax(0, analysis.icon_palette_indices));
    row_icon_palettes.spin->setValue(qMax(0, analysis.icon_palettes));
    ui->spin_count->setValue(qMax(1, analysis.species_count));
    ui->splitter->setStretchFactor(1, 2);

    this->pkmn_exporter = new PokemonExporter(rom.data(), path);

    for (HexSpin *s : {row_front.spin, row_back.spin, row_palette.spin, row_shiny.spin, row_icons.spin, row_icon_index.spin, row_icon_palettes.spin})
        connect(s, QOverload<int>::of(&QSpinBox::valueChanged), this, &PokemonScanner::update_pokemon_sprite_preview);
    connect(row_names.spin, QOverload<int>::of(&QSpinBox::valueChanged), this, &PokemonScanner::reload_names);
    connect(ui->spin_count, QOverload<int>::of(&QSpinBox::valueChanged), this, &PokemonScanner::reload_names);
    connect(ui->list_species, &QListWidget::currentRowChanged, this, &PokemonScanner::update_pokemon_sprite_preview);
    connect(ui->check_names, &QCheckBox::toggled, this, &PokemonScanner::update_pokemon_sprite_preview);
    connect(ui->button_export, &QPushButton::clicked, this, &PokemonScanner::export_pokemon);

    this->reload_names(0);
}

PokemonScanner::~PokemonScanner()
{
    delete ui;
    delete pkmn_exporter;
}

void PokemonScanner::reload_names(int arg1)
{
    Q_UNUSED(arg1);
    if (this->pkmn_exporter == 0) return;

    int row = qMax(1, ui->list_species->currentRow());
    pokemon_names = this->pkmn_exporter->find_pokemon_names(row_names.spin->value(), ui->spin_count->value());
    ui->list_species->blockSignals(true);
    ui->list_species->clear();
    for (int i = 0; i < pokemon_names.count(); i++)
        ui->list_species->addItem(QString("#%1  %2").arg(i, 3, 10, QChar('0')).arg(pokemon_names.at(i).toString()));
    ui->list_species->blockSignals(false);
    set_status(row_names.status, pokemon_names.count() > 1, QString("%1 species").arg(pokemon_names.count()));
    ui->list_species->setCurrentRow(qMin(row, ui->list_species->count()-1));
    update_pokemon_sprite_preview();
}

void PokemonScanner::update_pokemon_sprite_preview()
{
    if (!pkmn_exporter) return;
    int i = ui->list_species->currentRow();
    OffsetFinder f;
    int species = ui->spin_count->value();
    auto check = [&](GuiHelpers::OffsetRow &row, int count, const QString &what) {
        set_status(row.status, count >= species, QString("%1 / %2 %3").arg(qMin(count, species)).arg(species).arg(what));
    };
    check(row_front, f.count_compressed_sheets(rom.data(), row_front.spin->value(), 0), "sprites");
    check(row_back, f.count_compressed_sheets(rom.data(), row_back.spin->value(), 0), "sprites");
    check(row_palette, f.count_compressed_palettes(rom.data(), row_palette.spin->value()), "palettes");
    check(row_shiny, f.count_compressed_palettes(rom.data(), row_shiny.spin->value()), "palettes");
    if (i < 0) return;

    pkmn_exporter->scale_sprites = false;
    pkmn_exporter->essentials_names_enabled = ui->check_names->isChecked();
    ui->label_file->setText(pkmn_exporter->file_name(i).isEmpty() ? QString("(not exported)") : pkmn_exporter->file_name(i) + ".png");
    ui->label_front->setPixmap(checkerboard(pkmn_exporter->sprite(row_front.spin->value(), row_palette.spin->value(), i), 2));
    ui->label_back->setPixmap(checkerboard(pkmn_exporter->sprite(row_back.spin->value(), row_palette.spin->value(), i), 2));
    ui->label_front_shiny->setPixmap(checkerboard(pkmn_exporter->sprite(row_front.spin->value(), row_shiny.spin->value(), i), 2));
    ui->label_back_shiny->setPixmap(checkerboard(pkmn_exporter->sprite(row_back.spin->value(), row_shiny.spin->value(), i), 2));
    QImage icon = pkmn_exporter->icon(row_icons.spin->value(), row_icon_index.spin->value(), row_icon_palettes.spin->value(), i);
    ui->label_icon->setPixmap(checkerboard(icon, 2));
    set_status(row_icons.status, !icon.isNull(), icon.isNull() ? "not found" : "ok");
}

void PokemonScanner::export_pokemon()
{
    RomAnalysis a = analysis;
    a.species_names = row_names.spin->value();
    a.species_count = ui->spin_count->value();
    a.front_pics = row_front.spin->value();
    a.back_pics = row_back.spin->value();
    a.palettes = row_palette.spin->value();
    a.shiny_palettes = row_shiny.spin->value();
    a.icons = row_icons.spin->value();
    a.icon_palette_indices = row_icon_index.spin->value();
    a.icon_palettes = row_icon_palettes.spin->value();

    ProjectExporter::Options options;
    options.essentials_names = ui->check_names->isChecked();
    options.scale_sprites = ui->check_scale->isChecked();
    options.icons = ui->check_icons->isChecked();
    options.pbs_pokemon = ui->check_pbs_pokemon->isChecked();
    options.pbs_trainers = false;
    options.replace_pbs = QSettings().value("replace_pbs", false).toBool();

    setEnabled(false);
    ui->progress->setVisible(true);
    ProjectExporter exporter(rom.data(), a, output_dir);
    exporter.export_pokemon(options, [this](const QString &message, int done, int total) {
        ui->progress->setMaximum(qMax(1, total));
        ui->progress->setValue(done);
        ui->progress->setFormat(message + "  %p%");
        QApplication::processEvents();
    });
    QString report = exporter.export_data(options);
    ui->progress->setVisible(false);
    setEnabled(true);
    QMessageBox::information(this, "YaRHT2", "Pokémon graphics exported to\n" + output_dir + "Graphics/Pokemon\n\n" + report);
}
