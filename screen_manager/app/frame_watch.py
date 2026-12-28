"""The frame watch: every decoded WebRTC frame of a camera looked at before a screen gets it (docs/CAMERA.md, "Every frame
looked at"): corrupt ones left out, gaps and flashes counted, and on a bench the moment itself kept as JPEGs.
tests/test_camera_source.py"""
import asyncio
import collections
import logging
import os
from pathlib import Path
import time

LOG = logging.getLogger(__name__)

# The frame watch (FrameWatch): its line at most this often, only when something was counted, and its totals this often
# whatever they are, so a quiet log still says the watch runs.
FRAME_REPORT_SECONDS = 10
FRAME_TOTALS_SECONDS = 300
# A flash: the picture at least FLASH_RISE times as bright as before it (the median of its last frames) and FLASH_STEPS of
# 255 brighter, falling back at least halfway within FLASH_FRAMES frames. One frame or a second of them: a flash
# was seen on every tile of a camera at once (2026-10-28), and a camera's own jump of exposure lasts frames, not one. A change of light that stays (a lamp, the camera's night mode) is no flash.
FLASH_RISE, FLASH_STEPS, FLASH_FRAMES = 1.25, 8, 15
# A gap: frames this many times the usual step between their timestamps apart.
GAP_STEPS = 1.8
# Evidence, on the bench: with this file in Home Assistant's config folder each flagged frame, the two before and the two
# after it go to DUMP_DIR as JPEGs, at most DUMP_MOST files in all (the oldest go).
HA_CONFIG = Path(os.environ.get('HA_CONFIG', '/homeassistant'))
DUMP_MARK = HA_CONFIG / 'tessera_frame_dump'
DUMP_DIR = HA_CONFIG / 'tessera_diagnostics' / 'frames'
DUMP_MOST = 50


def luma(frame):
    """The mean brightness (0 to 255) of a decoded frame, from a grid of 40 x 24 of its pixels: swscale picks them in grey,
    without RGB and without numpy (0.05 ms for 1080p)."""
    small = frame.reformat(width=40, height=24, format='gray', interpolation='POINT')
    plane = small.planes[0]
    data, stride = bytes(plane), plane.line_size
    return sum(sum(data[row * stride:row * stride + 40]) for row in range(24)) / 960


