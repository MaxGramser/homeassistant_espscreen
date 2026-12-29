"""The circular frame for board metadata, matching components/smart_display/display_shape.h.

Only geometry lives here. Native widgets are drawn by the firmware and its WASM preview.
"""
import math


def home(width, height, edge, touch, line, mark, gap, row_gap):
    radius = max(0, min(width, height) // 2 - max(0, edge))

    def band(top, bottom):
        dy = max(abs(top - height // 2), abs(bottom - height // 2))
        half = math.floor(math.sqrt(radius * radius - dy * dy)) if dy < radius else 0
        return dict(x=width // 2 - half, y=top, w=2 * half, h=max(0, bottom - top))

    half = min(radius, touch * 3 // 2 + edge // 2)
    bottom = height // 2 + math.floor(math.sqrt(max(0, radius * radius - half * half)))
    footer = band(max(height // 2, bottom - touch), bottom)
    top = height // 2 - radius + touch * 2 // 5
    status = band(top, top + line)
    heading = band(top + line + row_gap, top + line + row_gap + max(line, mark))
    grid = band(heading['y'] + heading['h'] + gap, footer['y'] - gap)
    middle = height // 2
    half = max(0, min(middle - grid['y'], grid['y'] + grid['h'] - middle))
    grid = band(middle - half, middle + half)
    heading_y = status['y'] + status['h'] + (grid['y'] - status['y'] - status['h'] - heading['h']) // 2
    heading = band(heading_y, heading_y + heading['h'])
    return dict(status=status, heading=heading, grid=grid, footer=footer)


def board_frame(values):
    edge = int(values['GRID_MARGIN']) or 8
    page_bar = int(values['PAGE_BAR_H'])
    touch = max(page_bar, edge * 4)
    line = max(16, page_bar // 2)
    return home(int(values['PANEL_W']), int(values['PANEL_H']), edge, touch, line, line, edge, edge)
