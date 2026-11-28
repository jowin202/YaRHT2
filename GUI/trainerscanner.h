#ifndef TRAINERSCANNER_H
#define TRAINERSCANNER_H

#include <QWidget>
#include <QDir>
#include <QSharedPointer>
#include <QListWidget>
#include <QLabel>
#include <QCheckBox>
#include <QPushButton>
#include <QPlainTextEdit>

#include "ROM/romanalysis.h"
#include "GUI/guihelpers.h"

class GBARom;

namespace Ui {
class TrainerScanner;
}

class TrainerScanner : public QWidget
{
    Q_OBJECT

public:
    explicit TrainerScanner(QSharedPointer<GBARom> rom, const RomAnalysis &analysis, QString path, QWidget *parent = nullptr);
    ~TrainerScanner();

private slots:
    void export_trainers();
    void reload();
    void update_preview();

private:
    QSharedPointer<GBARom> rom;
    RomAnalysis analysis;
    QString output_dir;

    Ui::TrainerScanner *ui;
    GuiHelpers::OffsetRow row_pics, row_palettes, row_classes;
};

#endif // TRAINERSCANNER_H
