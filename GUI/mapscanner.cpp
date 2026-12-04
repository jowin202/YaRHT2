#include "mapscanner.h"
#include "ui_mapscanner.h"

#include "ROM/gbarom.h"
#include "ROM/offsetfinder.h"
#include "ROM/mapexporter.h"
#include "ROM/tilesetexporter.h"
#include "ROM/scriptextractor.h"
#include "ROM/projectexporter.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QTabWidget>
#include <QScrollArea>
#include <QFormLayout>
#include <QGroupBox>
#include <QApplication>
#include <QMessageBox>
#include <QSettings>
#include <QPainter>

using namespace GuiHelpers;

MapScanner::MapScanner(QSharedPointer<GBARom> rom, const RomAnalysis &analysis, QString out_dir) :
    QWidget()
{
    ui = new Ui::MapScanner;
    ui->setupUi(this);
    ui->check_map_preview->setChecked(QSettings().value("map_preview", false).toBool());
    this->rom = rom;
    this->analysis = analysis;
    this->output_dir = out_dir;
    setWindowTitle("YaRHT2 – Maps: " + analysis.engine.name());

    row_groups = {ui->spin_groups, ui->status_groups};
    row_names = {ui->spin_names, ui->status_names};
    row_pics = {ui->spin_pics, ui->status_pics};
    row_palettes = {ui->spin_palettes, ui->status_palettes};
    row_encounters = {ui->spin_encounters, ui->status_encounters};
    row_groups.spin->setValue(qMax(0, analysis.map_groups));
    row_names.spin->setValue(qMax(0, analysis.map_names));
    row_pics.spin->setValue(qMax(0, analysis.event_pics));
    row_palettes.spin->setValue(qMax(0, analysis.event_palettes));
    row_encounters.spin->setValue(qMax(0, analysis.encounters));

    ui->combo_name_format->addItems({"FRLG (pointer table)", "RSE (region map entries)"});
    ui->combo_name_format->setCurrentIndex(analysis.map_names_fr_format ? 0 : 1);
    ui->tree_maps->setHeaderLabels({"Map", "Size"});
    ui->tree_maps->setColumnWidth(0, 260);
    ui->combo_zoom->addItems({"50%", "100%", "200%"});
    ui->combo_zoom->setCurrentIndex(1);
    ui->spin_person->setRange(0, qMax(0, analysis.event_pic_count-1));
    ui->button_export->setText("Export maps to " + out_dir);
    ui->splitter->setStretchFactor(1, 3);
    ui->splitter->setSizes({420, 860});
    ui->splitter_map->setSizes({520, 260});
    ui->splitter_events->setStretchFactor(1, 2);

    // ================= signals =================
    reload_timer.setSingleShot(true);
    reload_timer.setInterval(300);
    connect(&reload_timer, &QTimer::timeout, this, &MapScanner::reload_maps);
    auto changed = [this]() { reload_timer.start(); };
    connect(row_groups.spin, QOverload<int>::of(&QSpinBox::valueChanged), this, changed);
    connect(row_names.spin, QOverload<int>::of(&QSpinBox::valueChanged), this, &MapScanner::reload_names);
    connect(ui->combo_name_format, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MapScanner::reload_names);
    connect(row_pics.spin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() { update_person_preview(); update_map_preview(); });
    connect(row_palettes.spin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() { update_person_preview(); update_map_preview(); });
    connect(row_encounters.spin, QOverload<int>::of(&QSpinBox::valueChanged), this, &MapScanner::update_map_preview);
    connect(ui->tree_maps, &QTreeWidget::currentItemChanged, this, &MapScanner::update_map_preview);
    connect(ui->combo_zoom, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MapScanner::update_map_preview);
    connect(ui->check_events, &QCheckBox::toggled, this, &MapScanner::update_map_preview);
    connect(ui->list_events, &QListWidget::currentRowChanged, this, &MapScanner::update_event_script);
    connect(ui->spin_person, QOverload<int>::of(&QSpinBox::valueChanged), this, &MapScanner::update_person_preview);
    connect(ui->button_export, &QPushButton::clicked, this, &MapScanner::export_maps);

    reload_maps();
    update_person_preview();
}

MapScanner::~MapScanner()
{
    delete ui;
    delete exporter;
}

