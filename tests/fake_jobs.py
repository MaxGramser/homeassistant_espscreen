"""What Firmware.start gives the build line (firmware/job.py), for the tests whose ESPHome is a fake with one job at a time:
it keeps `task`, `job` (the facts, a dict) and maybe `logs` on itself, and its tests read and change them there."""
from build_logs import Tee


class FakeJob:
    def __init__(self, firmware):
        self.firmware, self.task, self.kept = firmware, firmware.task, None
        self.task.add_done_callback(self._keep)   # the next job takes its place there

    def _keep(self, _):
        self.kept = (self.facts, self.logs)

    @property
    def facts(self):
        return self.kept[0] if self.kept else getattr(self.firmware, 'job', None) or {}

    @property
    def logs(self):
        if self.kept:
            return self.kept[1]
        lines = getattr(self.firmware, 'logs', None) or []
        if isinstance(lines, Tee):
            return lines
        log = Tee(300)
        log.extend(lines)
        return log

    @property
    def state(self):
        return self.facts.get('state')
