/*
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Assertions.h>
#include <UI/Qt/RimeTabStyle.h>
#include <UI/Qt/Theme.h>

#include <QBrush>
#include <QPainter>
#include <QPalette>
#include <QPen>

namespace Ladybird::RimeTabStyle {

// The row is dark when its color is: a little white goes a long way on it, while a light row takes more.
static bool row_is_dark(QPalette const& palette)
{
    return Theme::chrome(palette).strip.lightnessF() < 0.5;
}

static QColor with_alpha(QColor color, int alpha)
{
    color.setAlpha(alpha);
    return color;
}

// The lit lines and rims: light on a dark row, dark on a light one.
static QColor polish_base(QPalette const& palette)
{
    return row_is_dark(palette) ? QColor(Qt::white) : QColor(Qt::black);
}

QColor chip_color(QPalette const& palette, Chip chip)
{
    auto dark = row_is_dark(palette);
    // Frostmoth: on a dark row, the chips are fainter than Rime's, so the selected tab's light title stays clear on it.
    auto alpha = [&] {
        switch (chip) {
        case Chip::PinnedTray:
        case Chip::PinnedTile:
            return dark ? 0x0E : 0x59;
        case Chip::PinnedTabHovered:
        case Chip::HoveredTab:
            return dark ? 0x16 : 0x80;
        case Chip::SelectedTab:
            return dark ? 0x22 : 0xE0;
        }
        VERIFY_NOT_REACHED();
    }();
    return with_alpha(Qt::white, alpha);
}

QColor title_color(QPalette const& palette, bool selected, qreal hover_progress, bool window_is_active)
{
    auto dark = row_is_dark(palette);
    QColor active = dark ? QColor(0xFA, 0xFA, 0xFA) : QColor(0x0F, 0x0F, 0x0F);
    QColor inactive = dark ? QColor(0xAF, 0xAF, 0xAF) : QColor(0x60, 0x60, 0x60);
    if (!window_is_active)
        return Theme::chrome(palette).muted;
    if (selected)
        return active;
    auto t = 0.5 * hover_progress;
    return QColor::fromRgbF(
        static_cast<float>(inactive.redF() + ((active.redF() - inactive.redF()) * t)),
        static_cast<float>(inactive.greenF() + ((active.greenF() - inactive.greenF()) * t)),
        static_cast<float>(inactive.blueF() + ((active.blueF() - inactive.blueF()) * t)));
}

QPainterPath pill_path(QRectF const& rect)
{
    QPainterPath path;
    path.addRoundedRect(rect, PILL_RADIUS, PILL_RADIUS);
    return path;
}

void paint_selected_tab_lit_line(QPainter& painter, QPainterPath const& pill, QPalette const& palette)
{
    painter.save();
    QPainterPath outside;
    outside.addRect(pill.boundingRect().adjusted(-2, -2, 2, 4));
    painter.setClipPath(outside.subtracted(pill), Qt::IntersectClip);
    painter.fillPath(pill.translated(0, 1), with_alpha(polish_base(palette), 0x1A));
    painter.restore();
}

void paint_selected_tab_rim(QPainter& painter, QPainterPath const& pill, QPalette const& palette)
{
    auto base = polish_base(palette);
    painter.save();
    // A stroke centered on the edge, whose outer half is clipped away.
    painter.setClipPath(pill, Qt::IntersectClip);
    painter.strokePath(pill, QPen(with_alpha(base, 0x08), 2));
    // A little more along the top edge.
    auto bounds = pill.boundingRect();
    painter.fillRect(QRectF(bounds.left(), bounds.top(), bounds.width(), 1), with_alpha(base, 0x04));
    painter.restore();
}

void paint_chip_rim(QPainter& painter, QPainterPath const& chip, QPalette const& palette)
{
    painter.save();
    // A stroke centered on the edge, whose outer half is clipped away.
    painter.setClipPath(chip, Qt::IntersectClip);
    painter.strokePath(chip, QPen(with_alpha(polish_base(palette), 0x0C), 2));
    painter.restore();
}

void paint_pinned_tray(QPainter& painter, QRectF const& tray, QPalette const& palette)
{
    auto base = polish_base(palette);
    auto path = pill_path(tray);
    painter.save();
    painter.setPen(Qt::NoPen);

    // The lit line just below the tray.
    {
        painter.save();
        QPainterPath outside;
        outside.addRect(tray.adjusted(-2, -2, 2, 4));
        painter.setClipPath(outside.subtracted(path), Qt::IntersectClip);
        painter.fillPath(path.translated(0, 1), with_alpha(base, 0x05));
        painter.restore();
    }

    painter.fillPath(path, chip_color(palette, Chip::PinnedTray));

    // The rim, one pixel wide inside the tray's edge.
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(with_alpha(base, 0x0C), 1));
    painter.drawRoundedRect(tray.adjusted(0.5, 0.5, -0.5, -0.5), PILL_RADIUS - 0.5, PILL_RADIUS - 0.5);
    painter.restore();
}

}