void MapScanner::reload_maps()
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    delete exporter;
    exporter = new MapExporter(QDir::tempPath());
    exporter->set_engine(analysis.engine);
    int offset = row_groups.spin->value();
    map_data = exporter->export_maps(rom.data(), offset);

    int maps = 0;
    for (int i = 0; i < map_data.count(); i++)
        maps += map_data.at(i).toArray().count();
    set_status(row_groups.status, maps > 0, QString("%1 groups, %2 maps").arg(map_data.count()).arg(maps));

    names_offset = 999999;
    for (int i = 0; i < map_data.count(); i++)
        for (int j = 0; j < map_data.at(i).toArray().count(); j++)
            names_offset = qMin(names_offset, map_data.at(i).toArray().at(j).toObject().value("name_index").toInt());
    if (names_offset == 999999) names_offset = 0;

    reload_names();
    QApplication::restoreOverrideCursor();
}

void MapScanner::reload_names()
{
    int offset = row_names.spin->value();
    if (ui->combo_name_format->currentIndex() == 0)
        map_names = exporter->export_names_FR_LG(rom.data(), offset);
    else
        map_names = exporter->export_names_RU_SA_EM(rom.data(), offset);
    set_status(row_names.status, map_names.count() > 1, QString("%1 names").arg(map_names.count()));

    QStringList names;
    for (int i = 0; i < map_names.count(); i++)
        names << QString("%1  %2").arg(i + names_offset, 3).arg(map_names.at(i).toString());
    ui->text_names->setPlainText(names.join("\n"));

    // map tree
    QString current;
    if (ui->tree_maps->currentItem()) current = ui->tree_maps->currentItem()->data(0, Qt::UserRole).toString();
    ui->tree_maps->blockSignals(true);
    ui->tree_maps->clear();
    QTreeWidgetItem *select = nullptr;
    for (int g = 0; g < map_data.count(); g++)
    {
        QTreeWidgetItem *group = new QTreeWidgetItem(ui->tree_maps, {QString("Group %1").arg(g), QString("%1 maps").arg(map_data.at(g).toArray().count())});
        for (int m = 0; m < map_data.at(g).toArray().count(); m++)
        {
            QJsonObject map = map_data.at(g).toArray().at(m).toObject();
            QTreeWidgetItem *item = new QTreeWidgetItem(group, {QString("%1.%2  %3").arg(g).arg(m).arg(map_name(map)),
                                                                QString("%1×%2").arg(map.value("width").toInt()).arg(map.value("height").toInt())});
            QString key = QString("%1.%2").arg(g).arg(m);
            item->setData(0, Qt::UserRole, key);
            if (key == current || (current.isEmpty() && !select && (map.value("map_type").toInt() == 1 || map.value("map_type").toInt() == 2)))
                select = item;
        }
    }
    ui->tree_maps->blockSignals(false);
    if (select)
    {
        ui->tree_maps->setCurrentItem(select);
        ui->tree_maps->scrollToItem(select);
    }
    update_map_preview();
}

QString MapScanner::map_name(const QJsonObject &map) const
{
    int index = map.value("name_index").toInt() - names_offset;
    if (index >= 0 && index < map_names.count())
        return map_names.at(index).toString();
    return QString("section %1").arg(map.value("name_index").toInt());
}

QJsonObject MapScanner::current_map() const
{
    if (!ui->tree_maps->currentItem()) return QJsonObject();
    QStringList key = ui->tree_maps->currentItem()->data(0, Qt::UserRole).toString().split('.');
    if (key.count() != 2) return QJsonObject();
    return map_data.at(key.at(0).toInt()).toArray().at(key.at(1).toInt()).toObject();
}

