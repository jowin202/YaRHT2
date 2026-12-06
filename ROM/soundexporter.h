#ifndef SOUNDEXPORTER_H
#define SOUNDEXPORTER_H

#include <QString>
#include <QStringList>
#include <QVector>
#include <QMap>
#include <QByteArray>
#include <functional>

class GBARom;

/*
 * Exports the audio of the MP2K / m4a sound engine ("Sappy") used by all
 * generation III games (pokefirered include/gba/m4a_internal.h):
 *
 *   - songs (struct Song gSongTable[]) as standard MIDI files
 *   - the voicegroups (struct ToneData[128]) as one SoundFont (.sf2), every
 *     voicegroup is a bank, so the MIDI files sound like the game
 *   - the Pokemon cries (gCryTable) as WAV files
 *
 * All tables are found by their structure, no ROM addresses are hardcoded.
 */
class SoundExporter
{
public:
    explicit SoundExporter(GBARom *rom);

    // ---- tables ----
    int find_song_table();
    int count_songs(int offset);
    bool validate_song_header(int offset);
    int find_cry_table();
    int count_cries(int offset);
    // u16 table that maps the Hoenn species to their cry ids (SpeciesToCryId)
    int find_hoenn_cry_id_table(int cry_count, int species_count, int direct_species);
    int cry_id(int species, int hoenn_table, int species_count);

    // ---- songs ----
    struct SongInfo
    {
        int header = -1;
        int player = 0;     //music player (0 = BGM, others = SE)
        int tracks = 0;
        int voicegroup = -1;
    };
    SongInfo song_info(int song_table, int index);
    // MIDI file of a song; map_voice maps a tone (ToneData offset) to the
    // SoundFont slot (bank * 128 + program), -1 = keep the voice number
    QByteArray song_to_midi(int song_table, int index, std::function<int(int)> map_voice = nullptr);
    // identical tones share one SoundFont slot
    QByteArray tone_key(int tone);

    // ---- samples ----
    struct Sample
    {
        QVector<qint16> data;
        int rate = 13379;
        bool loop = false;
        int loop_start = 0;
        int root_key = 60;
        bool valid() const { return !data.isEmpty(); }
    };
    // struct WaveData (8 bit PCM or delta compressed)
    Sample wave_data(int offset);
    static QByteArray to_wav(const Sample &sample);

    // ---- soundfont ----
    // slot_tones: slot (bank * 128 + program) -> ToneData offset
    QByteArray build_soundfont(const QMap<int,int> &slot_tones, const QString &name);

    // ---- complete export ----
    // writes Audio/BGM/*.mid, Audio/SE/*.mid, Audio/SE/Cries/*.wav and the soundfont,
    // returns song index -> file name (without extension) of the BGMs
    QMap<int,QString> export_audio(const QString &output_dir, const QStringList &species_names,
                                   bool songs, bool cries,
                                   std::function<void(const QString&,int,int)> progress = nullptr,
                                   int song_table = -1, int cry_table = -1);

    static QString song_name(int index, int player);
    // song index -> BGM file name (music player 0) without exporting
    QMap<int,QString> bgm_names(int song_table);
    // song id -> (folder in Audio/, file name) of all exported songs
    QMap<int,QPair<QString,QString>> song_files(int song_table);

private:
    bool is_ram_pointer(int pos);
    GBARom *rom;
    int hoenn_cry_table_length = 0;
};

#endif // SOUNDEXPORTER_H
