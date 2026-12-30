#!/usr/bin/env python3
# Takes the Central Icon System icons (https://centralicons.com, a licensed
# pack) that Frostmoth uses in place of Ladybird's toolbar, menu and panel
# icons, from Central's npm package.
#
# Central is licensed to Frostmoth's owner. The raw SVGs must not be
# redistributed, so they stay out of git, in Build/central/svg. Only the
# generated UI/Qt/CentralIcons.cpp is committed.
#
# Usage:
#   python -I Meta/Frostmoth/central_icons.py --npm <central-icons-react-all-*.tgz>
#   python -I Meta/Frostmoth/central_icons.py
#
# --npm takes the SVGs from Central's @central-icons-react/all package
# (installing it needs CENTRAL_LICENSE_KEY); it holds every variant, so nothing
# is downloaded. Either way the script then writes UI/Qt/CentralIcons.cpp from
# the SVGs in Build/central/svg.
#
# Ladybird draws each icon as the centerline of its lines on a 16 unit canvas,
# with its own stroke width, so every Central drawing is scaled from Central's
# 24 unit grid to 16 and written as one SVG path: circles become two arcs, and
# a filled dot becomes a line of almost no length, which Ladybird's round caps
# draw as a dot. A filled shape can't be drawn that way and stops the script.

import argparse
import math
import re
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SVG_DIR = ROOT / 'Build' / 'central' / 'svg'
OUTPUT = ROOT / 'UI' / 'Qt' / 'CentralIcons.cpp'
ICON_H = ROOT / 'UI' / 'Qt' / 'Icon.h'

CENTRAL_GRID = 24
LADYBIRD_CANVAS = 16
SCALE = LADYBIRD_CANVAS / CENTRAL_GRID

# The variant Rime uses: outlined, round joins, a corner radius of 2 and the
# 1.5 unit stroke (on Central's 24 unit grid).
VARIANT = 'round-outlined-radius-2-stroke-1.5'

# Ladybird's ChromeIcon -> the Central icon that means the same. None keeps
# Ladybird's drawing: the reload icon that turns into a stop icon, the moving
# site settings icon and the window buttons. A ChromeIcon missing here also
# keeps Ladybird's, so icons Ladybird adds keep working until they're mapped.
LADYBIRD_TO_CENTRAL = {
    'Back': 'chevron-left', 'Forward': 'chevron-right',
    'Reload': None, 'Stop': None,
    'Home': 'home', 'NewTab': 'plus-large', 'AllTabs': 'browser-tabs',
    'Close': 'cross-large', 'TabClose': 'cross-large',
    'Bookmarks': 'folder-bookmarks',
    # Ladybird fills the star's outline for the filled star, so both take one shape.
    'Star': 'star', 'StarFilled': 'star',
    'Search': 'magnifying-glass', 'Globe': 'globe', 'Network': 'globe',
    'Folder': 'folder-1', 'Document': 'file-text', 'Image': 'images-1',
    'Compositor': 'layers-two', 'Hub': 'browser-window',
    'Download': 'arrow-inbox', 'Pause': 'pause',
    # Central's mute is drawn filled; volume-off is the same speaker as volume-full, in lines.
    'Volume': 'volume-full', 'VolumeMuted': 'volume-off',
    'ChevronUp': 'chevron-top', 'ChevronDown': 'chevron-bottom',
    'DoubleChevronRight': 'chevron-double-right',
    'ContentBlocking': 'shield', 'Moon': 'moon',
    'SiteSettings': None,
    'Microphone': 'microphone', 'Camera': 'video', 'Display': 'share-screen',
    'Location': 'map-pin', 'Notifications': 'bell', 'Person': 'user',
    'Passkey': 'passkeys', 'SecurityKey': 'usb',
    'CheckCircle': 'check-circle', 'Warning': 'exclamation-triangle',
    'Feedback': 'bubble-text', 'Extensions': 'puzzle',
    'ExternalLink': 'square-arrow-top-right', 'ZoomOut': 'zoom-out',
    # Ladybird mirrors the left sidebar's icon for the right one.
    'Sidebar': 'sidebar-simple-left-wide', 'SidebarRight': 'sidebar-simple-left-wide',
    'WindowMinimize': None, 'WindowMaximize': None, 'WindowRestore': None, 'WindowClose': None,
}