void MapScanner::update_map_preview()
{
    if (!exporter) return;
    QJsonObject map = current_map();
    ui->list_events->blockSignals(true);
    ui->list_events->clear();
    ui->list_events->blockSignals(false);
    ui->text_script->clear();
    if (map.isEmpty())
    {
        ui->label_map->clear();
        ui->label_map_info->setText("Select a map.");
        return;
    }
    int width = map.value("width").toInt(), height = map.value("height").toInt();
    int t1 = map.value("tileset1_offset").toInt(), t2 = map.value("tileset2_offset").toInt();
    QImage img = exporter->tileset_exporter->render_map(rom.data(), t1, t2, width, height, map.value("map_data").toArray());

    // events
    QPainter p(&img);
    auto mark = [&](const QJsonArray &events, QColor color, const QString &type) {
        for (int i = 0; i < events.count(); i++)
        {
            QJsonObject e = events.at(i).toObject();
            int x = e.value("x").toInt(), y = e.value("y").toInt();
            QListWidgetItem *item = new QListWidgetItem(QString("%1 %2 (%3, %4)").arg(type).arg(i).arg(x).arg(y));
            item->setData(Qt::UserRole, type);
            item->setData(Qt::UserRole+1, i);
            item->setForeground(color.darker(150));
            ui->list_events->addItem(item);
            if (!ui->check_events->isChecked()) continue;
            if (type == "Person")
            {
                QImage sheet = exporter->person_sprite(rom.data(), row_pics.spin->value(), row_palettes.spin->value(), e.value("pic_no").toInt(), false);
                if (!sheet.isNull())
                {
                    QImage frame = sheet.copy(0, 0, sheet.width()/4, sheet.height()/4);
                    p.drawImage(16*x + 8 - frame.width()/2, 16*y + 16 - frame.height(), frame);
                    continue;
                }
            }
            p.setPen(QPen(color, 2));
            QColor fill = color; fill.setAlpha(70);
            p.setBrush(fill);
            p.drawRect(16*x+1, 16*y+1, 14, 14);
        }
    };
    mark(map.value("warp_events").toArray(), QColor(220,40,40), "Warp");
    mark(map.value("script_events").toArray(), QColor(40,170,40), "Trigger");
    mark(map.value("signposts").toArray(), QColor(230,180,0), "Sign");
    mark(map.value("person_events").toArray(), QColor(40,90,220), "Person");
    p.end();

    double zoom = ui->combo_zoom->currentIndex() == 0 ? 0.5 : (ui->combo_zoom->currentIndex() == 1 ? 1.0 : 2.0);
    QImage scaled = img.scaled(img.width()*zoom, img.height()*zoom);
    ui->label_map->setPixmap(QPixmap::fromImage(scaled));
    ui->label_map->resize(scaled.size());

    ui->label_map_info->setText(QString("<b>%1</b> – %2×%3, tilesets %4 / %5, music %6, weather %7, type %8, header %9")
                            .arg(map_name(map)).arg(width).arg(height).arg(hex(t1)).arg(hex(t2))
                            .arg(map.value("music_no").toInt()).arg(map.value("weather").toInt())
                            .arg(map.value("map_type").toInt()).arg(hex(map.value("header_offset").toInt())));

    // tileset
    TilesetExporter::RenderedPair pair = exporter->tileset_exporter->render_pair(rom.data(), t1, t2);
    QPixmap ts = checkerboard(pair.combined, 2);
    ui->label_tileset->setPixmap(ts);
    ui->label_tileset->resize(ts.size());

    // wild pokemon of this map
    QStringList enc;
    QStringList key = ui->tree_maps->currentItem()->data(0, Qt::UserRole).toString().split('.');
    QJsonArray encounters = exporter->export_encounters(rom.data(), row_encounters.spin->value());
    set_status(row_encounters.status, encounters.count() > 0, QString("%1 maps with encounters").arg(encounters.count()));
    QStringList species = RomAnalysis::species_internal_names(rom.data(), analysis.species_names, analysis.species_count);
    for (int i = 0; i < encounters.count(); i++)
    {
        QJsonObject e = encounters.at(i).toObject();
        if (e.value("bank").toInt() != key.at(0).toInt() || e.value("map").toInt() != key.at(1).toInt()) continue;
        for (QString type : {"land", "water", "rock_smash", "fishing"})
        {
            if (!e.contains(type)) continue;
            QJsonObject t = e.value(type).toObject();
            enc << QString("%1 (rate %2)").arg(type).arg(t.value("rate").toInt());
            QJsonArray mons = t.value("mons").toArray();
            for (int s = 0; s < mons.count(); s++)
            {
                QJsonArray m = mons.at(s).toArray();
                int sp = m.at(2).toInt();
                enc << QString("   slot %1: %2 Lv. %3-%4").arg(s, 2).arg(sp < species.count() ? species.at(sp) : QString::number(sp))
                       .arg(m.at(0).toInt()).arg(m.at(1).toInt());
            }
        }
    }
    ui->text_encounters->setPlainText(enc.isEmpty() ? "No wild Pokémon on this map." : enc.join("\n"));
}

