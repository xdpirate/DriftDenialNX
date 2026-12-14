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
