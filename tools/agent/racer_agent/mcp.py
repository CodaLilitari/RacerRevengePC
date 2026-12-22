"""A small Model Context Protocol server over standard input and output.

JSON-RPC 2.0, one message per line. One tool runs at a time, on its own thread, so pings
and cancellations are still answered while a race is running. Standard library only.
"""
from __future__ import annotations

import json
import queue
import sys
import threading
import time
import traceback

VERSIONS = ('2025-11-25', '2025-06-18', '2025-03-26', '2024-11-05')
LONGEST_LINE = 4 * 1024 * 1024


class ToolError(RuntimeError):
    """Shown to the agent as the tool's own error."""


class Call:
    """What a running tool may ask of the server."""

    def __init__(self, server, token):
        self._server, self._token, self._last = server, token, 0.0
        self._cancelled = threading.Event()

    @property
    def cancelled(self):
        return self._cancelled.is_set()

    def cancel(self):
        self._cancelled.set()

    def progress(self, done, total=None, message=None):
        """At most one note every two seconds, and only if the client asked for them."""
        now = time.monotonic()
        if self._token is None or now - self._last < 2:
            return
        self._last = now
        self._server.write({'jsonrpc': '2.0', 'method': 'notifications/progress', 'params': {
            'progressToken': self._token, 'progress': done, **({'total': total} if total else {}),
            **({'message': message} if message else {})}})


class Server:
    def __init__(self, name, version, instructions, tools, on_close=lambda: None, source=None, sink=None):
        self.name, self.version, self.instructions = name, version, instructions
        self.tools = {tool['name']: tool for tool in tools}
        self.on_close = on_close
        self.source, self.sink = source or sys.stdin.buffer, sink or sys.stdout.buffer
        self._lock = threading.Lock()
        self._work = queue.Queue()
        self._calls = {}

    def write(self, message):
        line = json.dumps(message, ensure_ascii=False, separators=(',', ':'), allow_nan=False).encode('utf-8') + b'\n'
        with self._lock:
            self.sink.write(line)
            self.sink.flush()

    def _fail(self, identity, code, text):
        self.write({'jsonrpc': '2.0', 'id': identity, 'error': {'code': code, 'message': text}})

    def run(self):
        worker = threading.Thread(target=self._worker, name='tools', daemon=True)
        worker.start()
        try:
            while True:
                line = self.source.readline(LONGEST_LINE + 1)
                if not line:
                    break
                if len(line) > LONGEST_LINE:
                    self._fail(None, -32600, 'the message is too long')
                    break
                if line.strip():
                    self._receive(line)
        finally:
            for call in list(self._calls.values()):
                call.cancel()
            self._work.put(None)
            worker.join(30)
            self.on_close()

    def _receive(self, line):
        try:
            message = json.loads(line.decode('utf-8'))
        except (UnicodeDecodeError, ValueError):
            return self._fail(None, -32700, 'not valid JSON')
        if not isinstance(message, dict) or message.get('jsonrpc') != '2.0' or not isinstance(message.get('method'), str):
            if isinstance(message, dict) and ('result' in message or 'error' in message):
                return None  # an answer to something this server never asks
            return self._fail(message.get('id') if isinstance(message, dict) else None, -32600, 'not a JSON-RPC 2.0 request')
        method, identity = message['method'], message.get('id')
        params = message.get('params') or {}
        if 'id' in message and (isinstance(identity, bool) or not isinstance(identity, (str, int, float))):
            return self._fail(None, -32600, 'an id must be a string or a number')
        if not isinstance(params, dict):
            return self._fail(identity, -32602, 'params must be an object') if 'id' in message else None
        if 'id' not in message:
            asked = params.get('requestId')
            if method == 'notifications/cancelled' and isinstance(asked, (str, int, float)) and asked in self._calls:
                self._calls[asked].cancel()
            return None
        if method == 'initialize':
            asked = params.get('protocolVersion')
            return self._answer(identity, {
                'protocolVersion': asked if asked in VERSIONS else VERSIONS[0], 'capabilities': {'tools': {'listChanged': False}},
                'serverInfo': {'name': self.name, 'version': self.version}, 'instructions': self.instructions})
        if method == 'ping':
            return self._answer(identity, {})
        if method == 'tools/list':
            return self._answer(identity, {'tools': [
                {k: tool[k] for k in ('name', 'title', 'description', 'inputSchema', 'annotations') if k in tool} for tool in self.tools.values()]})
        if method == 'tools/call':
            tool = self.tools.get(str(params.get('name')))
            arguments = params.get('arguments') or {}
            if tool is None:
                return self._fail(identity, -32602, f"unknown tool: {params.get('name')}")
            if identity in self._calls:
                return self._fail(identity, -32600, 'this id is still in use')
            if not isinstance(arguments, dict):
                return self._fail(identity, -32602, 'arguments must be an object')
            call = Call(self, (params.get('_meta') or {}).get('progressToken'))
            self._calls[identity] = call
            self._work.put((identity, tool, arguments, call))
            return None
        return self._fail(identity, -32601, f'unknown method: {method}')

    def _answer(self, identity, result):
        self.write({'jsonrpc': '2.0', 'id': identity, 'result': result})

    def _worker(self):
        while True:
            job = self._work.get()
            if job is None:
                return
            identity, tool, arguments, call = job
            try:
                if call.cancelled:
                    continue  # the client no longer waits for it
                check(tool['inputSchema'], arguments)
                content = tool['run'](arguments, call)
                if not call.cancelled:  # a cancelled call gets no answer
                    self._answer(identity, {'content': content, 'isError': False})
            except ToolError as error:
                self._answer(identity, {'content': [{'type': 'text', 'text': str(error)}], 'isError': True})
            except Exception as error:  # a fault in this server: say so, keep serving
                traceback.print_exc(file=sys.stderr)
                self._answer(identity, {'content': [{'type': 'text', 'text': f'{type(error).__name__}: {error}'}], 'isError': True})
            finally:
                self._calls.pop(identity, None)


