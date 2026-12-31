/*
 * Adapted from Rime's window_backdrop_win.h and winui_backdrop_win.h.
 *
 * You can use, redistribute, and/or modify this source code under the terms of the GPL-3.0 license, as Rime's.
 */

#pragma once

#include <AK/Windows.h>

#include <QColor>

// Frostmoth: the material behind a translucent browser window. As in Rime, it is Aside's acrylic: WinUI's
// DesktopAcrylicController, from the Windows App SDK runtime installed on the system, which keeps drawing while the
// window is inactive. Without that runtime, it is DWM's acrylic.
namespace Ladybird::WindowBackdrop {

enum class Material {
    None,
    WinUIAcrylic,
    DwmAcrylic,
};

// Whether Windows can draw a material behind the client area. DWM system backdrops arrived in Windows 11 22H2.
bool is_supported();

// Puts the material behind the window, or follows a change between dark and light. Cheap when nothing changed.
//
// WinUI's acrylic lies above what the window paints into itself, as anything the Desktop Window Manager composes for a
// window does, so the window has to show its content in a layer above it. Without layers, it takes DWM's acrylic.
Material attach(HWND, bool dark, bool allow_winui);

// Takes the material away before the window goes.
void detach(HWND);

// The color the window paints over its material, standing in for the opaque background.
QColor tint(HWND, bool dark, QColor const& background);

}
