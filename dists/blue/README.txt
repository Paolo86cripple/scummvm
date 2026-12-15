ScummVM Blue for Windows (64-bit)
=================================

ScummVM Blue is a fork of ScummVM that adds games upstream ScummVM does not
play yet. Everything ScummVM supports still works.

Added in this fork
  Black Dahlia (Take 2, 1998)    new "blackdahlia" engine, plays to the ending
  Discworld Noir (1999)          Tinsel engine work, plays to the ending
                                 (English Windows 3-CD version)
  Hell: A Cyberpunk Thriller     new "hell" engine, plays to the ending
  (Take-Two, 1994)               (English DOS CD version)
  The Journeyman Project 3:      new "jmp3" engine, plays to the ending
  Legacy of Time (1998)          (English Windows version, GOG copy)
  Riana Rouge (1997)             new "riana" engine, plays to the ending
                                 (English Windows 3-CD version)
  Ripper (Take-Two, 1996)        "ripper" engine (ScummVM pull request 8076),
                                 plays to the ending (English DOS 6-CD version)
  The X-Files Game (1998)        new "xfiles" engine, plays to the ending
                                 (English DVD edition)
  Under a Killing Moon (1994)    new "texmurphy" engine, plays to the ending
                                 (English DOS CD version 1.97)
  Tex Murphy: Overseer (1998)    "texmurphy" engine, plays to the ending
                                 (English Windows version, GOG copy)

No game data is included. You need your own copy of each game.

Start
  1. Extract the whole zip to a folder of its own, for example
     C:\Games\ScummVM Blue. Do not run it from inside the zip.
  2. Double-click scummvm.exe.
  3. Click "Add Game...", pick the folder with your game files, and confirm.
  4. Click "Start". ScummVM warns that the game is not fully supported;
     accept the warning to play.

This build is portable: settings are kept in scummvm.ini next to scummvm.exe
and saves in the Saves folder next to it, so it does not touch an existing
ScummVM installation. Autosave is off by default; save by hand while playing.
To remove it, delete the folder.

Setting up the games
  Discworld Noir
    Copy the contents of the cd1 folder from CD 1, cd2 from CD 2 and cd3 from
    CD 3 into one game folder, with the files directly in it (no cd1/cd2/cd3
    subfolders). Repeated files are identical; skip or replace them. The
    result is 317 files, about 1.2 GB.

  Black Dahlia
    Put the installed game folder (with bd_win.exe and SCRIPT\) and the
    contents of all eight CDs in folders under one game folder, for example
      Black Dahlia\HDD\BlackDahlia\
      Black Dahlia\CD1\ ... Black Dahlia\CD8\
    and add that game folder. The engine searches the whole tree, so the exact
    layout is flexible.
    Controls: left click to act, hold the left button and move to look
    around, right click or Esc for the game menu, F1 for help, Tab shows the
    hotspots, Esc or Space skips a movie.

  The X-Files Game
    Copy the English folder from the DVD into a game folder and add that
    game folder (the engine finds XFiles.hdb and XFiles.gam in
    English\MININST). Only the English DVD edition is recognised.
    Controls: left click to act, Esc for the game menu.

  Under a Killing Moon
    Add the folder that holds TEX197.EXE, ROOMTEXT.AP and the other .AP
    files with all the game data in it (in the Steam copy this is the TEX3
    folder). Only the English DOS CD version 1.97 is recognised.
    Controls: as in the original. Space switches between walking and the
    interactive mode, the mouse steers while walking, the right button
    stops, P opens the main menu.

  Tex Murphy: Overseer
    Add the folder that holds OVERSEER.EXE, SOS9505.DLL and the .LS files
    (the GOG install folder). Only that English Windows version is
    recognised. Controls: as in the original. The arrow keys or the right
    mouse button walk, Shift runs, Home and End look up and down, Page Up
    and Page Down crouch; the system, inventory and travel panels open at
    the top, right and left edges of the screen.

  The Journeyman Project 3: Legacy of Time
    Add the folder that holds Legacy.exe and the data and J3data folders
    (the GOG install folder). Only that English Windows version is
    recognised. Controls: as in the original. Hold the left button to look
    around (the view turns faster the further the pointer is from the
    centre), click a hotspot to walk or act and hold it to keep walking,
    drag items to and from the left bowl, click the centre bowl to change
    disguise, Esc skips a movie. Ctrl+F5 opens the ScummVM menu for saving
    and loading.

  Riana Rouge
    Make a game folder with Riana.exe from the first CD and the contents of
    the three CDs in subfolders named disk1, disk2 and disk3, and add that
    game folder. Only the English Windows version is recognised.
    Controls: left click to act, Space skips a movie, the small bar at the
    bottom of the screen opens Save, Load, Skip and Quit.

  Hell: A Cyberpunk Thriller
    Make a game folder with the installed DOS game (HELL.COM, HELL.DAT,
    HELL.ML, MAPS.ML, SCRIPT.ML and the rest) and the contents of the CD in
    a subfolder named cd, and add that game folder. Only the English DOS
    version is recognised. The original DOS program runs inside the engine.
    Controls: as in the original. Left click to act, right click to cancel,
    move the pointer to the top of the screen for the toolbar, Esc skips a
    movie.

  Ripper
    Make a game folder with the files from the INSTALL folder of CD 1
    (RIPPER.EXE, INTERFAC.PL, SOUND.PL, SCRIPT.PL and the rest) and the
    contents of the six CDs in subfolders named cd1 to cd6, and add that
    game folder. Only the English DOS version is recognised.
    Controls: left click to act, Esc skips a movie, move the pointer to the
    top of the screen for the toolbar (WAC, map, save, restore, quit).

All nine games are new work and are marked unstable. Please report bugs at
https://github.com/Alexbeav/scummvm-blue/issues with a save from just before
the problem and a screenshot.

Licence
  ScummVM and ScummVM Blue are free software under the GNU General Public
  License, version 3 or later (COPYING). Third-party licences are in
  LICENSES\. The source code for this build is at
  https://github.com/Alexbeav/scummvm-blue (the release tag names the exact
  commit).

Discworld Noir is (c) Perfect Entertainment and GT Interactive; Discworld is a
trademark of the Terry Pratchett estate. Black Dahlia, Hell and Ripper
are (c) Take-Two Interactive. This project is not affiliated with them or with
the ScummVM team.
