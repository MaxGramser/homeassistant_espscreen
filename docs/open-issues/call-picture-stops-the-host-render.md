# A call's picture stops the host render

## The symptom
`tools/render/features.py jc8012p4a1` (calls between screens, on the 10.1 built for the computer) stops in the calls
round on dev b29f2598 (2026-12-06): the screen rings, the call turns live, it asks for the other screen's picture
(`asked for camera.tessera_call`), logs `camera: loaded, ... bytes`, and the program is gone. The script then reports
`ConnectionNotEstablishedAPIError: Not connected to render-jc8012p4a1` after 13 pictures (the to-do round, the call
list, the call page, the ring); no live call, sound call or doorbell picture is drawn.

## What we know
- It happens with the script's own drawn stand-in pictures and with photographs (`--pictures`, 1280 x 720), with the
  host keeping pictures as a board with PSRAM does (`KEPT_PAGES_HOST=1`, `PICTURES_HOST_BYTES=6291456`) and without.
- The picture loads (1.6 to 2.2 MB, `picture:355`): the end comes after that line, before the next render.
- A doorbell's ring with a photograph draws on the same build (`tools/render/welcome.py`, 2026-12-06), so the picture
  path in general works; it is the call's picture, or what the call does once it has one.

## Ruled out
- The pictures themselves: drawn stand-ins stop it too.
- The host's picture budget: it stops with and without the P4's budget.

## Candidates
- The call view's live room (module_call.cpp) on the host: something a real P4 has (the camera of its own, the audio
  owner, a task) that the host program lacks, which a live call reaches only after its first picture.
- A real fault of the call view after its first picture, which a P4 on the bench would show as a restart.

## The deciding experiment
Run the host program under lldb (`build.program` of the render, started by hand, then the calls round of features.py
against it) for the backtrace at the stop. Then a call between two P4 screens on the bench: if a screen restarts when
the call turns live, it is the firmware's; if not, the host's.

## Pointers
tools/render/features.py (the calls round, `send_call`), components/smart_display/module_call.cpp, picture_loader.h.

## Solved

2026-12-13: a real fault of the firmware, the second candidate. A full view's first still lifts the view's name over the
picture (`picture_rounds_lvgl.h`), and a call's view has no name: LVGL was handed a null pointer. A call on a P4 streams, so
it met this only when its stream had failed and the view fell back to stills; then the screen restarted. `features.py
jc8012p4a1` runs to its end now (30 pictures), and `tools/render/run.py guition --only owner` answers a call with a still.
