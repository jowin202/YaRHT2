#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "GUI/mapscanner.h"
#include "ROM/gbarom.h"

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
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


void MainWindow::on_button_rom_clicked()
{
    this->rom = new GBARom(this->ui->line_path->text());
    MapScanner *mapscanner = new MapScanner(this->rom, this->ui->line_path->text(), this->ui->line_output->text());
    mapscanner->show();
}

