"""The add-on's log without the libraries' floods (screen_manager/app/quiet_logs.py): a troubleshooting report's last
1500 lines held 1078 of one aiortc warning (TR-ZFE8J8), one per H.264 packet a camera's stream could not decode."""
import logging
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))
import quiet_logs  # noqa: E402

WARNING = "H264Decoder() failed to decode, skipping package: [Errno 1094995529] Invalid data found when processing input: 'avcodec_send_packet()'"


class Lines(logging.Handler):
    def __init__(self):
        super().__init__()
        self.lines = []

    def emit(self, record):
        self.lines.append(record.getMessage())


class QuietLogs(unittest.TestCase):
    def setUp(self):
        self.now = [0.0]
        self.logger = logging.getLogger('test.quiet_logs.h264')
        self.logger.propagate = False
        self.lines = Lines()
        self.logger.handlers, self.logger.filters = [self.lines], []
        self.logger.addFilter(quiet_logs.Repeats(clock=lambda: self.now[0]))

    def test_a_warning_for_every_packet_shows_once_a_minute(self):
        for second in range(0, 150):
            self.now[0] = float(second)
            for _packet in range(10):
                self.logger.warning(WARNING)
        self.assertEqual(len(self.lines.lines), 3, 'the first, then one at 60 s and one at 120 s')
        self.assertEqual(self.lines.lines[0], WARNING)
        self.assertEqual(self.lines.lines[1], f'{WARNING} (599 more like it in the last minute)')

    def test_another_message_is_not_held_back(self):
        self.logger.warning(WARNING)
        self.logger.warning('Camera stream ended')
        self.logger.warning('Camera stream ended')
        self.assertEqual(self.lines.lines, [WARNING, 'Camera stream ended'])

    def test_install_quiets_the_libraries_once(self):
        quiet_logs.install()
        quiet_logs.install()
        h264 = logging.getLogger('aiortc.codecs.h264')
        self.assertEqual(sum(isinstance(item, quiet_logs.Repeats) for item in h264.filters), 1)
        self.assertEqual(logging.getLogger('aioice.ice').level, logging.WARNING)


if __name__ == '__main__':
    unittest.main()
