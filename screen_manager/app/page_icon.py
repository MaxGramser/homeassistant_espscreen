"""The icon the Dock shows for a page that has none of its own (docs/PAGES.md, "The Dock").

What the page is called says it first: a room or a subject in any language the app speaks. A name that says nothing gives
the Home page a house, and any other page the icon of what takes the most room on it. The tables are the one copy: the
editor reads them from page-rules.json (tools/generate_page_rules.py) and shows the same icon before anything is sent
(web/src/model/page-icon.ts). tests/fixtures/page-icon.json holds the cases both answer alike.

A word ending in * stands for every word that starts so ("keuken*": Keukentafel). The first row with a word in the name
wins, so what is more exact stands higher: a children's bedroom is the children's, a home office is an office. Every icon
is one of the picker's, which the fonts of every board carry."""
import re
import unicodedata

HOME = 'home'
# A page whose name and tiles say nothing: an empty one, or one of a plugin.
OTHER = 'toggle-switch'

NAMES = (
    ('account-child', 'kid kids children* child nursery baby* toddler* kinder* peuter* enfant* bebe niño* niña* infantil bambin* cameretta '
                      'criança* dzieci* dziecięc* gyerek* gyermek* детск* ребён*'),
    ('washing-machine', 'laundry* utility* washing* washer washhouse wasmachine* washok* waskamer* wasruimte* bijkeuken* wasch* hauswirtschaft* '
                        'buanderie* lessive* lavander* lavadero* lavadora* colada pralni* pranie mosókonyha* mosógép* прачечн* стирк* стиральн*'),
    ('pool', 'pool* swimming* jacuzzi* hottub zwembad* schwimm* whirlpool* piscin* basen* medence* бассейн*'),
    ('toilet', 'toilet* wc restroom* gästewc klo aseo* toalet* mosdó* vécé* туалет*'),
    ('shower', 'bathroom* bath shower* badkamer* bad douche* badezimmer* gästebad* dusche* salle_de_bain* salle_d_eau baño* ducha* bagno* doccia* '
               'banheiro* casa_de_banho* duche* łazienk* prysznic* fürdő* zuhany* ванн* душ душев*'),
    ('silverware-fork-knife', 'kitchen* dining* keuken* eetkamer* eethoek* küche* kueche* esszimmer* essbereich* cuisine* salle_à_manger cocina* comedor* '
                              'cucina* sala_da_pranzo cozinha* sala_de_jantar kuchni* jadalni* konyha* étkező* кухн* столов*'),
    ('desk', 'office* study workspace workroom work kantoor* werkkamer* werkplek* studeerkamer* büro* arbeitszimmer* bureau* oficina* despacho* estudio* '
             'ufficio* studio* escritório* biuro* gabinet* iroda* dolgozó* офис* кабинет*'),
    ('movie-open', 'cinema* movie* film* theater* theatre* bioscoop* kino* heimkino* cine* mozi* кино*'),
    ('bed', 'bedroom* bed guest* slaap* logeer* gasten* schlaf* gästezimmer* chambre* dormitorio* habitación* camera_da_letto camere camera_matrimoniale '
            'quarto* sypialni* háló hálószob* vendégszob* спальн* гостев*'),
    ('garage', 'garage* carport* driveway* oprit* garaje* garagem* garaż* garázs* гараж*'),
    ('robot-mower', 'mower* lawn* grasmaaier* maairobot* rasen* mähroboter* tondeuse* cortacésped* tagliaerba* kosiark* fűnyír* газон*'),
    ('flower', 'garden* backyard* yard patio* terrace* balcony* outside outdoor* tuin* terras* balkon* buiten* garten* draußen außen* jardin* extérieur* '
               'dehors balcon* terraza* jardín* exterior* giardin* terrazz* estern* jardim* varanda* ogród* ogrod* taras* balkon* kert* terasz* erkély* '
               'сад саду двор* террас* балкон* улиц*'),
    ('sofa', 'living* lounge* family_room sitting_room woonkamer* huiskamer* zitkamer* zithoek* wohn* salon* séjour* sala* salotto* soggiorno* '
             'pokój_dzienny nappali* гостин* зал'),
    ('doorbell', 'doorbell* deurbel* klingel* türklingel* sonnette* timbre* campanell* campainha* dzwon* csengő* звонок*'),
    ('door-closed', 'hall* entrance* entry* door doors porch* hal gang* voordeur* deur* flur* eingang* diele* tür türen haustür* entrée* couloir* porte* '
                    'entrada* pasillo* puerta* ingress* corridoio* porta* corredor* korytarz* wejści* przedpok* drzwi* előszob* folyosó* bejárat* ajtó* '
                    'прихож* коридор* вход* двер*'),
    ('solar-power', 'solar* pv zonne* zonnepanelen* sonnenenergie* photovolta* solaire* fotovolta* fotowolt* napelem* солнечн*'),
    ('ev-station', 'ev charger* charging* laadpaal* laden ladestation* wallbox* recharge* cargador* ricarica* carregador* ładowark* töltő* зарядк*'),
    ('flash', 'energy* power electric* energie* stroom* elektr* strom* énergie* électri* energía* energia* elettric* eletric* prąd* áram* villany* '
              'энерг* электр*'),
    ('cctv', 'camera cameras cam cams cctv surveillance* kamera* überwachung* caméra* cámara* telecamer* videocamer* câmara* câmera* kamery камер* '
             'видеонаблюд*'),
    ('shield-home', 'security* alarm* beveilig* sicherheit* sécurité* seguridad* sicurezza* segurança* bezpiecz* biztons* безопасн* охран* сигнализ*'),
    ('thermometer', 'climate* heating* hvac temperature* thermostat* klimaat* verwarming* temperatuur* klima* heizung* temperatur* chauffage* climat* '
                    'calefacción* clima* temperatura* riscaldament* termostat* aquecimento* ogrzewani* fűtés* hőmérséklet* климат* отоплен* температур*'),
    ('weather-partly-cloudy', 'weather* forecast* weer weerbericht* buien* wetter* météo* tiempo pronóstico* meteo* previsão* tempo pogod* időjárás* погод*'),
    ('television', 'tv television* televisie* fernseh* télé télévision* televis* telewiz* telewizor* tévé* телевиз*'),
    ('music-note', 'music* media audio speaker speakers sonos spotify radio* muziek* musik* musique* música* musica* muzyk* zene* музык*'),
    ('gamepad-variant', 'game games gaming* gameroom* playroom* speel* spiel* jeu jeux juego* gioco giochi jogo* gry gier játék* игр*'),
    ('lightbulb-group', 'light lights lighting* lamp lamps licht* lampen verlichting* beleuchtung* lumière* éclairage* luz luces iluminac* luce luci '
                        'illuminazion* luzes światł* oświetl* lampy lámpák világít* свет* освещ* ламп*'),
    ('blinds', 'blind blinds shades shutter shutters curtain curtains gordijn* rolluik* zonwering* jaloezie* jalousie* rollladen* rolladen* vorhäng* volet* '
               'rideau* persian* cortina* tapparell* tende estore* rolet* zasłon* żaluzj* redőny* függöny* жалюзи штор*'),
    ('robot-vacuum', 'vacuum* roomba cleaning stofzuig* schoonmaak* staubsaug* saugrobot* aspirateur* aspirador* aspirapolvere* odkurz* porszívó* пылесос* '
                     'уборк*'),
    ('printer-3d', '3d printer printers bambu imprimante* impresora* stampante* impressora* drukark* nyomtató* принтер*'),
    ('calendar', 'calendar* agenda* planning kalender* calendrier* calendario* calendário* kalendarz* naptár* календар*'),
    ('trash-can', 'trash garbage waste rubbish afval* müll* poubelle* déchets basura* rifiuti lixo* śmieci* szemét* мусор*'),
    ('train', 'train trains transit trein* treinen ov zug züge bahn* tren trenes treno treni pociąg* vonat* поезд*'),
    ('car', 'car cars auto autos voiture* coche* macchina carro* samochód* kocsi машин* авто'),
    ('account-group', 'family people gezin* familie* famille* familia* famiglia* família* rodzin* család* семь*'),
    ('run', 'gym fitness* workout* training sport* sportschool* gimnasio* palestra* ginásio* siłowni* edző* спорт*'),
    ('water', 'water* wasser* eau agua* acqua* água* woda wody víz* вода воды'),
    ('router-wireless', 'network* wifi internet netwerk* netzwerk* réseau* rete rede sieć hálózat* сеть интернет'),
    ('palette', 'scene scenes mood* sfeer* szene* stimmung* ambiance* escena* scen* cena cenas jelenet* сцен*'),
    ('heart', 'favorite* favourite* favorit* favoriet* favori* preferit* ulubion* kedvenc* избранн*'),
    ('weather-night', 'night* bedtime nacht* nuit* noche* notte* noite* noc nocn* éjszak* ночь ночн*'),
    ('clock-outline', 'clock* klok* uhr* horloge* reloj* orolog* relógio* zegar* óra час часы'),
    ('cog', 'settings instellingen* einstellung* paramètres réglages ajustes configur* impostazion* definições ustawieni* beállítás* настройк*'),
    (HOME, 'home house main overview start dashboard thuis* huis overzicht* hoofd* zuhause haus übersicht* startseite accueil* maison aperçu inicio* casa '
           'resumen principal* panoramica* início* dom główn* przegląd* otthon* ház főoldal* áttekint* дом главн* обзор*'),
)

