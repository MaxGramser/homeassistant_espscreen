"""The pictures the app draws for a screen, in the colours of the screen's theme (docs/THEMES.md, "Pictures the app
draws"): the streets of a map and the floors of a robot's plan. Worked out from the few colours every theme has, so a
theme says nothing about maps and has one that is its own all the same. A screen without a theme keeps the standard
looks (map_card.LIGHT and DARK, vacuum_map.LIGHT and DARK)."""
import theming


def mix(colour, ground, share):
    """`share` per cent of a colour over a ground."""
    return sum(((colour >> at & 255) * share + (ground >> at & 255) * (100 - share) + 50) // 100 << at for at in (16, 8, 0))


class Inks:
    """A theme's colours by name, from what the editor gets of it as well (plugin_theme.Look.view)."""

    def __init__(self, view):
        self.key, own = view['key'], theming.standard()
        self.colors = {**{name.upper(): value for name, value in own['colors'].items()}, **view['colors']}
        self.states = {**own['states'], **view['states']}

    def of(self, role, dark):
        return self.colors[role][bool(dark)]

    def map_look(self, dark):
        """map_card's look."""
        role, state = lambda name: self.of(name, dark), self.states.__getitem__
        land, line, card, accent = role('PAGE'), role('LINE'), role('CARD'), role('ACCENT')
        water = mix(state('blue'), land, 28)
        return {'land': land, 'green': mix(state('green'), land, 18), 'water': water, 'water_line': water,
                'building': mix(role('INK'), land, 5), 'road': card, 'road_case': line, 'major': card,
                'major_case': mix(role('TICK'), line, 45), 'path': mix(line, land, 60), 'rail': role('TICK'), 'place': role('MUTED'),
                'halo': land, 'ink': role('INK'), 'muted': role('MUTED'), 'card': card, 'accent': accent, 'zone_fill': accent,
                'zone_alpha': 44 if dark else 30, 'zone_edge': accent, 'shadow': 0, 'shadow_alpha': 120 if dark else 60}

    def plan_look(self, dark, ground):
        """vacuum_map's look, over the ground the map stands on."""
        split = lambda colour: (colour >> 16, colour >> 8 & 255, colour & 255)
        rooms = [self.states[name] for name in ('blue', 'red', 'purple', 'orange', 'green', 'amber')]
        return {'rooms': tuple(split(mix(colour, ground, 34 if dark else 28)) for colour in rooms),
                'walls': split(self.of('INK_SOFT', dark)), 'mass': split(self.of('TICK', dark))}


def inks(view):
    """The Inks of a screen's theme (Plugins.theme_of), or None for a screen without one."""
    return Inks(view) if view else None
