#ifndef POKEMONSCANNER_H
#define POKEMONSCANNER_H

#include <QWidget>
#include <QJsonArray>
#include <QDir>
#include <QSharedPointer>
#include <QListWidget>
#include <QLabel>
#include <QCheckBox>
#include <QPushButton>
#include <QProgressBar>
#include <QSpinBox>

#include "ROM/romanalysis.h"
#include "GUI/guihelpers.h"

class GBARom;
class PokemonExporter;

namespace Ui {
class PokemonScanner;
}

class PokemonScanner : public QWidget
{
    Q_OBJECT

public:
    explicit PokemonScanner(QSharedPointer<GBARom> rom, const RomAnalysis &analysis, QString path, QWidget *parent = nullptr);
    ~PokemonScanner();

private slots:
    void reload_names(int arg1);
    void export_pokemon();

    void update_pokemon_sprite_preview();

private:
    QSharedPointer<GBARom> rom;
    RomAnalysis analysis;
    QString output_dir;
    QJsonArray pokemon_names;

    PokemonExporter *pkmn_exporter = 0;

    Ui::PokemonScanner *ui;
    GuiHelpers::OffsetRow row_names, row_front, row_back, row_palette, row_shiny, row_icons, row_icon_index, row_icon_palettes;
};

#endif // POKEMONSCANNER_H
