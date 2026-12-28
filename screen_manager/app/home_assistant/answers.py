"""What Home Assistant answers when it does not do what was asked, and how long an answer may take."""


# A screen that answers its ping (firmware 0.2.49+) is asked with this timeout, so a busy screen never holds
# up the others. An answer that the screen lacks something repeats everything, after this many seconds right
# after a full send, doubling up to RESEND_GUARD_SECONDS while it keeps failing.
ANSWER_TIMEOUT_SECONDS = 5


class Refused(ConnectionError):
    """Home Assistant answered a command with an error; `detail` is its own message and `code` its websocket code
    (`unknown_error`: an exception the integration did not handle, such as a NotImplementedError)."""
    def __init__(self, detail='', code=''):
        super().__init__('Home Assistant refused the command.')
        self.detail = detail
        self.code = code



