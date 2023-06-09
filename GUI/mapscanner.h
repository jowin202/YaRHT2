#ifndef MAPSCANNER_H
#define MAPSCANNER_H

#include <QJsonDocument>
#include <QWidget>
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>

class GBARom;

namespace Ui {
class MapScanner;
}

class MapScanner : public QWidget
{
    Q_OBJECT

public:
    explicit MapScanner(GBARom *rom, QString path, QString out_dir);
    ~MapScanner();

private slots:
    void create_project_files();

    void on_button_next_clicked();
    void on_spin_map_names_offset_valueChanged(int arg1);
    void on_spin_map_bank_header_offset_valueChanged(int arg1);

private:
    Ui::MapScanner *ui;
    GBARom *rom;
    QString path;
    QString output_dir;

    QJsonObject tileset_pos_information;
    QJsonArray map_data;
    QJsonArray map_names;
};

#endif // MAPSCANNER_H
