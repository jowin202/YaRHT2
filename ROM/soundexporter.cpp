#include "soundexporter.h"
#include "ROM/gbarom.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QtEndian>
#include <QtMath>
#include <algorithm>

namespace {

// gClockTable (src/m4a_tables.c): lengths of the wait and note commands
const int clock_table[49] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24,
    28, 30, 32, 36, 40, 42, 44, 48, 52, 54, 56, 60, 64, 66, 68, 72, 76, 78, 80, 84, 88, 90, 92, 96
};

// tools/aif2pcm: deltas of the compressed samples
const int delta_table[16] = { 0, 1, 4, 9, 16, 25, 36, 49, -64, -49, -36, -25, -16, -9, -4, -1 };

const int MIDI_DIVISION = 24; //MP2K: 24 clocks per quarter note

void put16(QByteArray &b, int v) { b.append(char(v & 0xFF)); b.append(char((v >> 8) & 0xFF)); }
void put32(QByteArray &b, quint32 v) { for (int i = 0; i < 4; i++) b.append(char((v >> (8*i)) & 0xFF)); }
void put32be(QByteArray &b, quint32 v) { for (int i = 3; i >= 0; i--) b.append(char((v >> (8*i)) & 0xFF)); }
void put16be(QByteArray &b, int v) { b.append(char((v >> 8) & 0xFF)); b.append(char(v & 0xFF)); }
void put_name(QByteArray &b, const QString &name, int len)
{
    QByteArray n = name.toLatin1().left(len-1);
    b.append(n);
    b.append(QByteArray(len - n.length(), '\0'));
}
QByteArray chunk(const char *id, const QByteArray &data)
{
    QByteArray b(id, 4);
    put32(b, data.length());
    b.append(data);
    if (data.length() & 1) b.append('\0');
    return b;
}
QByteArray list_chunk(const char *type, const QByteArray &data)
{
    QByteArray inner(type, 4);
    inner.append(data);
    return chunk("LIST", inner);
}
void put_vlq(QByteArray &b, quint32 v)
{
    QByteArray tmp;
    tmp.prepend(char(v & 0x7F));
    v >>= 7;
    while (v)
    {
        tmp.prepend(char((v & 0x7F) | 0x80));
        v >>= 7;
    }
    b.append(tmp);
}

struct MidiEvent
{
    qint64 tick;
    int order; //0 note off, 1 control, 2 note on
    int seq;
    QByteArray data;
};

QByteArray midi_track(QList<MidiEvent> events, qint64 end_tick)
{
    std::stable_sort(events.begin(), events.end(), [](const MidiEvent &a, const MidiEvent &b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        if (a.order != b.order) return a.order < b.order;
        return a.seq < b.seq;
    });
    QByteArray data;
    qint64 last = 0;
    for (const MidiEvent &e : events)
    {
        put_vlq(data, quint32(e.tick - last));
        data.append(e.data);
        last = e.tick;
    }
    put_vlq(data, quint32(qMax<qint64>(0, end_tick - last)));
    data.append(char(0xFF)); data.append(char(0x2F)); data.append(char(0x00));
    QByteArray track("MTrk");
    put32be(track, data.length());
    track.append(data);
    return track;
}

// SoundFont 2 timecents for a time in seconds
int timecents(double seconds)
{
    if (seconds <= 0.001) return -12000;
    return qBound(-12000, int(qRound(1200.0 * std::log2(seconds))), 8000);
}

}

SoundExporter::SoundExporter(GBARom *rom)
{
    this->rom = rom;
}

QMap<int,QString> SoundExporter::bgm_names(int song_table)
{
    QMap<int,QString> names;
    int count = count_songs(song_table);
    for (int i = 0; i < count; i++)
    {
        SongInfo info = song_info(song_table, i);
        if (info.tracks > 0 && info.player == 0)
            names.insert(i, song_name(i, 0));
    }
    return names;
}

QMap<int,QPair<QString,QString>> SoundExporter::song_files(int song_table)
{
    QMap<int,QPair<QString,QString>> files;
    int count = count_songs(song_table);
    for (int i = 0; i < count; i++)
    {
        SongInfo info = song_info(song_table, i);
        if (info.tracks > 0)
            files.insert(i, qMakePair(QString(info.player == 0 ? "BGM" : "SE"), song_name(i, info.player)));
    }
    return files;
}

QString SoundExporter::song_name(int index, int player)
{
    return QString(player == 0 ? "song_%1" : "se_%1").arg(index, 3, 10, QChar('0'));
}

bool SoundExporter::is_ram_pointer(int pos)
{
    quint32 v = (quint32)rom->read32bit(pos);
    return (v & 0xFF000000u) == 0x03000000u || (v & 0xFF000000u) == 0x02000000u;
}

// =====================================================================
// tables
// =====================================================================

