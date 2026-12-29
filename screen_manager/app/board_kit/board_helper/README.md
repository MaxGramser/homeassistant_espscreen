# Tessera board helper

With this folder you make a screen that Tessera does not know yet work with Tessera. You do it together with an AI that
can run commands on your computer, such as Claude Code. You need no experience with ESPHome.

## What you need

- the board, with its exact name (the shop page, or what is printed on the back);
- a USB cable that carries data, from the board to this computer;
- Claude Code or a similar AI tool, opened in this folder.

## How it goes

1. Unzip this folder, open it in Claude Code and say:

   > Make my board work with Tessera. It is a ... (name, size, a link to the shop page)

2. The AI looks up the board, tries the display and the touch over the USB cable, and asks you what you see. Your eyes
   are the test: are the colours right, is the picture the right way up, does it feel your finger where you tap?
3. At the end there are two files in `my-board/`: `board.yaml`, how the board is wired, and `tessera-board.yaml`, what
   works, what doesn't and what nobody has tried yet.

It writes test software to your board, so what is on it now is gone. The AI asks before it does that.

## Use it in Tessera

- **On your own Home Assistant.** Put the folder `my-board` in `/config/tessera-boards/`. In Tessera go to New screen >
  I have another screen > Add a board with a link or a folder, and choose the folder there.
- **Send it to someone.** Ask the AI for a zip (`python3 tools/own_board.py pack my-board`). The other person adds it in
  the same place with File.
- **Share it online.** Put the two files in a GitHub repository. Everyone can then add it with the link.

Never put a password, a Wi-Fi name or a token in these files. They need none.

You can also send your board to the Tessera project, with a pull request to
https://github.com/MaxGramser/homeassistant_espscreen (branch `dev`). `board.yaml` is written the way Tessera's own boards
are, so it fits there as it is.
