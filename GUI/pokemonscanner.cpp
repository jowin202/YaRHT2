#include "pokemonscanner.h"
#include "ui_pokemonscanner.h"

#include "ROM/offsetfinder.h"
#include "ROM/pokemonexporter.h"

PokemonScanner::PokemonScanner(GBARom *rom, QString path, QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PokemonScanner)
{
    ui->setupUi(this);
    this->rom = rom;
    this->output_dir = path;
    this->ui->stackedWidget->setCurrentIndex(0);
    this->ui->spin_pkmn_names_offset->setValue(OffsetFinder().find_pokemon_name_offset(rom));

    this->pkmn_exporter = new PokemonExporter(rom, path);
    this->on_spin_pkmn_names_offset_valueChanged(0); // do this after creating pkmn exporter

    this->ui->spin_pkmn_front_offset->setValue(OffsetFinder().find_front_sprite_offset(rom));
    this->ui->spin_pkmn_back_offset->setValue(OffsetFinder().find_back_sprite_offset(rom));
    this->ui->spin_pkmn_palette_offset->setValue(OffsetFinder().find_pokemon_palette_offset(rom));
    this->ui->spin_pkmn_shiny_palette_offset->setValue(OffsetFinder().find_pokemon_shiny_palette_offset(rom));
}

PokemonScanner::~PokemonScanner()
{
    delete ui;
}

void PokemonScanner::on_spin_pkmn_names_offset_valueChanged(int arg1)
{
    Q_UNUSED(arg1);
    if (this->pkmn_exporter == 0) return; //signal called before pkmn exporter is created

    this->ui->plaintext_pkmn_names->setPlainText("");
    pokemon_names = this->pkmn_exporter->find_pokemon_names(this->ui->spin_pkmn_names_offset->value());
    for (int i = 0; i < pokemon_names.count(); i++)
        this->ui->plaintext_pkmn_names->appendPlainText(pokemon_names.at(i).toString());
}


void PokemonScanner::on_button_next_clicked()
{
    if (this->ui->stackedWidget->currentIndex() == 0)
    {
        this->ui->stackedWidget->setCurrentIndex(1);
    }
    else if (this->ui->stackedWidget->currentIndex() == 1)
    {
        QDir dir;
        dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator() + "Back");
        dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator() + "Back shiny");
        dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator() + "Front");
        dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator() + "Front shiny");
        dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator() + "Eggs");
        dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator() + "Icons");
        dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator() + "Icons shiny");
        dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator() + "Footprints");
        dir.mkpath(output_dir + "Graphics" + QDir::separator() + "Pokemon" + QDir::separator() + "Shadow");

        this->pkmn_exporter->export_basic_pokemon_sprites(this->ui->spin_pkmn_front_offset->value(),
                                                          this->ui->spin_pkmn_back_offset->value(),
                                                          this->ui->spin_pkmn_palette_offset->value(),
                                                          this->ui->spin_pkmn_shiny_palette_offset->value());
    }
}

void PokemonScanner::update_pokemon_sprite_preview()
{

}

