# Signals: what Tessera tells automations, and does for them

A plugin, or a part of the app such as Zoom, can tell Home Assistant that something happened (an **event**) and do something
an automation asks for (an **action**). It declares both, with the fields they carry, and that declaration is all there is to
add: the check, the way to and from Home Assistant, the page in Events and its wizard are the same for every one of them.

## On the bus

Two events of Home Assistant carry them all, flat:

| Event | From | Fields |
|---|---|---|
| `esp_screens_event` | Tessera | `source`, `event`, `screen` (its device name, when it happened on one), and the event's own fields |
| `esp_screens_action` | an automation | `source`, `action`, `screen`, and the action's own fields |

`source` is the plugin's id, or `zoom`. `screen` is a screen's device name, the name Home Assistant shows, a room, or a list of
those. An action that is for one screen (`screens: one`) needs exactly one that can; any other goes to those named, or without
`screen` to every screen that can.

## The declaration

A plugin writes it in its manifest (plugin API 0.35), the app in a dict beside its code (`SIGNALS` in `zoom_calls.py`):

```yaml
events:
  - id: done
    label: done            # a key of the translations, as every text
    hint: done_hint
    fields:
      - { id: name, kind: text, label: name, filter: true }
      - { id: minutes, kind: number, label: minutes }
actions:
  - id: start
    label: start
    screens: one           # one, or any (the default)
    fields:
      - { id: minutes, kind: number, label: minutes }
      - { id: loud, kind: toggle, label: loud }
      - { id: mode, kind: choice, label: mode, default: soft, options: [{ value: soft, label: soft }, { value: hard, label: hard }] }
```

- `kind` is `text` (255 characters), `number`, `toggle` or `choice`. A field cannot be called source, event, action or screen.
- An event sends every field it declares. `filter` lets the wizard ask which words the text must hold.
- An action's field without a `default` must be given. A toggle nobody mentions is **off**: nothing goes on by itself.
- A field of an action with the name and the kind of one of the event is filled from it (`{{ trigger.event.data.minutes }}`),
  so the wizard does not ask for it.
- At most eight events, eight actions and eight fields each.

## The road

| Step | Where |
|---|---|
| Check of the declaration | `declared()` in `plugin_manifest.py`, which the plugins repository runs as well |
| The register, the check of what goes out and comes in | `signals.py`: `Signals.tell()`, `Signals.do()` |
| Zoom | `zoom_source()` and `zoom_do()` in `manager/calls.py`, the declaration in `zoom_calls.py` |
| Plugins | `Plugins.signal_sources()` in `plugins/answers.py`: every plugin on a screen that declares any |
| On the screen | `tessera::emit(this, "done", fields)` sends an event; `Plugin::on_action(action, fields)` gets an action, with every field, also in standby |
| Saving an automation | `automations.py`: the kind of an automation is `alert`, `doorbell` or a source, which may fire its own actions alone |
| In the editor | `web/src/model/signals.ts`, `SignalsView.vue`, `SignalWizard.vue`, all from the declaration; the events also start an alert (`TriggerStep.vue`) |

What is not declared does not go through: an unknown source, action or field, a missing value or a wrong kind is one line in the
app's log and nothing else. A source may say 30 events a minute on a screen; more are dropped, with a line. A screen is asked only
for what the version of the plugin it runs declares.

## Adding one

- **To a plugin**: declare it, call `emit` or answer `on_action`. The plugins repository's docs/MANIFEST.md has the fields.
- **To the app**: a dict like `zoom_calls.SIGNALS`, its words under `addon.signals.<source>` in the translations (with a
  `summary`), and `signals.built_in(...)` with `can` (which screens) and `do`. Its id goes into `EVENT_PARTS` in
  `plugin_manifest.py`, so no plugin takes the name.

`tests/test_signals.py` proves the road with a source of its own, `tests/test_zoom_calls.py` Zoom over it,
`web/tests/signals.spec.ts` the automations, and the host probe (docs/TESTING.md) the screen's end.
