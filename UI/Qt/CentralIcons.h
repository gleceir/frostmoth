/*
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Optional.h>
#include <AK/StringView.h>
#include <UI/Qt/Icon.h>

namespace Ladybird {

// Frostmoth: the Central Icon System drawing of an icon, on Ladybird's 16 unit icon canvas, or nothing to keep
// Ladybird's own. Generated into CentralIcons.cpp by Meta/Frostmoth/central_icons.py.
Optional<StringView> central_icon_path(ChromeIcon);

}
