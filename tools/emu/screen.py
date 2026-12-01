"""What a saved frame shows: one colour, the kernel's own drawing, or something else.

The kernel draws the Apple logo and its progress bar (video console), the XNU console text, and the diagnostics screens
of `diagnostics/switch` (the "XNU VM INITIALIZED" band, the HUD, the panic page), so a frame with colours in it is not
yet a frame a user-space process drew. "gui-candidate" is whatever none of the three describes. It is a heuristic
from the frame alone; the thresholds are not measured on a real home screen, and the measures are printed so they can
be tuned against one.
"""

from collections import Counter

BLANK = 'blank'
LOGO = 'boot-logo'
DIAGNOSTICS = 'kernel-diagnostics'
TEXT = 'console-text'
CANDIDATE = 'gui-candidate'

# diagnostics/switch/SwitchDiagDisplay.h, plus the black of the framebuffer that nothing has written. The header's
# values are 0xAARRGGBB or 0xAABBGGRR depending on the scanout format, so a colour counts in both channel orders.
DIAGNOSTIC_COLOURS = (0xFF20140C, 0xFF70FF70, 0xFF7070FF, 0xFFFFFFFF)
BLANK_SHARE = 0.001  # of the pixels that differ from the commonest colour
LOGO_BOX = 0.25  # of the frame: the logo and its bar are small
LOGO_OFFSET = 0.1  # of the width and the height: they sit in the middle
GREY_SHARE = 0.99  # of the drawn pixels: the logo is white on black, grey after anti-aliasing
FLAT_COLOURS = 6  # the console font is not anti-aliased: text in any tint is a handful of flat colours
TEXT_DENSITY = 0.35  # drawn pixels per pixel of their bounding box: text is sparse, a colour block is not


def _palette() -> frozenset[bytes]:
    colours = {bytes(3)}
    for value in DIAGNOSTIC_COLOURS:
        rgb = bytes((value >> 16 & 255, value >> 8 & 255, value & 255))
        colours.update((rgb, rgb[::-1]))
    return frozenset(colours)


PALETTE = _palette()


def _box(width: int, height: int, rgb: bytes, background: bytes) -> tuple[int, int, int, int]:
    """(left, top, right, bottom) of the pixels that are not the background, inclusive."""
    stride = width * 3
    empty = background * width
    left, right, top, bottom = width, -1, height, -1
    for y in range(height):
        row = rgb[y * stride : (y + 1) * stride]
        if row == empty:
            continue
        first = next(x for x in range(width) if row[x * 3 : x * 3 + 3] != background)
        last = next(x for x in range(width - 1, -1, -1) if row[x * 3 : x * 3 + 3] != background)
        left, right = min(left, first), max(right, last)
        top, bottom = min(top, y), max(bottom, y)
    return left, top, right, bottom


def classify(width: int, height: int, rgb: bytes) -> tuple[str, str]:
    """(kind, the measures behind it) for one frame of width x height RGB pixels."""
    counts = Counter(rgb[i : i + 3] for i in range(0, len(rgb), 3))
    background, commonest = counts.most_common(1)[0]
    drawn = width * height - commonest
    share = drawn / (width * height)
    measures = f'{len(counts)} colours, {share:.2%} off the commonest'
    if share < BLANK_SHARE:
        return BLANK, measures
    left, top, right, bottom = _box(width, height, rgb, background)
    box = (right - left + 1) * (bottom - top + 1)
    grey = sum(n for c, n in counts.items() if c != background and c[0] == c[1] == c[2]) / drawn
    offset_x = abs((left + right + 1) / 2 / width - 0.5)
    offset_y = abs((top + bottom + 1) / 2 / height - 0.5)
    measures += f', box {box / (width * height):.1%} of the frame, {drawn / box:.0%} filled, {grey:.0%} grey'
    if set(counts) <= PALETTE:
        return DIAGNOSTICS, measures
    if box / (width * height) <= LOGO_BOX and grey >= GREY_SHARE and max(offset_x, offset_y) <= LOGO_OFFSET:
        return LOGO, measures
    if len(counts) - 1 <= FLAT_COLOURS and drawn / box <= TEXT_DENSITY:
        return TEXT, measures
    return CANDIDATE, measures
