#include "audioscanner.h"
#include "ui_audioscanner.h"

#include "ROM/gbarom.h"
#include "ROM/soundexporter.h"
#include "ROM/projectexporter.h"

#include <QApplication>
#include <QMessageBox>
#include <QFile>
#ifdef HAVE_MULTIMEDIA
#include <QSoundEffect>
#include <QUrl>
#endif

using namespace GuiHelpers;

AudioScanner::AudioScanner(QSharedPointer<GBARom> rom, const RomAnalysis &analysis, QString path, QWidget *parent) :
    QWidget(parent)
{
    ui = new Ui::AudioScanner;
    ui->setupUi(this);
    this->rom = rom;
    this->analysis = analysis;
    this->output_dir = path;
    this->sound = new SoundExporter(rom.data());

    row_songs = {ui->spin_songs, ui->status_songs};
    row_cries = {ui->spin_cries, ui->status_cries};
    row_songs.spin->setValue(qMax(0, analysis.song_table));
    row_cries.spin->setValue(qMax(0, analysis.cry_table));
    ui->tree_songs->setHeaderLabels({"Song", "File", "Player", "Tracks", "Voicegroup"});
    ui->splitter->setStretchFactor(1, 1);
#ifndef HAVE_MULTIMEDIA
    ui->button_play_cry->setEnabled(false);
    ui->button_play_cry->setToolTip("Qt Multimedia is not available");
#else
    effect = new QSoundEffect(this);
#endif

    species = RomAnalysis::species_internal_names(rom.data(), analysis.species_names, analysis.species_count);

    connect(row_songs.spin, QOverload<int>::of(&QSpinBox::valueChanged), this, &AudioScanner::reload_songs);
    connect(row_cries.spin, QOverload<int>::of(&QSpinBox::valueChanged), this, &AudioScanner::reload_cries);
    connect(ui->tree_songs, &QTreeWidget::currentItemChanged, this, &AudioScanner::update_song_info);
    connect(ui->list_cries, &QListWidget::currentRowChanged, this, &AudioScanner::update_cry_info);
    connect(ui->list_cries, &QListWidget::itemDoubleClicked, this, &AudioScanner::play_cry);
    connect(ui->button_play_cry, &QPushButton::clicked, this, &AudioScanner::play_cry);
    connect(ui->button_export, &QPushButton::clicked, this, &AudioScanner::export_audio);

    reload_songs();
    reload_cries();
}

AudioScanner::~AudioScanner()
{
    delete sound;
    delete ui;
}

void AudioScanner::reload_songs()
{
    int table = row_songs.spin->value();
    int count = sound->count_songs(table);
    set_status(row_songs.status, count > 0, QString("%1 songs").arg(count));
    ui->tree_songs->clear();
    for (int i = 0; i < count; i++)
    {
        SoundExporter::SongInfo info = sound->song_info(table, i);
        QTreeWidgetItem *item = new QTreeWidgetItem(ui->tree_songs, {
            QString::number(i), info.tracks > 0 ? SoundExporter::song_name(i, info.player) + ".mid" : QString("(empty)"),
            info.player == 0 ? QString("BGM") : QString("SE %1").arg(info.player),
            QString::number(info.tracks), hex(info.voicegroup)});
        item->setData(0, Qt::UserRole, i);
    }
}

void AudioScanner::update_song_info()
{
    QTreeWidgetItem *item = ui->tree_songs->currentItem();
    if (!item) return;
    int index = item->data(0, Qt::UserRole).toInt();
    SoundExporter::SongInfo info = sound->song_info(row_songs.spin->value(), index);
    QStringList lines;
    lines << QString("Song %1, header %2").arg(index).arg(hex(info.header));
    lines << QString("Music player %1 (%2)").arg(info.player).arg(info.player == 0 ? "BGM" : "sound effect");
    lines << QString("Tracks: %1, voicegroup %2").arg(info.tracks).arg(hex(info.voicegroup));
    for (int t = 0; t < info.tracks; t++)
        lines << QString("  track %1 at %2").arg(t).arg(hex(rom->read_offset(info.header + 8 + 4*t)));
    QByteArray midi = sound->song_to_midi(row_songs.spin->value(), index);
    lines << "" << QString("MIDI size: %1 bytes").arg(midi.size());
    ui->text_song->setPlainText(lines.join("\n"));
}

void AudioScanner::reload_cries()
{
    int table = row_cries.spin->value();
    int count = sound->count_cries(table);
    set_status(row_cries.status, count > 0, QString("%1 cries").arg(count));
    int direct = 1;
    while (direct < species.count() && !species.at(direct).isEmpty()) direct++;
    hoenn_table = direct < species.count() ? sound->find_hoenn_cry_id_table(count, species.count(), direct - 1) : -1;
    ui->list_cries->clear();
    for (int s = 1; s < species.count(); s++)
    {
        if (species.at(s).isEmpty()) continue;
        QListWidgetItem *item = new QListWidgetItem(QString("#%1  %2").arg(s, 3, 10, QChar('0')).arg(species.at(s)));
        item->setData(Qt::UserRole, s);
        ui->list_cries->addItem(item);
    }
}

void AudioScanner::update_cry_info()
{
    QListWidgetItem *item = ui->list_cries->currentItem();
    if (!item) return;
    int s = item->data(Qt::UserRole).toInt();
    int id = sound->cry_id(s, hoenn_table, species.count());
    int wav = rom->read_offset(row_cries.spin->value() + 12*id + 4);
    SoundExporter::Sample sample = sound->wave_data(wav);
    ui->label_cry_info->setText(sample.valid() ? QString("cry %1, %2 Hz, %3 s").arg(id).arg(sample.rate)
                                                 .arg(sample.data.count() / double(sample.rate), 0, 'f', 2)
                                               : QString("cry %1: no sample").arg(id));
}

void AudioScanner::play_cry()
{
#ifdef HAVE_MULTIMEDIA
    QListWidgetItem *item = ui->list_cries->currentItem();
    if (!item || !temp_dir.isValid()) return;
    int s = item->data(Qt::UserRole).toInt();
    int id = sound->cry_id(s, hoenn_table, species.count());
    SoundExporter::Sample sample = sound->wave_data(rom->read_offset(row_cries.spin->value() + 12*id + 4));
    if (!sample.valid()) return;
    QString file = temp_dir.filePath(QString("cry_%1.wav").arg(s));
    QFile f(file);
    if (f.open(QIODevice::WriteOnly))
    {
        f.write(SoundExporter::to_wav(sample));
        f.close();
    }
    effect->stop();
    effect->setSource(QUrl::fromLocalFile(file));
    effect->play();
#endif
}

void AudioScanner::export_audio()
{
    RomAnalysis a = analysis;
    a.song_table = row_songs.spin->value();
    a.cry_table = row_cries.spin->value();
    ProjectExporter::Options options;
    options.songs = ui->check_songs->isChecked();
    options.cries = ui->check_cries->isChecked();

    setEnabled(false);
    ui->progress->setVisible(true);
    ProjectExporter exporter(rom.data(), a, output_dir);
    exporter.export_audio(options, [this](const QString &message, int done, int total) {
        ui->progress->setMaximum(qMax(1, total));
        ui->progress->setValue(done);
        ui->progress->setFormat(message + "  %p%");
        QApplication::processEvents();
    });
    ui->progress->setVisible(false);
    setEnabled(true);
    QMessageBox::information(this, "YaRHT2", "Audio exported to\n" + output_dir + "Audio\n\nSoundFont: " + output_dir + "soundfont_gba.sf2");
}