# Where the npm package names an icon differently from Central's Figma file.
NPM_NAMES = {'check-circle': 'circle-check', 'images-1': 'images-1-alt'}


def _key(name):
    """A name reduced to compare: lowercase letters and digits, without the
    Icon prefix the package puts on every name."""
    key = re.sub(r'[^a-z0-9]', '', name.lower())
    return key[4:] if key.startswith('icon') else key


def central_names():
    return sorted({name for name in LADYBIRD_TO_CENTRAL.values() if name})


def import_npm(tgz):
    """Writes the mapped icons' SVGs into Build/central/svg. The package keeps
    every variant's inner SVG in icons/index.mjs, keyed
    "<join>-<fill>-radius-<r>-stroke-<s>/Icon<Name>"."""
    with tarfile.open(tgz) as tar:
        text = tar.extractfile('package/icons/index.mjs').read().decode('utf-8')
    icons = {}
    for m in re.finditer(r'"%s/(Icon\w+)":\'([^\']*)\'' % re.escape(VARIANT), text):
        icons.setdefault(_key(m.group(1)), m.group(2))
    if not icons:
        sys.exit('error: %s has no %s icons' % (tgz, VARIANT))
    found = {n: icons.get(_key(NPM_NAMES.get(n, n))) for n in central_names()}
    missing = [n for n, body in found.items() if not body]
    if missing:
        sys.exit('error: %s has no %s drawing for %s' % (tgz, VARIANT, ', '.join(missing)))
    SVG_DIR.mkdir(parents=True, exist_ok=True)
    for old in SVG_DIR.glob('*.svg'):
        if old.stem not in found:
            old.unlink()  # No longer mapped.
    for name, body in found.items():
        svg = ('<svg width="24" height="24" viewBox="0 0 24 24" fill="none" '
               'xmlns="http://www.w3.org/2000/svg">\n%s\n</svg>\n' % body)
        (SVG_DIR / (name + '.svg')).write_text(svg, encoding='utf-8', newline='\n')
    print('wrote %d Central SVGs (%s) to %s' % (len(found), VARIANT, SVG_DIR))


_TOKEN = re.compile(r'[A-Za-z]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?')
_ATTR = re.compile(r'([\w-]+)="([^"]*)"')
# How many numbers each command takes, and which of them are flags or radii
# that scale differently: arcs keep their rotation and flags.
_ARGS = {'M': 2, 'L': 2, 'H': 1, 'V': 1, 'C': 6, 'S': 4, 'Q': 4, 'T': 2, 'A': 7, 'Z': 0}


def _fmt(value):
    # Two decimals are a hundredth of an icon pixel, and drop the stray digits
    # some drawings have (12.0009 for 12), which Ladybird would fit to pixels
    # as a line just off the middle.
    text = ('%.2f' % value).rstrip('0').rstrip('.')
    return '0' if text in ('-0', '') else text


def scale_path(d, name):
    """d scaled from Central's grid to Ladybird's canvas."""
    out = []
    tokens = _TOKEN.findall(d)
    i = 0
    command = None
    while i < len(tokens):
        if tokens[i].isalpha():
            command = tokens[i]
            i += 1
            out.append(command)
            if command.upper() == 'Z':
                continue
        if command is None or command.upper() not in _ARGS:
            sys.exit('error: %s uses the path command %r' % (name, command))
        count = _ARGS[command.upper()]
        args = [float(t) for t in tokens[i:i + count]]
        if len(args) != count:
            sys.exit('error: %s has a short %s command' % (name, command))
        i += count
        if command.upper() == 'A':
            rx, ry, rotation, large, sweep, x, y = args
            parts = [_fmt(rx * SCALE), _fmt(ry * SCALE), _fmt(rotation), str(int(large)), str(int(sweep)),
                     _fmt(x * SCALE), _fmt(y * SCALE)]
        else:
            parts = [_fmt(a * SCALE) for a in args]
        out.append(' '.join(parts))
        # More numbers after a moveto continue as linetos, which the next
        # round of the loop reads with the same command letter.
        if command == 'M':
            command = 'L'
        elif command == 'm':
            command = 'l'
    return re.sub(r' ?([A-Za-z]) ?', r'\1', ' '.join(out)).strip()


