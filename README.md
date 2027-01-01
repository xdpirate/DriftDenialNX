# DriftDenialNX

**Eliminates Nintendo Switch stick drift through software**

![App screenshot](screenshots/screenshot0.jpg)

<div style="text-align: center;">
  <img src="screenshots/screenshot1.jpg" width="32%" />
  <img src="screenshots/screenshot2.jpg" width="32%" />
  <img src="screenshots/screenshot3.jpg" width="32%" /><br />
  <img src="screenshots/screenshot4.jpg" width="32%" />
  <img src="screenshots/screenshot5.jpg" width="32%" />
  <img src="screenshots/screenshot6.jpg" width="32%" /><br />
  <img src="screenshots/screenshot7.jpg" width="32%" />
  <img src="screenshots/screenshot8.jpg" width="32%" />
  <img src="screenshots/screenshot9.jpg" width="32%" /><br />
</div>

Worn or defective analogue sticks can report small movements even when you are not touching them (commonly known as "drift"), which makes characters walk and cameras spin by themselves without any input. DriftDenialNX adds a configurable deadzone to each stick of each controller, so the small unwanted movements are filtered out before the game receives them. It runs in the background on homebrewed consoles running [Atmosphere](https://github.com/Atmosphere-NX/Atmosphere), works in games and homebrew, and you configure it with a small app.

**Download the latest release from [releases](https://github.com/xdpirate/DriftDenialNX/releases/latest)!**

## Features

* An automatic calibration wizard that suggests values for your particular sticks
* Set a deadzone from 1 to 50% per stick (a percentage of the stick's range that will be ignored)
* Set a saturation point from 0-100% (how far to push the stick before it registers at its maximum)
* Set a negative deadzone from 0-90% (for games with their own deadzone: the stick's output starts at this value as soon as it moves)
* Set a response curve from -100% to +100% (makes the stick softer or more sensitive around the centre, for finer control)
* Axis snap (8-way, 4-way or diagonal-only) per stick
* Game profiles let you apply separate settings to specific games
* Export and import all settings as a zip file
* Touch screen support in the app
* Two switchable preview views shows exactly where your stick is (live) and what the game will see (preview)
* Starts by itself when the console boots
* Changes apply immediately, no reboot needed (except if disabling the sysmodule)
* Settings are per controller: built-in/handheld controls, Joy-Cons and Pro Controllers (3rd party controllers should also work, but are as of now untested, feedback welcome)
* Supports all connected controller slots (1-8)

## Usage notice

Keep in mind that a software solution such as this can merely *hide* the drift, it does not repair the stick. If the drift gets worse, or exceeds the limits of the program, you should either [change out the stick module](https://www.ifixit.com/Guide/Left+Joy-Con+Joystick+Replacement/113182), or buy a new one. 

If you have to buy a new one, I urge you to buy a quality 3rd party controller (such as one from 8bitdo), to avoid having the same problem down the line in 6 months, and to avoid supporting manufacturers that release defective products.

## Install

1. Download the [newest release](https://github.com/xdpirate/DriftDenialNX/releases/latest), unpack the zip file, and copy its contents to the root of the SD card, overwriting and merging folders.
2. Reboot the console into Atmosphere. The module starts automatically upon boot.

## Basic usage

1. Start **DriftDenialNX** from the Homebrew Menu.
2. Choose the controller you want to set up in the **Controller** row.
3. Either run the auto-calibration function, or read on to define values manually
4. Look at the live stick view. If the dot(s) sit(s) off-center while you are not touching the stick, that is your drift. Raise the **Deadzone (left stick)** or **Deadzone (right stick)** until the preview says `games see: CENTERED`, then add another % or two for good measure.
5. Press **X** to save. That is all: games now see the filtered input. Press + or the Home button to exit
6. Play on with no drift!

### App controls

| Button | Action |
| --- | --- |
| Up / Down | select a row |
| Left / Right | change value |
| L / R | change value by 5 |
| A | confirm / activate |
| B | back to main page |
| X | save |
| Y | reset/delete settings |
| ZL | open diagnostics page |
| ZR | open options page |
| - | toggle stick preview |
| + | quit |

## Explanation of pages and their options

### Main page

This opens by default when the app is started, and when you return from the Diagnostics or Options page by pressing **ZL** or **ZR** again.

* **Game profile**: Use to set settings for all games, or have separate settings per game.
* **Auto-calibration**: launches an auto-calibration wizard that guides you through the process of measuring your stick drift and travel, in order to suggest values to use. Flip the option between left, right or both sticks, then press **A** to start the calibration.
* **Deadzone**: the main option to eliminate drift. This sets how much of the stick's inner range should be ignored in order to cancel out drift. Set it to a few percent above your maximum drift for the best effect.
* **Saturation point**: controls how far a stick has to be pushed before it reaches its maximum value. At 0%, any movement outside the deadzone is full deflection, at 100% it functions like normal. It's configurable per controller/slot. Stick previews show a green ring at the saturation point (if it's below 100%)
* **Negative deadzone**: the opposite of a deadzone, for games that have a deadzone of their own that you can't turn off. Normally a game ignores small stick movements, so a slightly moved stick does nothing. With a negative deadzone, the moment the stick moves (past your own deadzone, so drift is still ignored), the output jumps to this value and then rises smoothly to 100% at full tilt, so the game's own deadzone is skipped. At 0% it is off. Start around 5-15% and raise it until the game reacts immediately. Don't set it so high that tiny movements turn into big ones. Stick previews show a blue ring where the output starts (if it's above 0%). It is applied last, after the deadzone, rescale and saturation point, so it is always safe to combine with them. Keep a deadzone set that is above your drift, or the drift will be lifted too.
* **Response curve**: changes how the stick *feels* between the centre and the edge, without moving either end: the centre is still the centre, and a fully pushed stick still reads full. At `0%` the stick behaves normally (a straight line: push it halfway and the game sees halfway). A **positive** value makes the stick *softer* around the centre: small pushes give even smaller movements, so it is easier to make fine adjustments (aiming, slow walking), and the output catches up towards the edge. For example, a half push might give about a third of full speed. A **negative** value does the opposite and makes the stick *more sensitive* around the centre: small pushes already give a good amount of movement, which is handy for a stiff stick or a game that feels sluggish. The further from 0%, the stronger the effect. Stick previews show a small graph of the curve (push on the bottom, output on the left), with a dot where your stick is right now. The dotted line is the unchanged straight line. The curve is applied after the deadzone, rescale and saturation point, and just before the negative deadzone.
* **Rescale**: remaps the remaining stick range so there is no jump when the stick leaves the deadzone. Turn it off for a plain cut-off. This is set per stick, per controller.
* **Axis snap**: snaps the stick direction to a fixed set of directions while keeping how far it is pushed. `None` is off. `Principal (8-way)` snaps to N, NE, E, SE, S, SW, W and NW, `Cardinal (4-way)` to N, S, W and E, and `Intercardinal (4-way diagonal)` to NE, SE, SW and NW. Useful for menus, 2D games and games that need precise straight or diagonal movement. It is applied last, after everything else. Set per stick, per controller (and per game profile).
* **Copy above settings to all controller slots**: handy if you use several controllers with the same problem.
* **Delete this/these profile(s)**: shown when editing a game-specific profile. Deletes the profile(s) of the selected game(s) and falls back to the global profile.

Player slots follow the order in which the console assigned the controllers. If you swap which controller is Player 1, the settings stay with the slot, not the controller.

### Diagnostics page (ZL)

This page shows diagnostic information used for troubleshooting: the raw stick values, the connected controllers and the health of the sysmodule (version, sessions and how many are filtered, SD card and config status, loaded profiles, uptime, logging, memory used), and how much memory the app itself uses (heap and static data). If the app and the sysmodule are from different releases, a warning is shown at the top. Press **B** or **ZL** to go back to the main page.

### Options page (ZR)

* **Start at boot**: whether the sysmodule should start at boot. Essentially an enable/disable toggle for the whole app. Takes effeect after a reboot.
* **Activate debug logging**: off by default. When on, the module and the app write log files to `sdmc:/config/DriftDenialNX`, to help with troubleshooting. Leave this off normally, because it writes to the SD card.
* **Theme**: dark mode, light mode, and custom theme. Pressing **A** on the `Custom` option will open up a dialogue box where you can define custom colours. Tap a hex field, or press **ZR** on a colour, to type the value with the on-screen keyboard. You can also define them in `smdc:/config/DriftDenialNX/config.ini`.
* **Reboot console**: does what it says on the tin. Will prompt you if you have unsaved changes and offer to save.
* **Export settings**: saves `config.ini` and all game profiles to `sdmc:/config/DriftDenialNX/ddnx-export-YYYYMMDDHHMMSS.zip`. Unsaved changes are not included, press **X** first.
* **Import settings**: lists the `.zip` files in `sdmc:/config/DriftDenialNX`. Pick one with **A**. Files that are not valid exports (no `config.ini`, damaged) are rejected without changing anything. A valid file asks for confirmation: **overwrite** (**A**) replaces `config.ini` and all per-game profiles, **merge** (**Y**) replaces `config.ini` and the profiles in the zip but keeps your other existing profiles (only offered if there are any). Neither can be undone.
* **Delete all per-game profiles**: deletes every game-specific profile. Your global settings are kept.
* **Delete all settings**: deletes all game profiles, and resets the app to its defaults.
* **About DriftDenialNX**: shows information about the app.

The sysmodule cannot be stopped while the console is running: Atmosphere's service manager would crash the console the next time anything uses controller input. To turn it off, disable **Start at boot**, then reboot.

The configuration file lives at `sdmc:/config/DriftDenialNX/config.ini` and is automatically generated by the app. Game profiles live in `sdmc:/config/DriftDenialNX/games`.

## Troubleshooting

* **Header says `sysmodule: NOT running`.** Check that `atmosphere/contents/00FF000044444E58/`
  contains `exefs.nsp` and `flags/boot2.flag` (and that **Start at boot** is not disabled),
  then reboot. Turn on logging and attach the text files generated in `config/DriftDenialNX` when reporting a problem.
* **The console shows an error screen right after boot, or hangs at the Nintendo logo.** Delete
  `atmosphere/contents/00FF000044444E58` from the SD card on a PC (or only its `flags/boot2.flag`
  to stop the automatic start) and report the problem. If there's been a major firmware upgrade, disable the sysmodule while you wait for me to release an update.
* **Games do not seem to use the deadzone.** The filter only applies to games and homebrew, not to
  the Home menu or overlays. Make sure you pressed **X** to save, and that you set the deadzone
  for the controller that is actually in use.

## Known limitations

* Not applied in the Home menu or overlays (only games and homebrew).
* Homebrew (game ports and other apps started from the Homebrew Menu, in applet mode or through title takeover) is filtered with the **global** settings. Game profiles cannot be used for it: every homebrew program runs inside the same host program, so the sysmodule has no way to tell two of them apart. Homebrew that is installed as its own title (for example as a forwarder) shows up in the game list like any game and can have a profile.
* Button presses derived from the stick direction (for example a stick used as a D-pad) are not
  recomputed. This does not matter for small deadzones.

## Building

### With Docker (recommended)

No toolchain is needed on your machine, only Docker. The image is Debian-based (devkitPro's
`devkita64`) with libnx and Atmosphere with its libraries prebuilt:

```
docker build -t driftdenialnx-build .
# optional: pin versions
#   docker build --build-arg AMS_REF=<tag> --build-arg LIBNX_REF=<tag> -t driftdenialnx-build .

docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/work driftdenialnx-build
```

The SD-card tree appears in `./dist`. After editing sources, rerun the `docker run` line; only
the project is rebuilt. For a shell inside the container, add `bash` at the end of the command.

### Without Docker

Prerequisites: devkitPro (devkitA64, libnx) and an Atmosphere source checkout that builds on its
own.

```
tools/install_into_atmosphere.sh /path/to/Atmosphere
```

## How it works

Games read input from a 0x40000-byte shared-memory block that `hid` hands out through
`IAppletResource::GetSharedMemoryHandle`; clients map it read-only. The sysmodule is a
man-in-the-middle (MITM) of `hid`. For each game or homebrew client it:

1. forwards `CreateAppletResource` to the real service, so the real block is still created
   for that client,
2. maps the real block read-only and creates its own,
3. runs a thread (about 200 Hz) that copies the real block into its own; for every controller
   with a deadzone configured (npad entries 0 to 7 = Player 1 to 8, 8 = handheld / built-in), every
   stick sample in every lifo (full key, handheld, joy dual, joy left, joy right, system ext;
   all history entries) is passed through a **radial** deadzone, staged in a scratch buffer so
   clients never see unfiltered values,
4. gives the client the handle of its own block.

All other `hid` commands are forwarded untouched. The Home menu, overlays and other system
modules are not intercepted.

The app communicates with the sysmodule through a tiny in-memory IPC service (`dz:cfg`), so
no files are written while you use it.

### Implementation notes

Things that took effort to find out and may help other Atmosphere module authors:

* **Title ID range.** Atmosphere's loader treats IDs from `0x0100000000010000` upward as games
  and looks for a base game package, so an SD-only module with such an ID is never launched by
  `boot2`, silently, while launching it by hand works. Custom modules belong in the `0x00FF...`
  range.
* `CreateAppletResource` carries one 8-byte value (the aruid) plus the process ID in the IPC
  header. libstratosphere models "process ID in the header" as a parameter that also occupies 8
  raw bytes, so the handler declares only the process ID and reads the aruid from the request in
  the TLS buffer. Declaring both makes libstratosphere reject every request (`2011-0301` in
  games).
* The server needs domain support (`MaxDomains > 0`) because clients may convert the session.
* A MITM module cannot be terminated: `sm` keeps a session to its query interface and aborts
  (console crash) at the next lookup of the MITM'd service. Hence there is no "stop" button.
* There is intentionally no `mitm.lst`: with it, `sm` blocks every `hid` client until the
  module registers, so a module that fails to start would hang the boot at the logo.
* `hid` must be registered with `sm` before the MITM can be installed, so the module retries at
  boot; if another copy already installed the MITM it exits quietly.

## LLM disclosure and policy

I've been looking for something that adds deadzones to Nintendo Switch controllers since it became apparent that Switch sticks get drift at a high rate. Even with high activity in the NX homebrew scene, no one ever made an implementation of this, and it was never added to the official firmware either, even though it could "fix" a ton of controllers that only had slight drift within the first ~15% of the sticks' range.

I dislike the proliferation of LLMs as much as the next guy, but I've also come to accept that they're here to stay. I'm an IT professional with a degree, and a developer, so I have knowledge of the the tools and methodologies involved in creating software like this. I do not however have any knowledge of the internals of the Nintendo Switch, Atmosphere, or working with ARM-based machines, and just wanted to solve a problem, hence why this is mostly written by Claude (the free edition). I built, guided, tested, and troubleshot it, but I did not write it, so I cannot take credit for that.

You are free to ignore the project if you're opposed to LLM usage, but whining about it in issues or discussions will not be accepted. My personal opinion is that this is the only thing an LLM should be used for; as a coding agent/tutor to expedite software development, it is much more worrying that people use these statistical word generators as therapists or as a canonical source of truth.

LLM contributions are thus welcome, but **you** yourself are responsible for their contents and testing. Posting untested slop will get you barred from contributing to the project.

## Licence

This project is released under the MIT licence:

    MIT License

    Copyright ⓒ 2026 xdpirate

    Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
    associated documentation files (the "Software"), to deal in the Software without restriction, including
    without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
    copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
    following conditions:

    The above copyright notice and this permission notice shall be included in all copies or substantial
    portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT
    LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO
    EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
    IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE
    USE OR OTHER DEALINGS IN THE SOFTWARE.

## Credits

* Most of the code was written by [Claude](https://www.claude.ai/), using the Free version. 
* Icon by xdpirate, adapted from [Joy Con Graphic by Kuzer2](https://www.realclipart.com/middle/m2i8m2K9d3K9K9m2_joy-con-graphic-by-kuzer2-joy-con/) and [403 Forbidden](https://www.realclipart.com/middle/m2i8H7b1m2Z5K9H7_zusammenfassung-kw37-vandalismussch%C3%A4den-403-forbidden/).
* Inspired by [hid-mitm](https://github.com/jakibaki/hid-mitm), [MissionControl](https://github.com/ndeadly/MissionControl), and the incompetence of Nintendo in making a whole generation of controllers that cost €100 and readily break without attempting to fix it
