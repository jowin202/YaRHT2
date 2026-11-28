#ifndef ESSENTIALSNAMES_H
#define ESSENTIALSNAMES_H

#include <QString>
#include <QStringList>
#include <QSet>

/*
 * Pokemon Essentials uses internal names (IDs) like BULBASAUR, NIDORANfE,
 * MRMIME, POKEBALL for species, items ... (PBS files and graphic names).
 */
namespace EssentialsNames
{
    // "NIDORAN♀" -> "NIDORANfE", "MR. MIME" -> "MRMIME", "POKé BALL" -> "POKEBALL"
    inline QString internal_name(const QString &name)
    {
        QString result;
        for (QChar c : name)
        {
            if (c == QChar(0x2640)) result += "fE";       // ♀
            else if (c == QChar(0x2642)) result += "mA";  // ♂
            else
            {
                QString d = QString(c).normalized(QString::NormalizationForm_D);
                QChar base = d.isEmpty() ? c : d.at(0);
                if (base == QChar(0x00DF)) { result += "SS"; continue; } // ß
                if (base.isLetterOrNumber() && base.unicode() < 128)
                    result += base.toUpper();
            }
        }
        if (!result.isEmpty() && result.at(0).isDigit())
            result = "X" + result;
        return result;
    }

    // internal names for a list of names, invalid names ("??????????") are
    // empty, duplicates get a suffix
    inline QStringList internal_names(const QStringList &names)
    {
        QStringList result;
        QSet<QString> used;
        for (const QString &n : names)
        {
            QString id = internal_name(n);
            if (id.isEmpty()) { result << ""; continue; }
            QString unique = id;
            int i = 2;
            while (used.contains(unique))
                unique = id + "_" + QString::number(i++);
            used.insert(unique);
            result << unique;
        }
        return result;
    }
}

#endif // ESSENTIALSNAMES_H
