"""A report to the Tessera website, after a consent per report. tests/test_reports.py"""
import asyncio
import json
import re

from aiohttp import ClientError, ClientSession, ClientTimeout, FormData

import feedback
from i18n import t
from reports.crashes import now_iso

REPORTS_URL = f'{feedback.API}/reports'
ZIP_MAX = 8 * 1024 * 1024    # what the website takes
NOTE_MAX = 2000
EMAIL_TEXT = re.compile(r'[^@\s]+@[^@\s]+\.[^@\s]+')


def clean_note(note):
    if note is None:
        return None
    if not isinstance(note, str):
        raise ValueError('note')
    note = note.strip()
    if len(note) > NOTE_MAX:
        raise ValueError('note')
    return note or None


def clean_email(email):
    if email in (None, ''):
        return None
    if not isinstance(email, str) or len(email) > 254 or not EMAIL_TEXT.fullmatch(email.strip()):
        raise ValueError('email')
    return email.strip()


class Sending:
    """What Reports sends, and what the website answered."""

    def _token_for(self, device):
        record = self.manager.feedback.record(device)
        if not feedback.TOKEN_TEXT.fullmatch(record.get('token') or ''):
            record['token'] = feedback.new_token()
            self.manager.feedback.save()
        return record['token']

    async def send(self, id, consent, note, email, remember_email, screen):
        report = self.get(id)
        if consent is not True:
            raise ValueError(t('addon.errors.report.consent'))
        if report.state not in ('ready', 'sent'):
            raise ValueError(t('addon.errors.report.not_ready'))
        note, email = clean_note(note), clean_email(email)
        if remember_email:
            self.remember(email=email)
        elif self.settings.get('email') and not email:
            self.remember(email=None)
        if report.size > ZIP_MAX:
            return {'state': 'too_large', 'error': t('addon.errors.report.too_large')}
        board = self.manager.feedback_board(screen)
        if not board:
            return {'state': 'invalid', 'error': t('addon.errors.feedback.unknown_board')}
        device = screen.get('device_id')
        token = self._token_for(device)
        fields = {'board_id': board, 'depth': report.depth, 'consent': 'true',
                  'summary': json.dumps(self._site_summary(report.summary, report.files), ensure_ascii=False)[:16 * 1024]}
        for key, value in self.manager.feedback_versions(screen).items():
            if value:
                fields[key] = value
        if note:
            fields['note'] = note
        if email:
            fields['email'] = email
        result = await self.transport(token, fields, report.path.read_bytes(), self.filename(id))
        if result.get('state') == 'sent':
            report.state, report.reference = 'sent', result['reference']
            report.sent_at, report.expires_at = now_iso(self.clock), result.get('expires_at')
            if result.get('retention_days'):
                self.remember(retention_days=result['retention_days'])
            self._save_index()
            self.manager.notify()
            return {'state': 'sent', 'reference': report.reference, 'expires_at': report.expires_at}
        words = {'retry': 'addon.errors.report.retry', 'offline': 'addon.errors.report.offline',
                 'too_large': 'addon.errors.report.too_large', 'invalid': 'addon.errors.report.invalid'}
        return {'state': result.get('state', 'retry'), 'error': t(words.get(result.get('state'), 'addon.errors.report.retry'))}

    @staticmethod
    def _site_summary(summary, files):
        keep = ('board', 'board_name', 'chip', 'firmware', 'channel', 'esphome', 'addon', 'ha', 'supervisor', 'os', 'machine', 'arch',
                'plugins', 'crash', 'online', 'built_on', 'elf', 'depth', 'pages', 'tiles', 'cards', 'status', 'memory')
        out = {k: summary.get(k) for k in keep if summary.get(k) is not None}
        if isinstance(out.get('crash'), dict):
            out['crash'] = {'reason': out['crash'].get('reason'), 'at': out['crash'].get('at')}
        out['files'] = [f['name'] for f in files]
        return out

    async def _post(self, token, fields, data, filename):
        """One upload to the website. {'state': 'sent', 'reference', 'expires_at', 'retention_days'} or a state to show."""
        form = FormData()
        for key, value in fields.items():
            form.add_field(key, value)
        form.add_field('report', data, filename=filename, content_type='application/zip')
        headers = {'Authorization': f'Bearer {token}', 'Accept': 'application/json'}
        try:
            async with ClientSession() as session:
                async with session.post(REPORTS_URL, data=form, headers=headers, timeout=ClientTimeout(total=120), allow_redirects=False) as response:
                    if response.status == 201:
                        try:
                            body = await response.json()
                        except (ValueError, ClientError):
                            return {'state': 'retry'}
                        row = body.get('data') if isinstance(body, dict) else None
                        if isinstance(row, dict) and isinstance(row.get('reference'), str):
                            return {'state': 'sent', 'reference': row['reference'], 'expires_at': row.get('expires_at'),
                                    'retention_days': row.get('retention_days')}
                        return {'state': 'retry'}
                    if response.status == 413:
                        return {'state': 'too_large'}
                    if response.status in (429,) or response.status >= 500:
                        return {'state': 'retry'}
                    return {'state': 'invalid', 'status': response.status}
        except (ClientError, asyncio.TimeoutError, OSError):
            return {'state': 'offline'}