def check(schema, arguments):
    """The part of JSON Schema the tools below use: known names, types, ranges, choices."""
    known = schema.get('properties', {})
    for name in arguments:
        if name not in known:
            raise ToolError(f'unknown argument: {name} (known: {", ".join(known) or "none"})')
    for name in schema.get('required', []):
        if name not in arguments:
            raise ToolError(f'{name} is needed')
    for name, value in arguments.items():
        _check_value(name, known[name], value)
        if known[name].get('type') == 'integer':
            arguments[name] = int(value)  # JSON may write a whole number as 3.0


def _check_value(name, rule, value):
    kinds = {'string': str, 'boolean': bool, 'array': list, 'object': dict}
    kind = rule.get('type')
    if kind in ('number', 'integer'):
        if isinstance(value, bool) or not isinstance(value, (int, float)) or value != value or (kind == 'integer' and value != int(value)):
            raise ToolError(f'{name} must be a {"whole number" if kind == "integer" else "number"}')
        if 'minimum' in rule and value < rule['minimum'] or 'maximum' in rule and value > rule['maximum']:
            raise ToolError(f"{name} must be from {rule.get('minimum', '-')} to {rule.get('maximum', '-')}")
    elif kind in kinds and not isinstance(value, kinds[kind]):
        raise ToolError(f'{name} must be a {kind}')
    if 'enum' in rule and value not in rule['enum']:
        raise ToolError(f"{name} must be one of: {', '.join(map(str, rule['enum']))}")
    if kind == 'array':
        if len(value) > rule.get('maxItems', 64):
            raise ToolError(f'{name} has too many entries')
        for item in value:
            _check_value(f'each entry of {name}', rule.get('items', {}), item)
