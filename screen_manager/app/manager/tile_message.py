"""The state message of one tile, made in the order it is read here: what Home Assistant says of its entity, what the card
of its kind needs beside that, and what only a screen whose hello asks for it gets. What a kind needs from the network is
read before the message is made; everything else is a look at what the app holds. tests/test_scaling.py, and the tests of
each kind (test_media_card.py, test_vacuum_card.py, test_todo_feed.py, ...), hold what comes out."""
import hashlib
import time

import camera_card
import catalogue
import cover_groups
import energy_history
import ha_catalogue
import header_bar
import light_groups
import live_stream
import media_library
import rest_mosaic
import scene_light
import speakers
import tile_icons
import vacuum_card
import vacuum_live
import vacuum_notices
from core import (alarm_extras, drawn_controls, ENERGY_TILE, extras, FAVORITE_KINDS, forecast_kinds, lock_extras,
    MEDIA_TAKEOVER_FEATURE, state_message, takes_page, WEATHER_WEEK)
from i18n import screen_t

FORECAST_SECONDS = 1800


def row_icon(eid, state, attrs, entry):
    """Codepoint of the icon Home Assistant shows for a row of a light's effects page, when the screen's fonts carry it."""
    return tile_icons.ha_icon(attrs) or tile_icons.default_glyph(eid, state, attrs, entry)


async def nothing():
    return []


