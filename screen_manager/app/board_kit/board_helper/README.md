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
- **Share it with everyone.** Say to the AI:

  > Share my board with everyone.

  Your board then stands in Tessera under Plugins > Boards, with your name. You need an account on GitHub and a photo of the
  screen. The AI puts the files in a repository of yours and asks to have it listed; it shows you everything first.

A board you share is yours to look after. For a new version you say "Make an update of my board" in this folder; there is
nothing to ask anyone. When a new Tessera does not work with your board yet, GitHub sends you a message, and until you
have mended it everyone's screen stays as it is.

Never put a password, a Wi-Fi name or a token in these files. They need none.