void MapScanner::update_event_script()
{
    QListWidgetItem *item = ui->list_events->currentItem();
    QJsonObject map = current_map();
    if (!item || map.isEmpty()) return;
    QString type = item->data(Qt::UserRole).toString();
    int index = item->data(Qt::UserRole+1).toInt();

    QStringList lines;
    int script = -1;
    if (type == "Person")
    {
        QJsonObject e = map.value("person_events").toArray().at(index).toObject();
        script = e.value("script_offset").toInt();
        lines << QString("graphic %1, movement 0x%2, flag 0x%3, trainer %4 (range %5)")
                 .arg(e.value("pic_no").toInt()).arg(e.value("movement_type").toInt(), 2, 16, QChar('0'))
                 .arg(e.value("person_id").toInt(), 4, 16, QChar('0')).arg(e.value("trainer").toInt()).arg(e.value("view_radius").toInt());
    }
    else if (type == "Trigger")
    {
        QJsonObject e = map.value("script_events").toArray().at(index).toObject();
        script = e.value("script_offset").toInt();
        lines << QString("runs if var 0x%1 == %2").arg(e.value("var_num").toInt(), 4, 16, QChar('0')).arg(e.value("var_value").toInt());
    }
    else if (type == "Sign")
    {
        QJsonObject e = map.value("signposts").toArray().at(index).toObject();
        if (e.contains("script_offset")) script = e.value("script_offset").toInt();
        else lines << QString("hidden item %1, flag %2, quantity %3").arg(e.value("item_id").toInt())
                      .arg(e.value("hidden_id").toInt()).arg(e.value("quantity").toInt());
    }
    else if (type == "Warp")
    {
        QJsonObject e = map.value("warp_events").toArray().at(index).toObject();
        lines << QString("warp to map %1.%2, warp %3").arg(e.value("target_bank").toInt())
                 .arg(e.value("target_map").toInt()).arg(e.value("target_warp_no").toInt());
    }
    if (script >= 0)
    {
        lines << QString("script at %1").arg(hex(script)) << "";
        ScriptExtractor extractor(analysis.engine);
        lines << ScriptExtractor::event_list_to_text(extractor.convert_script_to_rpgmaker_event_list(rom.data(), script, 0, 0));
    }
    ui->text_script->setPlainText(lines.join("\n"));
}

void MapScanner::update_person_preview()
{
    if (!exporter) return;
    int count = exporter->count_person_sprites(rom.data(), row_pics.spin->value());
    set_status(row_pics.status, count > 0, QString("%1 sprites").arg(count));
    ui->spin_person->setMaximum(qMax(0, count-1));
    QImage img = exporter->person_sprite(rom.data(), row_pics.spin->value(), row_palettes.spin->value(), ui->spin_person->value(), false);
    set_status(row_palettes.status, !img.isNull(), img.isNull() ? "palette not found" : "ok");
    ui->label_person->setPixmap(checkerboard(img, 3));
}

void MapScanner::export_maps()
{
    RomAnalysis a = analysis;
    a.map_groups = row_groups.spin->value();
    a.map_names = row_names.spin->value();
    a.map_names_fr_format = ui->combo_name_format->currentIndex() == 0;
    a.event_pics = row_pics.spin->value();
    a.event_palettes = row_palettes.spin->value();
    a.encounters = row_encounters.spin->value();

    ProjectExporter::Options options;
    options.layered_tilesets = ui->check_layered->isChecked();
    options.person_sprites = ui->check_sprites->isChecked();
    options.pbs_files = ui->check_pbs->isChecked();
    options.map_previews = ui->check_map_preview->isChecked();
    QSettings().setValue("map_preview", options.map_previews);

    setEnabled(false);
    ui->progress->setVisible(true);
    ProjectExporter exporter(rom.data(), a, output_dir);
    exporter.export_maps(options, [this](const QString &message, int done, int total) {
        ui->progress->setMaximum(qMax(1, total));
        ui->progress->setValue(done);
        ui->progress->setFormat(message + "  %p%");
        QApplication::processEvents();
    });
    ui->progress->setVisible(false);
    setEnabled(true);
    QMessageBox::information(this, "YaRHT2", "Maps exported to\n" + output_dir);
}