# What the tiles are, by domain, or by the name of a card of the screen's own. A tile left out here (one that goes to a
# page, a button, a plugin's) says nothing of the page.
TILES = {
    'light': 'lightbulb-group', 'climate': 'thermometer', 'water_heater': 'water-boiler', 'humidifier': 'water-percent', 'fan': 'fan',
    'media_player': 'music-note', 'remote': 'remote-tv', 'cover': 'blinds', 'camera': 'cctv', 'image': 'cctv', 'weather': 'weather-partly-cloudy',
    'sun': 'weather-sunny', 'vacuum': 'robot-vacuum', 'lock': 'lock', 'alarm_control_panel': 'shield-home', 'person': 'account-group',
    'calendar': 'calendar', 'todo': 'script-text', 'timer': 'timer-outline', 'scene': 'palette', 'script': 'script-text', 'automation': 'script-text',
    'switch': 'toggle-switch', 'input_boolean': 'toggle-switch', 'sensor': 'gauge', 'binary_sensor': 'gauge', 'number': 'gauge', 'input_number': 'gauge',
    'screen.clock': 'clock-outline', 'screen.nightstand': 'weather-night', 'screen.settings': 'cog', 'screen.map': 'map-marker', 'screen.energy': 'flash',
    'screen.energy_today': 'flash', 'screen.solar_today': 'solar-power', 'screen.call': 'phone', 'screen.text': 'script-text',
}