bool SoundExporter::validate_song_header(int offset)
{
    // struct SongHeader { u8 trackCount, blockCount, priority, reverb; ToneData *tone; u8 *part[]; }
    if (offset < 0 || offset + 8 > rom->size()) return false;
    int tracks = rom->read8bit(offset);
    if (tracks > 16) return false;
    if (tracks == 0) return true;
    if (rom->read_offset(offset+4) < 0) return false;
    for (int i = 0; i < tracks; i++)
    {
        int track = rom->read_offset(offset + 8 + 4*i);
        if (track < 0) return false;
        int first = rom->read8bit(track);
        if (first < 0x80) return false; //a track starts with a command
    }
    return true;
}

int SoundExporter::count_songs(int offset)
{
    // struct Song { SongHeader *header; u16 ms; u16 me; }
    int n = 0;
    if (offset < 0) return 0;
    while (n < 4096)
    {
        int e = offset + 8*n;
        if (rom->read16bit(e+4) > 31 || rom->read16bit(e+6) > 31) break;
        if (!validate_song_header(rom->read_offset(e))) break;
        n++;
    }
    return n;
}

int SoundExporter::find_song_table()
{
    // anchor: gMPlayTable (struct MusicPlayer { MusicPlayerInfo *info; MusicPlayerTrack *track;
    // u8 numTracks; u8 unk; u16 unk; }) points to RAM and is directly followed by gSongTable
    int best = -1, best_n = 0;
    for (int pos = 0; pos + 64 < rom->size(); pos += 4)
    {
        if (!is_ram_pointer(pos) || !is_ram_pointer(pos+4)) continue;
        if (pos >= 12 && is_ram_pointer(pos-12) && is_ram_pointer(pos-8)) continue; //not the start
        int players = 0;
        while (players < 32 && is_ram_pointer(pos + 12*players) && is_ram_pointer(pos + 12*players + 4)
               && rom->read8bit(pos + 12*players + 8) <= 16)
            players++;
        if (players < 2) continue;
        int table = pos + 12*players;
        int n = count_songs(table);
        if (n > best_n) { best_n = n; best = table; }
    }
    if (best_n >= 20)
        return best;

    // fallback: longest table of valid songs
    for (int pos = 0; pos + 16 < rom->size(); pos += 4)
    {
        if (rom->read_offset(pos) < 0) continue;
        if (pos >= 8 && count_songs(pos-8) > 0) continue;
        int n = count_songs(pos);
        if (n > best_n) { best_n = n; best = pos; }
        if (n > 0) pos += 8*(n-1);
    }
    return best_n >= 20 ? best : -1;
}

int SoundExporter::count_cries(int offset)
{
    // cry macro (asm/macros/music_voice.inc): .byte 0x20, 60, 0, 0; .4byte sample; .byte 0xff, 0, 0xff, 0
    // hacks replace single cries with normal DirectSound tones (type 0x00/0x08),
    // gCryTable_Reverse (type 0x30) follows directly and is not part of the table
    int n = 0;
    if (offset < 0) return 0;
    int first_type = rom->read8bit(offset);
    while (n < 4096)
    {
        int e = offset + 12*n;
        int type = rom->read8bit(e);
        if (type != first_type && type != 0x00 && type != 0x08) break;
        if (rom->read8bit(e+1) != 60) break;
        if (rom->read_offset(e+4) < 0) break;
        if (rom->read8bit(e+8) != 0xFF || rom->read8bit(e+10) != 0xFF) break;
        n++;
    }
    return n;
}

int SoundExporter::find_cry_table()
{
    int best = -1, best_n = 0;
    for (int pos = 0; pos + 12 < rom->size(); pos += 4)
    {
        if (rom->read8bit(pos) != 0x20 || rom->read8bit(pos+1) != 60) continue;
        if (pos >= 12 && rom->read8bit(pos-12) == 0x20 && count_cries(pos-12) > 0) continue; //not the start
        int n = count_cries(pos);
        if (n > best_n) { best_n = n; best = pos; }
        if (n > 0) pos += 12*(n-1);
    }
    return best_n >= 50 ? best : -1;
}

