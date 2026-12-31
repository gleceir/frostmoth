/*
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <QColor>
#include <QPainterPath>
#include <QRectF>

class QPainter;
class QPalette;

// Frostmoth: Rime's horizontal tab row, as in Aside: flat tabs whose selected one is a lighter pill, with a faint rim
// and a soft lit line below it, and the pinned tabs as icons in one rounded tray. The numbers are Rime's
// (tab-row-polish.patch, frame_chip_colors.cc and aside_metrics.h).
namespace Ladybird::RimeTabStyle {

// The row is 42 px tall, and each tab's pill starts 4 px below its top and is 33 px tall.
constexpr int ROW_HEIGHT = 42;
constexpr int PILL_TOP = 4;
constexpr int PILL_HEIGHT = 33;
constexpr int PILL_BOTTOM_INSET = ROW_HEIGHT - PILL_TOP - PILL_HEIGHT;
constexpr qreal PILL_RADIUS = 8;
// What sits on the row beside the tabs, such as the window controls and the mark, is centered on it.
constexpr int ROW_CENTER = ROW_HEIGHT / 2;

// A tab's favicon sits this far inside its pill.
constexpr int FAVICON_INSET = 10;

// Each pinned tab is a slot of this width in the tray, which reaches a pixel past the outer slots, so 9 px past the
// outer favicons. The tray stands this far apart from the tabs after it.
constexpr int PINNED_SLOT_WIDTH = 32;
constexpr qreal PINNED_TRAY_OVERHANG = 1;
constexpr int PINNED_TRAY_TRAILING_GAP = 6;

// The New Tab button is a dim plus with no background at rest. Under the pointer, a faint square shows behind it, with
// the tabs' corners, and the plus brightens.
constexpr int NEW_TAB_BUTTON_SIZE = 32;
constexpr qreal NEW_TAB_BUTTON_RADIUS = PILL_RADIUS;
constexpr qreal NEW_TAB_ICON_OPACITY = 0.4;
constexpr qreal NEW_TAB_ICON_HOVERED_OPACITY = 0.73;
// A wash of a control's own foreground color: 8% under the pointer, 14% pressed.
constexpr qreal CONTROL_HOVER_ALPHA = 0x14 / 255.0;
constexpr qreal CONTROL_PRESSED_ALPHA = 0x24 / 255.0;

// The washes of white that tabs and the pinned tray are drawn in over the row.
enum class Chip {
    PinnedTray,
    PinnedTile,
    PinnedTabHovered,
    HoveredTab,
    SelectedTab,
};
QColor chip_color(QPalette const&, Chip);

// A tab's title: brightest on the selected tab, dimmer on the others, and between the two on a hovered one.
QColor title_color(QPalette const&, bool selected, qreal hover_progress, bool window_is_active);

QPainterPath pill_path(QRectF const&);

// The selected tab's lit line, the pill's shape a pixel lower, outside the pill. Paint it before the pill.
void paint_selected_tab_lit_line(QPainter&, QPainterPath const& pill, QPalette const&);
// The selected tab's rim, inside its edge and a little brighter along its top. Paint it after the pill.
void paint_selected_tab_rim(QPainter&, QPainterPath const& pill, QPalette const&);

// The tray behind the pinned tabs, with its own rim and lit line.
void paint_pinned_tray(QPainter&, QRectF const& tray, QPalette const&);

// The rim of a chip that reads as a button, such as a pinned tile in the sidebar: one pixel wide inside its edge, as the
// pinned tray's is.
void paint_chip_rim(QPainter&, QPainterPath const& chip, QPalette const&);

}
