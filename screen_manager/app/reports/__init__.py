"""My screen doesn't work right (app 0.4.91): one troubleshooting report per screen, read before anything leaves.

The owner presses one button on the screen's page. The app then gathers, in the background, everything a developer
asks for one by one today and nobody can find: the board and every version, the screen's own YAML and plugins, the
crash the screen kept from its previous boot and a minute of its live log, Home Assistant's log lines about this
screen, Home Assistant's own diagnostics of the ESPHome device, the app's own log and the last build. All of it goes
through redaction.py (keys, addresses, Wi-Fi names, the screen's names) and into one zip under /data/reports. The page
lists every file, shows any of them in full, offers the zip to download, and only after a consent per report sends it
to the Tessera website with the board's feedback key as the bearer (feedback.py), with a note and, if the owner wants a
question back, an e-mail address. The website answers a reference (TR-XXXXXX) to quote on GitHub or Discord, and keeps
the report for its retention period.

Depth (docs/REPORTS.md): `basic` holds what is about this screen alone; `full` is an opt-in on the page that adds the
screen's pages and tiles with their entity ids, every ESPHome log line of every screen and every warning Home Assistant
kept, and the whole storage of the ESPHome entry. The person is told what that adds before choosing it.

Crashes (crash_watch.py): a screen that reboots changes its "Last boot" sensor. The app then connects to it over the native
API for a few seconds, as the first log subscriber, and keeps what ESPHome stored in .noinit RAM about the crash (reason,
PC, backtrace) plus the debug component's reset reason, in /data/crashes.json, decoded through addr2line when the ELF
of that build is here. The page shows the last crash; the report carries all of them. Never more than one capture
per screen per CAPTURE_SPACING seconds.

What a build server built has no ELF here (build_server.SKIP_SUFFIXES): such a crash stays a list of addresses, and the
report says so (warning no_elf)."""
from reports.collection import plugin_lines, plugin_summary
from reports.crashes import ADDRESS, crash_summary, CrashStore, Decoder, now_iso
from reports.live_log import CAPTURE_SECONDS, screen_log
from reports.logs import ha_log_lines, system_log_text
from reports.sending import clean_email, clean_note
from reports.store import Reports

__all__ = ('ADDRESS', 'CAPTURE_SECONDS', 'clean_email', 'clean_note', 'crash_summary', 'CrashStore', 'Decoder', 'ha_log_lines',
           'now_iso', 'plugin_lines', 'plugin_summary', 'Reports', 'screen_log', 'system_log_text')
