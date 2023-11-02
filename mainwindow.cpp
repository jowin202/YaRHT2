#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "GUI/trainerscanner.h"
#include "GUI/pokemonscanner.h"
#include "GUI/mapscanner.h"
#include "ROM/gbarom.h"

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    this->rom = 0;
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::dropEvent(QDropEvent *event)
{
    if (event->mimeData()->hasUrls() && event->mimeData()->urls().count() > 0){
        this->ui->line_path->setText(event->mimeData()->urls().at(0).toLocalFile());
    }
    event->acceptProposedAction();
}


void MainWindow::on_button_maps_clicked()
{
    this->rom = new GBARom(this->ui->line_path->text());
    MapScanner *mapscanner = new MapScanner(this->rom, this->ui->line_output->text());
    mapscanner->show();
}


void MainWindow::on_button_browse_clicked()
{
    QString path = QFileDialog::getOpenFileName(this, "Choose ROM", this->ui->line_path->text());
    if (path != "")
        this->ui->line_path->setText(path);
}


void MainWindow::on_button_pokemon_clicked()
{
    this->rom = new GBARom(this->ui->line_path->text());
    PokemonScanner *pkmnscanner = new PokemonScanner(this->rom, this->ui->line_output->text());
    pkmnscanner->show();
}


void MainWindow::on_button_trainers_clicked()
{
    this->rom = new GBARom(this->ui->line_path->text());
    TrainerScanner *trainerscanner = new TrainerScanner(this->rom, this->ui->line_output->text());
    trainerscanner->show();
}