int SoundExporter::find_hoenn_cry_id_table(int cry_count, int species_count, int direct_species)
{
    // sHoennSpeciesIdToCryId: u16 table with distinct cry ids of the Hoenn
    // species (an almost contiguous range above the directly mapped cries).
    // The tail of sSpeciesToNationalPokedexNum looks similar, it is excluded:
    // that table starts with 1, 2, 3, ... (species = national dex number)
    int len = rom->size();
    QList<QPair<int,int>> dex_tables; //[start, end)
    for (int pos = 0; pos + 64 < len; pos += 2)
    {
        bool identity = true;
        for (int i = 0; i < 30 && identity; i++)
            if (rom->read16bit(pos + 2*i) != i + 1) identity = false;
        if (identity)
            dex_tables << QPair<int,int>(pos, pos + 2*species_count);
    }

    int best = -1, best_n = 0, best_score = -1;
    for (int pos = 0; pos + 200 < len; pos += 2)
    {
        int first = rom->read16bit(pos);
        if (first >= cry_count || first < 100) continue;
        int n = 0, min = 0xFFFF, max = 0;
        QSet<int> seen;
        while (pos + 2*n < len && n < species_count)
        {
            int v = rom->read16bit(pos + 2*n);
            if (v >= cry_count || v < 100 || seen.contains(v)) break;
            seen.insert(v);
            min = qMin(min, v); max = qMax(max, v);
            n++;
        }
        if (n < 50 || (max - min + 1) - n > 10)
        {
            pos += 2*qMax(0, n-1);
            continue;
        }
        bool in_dex = false;
        for (auto &d : dex_tables)
            if (pos >= d.first && pos < d.second) in_dex = true;
        if (!in_dex)
        {
            int score = (min == direct_species ? 2 : 0) + (qAbs(min - direct_species) <= 1 ? 1 : 0);
            if (score > best_score || (score == best_score && n > best_n)) { best_score = score; best_n = n; best = pos; }
        }
        pos += 2*(n-1);
    }
    hoenn_cry_table_length = best_n;
    return best;
}

int SoundExporter::cry_id(int species, int hoenn_table, int species_count)
{
    if (hoenn_table >= 0)
    {
        //the table covers the species at the end of the species list
        int hoenn_start = species_count - hoenn_cry_table_length;
        if (species >= hoenn_start && species < species_count)
            return rom->read16bit(hoenn_table + 2*(species - hoenn_start));
    }
    return species - 1;
}

// =====================================================================
// samples
// =====================================================================

SoundExporter::Sample SoundExporter::wave_data(int offset)
{
    // struct WaveData { u16 type; u16 status; u32 freq; u32 loopStart; u32 size; s8 data[]; }
    Sample s;
    if (offset < 0 || offset + 16 > rom->size()) return s;
    int type = rom->read16bit(offset);
    int status = rom->read16bit(offset+2);
    quint32 freq = (quint32)rom->read32bit(offset+4);
    int loop_start = rom->read32bit(offset+8);
    int size = rom->read32bit(offset+12);
    if (size <= 0 || size > 0x400000 || offset + 16 + (type == 1 ? size*33/64 : size) > rom->size() + 64) return s;
    if (type != 0 && type != 1) return s;
    s.rate = qBound(1000, int(freq / 1024), 96000);
    s.loop = (status & 0xC000) != 0;
    s.loop_start = qBound(0, loop_start, size-1);
    s.data.resize(size);
    const char *d = rom->rom_data.constData() + offset + 16;
    int available = rom->size() - offset - 16;
    if (type == 0)
    {
        for (int i = 0; i < size; i++)
            s.data[i] = i < available ? qint16(qint8(d[i]) * 256) : 0;
    }
    else
    {
        // delta compressed blocks of 64 samples (33 bytes)
        int i = 0, j = 0;
        while (j < size && i < available)
        {
            qint8 base = qint8(d[i++]);
            s.data[j++] = base * 256;
            if (j >= size || i >= available) break;
            base += delta_table[d[i] & 0xF];
            s.data[j++] = base * 256;
            i++;
            for (int k = 0; k < 31 && j < size && i < available; k++)
            {
                base += delta_table[(d[i] >> 4) & 0xF];
                s.data[j++] = base * 256;
                if (j >= size) break;
                base += delta_table[d[i] & 0xF];
                s.data[j++] = base * 256;
                i++;
            }
        }
        s.data.resize(j);
    }
    return s;
}

QByteArray SoundExporter::to_wav(const Sample &sample)
{
    QByteArray pcm;
    for (qint16 v : sample.data) put16(pcm, v);
    QByteArray fmt;
    put16(fmt, 1);              //PCM
    put16(fmt, 1);              //mono
    put32(fmt, sample.rate);
    put32(fmt, sample.rate*2);
    put16(fmt, 2);
    put16(fmt, 16);
    QByteArray body("WAVE");
    body.append(chunk("fmt ", fmt));
    body.append(chunk("data", pcm));
    return chunk("RIFF", body);
}

// =====================================================================
// songs -> MIDI
// =====================================================================

SoundExporter::SongInfo SoundExporter::song_info(int song_table, int index)
{
    SongInfo info;
    int e = song_table + 8*index;
    info.header = rom->read_offset(e);
    info.player = rom->read16bit(e+4);
    if (info.header >= 0)
    {
        info.tracks = rom->read8bit(info.header);
        info.voicegroup = rom->read_offset(info.header+4);
    }
    return info;
}

