#ifndef AUDIOSCANNER_H
#define AUDIOSCANNER_H

#include <QWidget>
#include <QSharedPointer>
#include <QStringList>
#include <QTemporaryDir>

#include "ROM/romanalysis.h"
#include "GUI/guihelpers.h"

class GBARom;
class SoundExporter;
#ifdef HAVE_MULTIMEDIA
class QSoundEffect;
#endif

namespace Ui {
class AudioScanner;
}

class AudioScanner : public QWidget
{
    Q_OBJECT

public:
    explicit AudioScanner(QSharedPointer<GBARom> rom, const RomAnalysis &analysis, QString path, QWidget *parent = nullptr);
    ~AudioScanner();

private slots:
    void reload_songs();
    void reload_cries();
    void update_song_info();
    void update_cry_info();
    void play_cry();
    void export_audio();

private:
    Ui::AudioScanner *ui;
    QSharedPointer<GBARom> rom;
    RomAnalysis analysis;
    QString output_dir;
    SoundExporter *sound = nullptr;
    QStringList species;
    int hoenn_table = -1;
    QTemporaryDir temp_dir;
#ifdef HAVE_MULTIMEDIA
    QSoundEffect *effect = nullptr;
#endif

    GuiHelpers::OffsetRow row_songs, row_cries;
};

#endif // AUDIOSCANNER_H
