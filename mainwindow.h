#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QMimeData>
#include <QSharedPointer>

#include "ROM/romanalysis.h"

class GBARom;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

    void dragEnterEvent(QDragEnterEvent *event) { event->acceptProposedAction(); }
    void dropEvent(QDropEvent *event);

private slots:
    void open_maps();
    void browse_rom();
    void browse_output();
    void open_pokemon();
    void open_trainers();
    void open_audio();
    void export_all();
    void load_rom();

private:
    QString output_dir() const;
    void update_info();

    Ui::MainWindow *ui;
    QSharedPointer<GBARom> rom;
    RomAnalysis analysis;
};
#endif // MAINWINDOW_H
