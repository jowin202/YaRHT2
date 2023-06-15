#ifndef POKEMONSCANNER_H
#define POKEMONSCANNER_H

#include <QWidget>
#include <QJsonArray>
#include <QDir>

class GBARom;
class PokemonExporter;

namespace Ui {
class PokemonScanner;
}

class PokemonScanner : public QWidget
{
    Q_OBJECT

public:
    explicit PokemonScanner(GBARom *rom, QString path, QWidget *parent = nullptr);
    ~PokemonScanner();

private slots:
    void on_spin_pkmn_names_offset_valueChanged(int arg1);
    void on_button_next_clicked();

    void update_pokemon_sprite_preview();

private:
    Ui::PokemonScanner *ui;
    GBARom *rom;
    QString output_dir;
    QJsonArray pokemon_names;

    PokemonExporter *pkmn_exporter = 0;
};

#endif // POKEMONSCANNER_H
