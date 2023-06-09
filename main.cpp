#include "mainwindow.h"

#include "ROM/gbarom.h"
#include "ROM/mapexporter.h"
#include "ROM/tilesetexporter.h"
#include "ROM/offsetfinder.h"
#include <QDir>
#include <QApplication>

#include <QJsonDocument>


int main(int argc, char *argv[])
{

    QDir dir("/home/johannes/ROM_Hacks/Hacked Roms/");
    QStringList files = dir.entryList(QDir::Files | QDir::NoDotAndDotDot);

    for (int i = 1; i < files.length(); i++)
    {
        /*
        GBARom rom(dir.path() + QDir::separator() + files.at(i));

        MapExporter map_exporter("/tmp/");
        int offset = OffsetFinder().find_map_header_offset(&rom);
        //qDebug() << i << (dir.path() + QDir::separator() + files.at(i)) << QString::number(offset,16);
        QJsonDocument doc(map_exporter.export_maps(&rom, offset));
        map_exporter.tileset_exporter->generate_tilesets(&rom);
        */

        /*
        QFile f("/tmp/aaaa" + files.at(i) + ".json");
        f.open(QIODevice::WriteOnly);
        f.write(doc.toJson());
        f.close();
        */

        /*
        qDebug() << i << (dir.path() + QDir::separator() + files.at(i))
                    << map_exporter.tileset_exporter->primary_tilesets.count()
                    << map_exporter.tileset_exporter->secondary_tilesets.count();
        break;
        */

        /*
        //Test Map Names
        int offset = OffsetFinder().find_map_name_offset_FR_LG(&rom);
        if (offset < 0)
            offset = OffsetFinder().find_map_name_offset_EM(&rom);
        if (offset < 0)
            offset = OffsetFinder().find_map_name_offset_RU_SA(&rom);
        QJsonArray map_names = MapExporter().export_names_FR_LG(&rom, offset);
        if (map_names.count() < 2)
            map_names = MapExporter().export_names_RU_SA_EM(&rom, offset);
        qDebug() << (dir.path() + QDir::separator() + files.at(i)) << QString::number(offset,16) << map_names.count();
        if (map_names.count() < 20)
        {
            qDebug() << "Error";
            exit(3);
        }
        */

        /*
        //Test encounters //1 error left
        int encounter_offset = OffsetFinder().find_map_encounter_offset_FR_LG(&rom);
        if (encounter_offset <= 0)
            encounter_offset = OffsetFinder().find_map_encounter_offset_EM(&rom);
        if (encounter_offset <= 0)
            encounter_offset = OffsetFinder().find_map_encounter_offset_RU_SA(&rom);
        qDebug() << (dir.path() + QDir::separator() + files.at(i)) << QString::number(encounter_offset,16);
        //if (encounter_offset <= 0)
        //    exit(3);
        */

    }


    QApplication a(argc, argv);
    MainWindow w;
    w.show();
    return a.exec();
}