def plain(text):
    """A text as its words are compared: small letters without accents, one space around each word."""
    text = text.lower().replace('ß', 'ss').replace('ł', 'l')
    text = ''.join(letter for letter in unicodedata.normalize('NFKD', text) if not unicodedata.category(letter).startswith('M'))
    return f" {' '.join(re.findall(r'[^\W_]+', text))} "


def rules():
    """The tables as both sides use them: a word is looked for with the space before it, and with the one after it where
    it is a whole word."""
    def pattern(word):
        found = plain(word.replace('_', ' '))
        return found[:-1] if word.endswith('*') else found
    return {'home': HOME, 'other': OTHER, 'names': [[icon, list(dict.fromkeys(pattern(word) for word in words.split()))] for icon, words in NAMES],
            'tiles': TILES}


RULES = rules()


def of_name(name):
    """The icon a page's name asks for, or None."""
    name = plain(name)
    return next((icon for icon, words in RULES['names'] if any(word in name for word in words)), None)


def of_tiles(page):
    """The icon of what takes the most cells of a page, the first of two alike; None where no tile says anything."""
    cells = {}
    for tile in sorted(page['tiles'], key=lambda tile: (tile['placement']['row'], tile['placement']['column'])):
        content = tile['content']
        kind = f"screen.{content['name']}" if content['kind'] == 'builtin' else content['entityId'].split('.')[0] if content['kind'] == 'entity' else ''
        if kind in TILES:
            cells[TILES[kind]] = cells.get(TILES[kind], 0) + tile['placement']['columns'] * tile['placement']['rows']
    return max(cells, key=cells.get) if cells else None


def automatic(page, home=False):
    """The name of the icon the Dock shows for a page without one of its own; `home`: it is the Home page."""
    title = page['topbar']['title']
    return (title['source'] == 'text' and of_name(title['text'])) or (HOME if home else of_tiles(page)) or OTHER


def in_dock(page):
    """Whether the Dock shows a page at all: not one it leaves out, nor one a swipe skips."""
    return page['navigation'].get('showInDock', True) and not page['navigation']['excludeFromPagination']