def element_path(tag, attrs, name):
    """One SVG element as path data on Central's grid."""
    filled = attrs.get('fill', 'none') != 'none'
    stroked = attrs.get('stroke', 'none') != 'none'
    if tag == 'path':
        if filled and not stroked:
            sys.exit('error: %s is drawn filled, which Ladybird\'s icons can\'t show; map another icon' % name)
        return attrs['d']
    if tag == 'circle':
        cx, cy, r = (float(attrs[k]) for k in ('cx', 'cy', 'r'))
        if filled and not stroked:
            if r > 1.25:
                sys.exit('error: %s has a filled circle of radius %g' % (name, r))
            # A dot: Ladybird's round caps draw it at the width of its lines.
            return 'M%s %sv.015' % (_fmt(cx), _fmt(cy))
        return ('M%s %sA%s %s 0 1 1 %s %sA%s %s 0 1 1 %s %sZ'
                % (_fmt(cx - r), _fmt(cy), _fmt(r), _fmt(r), _fmt(cx + r), _fmt(cy),
                   _fmt(r), _fmt(r), _fmt(cx - r), _fmt(cy)))
    sys.exit('error: %s has a <%s>, which this script doesn\'t convert' % (name, tag))


def icon_path(name):
    svg = (SVG_DIR / (name + '.svg')).read_text(encoding='utf-8')
    parts = []
    for tag, body in re.findall(r'<(path|circle|rect|line|polyline|polygon|ellipse)\b([^>]*)/?>', svg):
        parts.append(scale_path(element_path(tag, dict(_ATTR.findall(body)), name), name))
    if not parts:
        sys.exit('error: %s has nothing to draw' % name)
    return ''.join(parts)


def chrome_icons():
    """The ChromeIcon names, in Icon.h's order."""
    text = ICON_H.read_text(encoding='utf-8')
    body = text.split('enum class ChromeIcon {', 1)[1].split('};', 1)[0]
    return re.findall(r'^\s*(\w+),', body, re.M)


def write_cpp():
    icons = chrome_icons()
    unknown = sorted(set(LADYBIRD_TO_CENTRAL) - set(icons))
    if unknown:
        sys.exit('error: Icon.h has no ChromeIcon %s' % ', '.join(unknown))
    paths = {name: icon_path(name) for name in central_names()}
    lines = [
        '/*',
        ' * Generated by Meta/Frostmoth/central_icons.py from the Central Icon System',
        ' * (https://centralicons.com), licensed to Frostmoth\'s owner. Do not edit.',
        ' *',
        ' * SPDX-License-Identifier: BSD-2-Clause',
        ' */',
        '',
        '#include <UI/Qt/CentralIcons.h>',
        '',
        'namespace Ladybird {',
        '',
    ]
    for name in sorted(paths):
        constant = 'CENTRAL_' + re.sub(r'[^A-Z0-9]', '_', name.upper())
        lines.append('static constexpr auto %s = "%s"sv;' % (constant, paths[name]))
    lines += ['', 'Optional<StringView> central_icon_path(ChromeIcon icon)', '{', '    switch (icon) {']
    unmapped = []
    for icon in icons:
        central = LADYBIRD_TO_CENTRAL.get(icon)
        if central is None:
            unmapped.append(icon)
            continue
        constant = 'CENTRAL_' + re.sub(r'[^A-Z0-9]', '_', central.upper())
        lines += ['    case ChromeIcon::%s:' % icon, '        return %s;' % constant]
    if unmapped:
        lines += ['    // Ladybird\'s own drawings.']
        lines += ['    case ChromeIcon::%s:' % icon for icon in unmapped]
        lines += ['        return {};']
    lines += ['    }', '    return {};', '}', '', '}', '']
    OUTPUT.write_text('\n'.join(lines), encoding='utf-8', newline='\n')
    print('wrote %s: %d of %d icons from Central' % (OUTPUT.relative_to(ROOT), len(icons) - len(unmapped), len(icons)))
    new = [icon for icon in icons if icon not in LADYBIRD_TO_CENTRAL]
    if new:
        print('note: not mapped yet, so still Ladybird\'s: %s' % ', '.join(new))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--npm', type=Path,
                        help="take the SVGs from Central's npm tarball (central-icons-react-all-*.tgz) first")
    args = parser.parse_args()
    if args.npm:
        import_npm(args.npm)
    write_cpp()


if __name__ == '__main__':
    main()
