"""The editor's API: a controller per subject, each with the table of its addresses. server.py serves them all."""
from routes.app_settings import AppSettings
from routes.boards import Boards
from routes.builds import Builds
from routes.button_images import ButtonImages
from routes.entities import Entities
from routes.events import Events
from routes.faces import Faces
from routes.firmware import Firmware
from routes.icons import Icons
from routes.inventory import Inventory
from routes.layoutbot import Layoutbot
from routes.layouts import Layouts
from routes.media import Media
from routes.page import Page
from routes.plugins import Plugins
from routes.preview import Preview
from routes.reports import Reports
from routes.screens import Screens
from routes.shops import Shops
from routes.sounds import Sounds
from routes.storage import Storage
from routes.updates import Updates
from routes.vacuum_maps import VacuumMaps


def controllers(editor):
    """Every controller, in the order their addresses are tried."""
    kinds = [Page, Inventory, Entities, Layouts, Layoutbot, Screens, AppSettings, Updates, Media, Preview, Faces, Events, Sounds, Storage, VacuumMaps, ButtonImages, Boards, Firmware, Builds, Reports, Shops, Icons]
    if editor.features['plugins']:  # an app without plugins has none of their addresses
        kinds.append(Plugins)
    return [kind(editor) for kind in kinds]
