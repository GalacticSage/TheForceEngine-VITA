# The Force Engine (TFE) – PS Vita port
An unofficial port of [The Force Engine](https://theforceengine.github.io/) to the PlayStation Vita.

* [The Force Engine website](https://theforceengine.github.io/)
* [The Force Engine on GitHub](https://github.com/TheForceEngine/TheForceEngine)
* [Project Structure](ProjectStructure.md)

## About
“The Force Engine” is a project with the goal to reverse engineer and rebuild the “Jedi Engine” for modern systems and the games that used that engine, like “STAR WARS™: Dark Forces” and “Outlaws”. This repository ports it to the PS Vita, so “STAR WARS™: Dark Forces” runs natively on the handheld.

**A purchased copy of the original game is required and is not provided by “The Force Engine”.** The [documentation](https://theforceengine.github.io/Documentation.html) has some information on how to legally purchase “STAR WARS™: Dark Forces”. TFE is **not** a remaster, it is essentially a source port designed to run the *original* game natively with quality of life improvements and optional enhancements. “STAR WARS™: Dark Forces” and “Outlaws” are owned by Disney and are still active, commercial products. The IP is owned solely by Disney.

## Current State
**Playtest 1 (0.01)** – unofficial, not ready for release.

* “STAR WARS™: Dark Forces” is playable
* Native 960×544 at a stable 60 fps with vsync, using TFE's GPU renderer ported to vitaGL
* 8-bit color modes only (no true color, bilinear filtering, mipmaps, bloom or HD assets)
* The PDA uses the software renderer while it is open, which causes a short hitch when opening and closing it
* Some very open areas can drop to 57–59 fps

## Installing
The game files are **not** included, you need your own copy of “STAR WARS™: Dark Forces” (e.g. Steam or GOG).

* Install `tfe.vpk` with VitaShell
* Copy these files from the Dark Forces game folder of your copy to `ux0:/data/TheForceEngine/Game/`: `DARK.GOB`, `SOUNDS.GOB`, `SPRITES.GOB`, `TEXTURES.GOB`, `LOCAL.MSG` and the `LFD` folder
* Settings, saves and the log file are stored in `ux0:/data/TheForceEngine/`
* On the first launch the default settings are applied automatically (GPU renderer, 960×544 widescreen, 8-bit color, vsync, crosshair)

## Controls
| Button | Action |
|---|---|
| Left stick | Move / strafe |
| Right stick | Look |
| Cross | Use / open doors |
| Circle | Fire |
| R | Secondary fire |
| Square | Next weapon |
| D-pad Left | Previous weapon |
| Triangle | Jump |
| D-pad Down | Crouch |
| L | Run |
| D-pad Up | Automap |
| Start | Game menu |
| Select | PDA |
| D-pad Right | Settings menu |

In the settings menu, the D-pad moves between the category list and the settings. D-pad Left on the category list closes the menu.

## Reporting problems
Please include `ux0:/data/TheForceEngine/the_force_engine_log.txt` when reporting a problem. It contains a performance line (fps, frame times) every few seconds. Quit through the game menu if possible, so the log is written completely.

## Building from source
### Setup build environment

Create directory for the build environment & enter it

```shellscript
mkdir TFE-VITA
cd TFE-VITA
```

#### Installing VITASDK

[Vita SDK](https://vitasdk.org)

Set the environment variable VITASDK to be the install destination for Vita SDK. We recommend using /usr/local/vitasdk. We also recommend making the change to your .bashrc or equivalent (.bash\_profile on OSX) since using the toolchain requires VITASDK to be set.

```shellscript
export VITASDK=/usr/local/vitasdk
export PATH=$VITASDK/bin:$PATH # add vitasdk tool to $PATH
```

Download the host package manager and bootstrap VitaSDK. The bootstrap installs the newest supported release — currently 2026.08 — and selects its channel:

```shellscript
git clone https://github.com/vitasdk/vdpm
cd vdpm
./bootstrap-vitasdk.sh
```

Check what you got:

```shellscript
vdpm status
```

To install packages and libraries, dependencies are resolved automatically:

```shellscript
vdpm install zlib sdl2 libvita2d taihen sdl2_image libmathneon SceShaccCgExt vitaShaRK
```

#### Install and compile VitaGL

[vitaGL: OpenGL wrapper for PSVITA](https://github.com/GalacticSage/vitaGL)

```shellscript
git clone https://github.com/GalacticSage/vitaGL
cd vitaGL
make NO_SPLASHSCREEN=1 HAVE_SHARK_LOG=1 DEBUG_GLSL_TRANSLATOR=1 DEBUG_GLSL_PREPROCESSOR=1 LOG_ERRORS=1 -j2
sudo -E make install NO_SPLASHSCREEN=1 HAVE_SHARK_LOG=1 DEBUG_GLSL_TRANSLATOR=1 DEBUG_GLSL_PREPROCESSOR=1 LOG_ERRORS=1 -j2
```

> **Note:&#x20;**`sudo -E` preserves your `VITASDK` environment variable. Without it, `make install` writes to `/arm-vita-eabi/` at the filesystem root instead of the SDK.

**Verify the install landed in the right place:**

```shellscript
ls $VITASDK/arm-vita-eabi/include/vitaGL.h
ls $VITASDK/arm-vita-eabi/lib/libvitaGL.a
```

#### Install and compile SDL-vitagl

[SDL-vitagl: Simple DirectMedia Layer (vitagl branch)](https://github.com/Northfear/SDL/tree/vitagl)

```shellscript
git clone --depth 1 --branch vitagl https://github.com/Northfear/SDL.git SDL-vitagl
cd SDL-vitagl
cmake -S . -B build-vita \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DCMAKE_BUILD_TYPE=Release \
  -DVIDEO_VITA_VGL=ON \
  -DSDL_SHARED=OFF \
  -DSDL_STATIC=ON \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build build-vita -j"$(nproc)"
sudo cmake --install build-vita
```

> **IMPORTANT:** Before building, check the CMake options summary printed above. This line must read `ON` on the right-hand side:
>
> > `-- VIDEO_VITA_VGL (Wanted: ON): ON`
>
> If it says `OFF`, vitaGL was not found, go back and fix the vitaGL install before continuing. The build will otherwise succeed but produce an SDL without OpenGL support, failing at runtime with "Cannot initialize GPU/Window".


###### Build the VPK

```shellscript
git clone https://github.com/GalacticSage/TheForceEngine-VITA.git
cd TheForceEngine-VITA
cmake -S . -B ../tfe-vita-optin-build -DTFE_VITA=ON \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build ../tfe-vita-optin-build --target tfe_vpk -j"$(nproc)"
```

The VPK contains no game files; they are read from `ux0:/data/TheForceEngine/Game/` on the Vita.

###### Private builds with the game files inside the VPK
For your own testing only (never share such a VPK), the game files can be packed into the VPK. Copy the GOB files, `LOCAL.MSG` and the `LFD` folder from the Dark Forces game folder to a folder such as `TFE_Data` and add these options to the first `cmake` command:

```shellscript
  -DTFE_VITA_BUNDLE_GAME_DATA=ON -DTFE_VITA_GAME_DATA_DIR="$HOME/TFE-VITA/TFE_Data"
```
