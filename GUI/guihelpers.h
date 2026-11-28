#ifndef GUIHELPERS_H
#define GUIHELPERS_H

#include <QPixmap>
#include <QPainter>
#include <QImage>
#include <QLabel>
#include <QGroupBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QApplication>

#include "GUI/hexspin.h"

namespace GuiHelpers
{
    // image on a checkerboard background (to see transparency)
    inline QPixmap checkerboard(const QImage &img, int scale = 1)
    {
        if (img.isNull()) return QPixmap();
        QImage out(img.width()*scale, img.height()*scale, QImage::Format_ARGB32);
        QPainter p(&out);
        const int c = 8;
        for (int y = 0; y < out.height(); y += c)
            for (int x = 0; x < out.width(); x += c)
                p.fillRect(x, y, c, c, ((x/c + y/c) % 2) ? QColor(205,205,215) : QColor(235,235,242));
        p.drawImage(QRect(0, 0, out.width(), out.height()), img);
        p.end();
        return QPixmap::fromImage(out);
    }

    // hex spin box with a status label behind it
    struct OffsetRow
    {
        HexSpin *spin;
        QLabel *status;
    };

    inline OffsetRow add_offset_row(QFormLayout *form, const QString &label, int value, const QString &tooltip)
    {
        QWidget *w = new QWidget;
        QHBoxLayout *l = new QHBoxLayout(w);
        l->setContentsMargins(0,0,0,0);
        HexSpin *spin = new HexSpin(w);
        spin->setPrefix("0x");
        spin->setValue(qMax(0, value));
        spin->setToolTip(tooltip);
        spin->setMinimumWidth(110);
        QLabel *status = new QLabel(w);
        status->setMinimumWidth(150);
        l->addWidget(spin);
        l->addWidget(status, 1);
        form->addRow(label, w);
        return OffsetRow{spin, status};
    }

    inline void set_status(QLabel *label, bool ok, const QString &text)
    {
        label->setText((ok ? QString::fromUtf8("✔ ") : QString::fromUtf8("✖ ")) + text);
        label->setStyleSheet(ok ? "color: #2e7d32;" : "color: #c62828;");
    }

    inline QString hex(int v)
    {
        return v < 0 ? QString("–") : QString("0x%1").arg(v, 6, 16, QChar('0')).toUpper().replace("0X", "0x");
    }
}

#endif // GUIHELPERS_H
