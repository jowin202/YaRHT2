#ifndef DATCOMPILER_H
#define DATCOMPILER_H

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

/*
 * Ruby value for Marshal (Essentials compiled data).
 * Array: items; Hash: items = key, value, key, value, ...;
 * Object: s = class name, names = instance variables (without @), items = values
 */
struct RValue
{
    enum Type { Nil, True, False, Int, Str, Sym, Array, Hash, Object };
    Type type = Nil;
    qint64 i = 0;
    QString s;
    QList<RValue> items;
    QStringList names;

    RValue() {}
    static RValue nil() { return RValue(); }
    static RValue boolean(bool b) { RValue v; v.type = b ? True : False; return v; }
    static RValue integer(qint64 n) { RValue v; v.type = Int; v.i = n; return v; }
    static RValue string(const QString &s) { RValue v; v.type = Str; v.s = s; return v; }
    static RValue symbol(const QString &s) { RValue v; v.type = Sym; v.s = s; return v; }
    static RValue array(const QList<RValue> &items = QList<RValue>()) { RValue v; v.type = Array; v.items = items; return v; }
    static RValue hash() { RValue v; v.type = Hash; return v; }
    static RValue object(const QString &cls) { RValue v; v.type = Object; v.s = cls; return v; }

    bool is_nil() const { return type == Nil; }
    bool truthy() const { return type != Nil && type != False; }
    bool operator==(const RValue &o) const;
    bool operator!=(const RValue &o) const { return !(*this == o); }

    // Hash / Object (keeps the insertion order like Ruby)
    int index_of(const RValue &key) const;
    bool contains(const RValue &key) const { return index_of(key) >= 0; }
    RValue value(const RValue &key) const;
    void set(const RValue &key, const RValue &value);
    int size() const { return type == Hash ? items.count() / 2 : items.count(); }
    void ivar(const QString &name, const RValue &value) { names.append(name); items.append(value); }
};

// Ruby Marshal 4.8 of a value
QByteArray marshal_dump(const RValue &value);

/*
 * Compiles PBS files into Essentials (v21) .dat files like Compiler.compile_*:
 * encounters, trainer_types, trainers and map_metadata.
 */
namespace DatCompiler {
// PBS/<base>.txt and PBS/<base>_*.txt
QStringList pbs_files(const QString &pbs_dir, const QString &base);
// compiles PBS/<base>*.txt into Data/<base>.dat. Returns the number of entries (0: no PBS file) or sets error.
// The .dat gets the modification time of the newest PBS file, so Essentials in debug mode still
// compiles the PBS files itself.
int compile(const QString &pbs_dir, const QString &data_dir, const QString &base, QString *error);
// compiled data of the files (throws DatCompiler::Error)
RValue compile_files(const QString &base, const QStringList &paths);

struct Error { QString message; };

QStringList split_csv_line(const QString &string);
}

#endif // DATCOMPILER_H