QByteArray SoundExporter::song_to_midi(int song_table, int index, std::function<int(int)> map_voice)
{
    SongInfo info = song_info(song_table, index);
    QList<MidiEvent> conductor;
    QList<QByteArray> tracks;
    qint64 end_tick = 0;
    qint64 loop_tick = -1;
    int seq = 0;

    for (int t = 0; t < info.tracks; t++)
    {
        int channel = t < 9 ? t : qMin(15, t+1); //channel 10 (9) is the drum channel
        QList<MidiEvent> ev;
        auto add = [&](qint64 tick, int order, std::initializer_list<int> bytes) {
            QByteArray d;
            for (int b : bytes) d.append(char(b & 0xFF));
            ev.append(MidiEvent{tick, order, seq++, d});
        };
        add(0, 1, {0xB0 | channel, 7, 100});            //default volume like m4a

        int pos = rom->read_offset(info.header + 8 + 4*t);
        qint64 tick = 0;
        int running = 0;
        int key = 60, velocity = 127, keyshift = 0;
        QList<int> call_stack;
        QList<int> repeat_stack; //remaining repeats per PATT/REPT level
        QMap<int, qint64> visited;
        QMap<int, int> ties; //midi key -> count
        bool done = false;
        int steps = 0;

        auto note_on = [&](int k, int vel, qint64 length) {
            int midi_key = qBound(0, k + keyshift, 127);
            add(tick, 2, {0x90 | channel, midi_key, qMax(1, vel)});
            if (length >= 0)
                add(tick + length, 0, {0x80 | channel, midi_key, 0});
            else
                ties[midi_key]++;
        };

        while (!done && pos >= 0 && pos < rom->size() && steps++ < 200000 && tick < 24*4*2000)
        {
            if (call_stack.isEmpty() && !visited.contains(pos))
                visited.insert(pos, tick);
            int cmd = rom->read8bit(pos);
            if (cmd < 0x80)
            {
                if (running == 0) { pos++; continue; } //no running status yet
                cmd = running;
            }
            else
            {
                pos++;
                if (cmd >= 0xBD) running = cmd;
            }

            if (cmd >= 0x80 && cmd <= 0xB0) //wait
            {
                tick += clock_table[cmd - 0x80];
                continue;
            }
            if (cmd >= 0xCF) //TIE or note
            {
                // optional arguments: key, velocity, gate time
                if (rom->read8bit(pos) < 0x80)
                {
                    key = rom->read8bit(pos++);
                    if (rom->read8bit(pos) < 0x80)
                    {
                        velocity = rom->read8bit(pos++);
                        if (cmd != 0xCF && rom->read8bit(pos) < 0x80)
                        {
                            int gate = rom->read8bit(pos++);
                            note_on(key, velocity, clock_table[cmd - 0xCF] + gate);
                            continue;
                        }
                    }
                }
                note_on(key, velocity, cmd == 0xCF ? -1 : clock_table[cmd - 0xCF]);
                continue;
            }
            switch (cmd)
            {
            case 0xB1: //FINE
                done = true;
                break;
            case 0xB2: //GOTO
            {
                int target = rom->read_offset(pos);
                if (target < 0) { done = true; break; }
                if (visited.contains(target))
                {
                    if (loop_tick < 0 || t == 0) loop_tick = visited.value(target);
                    done = true;
                }
                else
                    pos = target;
                break;
            }
            case 0xB3: //PATT
            {
                int target = rom->read_offset(pos);
                if (target < 0 || call_stack.count() >= 3) { pos += 4; break; }
                call_stack.append(pos + 4);
                repeat_stack.append(1);
                pos = target;
                break;
            }
            case 0xB4: //PEND
                if (!call_stack.isEmpty())
                {
                    pos = call_stack.takeLast();
                    repeat_stack.removeLast();
                }
                break;
            case 0xB5: //REPT count, target
            {
                int count = rom->read8bit(pos);
                int target = rom->read_offset(pos+1);
                pos += 5;
                if (target < 0 || count == 0) break;
                for (int r = 0; r < count && call_stack.count() < 3; r++)
                {
                    //approximation: call the pattern count times
                    call_stack.append(pos);
                    repeat_stack.append(1);
                    pos = target;
                    break; //the PEND returns, further repeats are not emulated
                }
                break;
            }
            case 0xB9: //MEMACC
                pos += 3;
                break;
            case 0xBB: //TEMPO (bpm / 2)
            {
                int bpm = qMax(1, rom->read8bit(pos++) * 2);
                quint32 us = 60000000u / bpm;
                QByteArray d;
                d.append(char(0xFF)); d.append(char(0x51)); d.append(char(0x03));
                d.append(char((us >> 16) & 0xFF)); d.append(char((us >> 8) & 0xFF)); d.append(char(us & 0xFF));
                conductor.append(MidiEvent{tick, 1, seq++, d});
                break;
            }
            case 0xBC: //KEYSH
                keyshift = qint8(rom->read8bit(pos++));
                break;
            case 0xBD: //VOICE
            {
                int voice = rom->read8bit(pos++);
                int slot = map_voice && info.voicegroup >= 0 ? map_voice(info.voicegroup + 12*voice) : -1;
                if (slot >= 0)
                {
                    add(tick, 1, {0xB0 | channel, 0, (slot >> 7) & 0x7F}); //bank select
                    add(tick, 1, {0xC0 | channel, slot & 0x7F});
                }
                else
                    add(tick, 1, {0xC0 | channel, voice});
                break;
            }
            case 0xBE: //VOL
                add(tick, 1, {0xB0 | channel, 7, rom->read8bit(pos++)});
                break;
            case 0xBF: //PAN
                add(tick, 1, {0xB0 | channel, 10, rom->read8bit(pos++)});
                break;
            case 0xC0: //BEND
            {
                int v = qBound(0, (rom->read8bit(pos++) - 64) * 128 + 8192, 16383);
                add(tick, 1, {0xE0 | channel, v & 0x7F, v >> 7});
                break;
            }
            case 0xC1: //BENDR
            {
                int range = rom->read8bit(pos++);
                add(tick, 1, {0xB0 | channel, 101, 0});
                add(tick, 1, {0xB0 | channel, 100, 0});
                add(tick, 1, {0xB0 | channel, 6, range});
                break;
            }
            case 0xC4: //MOD
                add(tick, 1, {0xB0 | channel, 1, rom->read8bit(pos++)});
                break;
            case 0xBA: case 0xC2: case 0xC3: case 0xC5: case 0xC8: //PRIO, LFOS, LFODL, MODT, TUNE
                pos++;
                break;
            case 0xCD: //XCMD
                pos += 2;
                break;
            case 0xCE: //EOT
            {
                if (rom->read8bit(pos) < 0x80)
                    key = rom->read8bit(pos++);
                int midi_key = qBound(0, key + keyshift, 127);
                if (ties.value(midi_key) > 0)
                {
                    ties[midi_key]--;
                    add(tick, 0, {0x80 | channel, midi_key, 0});
                }
                break;
            }
            default: //unknown commands without arguments
                break;
            }
        }
        // end all tied notes
        for (auto it = ties.begin(); it != ties.end(); ++it)
            for (int i = 0; i < it.value(); i++)
                add(tick, 0, {0x80 | channel, it.key(), 0});
        end_tick = qMax(end_tick, tick);
        tracks.append(midi_track(ev, tick));
    }

    // loop point for RPG Maker / mkxp (CC #111)
    if (loop_tick >= 0)
    {
        QByteArray d;
        d.append(char(0xB0)); d.append(char(111)); d.append(char(0));
        conductor.append(MidiEvent{loop_tick, 1, seq++, d});
        QByteArray m;
        m.append(char(0xFF)); m.append(char(0x06)); m.append(char(9)); m.append("loopStart");
        conductor.append(MidiEvent{loop_tick, 1, seq++, m});
    }

    QByteArray midi("MThd");
    put32be(midi, 6);
    put16be(midi, 1);
    put16be(midi, tracks.count() + 1);
    put16be(midi, MIDI_DIVISION);
    midi.append(midi_track(conductor, end_tick));
    for (const QByteArray &t : tracks) midi.append(t);
    return midi;
}

