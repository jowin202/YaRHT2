#ifndef SCRIPTEXTRACTOR_H
#define SCRIPTEXTRACTOR_H

#include <QJsonArray>
#include <QObject>

class GBARom;

class ScriptExtractor
{
public:
    ScriptExtractor();

    QJsonArray convert_script_to_rpgmaker_event_list(GBARom *rom, int offset, int map_id, int event_id);

    QList<int> goto_addresses;
private:
};

#endif // SCRIPTEXTRACTOR_H
