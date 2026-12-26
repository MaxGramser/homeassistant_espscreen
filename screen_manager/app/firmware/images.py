"""What a build leaves of a screen: the image a browser or a cable writes, the one an update over Wi-Fi sends, and the room
the screen has for it. tests/test_firmware_download.py, tests/test_flash_layout.py, tests/test_build_server.py."""
import logging
from pathlib import Path

import build_files
from i18n import t

LOG = logging.getLogger('screen_manager')


class Images:
    """A trait of Firmware."""

    # ESPHome's "Factory format" (bootloader, partition table and app from address 0), the file ESPHome Web
    # flashes on a board. A build writes it next to firmware.bin: under .pioenvs/<node>/ with PlatformIO,
    # under build/ with ESPHome's native ESP-IDF toolchain.
    FACTORY_IMAGES = build_files.in_build('firmware.factory.bin')
    # Where the prebuilt firmware with a screen's passport stands (jobs.fill_prebuilt), one of FACTORY_IMAGES.
    PREBUILT = 'prebuilt/build/firmware.factory.bin'
    # The image an update over Wi-Fi sends, beside it.
    OTA_IMAGES = build_files.in_build('firmware.ota.bin')
    # One update slot of ESPHome's own table for 4 MB of flash, in bytes: what a screen that still has that table can
    # take. A board whose flash takes the wide table (boards.json `wide_slots`, app 0.4.56) builds for slots of
    # 2,031,616 bytes, and a firmware larger than this goes to a screen with the old table over a bridge
    # (docs/FLASH_LAYOUT.md).
    NARROW_SLOT = 0x1C0000
    WIDE_SLOT = 2031616

    def _newest(self, name, patterns):
        """The newest of a profile's build files, or None: a renamed node leaves its old folder behind."""
        found = [path for pattern in patterns for path in self.build_folder(name).glob(pattern)
                 if path.is_file() and not path.is_symlink()]
        return max(found, key=lambda path: path.stat().st_mtime_ns) if found else None

    def unfetched_folders(self):
        """The build folders (build/<profile>) of images the page has yet to fetch: kept by the automatic clean-up."""
        return {Path(name).stem for name in self.unfetched}

    def factory_image(self, profile):
        """The factory image in this profile's own build folder, or None."""
        return self._newest(profile.name, self.FACTORY_IMAGES)

    def image_size(self, name):
        """The size in bytes of the image this profile's last build sends over Wi-Fi, or None when there is none."""
        image = self._newest(self.profile(name).name, self.OTA_IMAGES)
        return image.stat().st_size if image else None

    def image_room(self, name, word=None):
        """{size, slot} of a 4 MB board's last build against the slot its screen has (`word`, the screen's Screen
        flash), for the editor's room for a plugin (web/src/model/plugins.ts headroomKb); None for a board with more
        flash, where a plugin fits without a thought, or before a build."""
        if not self.wide_slots(name):
            return None
        size = self.image_size(name)
        return {'size': size, 'slot': self.WIDE_SLOT if word in (None, 'wide') else self.NARROW_SLOT} if size else None

    def served_file(self, profile, action, target):
        """`--file` for an upload of what the build server built last for this profile: the factory image over USB
        (ESPHome writes it from address 0), the update image over Wi-Fi, the partition table for `widen`. Nothing for a
        build made here, which ESPHome finds in its own build folder."""
        images = self.served.get(profile.name) or {}
        path = images.get('table') if action == 'widen' else images.get('factory') if target.startswith('/dev/') \
            else images.get('ota')
        return ['--file', str(path)] if path and Path(path).is_file() else []

    def drop_prebuilt(self, name):
        """A prebuilt firmware is on the screen: the image with its keys goes, and the next build is one of its own."""
        self.quick.discard(name)
        path = self.build_folder(name) / self.PREBUILT
        if self.images.get(name) == path:
            self.images.pop(name)
        if (self.served.get(name) or {}).get('factory') == path:
            self.served.pop(name)
        path.unlink(missing_ok=True)

    # ----- The download in the browser

    def image(self, name):
        """(path, file name) of the image a profile's last build made, for the page's download.

        Only an image built by this process counts, and a new job for the profile withdraws it first, so the
        owner never gets firmware from before a change or a failed build."""
        profile = self.profile(name)
        if (self.job and self.job.get('file') == profile.name and self.job.get('state') == 'running') or \
                (self.builds is not None and any(b.action != 'validate' for b in self.builds.on_the_way(file=profile.name))):
            raise ValueError(t('addon.errors.firmware.still_building'))
        path = self.images.get(profile.name)
        if not path or not path.is_file():
            raise ValueError(t('addon.errors.firmware.build_first'))
        self.downloaded.add(profile.name)
        self.unfetched.discard(profile.name)
        return path, profile.stem + '.factory.bin'

    def flashed(self, name):
        """The page wrote this profile's image onto a screen from the browser (Web Serial): from now on it is an
        installed screen that waits for pairing, like one flashed from Home Assistant's own USB port, not a file
        someone still has to put on it. Only a profile whose image this process built and served counts."""
        profile = self.profile(name)
        if profile.name not in self.images or profile.name not in self.downloaded:
            raise ValueError(t('addon.errors.firmware.build_first'))
        self.downloaded.discard(profile.name)
        self.installed.add(profile.name)
        self.drop_prebuilt(profile.name)
        LOG.info('%s was installed from the browser', profile.name)
        return {'file': profile.name, 'installed': True}