// =====================================================================
// SoundFont
// =====================================================================

QByteArray SoundExporter::tone_key(int tone)
{
    // a tone is identified by its content (voicegroups share the same samples)
    return rom->read_bytes(tone, 12);
}

QByteArray SoundExporter::build_soundfont(const QMap<int,int> &slot_tones, const QString &name)
{
    struct Gen { int oper; int amount; };
    struct Zone { QList<Gen> gens; };
    struct SfSample { QString name; Sample sample; };

    QList<SfSample> samples;
    QMap<QString,int> sample_cache;       //key -> sample index
    QList<QPair<QString, QList<Zone>>> instruments;
    QMap<int,int> instrument_cache;       //tone offset -> instrument index

    struct Preset { QString name; int bank; int program; QList<Zone> zones; };
    QList<Preset> presets;

    const int GEN_PAN = 17, GEN_ATTACK = 34, GEN_DECAY = 36, GEN_SUSTAIN = 37, GEN_RELEASE = 38;
    const int GEN_INSTRUMENT = 41, GEN_KEYRANGE = 43, GEN_ATTENUATION = 48, GEN_COARSE = 51;
    const int GEN_SAMPLE = 53, GEN_MODES = 54, GEN_SCALE = 56, GEN_ROOTKEY = 58;

    auto synth_sample = [&](const QString &key, std::function<Sample()> make) -> int {
        if (sample_cache.contains(key)) return sample_cache.value(key);
        Sample s = make();
        if (!s.valid()) return -1;
        samples.append(SfSample{key, s});
        sample_cache.insert(key, samples.count()-1);
        return samples.count()-1;
    };

    auto tone_valid = [&](int tone) {
        int type = rom->read8bit(tone);
        int base = type & 0x07;
        if (type & 0xC0) return false;
        if (base == 0) return rom->read_offset(tone+4) >= 0 && rom->read16bit(rom->read_offset(tone+4)) <= 1;
        if (base == 3) return rom->read_offset(tone+4) >= 0;
        return base <= 4;
    };

    auto instrument_for = [&](int tone) -> int {
        if (instrument_cache.contains(tone)) return instrument_cache.value(tone);
        int type = rom->read8bit(tone);
        int base = type & 0x07;
        int sample = -1;
        bool fixed = false;
        if (base == 0) //DirectSound
        {
            int wav = rom->read_offset(tone+4);
            sample = synth_sample(QString("ds_%1").arg(wav, 0, 16), [&]() { return wave_data(wav); });
            fixed = (type & 0x08) != 0;
        }
        else if (base == 1 || base == 2) //square
        {
            int duty = rom->read32bit(tone+4) & 3;
            sample = synth_sample(QString("square_%1").arg(duty), [&]() {
                Sample s;
                const int high[4] = {4, 8, 16, 24}; //12.5%, 25%, 50%, 75% of 32
                for (int rep = 0; rep < 8; rep++)
                    for (int i = 0; i < 32; i++)
                        s.data.append(i < high[duty] ? 6000 : -6000);
                s.rate = 8372; s.loop = true; s.loop_start = 0;
                return s;
            });
        }
        else if (base == 3) //programmable wave: 16 bytes, 32 4-bit samples
        {
            int wave = rom->read_offset(tone+4);
            sample = synth_sample(QString("wave_%1").arg(wave, 0, 16), [&]() {
                Sample s;
                for (int rep = 0; rep < 8; rep++)
                    for (int i = 0; i < 32; i++)
                    {
                        int b = rom->read8bit(wave + i/2);
                        int v = (i & 1) ? (b & 0xF) : (b >> 4);
                        s.data.append(qint16((v - 8) * 1400));
                    }
                s.rate = 8372; s.loop = true; s.loop_start = 0;
                return s;
            });
        }
        else if (base == 4) //noise
        {
            int period = rom->read32bit(tone+4) & 1;
            sample = synth_sample(QString("noise_%1").arg(period), [&]() {
                Sample s;
                quint16 lfsr = 0x7FFF;
                for (int i = 0; i < 16384; i++)
                {
                    int bit = (lfsr ^ (lfsr >> 1)) & 1;
                    lfsr = (lfsr >> 1) | (bit << 14);
                    if (period) lfsr = (lfsr & ~0x40) | (bit << 6); //7 bit mode
                    s.data.append((lfsr & 1) ? 5000 : -5000);
                }
                s.rate = 32768; s.loop = true; s.loop_start = 0;
                return s;
            });
        }
        if (sample < 0) return -1;

        int a = rom->read8bit(tone+8), d = rom->read8bit(tone+9), su = rom->read8bit(tone+10), r = rom->read8bit(tone+11);
        double attack, decay, release;
        int sustain_cb;
        if (base == 0)
        {
            // m4a DirectSound envelope: per frame (60 Hz) env += attack; env = env*decay/256; ...
            attack = a >= 255 ? 0 : (a == 0 ? 4.0 : (255.0 / a) / 60.0);
            decay = (d == 0 || su >= 255) ? 0 : std::log(qMax(1, su) / 255.0) / std::log(qMax(1, d) / 256.0) / 60.0;
            sustain_cb = su == 0 ? 1440 : qBound(0, int(200.0 * std::log10(255.0 / su)), 1440);
            release = r == 0 ? 0 : (r >= 255 ? 10.0 : std::log(1.0 / 255.0) / std::log(r / 256.0) / 60.0);
        }
        else
        {
            // CGB envelopes (0-7, sustain 0-15)
            attack = a * 0.06;
            decay = d * 0.25 * (1.0 - (su & 0xF) / 15.0);
            sustain_cb = (su & 0xF) == 0 ? 1440 : qBound(0, int(200.0 * std::log10(15.0 / (su & 0xF))), 1440);
            release = r * 0.12;
        }

        Zone zone;
        int pan = rom->read8bit(tone+3);
        if (base == 0 && (pan & 0x80))
            zone.gens.append(Gen{GEN_PAN, qBound(-500, ((pan & 0x7F) - 64) * 500 / 64, 500)});
        zone.gens.append(Gen{GEN_ATTACK, timecents(attack)});
        zone.gens.append(Gen{GEN_DECAY, timecents(decay)});
        zone.gens.append(Gen{GEN_SUSTAIN, sustain_cb});
        zone.gens.append(Gen{GEN_RELEASE, timecents(qMin(release, 20.0))});
        if (base != 0) zone.gens.append(Gen{GEN_ATTENUATION, 30}); //CGB channels are a bit louder
        if (fixed) zone.gens.append(Gen{GEN_SCALE, 0});
        zone.gens.append(Gen{GEN_ROOTKEY, 60});
        zone.gens.append(Gen{GEN_MODES, samples.at(sample).sample.loop ? 1 : 0});
        zone.gens.append(Gen{GEN_SAMPLE, sample});
        instruments.append(QPair<QString, QList<Zone>>(QString("tone_%1").arg(tone, 0, 16), {zone}));
        instrument_cache.insert(tone, instruments.count()-1);
        return instruments.count()-1;
    };

    for (auto it = slot_tones.begin(); it != slot_tones.end(); ++it)
    {
        int bank = it.key() >> 7;
        int program = it.key() & 0x7F;
        int tone = it.value();
        {
            if (tone < 0 || tone + 12 > rom->size()) continue;
            int type = rom->read8bit(tone);
            Preset preset{QString("tone_%1").arg(tone, 0, 16), bank, program, {}};
            if (type == 0x80) //rhythm: every key has its own tone
            {
                int sub = rom->read_offset(tone+4);
                if (sub < 0) continue;
                for (int k = 0; k < 128; k++)
                {
                    int subtone = sub + 12*k;
                    if (!tone_valid(subtone)) continue;
                    int inst = instrument_for(subtone);
                    if (inst < 0) continue;
                    int subtype = rom->read8bit(subtone);
                    Zone z;
                    z.gens.append(Gen{GEN_KEYRANGE, k | (k << 8)});
                    if (!((subtype & 0x07) == 0 && (subtype & 0x08)))
                    {
                        z.gens.append(Gen{GEN_SCALE, -100}); //fixed pitch: the key of the tone
                        z.gens.append(Gen{GEN_COARSE, rom->read8bit(subtone+1) - 60});
                    }
                    z.gens.append(Gen{GEN_INSTRUMENT, inst});
                    preset.zones.append(z);
                }
            }
            else if (type == 0x40) //key split
            {
                int sub = rom->read_offset(tone+4);
                int table = rom->read_offset(tone+8);
                if (sub < 0 || table < 0) continue;
                int k = 0;
                while (k < 128)
                {
                    int index = rom->read8bit(table + k);
                    int lo = k;
                    while (k < 128 && rom->read8bit(table + k) == index) k++;
                    int subtone = sub + 12*index;
                    if (index > 127 || !tone_valid(subtone)) continue;
                    int inst = instrument_for(subtone);
                    if (inst < 0) continue;
                    Zone z;
                    z.gens.append(Gen{GEN_KEYRANGE, lo | ((k-1) << 8)});
                    z.gens.append(Gen{GEN_INSTRUMENT, inst});
                    preset.zones.append(z);
                }
            }
            else if (tone_valid(tone))
            {
                int inst = instrument_for(tone);
                if (inst < 0) continue;
                Zone z;
                z.gens.append(Gen{GEN_INSTRUMENT, inst});
                preset.zones.append(z);
            }
            if (!preset.zones.isEmpty())
                presets.append(preset);
        }
    }

    // ---- sdta ----
    QByteArray smpl;
    QByteArray shdr;
    for (int i = 0; i < samples.count(); i++)
    {
        const Sample &s = samples.at(i).sample;
        quint32 start = smpl.length() / 2;
        for (qint16 v : s.data) put16(smpl, v);
        quint32 end = smpl.length() / 2;
        for (int p = 0; p < 46; p++) put16(smpl, 0);
        put_name(shdr, samples.at(i).name, 20);
        put32(shdr, start);
        put32(shdr, end);
        put32(shdr, s.loop ? start + s.loop_start : start);
        put32(shdr, s.loop ? end : qMin(end, start + 1));
        put32(shdr, s.rate);
        shdr.append(char(60));   //original pitch
        shdr.append(char(0));    //pitch correction
        put16(shdr, 0);          //sample link
        put16(shdr, 1);          //mono
    }
    put_name(shdr, "EOS", 20);
    shdr.append(QByteArray(26, '\0'));

    // ---- instruments ----
    QByteArray inst, ibag, igen, imod;
    int bag = 0, gen = 0;
    for (auto &i : instruments)
    {
        put_name(inst, i.first, 20);
        put16(inst, bag);
        for (const Zone &z : i.second)
        {
            put16(ibag, gen); put16(ibag, 0);
            bag++;
            for (const Gen &g : z.gens)
            {
                put16(igen, g.oper); put16(igen, g.amount & 0xFFFF);
                gen++;
            }
        }
    }
    put_name(inst, "EOI", 20); put16(inst, bag);
    put16(ibag, gen); put16(ibag, 0);
    put32(igen, 0);
    imod.append(QByteArray(10, '\0'));

    // ---- presets ----
    QByteArray phdr, pbag, pgen, pmod;
    bag = 0; gen = 0;
    for (const Preset &p : presets)
    {
        put_name(phdr, p.name, 20);
        put16(phdr, p.program);
        put16(phdr, p.bank);
        put16(phdr, bag);
        put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
        for (const Zone &z : p.zones)
        {
            put16(pbag, gen); put16(pbag, 0);
            bag++;
            for (const Gen &g : z.gens)
            {
                put16(pgen, g.oper); put16(pgen, g.amount & 0xFFFF);
                gen++;
            }
        }
    }
    put_name(phdr, "EOP", 20);
    put16(phdr, 0); put16(phdr, 0); put16(phdr, bag);
    put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    put16(pbag, gen); put16(pbag, 0);
    put32(pgen, 0);
    pmod.append(QByteArray(10, '\0'));

    QByteArray info;
    QByteArray ifil; put16(ifil, 2); put16(ifil, 1);
    info.append(chunk("ifil", ifil));
    info.append(chunk("isng", QByteArray("EMU8000", 8)));
    QByteArray n = name.toLatin1(); n.append('\0'); if (n.length() & 1) n.append('\0');
    info.append(chunk("INAM", n));

    QByteArray pdta;
    pdta.append(chunk("phdr", phdr));
    pdta.append(chunk("pbag", pbag));
    pdta.append(chunk("pmod", pmod));
    pdta.append(chunk("pgen", pgen));
    pdta.append(chunk("inst", inst));
    pdta.append(chunk("ibag", ibag));
    pdta.append(chunk("imod", imod));
    pdta.append(chunk("igen", igen));
    pdta.append(chunk("shdr", shdr));

    QByteArray body("sfbk");
    body.append(list_chunk("INFO", info));
    body.append(list_chunk("sdta", chunk("smpl", smpl)));
    body.append(list_chunk("pdta", pdta));
    return chunk("RIFF", body);
}