class FrameDump:
    """The JPEGs of a flagged moment (DUMP_DIR/<entity>/<pts>.jpg): a corrupt frame or a flash, with the two frames before
    it and the two after it, made in a thread of their own, at most DUMP_MOST files in all. Every frame is kept as a copy
    of THUMB_WIDTH pixels wide while the dump is on, so a flash of a second of 1080p does not hold seconds of 1080p."""

    THUMB_WIDTH = 480

    def __init__(self, entity, folder=None, most=DUMP_MOST):
        self.folder = Path(folder or DUMP_DIR) / entity.replace('.', '_')
        self.most, self.recent, self.after = most, collections.deque(maxlen=FLASH_FRAMES + 4), 0

    def frame(self, frame, flagged=0):
        """Every frame the watch keeps; `flagged` the number of frames up to this one that make the moment (1 for this
        frame alone): those and the two before them go out now, the two after them as they come."""
        try:
            width = min(self.THUMB_WIDTH, frame.width)
            thumb = frame.reformat(width=width, height=max(2, frame.height * width // frame.width // 2 * 2), format='rgb24')
        except Exception:  # noqa: BLE001 - only evidence
            return
        thumb.pts = frame.pts
        self.recent.append(thumb)
        if flagged:
            self.write(list(self.recent)[-(flagged + 2):])
            self.after = 2
        elif self.after:
            self.after -= 1
            self.write([thumb])

    def write(self, frames):
        def save():
            self.folder.mkdir(parents=True, exist_ok=True)
            for each in frames:
                each.to_image().save(self.folder / f'{each.pts if each.pts is not None else id(each)}.jpg', 'JPEG', quality=90)
            files = sorted(self.folder.parent.glob('*/*.jpg'), key=lambda path: path.stat().st_mtime)
            for old in files[:max(0, len(files) - self.most)]:
                old.unlink(missing_ok=True)
        task = asyncio.get_running_loop().run_in_executor(None, save)
        task.add_done_callback(lambda done: done.exception() and LOG.warning('Live frame dump failed: %s', done.exception()))


class FrameWatch:
    """Every decoded frame of a camera's WebRTC before a screen gets it (a white flash was seen on a live tile now and then,
    2026-10-28): `feed` says whether to show it. A frame the decoder marks corrupt is left out and counted; a gap in the
    timestamps, a flash (FLASH_RISE) and the key frames are counted; `line` says it all every FRAME_REPORT_SECONDS when
    any of it is not 0, with the transport's packets lost, NACKs, PLIs and live_pictures' JPEGs the screen would refuse."""

    COUNTS = ('frames', 'corrupt', 'gaps', 'flashes', 'keys', 'lost', 'nacks', 'plis', 'refused', 'stills', 'not_turned')

    def __init__(self, entity, clock=time.monotonic, brightness=luma, dump=None):
        self.entity, self.clock, self.brightness, self.dump = entity, clock, brightness, dump
        self.now = dict.fromkeys(self.COUNTS, 0)
        self.total = dict.fromkeys(self.COUNTS, 0)
        self.last_pts, self.steps = None, collections.deque(maxlen=30)
        # The brightness of the last frames before any flash, and the flash going on: {'pts', 'base', 'peak', 'frames',
        # 'key'} from its first bright frame.
        self.calm, self.bright = collections.deque(maxlen=8), None
        self.reported = self.totaled = clock()

    def count(self, what, n=1):
        self.now[what] += n
        self.total[what] += n

    def feed(self, frame):
        """True to show `frame`; False for a corrupt one (the screen keeps the one before)."""
        self.count('frames')
        corrupt, key = bool(getattr(frame, 'is_corrupt', False)), bool(getattr(frame, 'key_frame', False))
        pts = getattr(frame, 'pts', None)
        if key:
            self.count('keys')
        if pts is not None and self.last_pts is not None and pts > self.last_pts:
            step = pts - self.last_pts
            usual = sorted(self.steps)[len(self.steps) // 2] if len(self.steps) >= 5 else None
            if usual and step > GAP_STEPS * usual:
                self.count('gaps', max(1, round(step / usual) - 1))
            else:
                self.steps.append(step)
        if pts is not None:
            self.last_pts = pts
        if corrupt:
            self.count('corrupt')
            LOG.info('Live %s: corrupt frame left out (pts %s%s)', self.entity, pts, ', a key frame' if key else '')
            if self.dump:
                self.dump.frame(frame, flagged=1)
            return False
        try:
            y = self.brightness(frame)
        except Exception:  # noqa: BLE001 - only for the count: the frame is shown whatever happens here
            return True
        flagged = 0
        flash = self.bright
        if flash is None:
            base = sorted(self.calm)[len(self.calm) // 2] if len(self.calm) >= 3 else None
            if base is not None and y >= base * FLASH_RISE and y - base >= FLASH_STEPS:
                self.bright = {'pts': pts, 'base': base, 'peak': y, 'frames': 1, 'key': key}
            else:
                self.calm.append(y)
        else:
            flash['frames'] += 1
            flash['peak'] = max(flash['peak'], y)
            if y <= flash['base'] + (flash['peak'] - flash['base']) / 2:
                self.count('flashes')
                flagged = flash['frames']  # its bright frames and this one it fell back on
                LOG.warning('Live %s: a flash at pts %s%s, %d frame(s): brightness %.0f, up to %.0f, then %.0f', self.entity,
                            flash['pts'], ', a key frame' if flash['key'] else '', flash['frames'] - 1, flash['base'],
                            flash['peak'], y)
                self.bright = None
                self.calm.append(y)
            elif flash['frames'] > FLASH_FRAMES:
                # The light changed and stays: the new light is calm.
                self.bright = None
                self.calm.clear()
                self.calm.append(y)
        if self.dump:
            self.dump.frame(frame, flagged=flagged)
        return True

    def due(self):
        return self.clock() - self.reported >= FRAME_REPORT_SECONDS

    def line(self, lost=0, nacks=0, plis=0, refused=0, stills=0, not_turned=0):
        """The report since the last one once FRAME_REPORT_SECONDS went by, when anything but frames was counted (and
        the totals every FRAME_TOTALS_SECONDS whatever they are); None otherwise. The transport's and the JPEGs' counts
        are handed in as totals since the session began."""
        now = self.clock()
        for what, value in (('lost', lost), ('nacks', nacks), ('plis', plis), ('refused', refused), ('stills', stills),
                            ('not_turned', not_turned)):
            if value > self.total[what]:
                self.count(what, value - self.total[what])
        if now - self.reported < FRAME_REPORT_SECONDS:
            return None
        counts, self.now, self.reported = self.now, dict.fromkeys(self.COUNTS, 0), now
        if now - self.totaled >= FRAME_TOTALS_SECONDS:
            self.totaled = now
            return f'Live {self.entity}: {self.words(self.total)} since the stream began'
        if not any(counts[what] for what in self.COUNTS if what not in ('frames', 'keys')):
            return None
        return f'Live {self.entity}: {self.words(counts)} in {FRAME_REPORT_SECONDS} s'

    @staticmethod
    def words(c):
        return (f"{c['frames']} frames ({c['keys']} key), {c['corrupt']} corrupt, {c['gaps']} missing, {c['flashes']} flashes; "
                f"{c['lost']} packets lost, {c['nacks']} NACKs and {c['plis']} PLIs sent; {c['refused']} JPEGs the screen "
                f"would refuse, {c['stills']} stills" + (f", {c['not_turned']} pictures not turned for a turned glass"
                                                          if c['not_turned'] else ''))
