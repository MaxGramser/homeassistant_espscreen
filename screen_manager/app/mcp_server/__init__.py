"""Tessera's own MCP server (docs/MCP.md): what an AI connected to Home Assistant can read of the screens and change on
them, as tools. Home Assistant finds it by itself (door.py) and hands its tools to whoever a person lets use them.

- protocol.py  the Model Context Protocol over HTTP: which message gets which answer
- door.py      who may ask (the key, the network), the port, and telling Home Assistant that the server is there
- tool.py      what a tool is: its name, its arguments, and how these are checked
- home.py      what every tool works with: the manager, the screens by name, and one layout changed safely
- history.py   a copy of a layout from before every change, so a change can be undone
- form.py      a page as the tools show and take it, to and from the page document (page_layout.py)
- place.py     where a tile or a section finds room on a page
- seats.py     the size of the console and the sidebar on every glass, and what goes in them; seated.py is a draft's work with them
- ideas.py     what an assistant may offer a person about a page
- draft.py     one layout being changed: its pages, sections and tiles by name
- options.py   every option of a tile in words, with its values from the tile catalogue
- presses.py   what a tap or a hold of a button does, in words; within.py looks into the scripts it runs
- making.py    the scripts and alert automations it makes in Home Assistant
- guide.py     the texts of the tool `guide`
- read.py, tiles.py, pages.py, screen.py, alerts.py   the tools, by subject
- everything.py   all of them in one list, and what the server says of itself

Everything it writes goes through the editor's own checks and its own save (page_service.py): no rule of a layout is
said again here."""
from mcp_server.door import Door

__all__ = ('Door',)
