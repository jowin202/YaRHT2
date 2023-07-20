#ifndef SCRIPTEXTRACTOR_H
#define SCRIPTEXTRACTOR_H

#include <QJsonArray>
#include <QObject>

class GBARom;

class ScriptExtractor
{
public:
    ScriptExtractor(GBARom *rom, int offset);

    QJsonObject get_messages_from_msgbox();
    QJsonArray convert_script_to_rpgmaker_event_list(int map_id);

private:
    GBARom *rom;
    int offset;
};

#endif // SCRIPTEXTRACTOR_H
