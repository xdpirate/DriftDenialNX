# v1.5.1
### Behind the scenes
* Fixed a bug that didn't filter inputs in Sphaira-created forwarders

# v1.5.0
### Features
* **Axis snap**: this new feature allows you to confine the stick output to principal, cardinal or intercardinal directions
* **Import/export settings**: new options. This produces a zip file in `sdmc:/config/DriftDenialNX` that can be kept for safekeeping. It includes all app and controller settings, and all game profiles
* **Touch support**: most of the UI now supports touch input. Tap elements or button hints to perform that action, or slide values left/right

### UI
* The game list when picking per-game profiles is now filterable
* Textual button hints have been replaced with dedicated button glyphs
* You can now swap beteween the default monospace font and a variable-width system font on the options page
* The Diagnostics page has been updated with more information
* A version mismatch warning is now shown on the Diagnostics page when the app and the sysmodule are not from the same release
* Holding Left/Right (or L/R) on a slider now speeds up the longer it is held
* In the game list, the red/green profile indicator now sits in front of the checkbox of every row (the text under the icon stays)

### Behind the scenes
* **Clean-up and memory pass** (no functional changes, no extra SD reads or writes). App: every settings/profile/zip read and write now shares one 8 KB buffer and one id list instead of six separate static buffers and four id arrays (about 60 KB less permanent RAM); the 196 KB icon decode buffer, the 16 KB installed-games list buffer and the 24 KB cache-delete list are only allocated while they are used; the zip file list is sorted in place; the three copies of "write a temp file and rename it" are one function, and the repeated "create the config folders" calls are one function; rectangles are filled row by row with a single clip (the full-screen clear that happens every frame is now plain row fills instead of a per-pixel blend). Sysmodule: the log snapshot reuses the config thread's scratch buffer (6 KB less RAM).
* **The sysmodule no longer polls the SD card.** Until now it re-read `config.ini` (and the profiles of running games) four times per second, forever. It now reads them only at start-up, when a program opens a controller session (a game starts), and when the app tells it that something was saved, imported or deleted (new `ReloadConfig` command on the `dz:cfg` service). Hand edits to `config.ini` or a profile are picked up the next time a game starts.
* Config and profile files are now read through an 8 KB buffer (was 4 KB); the sysmodule uses a static buffer for it. Config gains `<pad>_snap_left` and `<pad>_snap_right` keys.
* New `common/dz_zip.hpp` (zip writer and reader with a small inflate, no external dependencies) with host tests in `tests/test_zip.cpp`
* New `common/dz_version.hpp` is the single place for the version number. The `dz:cfg` service gets a second command that reports the sysmodule's health.

# v1.4.0
### Features
* **Per-game profiles**: New "Game profile" option at the top of the main page. Use it to switch between global settings, and game-specific settings.
* **Response curve**: New option that changes how the stick feels between the centre and the edge. Positive values make the stick softer around the centre for finer control, negative values make it more sensitive around the centre. It is applied after the deadzone, rescale and saturation point, and just before the negative deadzone. The stick previews show a small graph of the curve with a dot for the current stick position.
* New options on the options page: **Delete all per-game profiles**, **Delete installed titles cache**, and **Delete all settings** 

### UI
* The auto-calibration wizard now warns you when the measured drift is higher than half the stick's range
* The confirmation after saving now just says "Saved."
* All lists now repeat upon holding Up/Down
* Some text and button hints were adjusted

### Behind the scenes
* The config file gains `<pad>_curve_left` and `<pad>_curve_right` keys
* The app now caches installed titles and their icons to `smdc:/config/DriftDenialNX/cache`

# v1.3.0
### Features
* **Negative deadzone**: New option (per stick, per controller, 0-90%) for games that have a deadzone of their own. As soon as the stick moves past your deadzone, its output starts at the negative deadzone value instead of 0, and rises smoothly to full at the saturation point. It is applied last, after the deadzone, rescale and saturation point. Stick previews show a blue ring where the output starts (if the value is above 0%).
* **Rescale** is now a per-stick setting ("Rescale (left stick)" / "Rescale (right stick)") instead of one global value (still on by default). Existing config files keep working: the old global/per-controller value is applied to the sticks it covered until you save again.

### UI
* Pressing B on the diagnostics and options pages now takes you back to the main page (button hints updated)
* The About dialogue now shows a QR code that points to the GitHub repository
* Renamed options on the main page to make them easier to tell apart: "Deadzone (left stick)" / "(right stick)", "Saturation point (left stick)" / "(right stick)", "Negative deadzone (left stick)" / "(right stick)", "Rescale (left stick)" / "(right stick)", "Auto-calibration" and "Copy above settings to all controller slots"
* Options that trigger an action instead of just changing a value now show an `(A)` hint in the value field (auto-calibration, copy settings, custom theme, reboot console, about). The old "A: edit colours" and "press A" texts are gone
* The "Start at boot" value on the Options page is no longer green, to match the other options
* "Write log files" is now called "Activate debug logging"

### Behind the scenes
* The config file is now read through a 4 KB buffer (was 2 KB) to make room for the new per-controller settings, and gains `<pad>_negative_left`, `<pad>_negative_right`, `<pad>_rescale_left` and `<pad>_rescale_right` keys (the old global `rescale` key is no longer written)
* Added `tools/gen_qr.py`, which generates the QR code header used by the About dialogue
* The sysmodule and the app's preview now share a single filter function, so the preview can never disagree with what games see

# v1.2.0
### Features
* **Auto-Calibration**: Added an option to auto-calibrate the analogue sticks. This measures your drift and stick travel around its perimeter to suggest deadzone and saturation point values for you.
* An option to reboot the console has been added to the Options page (use when enabling/disabling the sysmodule auto-boot)

### UI
* Scaled the header text font so it looks nicer
* Fixed a bug that would make certain letters get cut off at the bottom
* Adjusted text and location of the button hints on diagnostics and options pages to match the button hints on the main page.
* Adjusted the names and layout of the options on the Options page
* Removed some superfluous help text on the options page
* Added an "About" section to the Options page

### Behind the scenes
* Added a patch to relax the version check for running the sysmodule on newer firmware versions than it was built for. This should stop the module from crashing the console on boot whenever a minor firmware update is installed (e.g. x.5.x → x.6.x). It will still abort on major firmware upgrades (e.g. 23.x.x → 24.x.x).
* Added scaffolding for scrollable views, for future additions to controller settings or app options
* Fixed a build time bug that left the Atmosphere repo in a detached HEAD state and produced some (harmless) errors when building the project
* Added helper scripts for building the project and rebuilding the Docker container the project is built in

# v1.1.1
* Support was added for firmware 23.6.0

# v1.1.0
### Features
* **Saturation point**: This new feature controls how far a stick has to be pushed before it reaches its maximum value. At 0%, any movement outside the deadzone is full deflection, at 100% it functions like normal. It's configurable per controller/slot. Stick previews show a green ring at the saturation point (if it's below 100%)
* **Stick previews**: The - button now toggles the stick previews between the raw/live stick and a "what the game sees" preview, with deadzones, smooth edge and saturation points applied

### UI
* Holding Left/Right/L/R on a slider row now repeats after a short delay
* "Copy these settings to ALL controllers" and Y (reset) now include the saturation points
* Reordered and reworded some of the help text on the main page

# v1.0.1
* Moved settings from Diagnostics page into its own Options page (ZR)
* Added theme options: Dark, light or custom
* Now shows app version next to the header on the main page

# v1.0.0
Initial release.
