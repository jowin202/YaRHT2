#ifndef TRAINERSCANNER_H
#define TRAINERSCANNER_H

#include <QWidget>
#include <QDir>

class GBARom;

namespace Ui {
class TrainerScanner;
}

class TrainerScanner : public QWidget
{
    Q_OBJECT

public:
    explicit TrainerScanner(GBARom *rom, QString path, QWidget *parent = nullptr);
    ~TrainerScanner();

private slots:
    void on_button_next_clicked();

private:
    Ui::TrainerScanner *ui;
    GBARom *rom;
    QString output_dir;
};

#endif // TRAINERSCANNER_H
