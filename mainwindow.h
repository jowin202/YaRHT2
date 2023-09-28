#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QMimeData>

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
    void on_button_maps_clicked();

    void on_button_browse_clicked();

    void on_button_pokemon_clicked();

    void on_button_trainers_clicked();

private:
    Ui::MainWindow *ui;
    GBARom *rom;
};
#endif // MAINWINDOW_H
