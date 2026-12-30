"""The Model Context Protocol over HTTP, as far as a server of tools needs it (docs/MCP.md): one address that takes a
JSON-RPC message with POST and answers it in the same response. Nothing is remembered between two requests, so there is no
session, no stream to keep open and nothing to end; that is what the protocol calls a stateless server
(modelcontextprotocol.io/specification/2025-11-25/basic/transports, "Streamable HTTP").

Written here rather than taken from the `mcp` package: the app needs these four messages, and the package brings a web server and
a dozen libraries of its own into an image whose libraries are pinned (requirements.txt). tests/test_mcp_door.py
holds the messages, and tools/mcp_try.py opens the server over a made-up home for a real client."""
import json
import logging

from aiohttp import ClientError, web

from mcp_server.tool import Answer
from i18n import REQUEST_LANGUAGE

LOG = logging.getLogger('screen_manager')
# The versions whose handshake this server speaks, the newest first. A client that asks for another gets the newest, and
# decides for itself whether it can go on (the specification's version negotiation).
VERSIONS = ('2025-11-25', '2025-06-18', '2025-03-26', '2024-11-05')
# A whole screen of 256 tiles written at once stays well under this.
MOST_BYTES = 512 * 1024
PARSE, INVALID, NO_METHOD, BAD_PARAMS = -32700, -32600, -32601, -32602


class Fault(Exception):
    def __init__(self, code, words):
        super().__init__(words)
        self.code, self.words = code, words


class Protocol:
    """`tools`: every Tool, in the order they are listed. `introduction`: what the server tells an assistant about itself."""

    def __init__(self, tools, version, introduction):
        self.tools, self.version, self.introduction = {tool.name: tool for tool in tools}, version, introduction
        self.methods = {'initialize': self.initialize, 'ping': self.ping, 'tools/list': self.list, 'tools/call': self.call}

    async def post(self, request):
        """One message in, its answer out; a notification gets an empty 202."""
        try:
            message = json.loads(await request.read(), parse_constant=no_number)
            json.dumps(message, ensure_ascii=False).encode()   # half a character (a lone surrogate) could be kept nowhere
        except web.HTTPRequestEntityTooLarge:
            return web.json_response(failure(None, INVALID, 'The message is too large.'), status=413)
        except (ValueError, RecursionError):
            return web.json_response(failure(None, PARSE, 'The message is not JSON.'), status=400)
        if not isinstance(message, dict) or message.get('jsonrpc') != '2.0':
            return web.json_response(failure(None, INVALID, 'The message is not a JSON-RPC 2.0 request.'), status=400)
        if 'id' not in message or 'method' not in message:
            return web.Response(status=202)   # a notification, or an answer to something nobody here asked
        return web.json_response(await self.answer(message))

    async def answer(self, message):
        number, method, params = message['id'], message['method'], message.get('params')
        try:
            if isinstance(number, bool) or not isinstance(number, (str, int)):
                raise Fault(INVALID, 'The id must be text or a number.')
            run = self.methods.get(method) if isinstance(method, str) else None
            if run is None:
                raise Fault(NO_METHOD, 'This server has no such method.')
            if params is not None and not isinstance(params, dict):
                raise Fault(BAD_PARAMS, 'The params must be an object.')
            return {'jsonrpc': '2.0', 'id': number, 'result': await run(params or {})}
        except Fault as fault:
            return failure(number if isinstance(number, (str, int)) and not isinstance(number, bool) else None, fault.code, fault.words)

    async def initialize(self, params):
        asked = params.get('protocolVersion')
        return {'protocolVersion': asked if asked in VERSIONS else VERSIONS[0],
                'capabilities': {'tools': {'listChanged': False}},
                'serverInfo': {'name': 'Tessera', 'title': 'Tessera', 'version': self.version or '0'},
                'instructions': self.introduction}

    async def ping(self, params):
        return {}

    async def list(self, params):
        return {'tools': [tool.listed() for tool in self.tools.values()]}

    async def call(self, params):
        """One tool. What it refuses is an answer an assistant can read and act on (isError), not a fault of the protocol."""
        tool = self.tools.get(params.get('name')) if isinstance(params.get('name'), str) else None
        if tool is None:
            raise Fault(BAD_PARAMS, 'This server has no such tool.')
        REQUEST_LANGUAGE.set('en')   # the tools speak English, whatever the editor's language is
        try:
            answer = await tool.run(**tool.checked(params.get('arguments')))
        except ValueError as error:
            LOG.info('MCP: %s refused', tool.name)
            return result(Answer(str(error)), wrong=True)
        except (ClientError, ConnectionError, TimeoutError) as error:
            LOG.info('MCP: %s got no answer from Home Assistant (%s)', tool.name, type(error).__name__)
            detail = getattr(error, 'detail', '')
            return result(Answer(f'Home Assistant refused it: {detail}' if detail else 'Home Assistant does not answer right now. Try again in a moment.'), wrong=True)
        except Exception as error:   # a slip of the app's own never ends the server, and never shows its insides
            LOG.warning('MCP: %s failed (%s)', tool.name, type(error).__name__, exc_info=True)
            return result(Answer('Tessera could not do this because of a mistake of its own. It is in the log of the app.'), wrong=True)
        if not tool.reads:
            LOG.info('MCP: %s done', tool.name)
        return result(answer)


def no_number(word):
    """NaN and Infinity, which Python reads and JSON does not have."""
    raise ValueError(word)


def result(answer, wrong=False):
    """A tool's answer: the sentence as text and the data beside it, each said once (Home Assistant hands both on)."""
    return {'content': [{'type': 'text', 'text': answer.said}], **({'structuredContent': answer.data} if answer.data else {}),
            'isError': wrong}


def failure(number, code, words):
    return {'jsonrpc': '2.0', 'id': number, 'error': {'code': code, 'message': words}}
