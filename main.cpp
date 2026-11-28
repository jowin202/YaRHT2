#include "mainwindow.h"

#include "ROM/gbarom.h"
#include "ROM/romanalysis.h"
#include "ROM/projectexporter.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QTextStream>

/*
 * GUI:  YaRHT2
 * CLI:  YaRHT2 --analyze <rom>
 *       YaRHT2 --export <rom> <output dir> [--maps] [--pokemon] [--trainers] [--audio] [--data] [--replace-pbs] [--combined-layers] [--no-scale] [--rom-names]
 *       (without --maps/--pokemon/--trainers/--audio/--data everything is exported)
 */
int run_cli(const QStringList &arguments)
{
    QCommandLineParser parser;
    parser.setApplicationDescription("YaRHT2 - GBA ROM to Pokemon Essentials");
    parser.addHelpOption();
    parser.addOption({"analyze", "Prints the found tables of <rom>.", "rom"});
    parser.addOption({"export", "Exports <rom> into the output folder (positional argument).", "rom"});
    parser.addOption({"maps", "Export maps, tilesets and events."});
    parser.addOption({"pokemon", "Export Pokemon graphics."});
    parser.addOption({"trainers", "Export trainer graphics."});
    parser.addOption({"audio", "Export songs (MIDI + SoundFont) and cries (WAV)."});
    parser.addOption({"data", "Export pokemon.txt, trainers.txt and trainer_types.txt."});
    parser.addOption({"replace-pbs", "Write the data PBS files into PBS/ instead of PBS_YaRHT2/."});
    parser.addOption({"combined-layers", "Combine bottom and top tile layer (old behaviour)."});
    parser.addOption({"no-scale", "Do not scale sprites 2x."});
    parser.addOption({"rom-names", "Use the names from the ROM as file names instead of Essentials IDs."});
    parser.addPositionalArgument("output", "Output folder for --export.");
    parser.process(arguments);

    QTextStream out(stdout);
    QString path = parser.isSet("analyze") ? parser.value("analyze") : parser.value("export");
    GBARom rom(path);
    if (!rom.valid)
    {
        out << "Could not open ROM " << path << "\n";
        return 1;
    }
    RomAnalysis analysis = RomAnalysis::analyze(&rom);
    out << analysis.summary() << "\n";
    out.flush();
    if (parser.isSet("analyze"))
        return 0;

    if (parser.positionalArguments().isEmpty())
    {
        out << "No output folder given\n";
        return 1;
    }
    ProjectExporter exporter(&rom, analysis, parser.positionalArguments().first());
    ProjectExporter::Options options;
    options.layered_tilesets = !parser.isSet("combined-layers");
    options.scale_sprites = !parser.isSet("no-scale");
    options.essentials_names = !parser.isSet("rom-names");
    options.replace_pbs = parser.isSet("replace-pbs");
    bool all = !parser.isSet("maps") && !parser.isSet("pokemon") && !parser.isSet("trainers") && !parser.isSet("audio") && !parser.isSet("data");
    QString last;
    auto progress = [&](const QString &message, int, int) {
        QString m = message;
        if (m.startsWith("Writing map")) m = "Writing maps";
        if (m.startsWith("Converting song")) m = "Converting songs";
        if (m.startsWith("Exporting cry")) m = "Exporting cries";
        if (m != last) { out << m << "\n"; out.flush(); last = m; }
    };
    if (all || parser.isSet("maps")) exporter.export_maps(options, progress);
    if (all || parser.isSet("pokemon")) exporter.export_pokemon(options, progress);
    if (all || parser.isSet("trainers")) exporter.export_trainers(options, progress);
    if (all || parser.isSet("audio")) exporter.export_audio(options, progress);
    if (all || parser.isSet("data")) out << exporter.export_data(options, progress) << "\n";
    out << "done\n";
    return 0;
}

int main(int argc, char *argv[])
{
    QApplication::setOrganizationName("YaRHT2");
    QApplication::setApplicationName("YaRHT2");

    bool cli = false;
    for (int i = 1; i < argc; i++)
    {
        QString arg = argv[i];
        if (arg == "--analyze" || arg == "--export" || arg == "--help" || arg == "-h")
            cli = true;
    }
    if (cli)
    {
        QGuiApplication::setAttribute(Qt::AA_Use96Dpi);
        qputenv("QT_QPA_PLATFORM", qgetenv("QT_QPA_PLATFORM").isEmpty() ? QByteArray("offscreen") : qgetenv("QT_QPA_PLATFORM"));
        QApplication a(argc, argv);
        return run_cli(a.arguments());
    }

    QApplication a(argc, argv);
    MainWindow w;
    w.show();
    return a.exec();
}
