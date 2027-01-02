// The words people look for a plugin with. A maker writes a name and a line in one language or two; someone looks for
// "vuilnis", "garbage" or "Abfall" and means the same plugin. Each row here is one thing in the ten languages of the
// editor, and a word of a row finds every plugin that says any other word of it, in whatever language its maker wrote.
// So no plugin needs a list of search words of its own, and one that appears tomorrow is found the same way.
// A row holds only words that mean that thing and little else ("bin" and "sun" are in too many others).
import { nameWords, queryWords } from "./search";

const ROWS = [
  // Buses and trains
  "train trein zug bahn tren treno comboio pociag поезд vonat bus autobus tram metro subway ubahn transit departures departure vertrektijden abfahrt abfahrten departs salidas partenze partidas odjazdy indulas ov opnv haltestelle bushalte bahnhof автобус остановка villamos",
  // The bins
  "waste garbage trash rubbish recycling bins afval vuilnis vuilnisbak kliko container mull abfall mulltonne dechets poubelle poubelles basura residuos rifiuti spazzatura lixo smieci odpady мусор отходы szemet hulladek",
  // The sun on the roof
  "solar pv photovoltaic zonnepanelen zonnepaneel zonnestroom zonne-energie omvormer photovoltaik solaranlage balkonkraftwerk solaire panneaux solares fotovoltaica fotovoltaico pannelli paineis fotowoltaika panele солнечные napelem inverter",
  // What power costs and uses
  "electricity energy tariff tibber nordpool stroom stroomprijs energie energieprijs elektriciteit strom strompreis electricite electricidad elettricita eletricidade energia prad электричество энергия aram villany",
  // Rain and the weather
  "rain precipitation regen buienradar neerslag regenradar niederschlag pluie lluvia pioggia chuva deszcz opady дождь eso csapadek",
  "weather forecast weer weerbericht weersverwachting wetter wettervorhersage meteo tiempo clima previsioni previsao pogoda prognoza погода idojaras",
  "pollen hooikoorts hayfever allergie allergy pollenflug heuschnupfen polen alergia polline allergia pylki пыльца аллергия",
  "air co2 luchtkwaliteit luft luftqualitat fijnstof feinstaub voc pm25 qualite aire aria powietrze воздух levego",
  // Days and time
  "calendar agenda kalender appointment afspraak afspraken termin termine calendrier calendario kalendarz wydarzenia календарь naptar event events",
  "birthday birthdays verjaardag verjaardagen geburtstag geburtstage anniversaire anniversaires cumpleanos compleanno compleanni aniversario aniversarios urodziny рождения szuletesnap",
  "clock klok uhr horloge reloj orologio relogio zegar часы ora wordclock woordklok",
  "timer kookwekker eierwekker eieruhr wecker minuteur temporizador minutnik таймер idozito pomodoro countdown aftellen",
  // Sound and picture
  "music muziek musik musique musica muzyka музыка zene spotify sonos song nummer playlist album vinyl platenspeler plattenspieler",
  "radio zender radiosender emisora stazione radyo rozglosnia радио webradio internetradio",
  "film films movie movies cinema bioscoop kino serie series tv televisie fernsehen television pelicula peliculas filmy фильм кино mozi jellyfin plex",
  "photo photos foto fotos picture pictures bilder fotolijst bilderrahmen diavoorstelling images zdjecia фото fenykep kepek slideshow",
  "news nieuws nachrichten actualites noticias notizie wiadomosci новости hirek headlines",
  // The house
  "printer printing 3d 3d-printer drucker imprimante impresora stampante impressora drukarka принтер nyomtato bambu creality filament",
  "washing washer laundry wasmachine wasdroger droger wassen waschmaschine trockner waschen lave-linge lessive lavadora secadora lavatrice pralka стиральная mosogep dryer",
  "lock slot deurslot code schloss turschloss serrure cerradura serratura fechadura zamek замок zar keypad pincode alarm",
  "camera kamera webcam telecamera камера",
  "heating thermostat verwarming heizung chauffage calefaccion riscaldamento aquecimento ogrzewanie отопление термостат futes termostat termosztat cronotermostato climate klimaat",
  "task tasks todo taak taken takenlijst boodschappen boodschappenlijst shopping aufgaben einkaufsliste taches courses tareas compras spesa tarefas zadania zakupy задачи покупки teendok bevasarlolista",
  "wifi wlan gast gasten guest guests gaste invites invitados ospiti convidados goscie гости vendeg qr",
  "voice spraak stem sprachassistent sprache voix voz voce glos голос hang assist microphone microfoon",
  "toothbrush tandenborstel zahnburste brosse cepillo spazzolino escova szczoteczka щетка fogkefe",
  "pool zwembad schwimmbad piscine piscina basen бассейн medence",
  "desk bureau zit-sta schreibtisch escritorio scrivania biurko стол asztal",
  "bluetooth presence aanwezigheid proxy",
  // On the road
  "traffic travel reistijd verkeer file files stau verkehr trafic trafico traffico transito korki пробки forgalom waze commute",
  "fuel petrol gas benzine brandstof tanken tankstation benzin diesel tankstelle carburant essence gasolina carburante combustivel paliwo бензин uzemanyag",
  "plane planes flight flights aircraft vliegtuig vliegtuigen vlucht flugzeug flugzeuge avion avions vuelo aereo aerei aviao samolot самолет repulo",
  // For fun
  "game games spel spelletje spellen spiel spiele jeu jeux juego giochi gioco jogo gra игра jatek charades hints",
  "screensaver schermbeveiliging bildschirmschoner economiseur salvapantallas salvaschermo wygaszacz заставка kepernyokimelo",
].map((row) => row.split(" ").flatMap((word) => queryWords(word)));

// A word of a row starts a longer one ("trein" in "treinen", "Abfall" in "Abfallkalender"); a short one only stands alone.
const WHOLE = 5;
const begins = (long: string, short: string) => long === short || (short.length >= WHOLE && long.startsWith(short));
/** The words that mean what was typed, itself not among them; none for a word of fewer than three letters. */
export function meansAlso(typed: string): string[] {
  const [word = ""] = queryWords(typed);
  if (word.length < 3) return [];
  return [...new Set(ROWS.filter((row) => row.some((own) => begins(word, own) || begins(own, word))).flat())].filter((own) => own !== word);
}
/** Whether a text says one of these words, each as a word of its own or the start of one. */
export function says(text: string, also: readonly string[]) {
  const words = nameWords(queryWords(text.replace(/[.,:;!?()/'’"·]/g, " ")).join(" "));
  return also.some((one) => words.some((word) => begins(word, one)));
}
