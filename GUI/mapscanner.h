#ifndef MAPSCANNER_H
#define MAPSCANNER_H

#include <QJsonDocument>
#include <QWidget>
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QSharedPointer>
#include <QTreeWidget>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QLabel>
#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QProgressBar>
#include <QSpinBox>
#include <QTimer>

#include "ROM/romanalysis.h"
#include "GUI/guihelpers.h"

class GBARom;
class MapExporter;

namespace Ui {
class MapScanner;
}

class MapScanner : public QWidget
{
    Q_OBJECT

public:
    explicit MapScanner(QSharedPointer<GBARom> rom, const RomAnalysis &analysis, QString out_dir);
    ~MapScanner();

private slots:
    void reload_maps();
    void reload_names();
    void update_map_preview();
    void update_event_script();
    void update_person_preview();
    void export_maps();

private:
    QJsonObject current_map() const;
    QString map_name(const QJsonObject &map) const;

    QSharedPointer<GBARom> rom;
    RomAnalysis analysis;
    QString output_dir;

    MapExporter *exporter = nullptr;
    QJsonArray map_data;
    QJsonArray map_names;
    int names_offset = 0;

    Ui::MapScanner *ui;
    GuiHelpers::OffsetRow row_groups, row_names, row_pics, row_palettes, row_encounters;
    QTimer reload_timer;
};

#endif // MAPSCANNER_H