// =====================================================================
// export
// =====================================================================

QMap<int,QString> SoundExporter::export_audio(const QString &output_dir, const QStringList &species_names,
                                              bool songs, bool cries,
                                              std::function<void(const QString&,int,int)> progress,
                                              int song_table, int cry_table)
{
    QMap<int,QString> bgm;
    QString out = output_dir;
    if (!out.endsWith('/')) out += '/';

    if (songs)
    {
        int table = song_table >= 0 ? song_table : find_song_table();
        int count = count_songs(table);
        QDir().mkpath(out + "Audio/BGM");
        QDir().mkpath(out + "Audio/SE");

        // every tone used by a song gets a SoundFont slot (bank * 128 + program),
        // identical tones share a slot
        QMap<QByteArray,int> key_to_slot;
        QMap<int,int> slot_tones; //slot -> tone
        auto collect = [&](int tone) {
            QByteArray key = tone_key(tone);
            if (!key_to_slot.contains(key) && key_to_slot.count() < 128*128)
            {
                int slot = key_to_slot.count();
                key_to_slot.insert(key, slot);
                slot_tones.insert(slot, tone);
            }
            return key_to_slot.value(key, -1);
        };
        for (int i = 0; i < count; i++)
        {
            SongInfo info = song_info(table, i);
            if (info.tracks == 0) continue;
            song_to_midi(table, i, collect); //first pass: collect the used tones
        }
        for (int i = 0; i < count; i++)
        {
            SongInfo info = song_info(table, i);
            if (info.tracks == 0) continue;
            if (progress && i % 20 == 0) progress(QString("Converting song %1 / %2").arg(i).arg(count), i, count);
            QString name = song_name(i, info.player);
            QFile f(out + (info.player == 0 ? "Audio/BGM/" : "Audio/SE/") + name + ".mid");
            if (f.open(QIODevice::WriteOnly))
            {
                f.write(song_to_midi(table, i, [&](int tone) { return key_to_slot.value(tone_key(tone), -1); }));
                f.close();
            }
            if (info.player == 0) bgm.insert(i, name);
        }
        if (progress) progress("Building SoundFont", count, count);
        QFile sf(out + "soundfont_gba.sf2");
        if (sf.open(QIODevice::WriteOnly))
        {
            sf.write(build_soundfont(slot_tones, "YaRHT2 " + rom->game_title()));
            sf.close();
        }
    }

    if (cries)
    {
        int table = cry_table >= 0 ? cry_table : find_cry_table();
        int count = count_cries(table);
        int species_count = species_names.count();
        // species before the first placeholder ("?") use cry id = species - 1
        int direct = 1;
        while (direct < species_count && !species_names.at(direct).isEmpty()) direct++;
        int hoenn = direct < species_count ? find_hoenn_cry_id_table(count, species_count, direct - 1) : -1;
        QDir().mkpath(out + "Audio/SE/Cries");
        for (int s = 1; s < species_count; s++)
        {
            if (species_names.at(s).isEmpty()) continue;
            int id = cry_id(s, hoenn, species_count);
            if (id < 0 || id >= count) continue;
            Sample sample = wave_data(rom->read_offset(table + 12*id + 4));
            if (!sample.valid()) continue;
            QFile f(out + "Audio/SE/Cries/" + species_names.at(s) + ".wav");
            if (f.open(QIODevice::WriteOnly))
            {
                f.write(to_wav(sample));
                f.close();
            }
            if (progress && s % 50 == 0) progress(QString("Exporting cry %1 / %2").arg(s).arg(species_count), s, species_count);
        }
    }
    return bgm;
}