class TileMessage:
    def __init__(self, manager, index, tile, lamps=False, features=None, inbox=None, grid=None):
        self.manager, self.ha, self.grid = manager, manager.ha, grid
        self.index, self.tile, self.inbox = index, tile, inbox
        self.entity, self.options = tile['entity'], tile.get('options') or {}
        self.domain = self.entity.split('.')[0]
        self.lamps, self.features = lamps, features
        self.states, self.words = self.ha.states, getattr(self.ha, 'state_words', None)
        self.entry = manager.registry_index().get(self.entity)
        # A vacuum's card also reads selects and the battery sensor of its device (app 0.2.46), a cover's card its battery
        # (0.2.58), a light's its presets.
        self.device = manager.device_entries(self.entity) if self.domain in ('vacuum', 'cover', 'light') else None
        self.menu = None       # a player's speakers and inputs (speakers.py)
        self.message = None

    async def build(self):
        self.follow_speaker()
        self.name_favorite()
        self.message = state_message(self.index, self.tile, self.states, await self.card(),
                                     precision=header_bar.precision_of(self.entry) if self.domain == 'sensor' else None,
                                     entry=self.entry, units=getattr(self.ha, 'units', None), week=self.says(WEATHER_WEEK))
        self.controls()
        self.takeover()
        # A camera tile set to Live: pace 0 to a screen that streams, the default pace to any other (live_stream.live_pace).
        live_stream.live_pace(self.message, self.tile, self.features)
        self.player()
        self.add({'w': ha_catalogue.screen_word(self.entity, self.message['state'], self.state.get('attributes'), self.entry,
                                                self.words)})   # the word where the screen would show the raw state (0.2.58+)
        # A select's options in Home Assistant's words, for its card; the screen still sends the options themselves.
        self.add({'ol': ha_catalogue.option_words(self.entity, (self.message.get('a') or {}).get('options'),
                                                  self.state.get('attributes'), self.entry, self.words)})
        self.members()
        self.keypad()
        # A second line set to a value of this entity (app 0.2.105): the finished line, or seconds for a moment in
        # time. The other three settings live in the option itself, so the screen keeps drawing them without us.
        self.add(ha_catalogue.subtitle_message(self.tile, self.state, getattr(self.ha, 'units', None), self.entry, self.words),
                 empty=True)
        self.history()
        return self.message

    # ----- What a screen draws -----
    def says(self, feature):
        """Whether the screen's hello names it: what an older screen would not know what to do with."""
        return self.features is not None and feature in self.features

    def takes(self, feature):
        """As says(), and yes for the editor's preview, which runs the newest firmware."""
        return self.features is None or feature in self.features

    @property
    def caps(self):
        sender = self.manager.page_senders.get(self.inbox) if self.inbox else None
        return getattr(sender, 'caps', None)

    @property
    def state(self):
        return self.states.get(self.entity, {})

    def add(self, values, empty=False):
        """Fields of the tile's `x`; one without a value stays away, unless it says something by being empty."""
        values = {key: value for key, value in values.items() if value or empty}
        if values:
            self.message.setdefault('x', {}).update(values)

    # ----- Before the message -----
    def follow_speaker(self):
        """A player that plays on a speaker of its library through this app shows that speaker, under its own name."""
        if self.domain != 'media_player' or not self.takes(speakers.FEATURE):
            return
        self.menu = self.manager.speaker_menu(self.entity)
        if self.menu['target']:
            self.states = self.manager.following_states(self.entity, self.menu['target'])

    @property
    def favorite(self):
        return self.domain == 'media_player' and self.options.get('display') == 'favorite'

    def name_favorite(self):
        """A favourite (app 0.4.42) is named after what it plays until it is given a name of its own."""
        if self.favorite and not self.tile.get('name') and isinstance(self.options.get('play'), dict):
            self.tile = {**self.tile, 'name': self.options['play'].get('title') or ''}

    async def card(self):
        """What the card of its kind shows beside the state (`x`), None where there is nothing."""
        extra = await self.common()
        more = {}
        if self.domain == 'vacuum':
            ha_catalogue.chip_words(extra, self.entity, self.ha.states, self.device, self.words)
            more = {'vc': self.vacuum()}
            if self.takes(vacuum_notices.FEATURE):
                more['nt'] = vacuum_notices.fitted(self.manager.robot_notices(self.entity, (extra or {}).get('room')), [extra, more])
        elif self.domain == 'scene' and self.options.get('display') in scene_light.DISPLAYS and self.takes(scene_light.FEATURE):
            more = {'sc': await self.manager.scene_light(self.entity)}
        elif self.domain == 'camera':
            # A camera's keys and its panel (camera_card.py).
            more = {'cc': self.manager.camera_block(self.tile) if self.takes(camera_card.FEATURE) else None}
        elif self.domain == 'calendar':
            return {**(extra or {}), 'cal': await self.manager.calendar_extras(self.tile, self.features, self.caps)}
        elif self.domain == 'todo':
            more = {'todo': self.manager.todo_extras(self.tile, self.features, self.caps)}
        elif self.entity in energy_history.TILES and self.says(energy_history.FEATURE):
            # Used today and Solar today (module energy_history): today's hours.
            return {**(extra or {}), 'et': await self.manager.energy_today(self.entity)}
        elif self.energy_device and energy_history.device_for(self.manager.energy_prefs(), self.entity):
            more = {'eh': 1}
        more = {key: value for key, value in more.items() if value}
        return {**(extra or {}), **more} if more else extra

    @property
    def energy_device(self):
        """A device of the Energy settings opens its energy history where the screen draws it (module energy_history)."""
        return self.domain == 'sensor' and self.says(energy_history.FEATURE)

    async def common(self):
        """What core.extras reads for every kind, from what the app holds of the house."""
        daily, hourly = await self.forecasts()
        manager, energy, light = self.manager, self.entity == ENERGY_TILE, self.domain == 'light'
        if (energy or self.energy_device) and hasattr(self.ha, 'request'):
            await manager.load_energy_prefs()
        return extras(self.tile, self.states, daily, getattr(self.ha, 'time_zone', None), hourly, device=self.device,
                      energy=manager.energy_prefs() if energy else None,
                      home_name=getattr(self.ha, 'location_name', '') if energy else '',
                      energy_labels=manager.power_labels() if energy else None,
                      entries=manager.registry_index() if light or self.options.get('display') == 'map' else None,
                      # A light's effects page (app 0.2.83) names the device's selects and numbers as Home Assistant does,
                      # with its icons.
                      words=self.words if light else None, icon_of=row_icon if light else None,
                      device_name=manager.device_name_of(self.entity) if light else None,
                      # A screen that draws the weather card's week takes seven days and 48 hours.
                      week=self.says(WEATHER_WEEK))

    async def forecasts(self):
        """(daily, hourly) of a weather entity, kept for half an hour; the hourly one feeds the card's next hours (0.2.23+).
        Only the forecasts the entity offers: asking Buienradar for hourly ones logged an error in Home Assistant every
        half hour. What it lacks is kept as empty, so the cache still counts its age."""
        if self.domain != 'weather' or not hasattr(self.ha, 'forecast'):
            return None, None
        kinds = forecast_kinds(self.ha.states.get(self.entity, {}).get('attributes', {}))
        kept, cached = self.manager.forecasts, self.manager.cached
        daily = await cached(kept, self.entity, FORECAST_SECONDS,
                             (lambda: self.ha.forecast(self.entity)) if 'daily' in kinds else nothing)
        hourly = await cached(kept, (self.entity, 'hourly'), FORECAST_SECONDS,
                              (lambda: self.ha.forecast(self.entity, 'hourly')) if 'hourly' in kinds else nothing)
        return daily, hourly

    def vacuum(self):
        """The card of the module (vacuum_card.py): its map, its rooms, its routines and why it stopped."""
        card = self.manager.vacuum_block(self.entity, self.device) if self.says(vacuum_card.FEATURE) else None
        if not card or not isinstance(card.get('map'), dict):
            return card
        mark = ahead = card['map']['m']
        own, at = self.manager.own_maps.of(self.entity), self.robot_at()
        if own:
            # A floor plan of one's own (vacuum_picture.py) is another picture. A screen that does not draw the robot
            # itself gets it in the picture, anew with each map.
            changed = '' if at or not self.inbox else hashlib.sha1(mark.encode()).hexdigest()[:8]
            mark, ahead = self.manager.own_maps.mark(own) + changed, None
        elif at:
            # The screen draws the robot itself; its map then comes without a robot on it, which is another picture.
            mark = mark[:39] + '~'
            ahead = mark.rstrip('~')   # what the screen will ask for
        # The map read ahead, so the card that opens only waits for its own size (vacuum_map_warm).
        if ahead:
            self.manager.snapshots.vacuum_warm(card['map']['e'], ahead)
        return {**card, 'map': {**card['map'], 'm': mark}, **({'at': at} if at else {})}

    def robot_at(self):
        """The robot's place on its map, for a screen that draws it there itself (vacuum_live.py)."""
        if not self.says(vacuum_live.FEATURE):
            return None
        robots = self.manager.robots
        if self.inbox:
            at = robots.shown(self.inbox, self.entity)
            self.manager.robots_told[(self.inbox, self.entity)] = at is not None
            return at
        # The editor: where it is as far as it is known, nothing is asked.
        return robots.at(self.entity) if self.manager.own_maps.of(self.entity) else None

    # ----- On the message -----
    def controls(self):
        """The controls the tile draws. A media player at rest keeps those it had while it played (GitHub #88): what it
        draws is cut to the widest features it reported, and the screen fades what it lacks right now."""
        self.widest = self.widest_features()
        said = self.message['a']
        if self.domain != 'media_player' or self.widest == said.get('supported_features', 0):
            drawn_controls(self.message, self.features)
            return
        reported = said.get('supported_features')
        said['supported_features'] = self.widest
        drawn_controls(self.message, self.features)
        if reported is None:
            said.pop('supported_features')
        else:
            said['supported_features'] = reported

    def takeover(self):
        """A player over the whole page takes the page over (docs/MEDIA_SHOW.md)."""
        if self.domain == 'media_player' and not self.favorite and takes_page(self.options, self.grid, self.features, MEDIA_TAKEOVER_FEATURE):
            self.message.setdefault('o', {}).update(size='full', takeover=True)

    def widest_features(self):
        players, attributes = self.manager.players, self.state.get('attributes') or {}
        widest = 0
        if self.domain == 'media_player':
            # A card that follows a speaker draws the speaker's keys, and leaves the player's own memory as it was.
            following = self.menu and self.menu['target']
            widest = media_library.features_of(attributes) if following else players.note(self.entity, attributes)
        if players.dirty:
            players.save()
        return widest

    def player(self):
        """The speaker, shuffle, repeat, the cover's colours and the library (firmware 0.24.0+)."""
        if self.domain != 'media_player' or not self.takes(media_library.FEATURE):
            return
        manager, attributes = self.manager, self.state.get('attributes') or {}
        more = media_library.player_extras(attributes, self.widest, manager.player_ground(self.entity, attributes),
                                           manager.player_browsable(self.entity, self.widest))
        if self.menu is not None:
            # The menu's rows replace source_list: a Sonos's inputs go behind their own key, never in the pill.
            more.pop('so', None)
            more.pop('sl', None)
            more.update(speakers.extras(self.menu))
        self.add(more, empty=True)
        if self.favorite:
            self.add(self.favorite_plays(attributes), empty=True)
        # A cover tile of a player at rest: the covers of its library, as a mosaic the screen asks for by its mark.
        if rest_mosaic.wants(self.options) and rest_mosaic.at_rest(self.states.get(self.entity)):
            pool = manager.rest_pool(self.entity, self.widest)
            if pool:
                self.add({'pic': rest_mosaic.mark(pool, rest_mosaic.step_at(time.time()))}, empty=True)
                manager.resting.add(self.entity)

    def favorite_plays(self, attributes):
        """What a favourite (firmware 0.24.0) plays, on which speaker, and whether it plays now."""
        play = self.options.get('play') or {}
        kind = play.get('class') or 'music'
        now = attributes if self.state.get('state') in ('playing', 'paused') else {}
        started = self.manager.started.get(self.entity) if media_library.holds_media(self.states.get(self.entity)) else None
        word = screen_t(f'addon.screen.media.{kind}') if kind in FAVORITE_KINDS else ''
        return media_library.favorite_extras(play, self.options.get('speaker'), now, started, word)

    def members(self):
        """The lights of a light group for its lamp page (app 0.3.16) and the covers of a cover group for its page
        (firmware 0.57.0)."""
        if self.lamps and self.domain == 'light':
            self.add({'lamps': light_groups.lamps(self.entity, self.ha.states)})
        if self.domain == 'cover' and self.says(cover_groups.FEATURE):
            self.add({'covers': cover_groups.covers(self.entity, self.ha.states)})

    def keypad(self):
        """What a code or a key needs: an alarm's and a lock's keypad, and what Home Assistant refused; a remote's keys
        (firmware 0.22.0) as its integration takes them."""
        if self.domain == 'alarm_control_panel':
            self.add(alarm_extras(self.state, self.entry), empty=True)
            refused = getattr(self.ha, 'alarm_refusals', {}).get(self.entity)
            if refused and time.time() < refused['until']:
                self.add({'af': refused['af']}, empty=True)
        elif self.domain == 'lock':
            self.add(lock_extras(self.entry), empty=True)
        elif self.domain == 'remote':
            self.add({'keys': catalogue.remote_keypad((self.entry or {}).get('platform'))})

    def history(self):
        """A sensor's graph, as the background task last read it; one that is not there yet is asked for."""
        if self.domain != 'sensor' or not hasattr(self.ha, 'history'):
            return
        hours = self.tile.get('options', {}).get('history_hours', 24)
        kept = self.manager.histories.get((self.entity, hours))
        if kept is None:
            self.manager.history_wake.set()
        else:
            self.message['history'] = {'hours': hours, 'values': kept[1]}
