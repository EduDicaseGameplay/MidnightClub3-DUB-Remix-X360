# Midnight Club 3: DUB Edition Remix on Xbox 360

My native port of Midnight Club 3: DUB Edition Remix (original Xbox, USA version) for RGH/JTAG Xbox 360 consoles. [Leia em português](LEIAME.md).

It's not an emulator and it's not backward compatibility. The game's x86 code is translated to C++ on a PC and compiled for the 360's PowerPC CPU, with the Xbox kernel, Direct3D 8 and DirectSound rebuilt on top of the 360's own libraries. The result is a real `default.xex`, built from your own copy of the game.

**No game here.** This repository has no game files, no prebuilt XEX and no SDK. You need your own copy of the game, and you have to install the tools yourself. The generated code and the XEX contain the game's code, so please don't share them.

## What's new in this version

The smoothest version so far, especially when you're right behind or next to the race opponents:

- The game is now really drawn at 1280x720. Before, it was drawn at 720x480 and only stretched at the end. Plates, signs, buildings, cars and the minimap look much sharper, at the same frame rate on my console.
- The sound mixer is lighter: engine, traffic and effect sounds (mono) are mixed with whole-number and vector math, four samples at a time. Near the opponents, where 30 to 50 sounds play at once, the mixer now holds the sound lock about a third as long.
- The game no longer waits behind the sound: the mixer hands the lock straight to the game between one sound and the next, so the game waits 6 to 20 milliseconds every 5 seconds instead of 100 to 350.
- Clearing memory is faster: the game clears structures and tables (car collision among them) in more than 650 places. That used to be done one word at a time; now it is a single direct clear.
- Fewer physics steps when the game slows down: the largest physics step is now 1/20 of a second instead of 1/30. Near the opponents the game runs about one physics step less per frame (almost 3 ms saved) and gains about 1 fps everywhere, with no shaking.

The mixer, sound lock and memory clearing changes were checked against the original code (sound block by block and every memory clear word by word) with no differences.

## Where it stands

- Boots to the menus, career, free roam and races. Music, engine sounds, the HUD, the minimap, the speed blur and the headlights on the road all work.
- The picture is drawn at 1280x720, widescreen (the original was 720x480). The glow of the lights and the blur keep their original size.
- The race follows real time: when a frame takes longer, the game advances the time that passed, so the race clock, traffic and opponents don't go into slow motion.
- Car physics runs in short steps of at most 1/20 of a second, even when a frame takes longer. Cars don't shake when stopped and the steering responds the way it should.
- The game's 5.1 sound is folded to stereo without clipping: the music doesn't lean to one side, and a limiter holds the peaks when many sounds play at once.
- Engines rev with the car: the game sets each car's revs on the submix its engine sounds play through, and that submix now places the sound, so traffic, horns and impacts also come from where they are and fade with distance.
- The music keeps up even at a low frame rate, the menu's song no longer plays over the race's, and sounds come out with less delay.
- The sound mixer reads each mono voice only once per sample, which made it about 28% lighter on the console. That helps most on busy streets, where 20 or more sounds play at once.
- The cars in the garage sit on the floor again. Before, they sank into it and shook: the garage ran its extra physics steps on the world only, without the car's own update, so gravity won over the suspension. Each extra step now runs both, and the 60 steps the game uses to settle a car on show use the original 1/60 of a second.
- The music decoder (WMA) is lighter: its heaviest parts now run as native code, with the same result as the original. On the console each block of music costs about half of what it did, so menus, the garage and song changes stutter much less.
- Races are smoother: the game's other threads no longer wait behind the sound mixer to run, which held the main thread back whenever many cars were close, like at the start. On my console that gave about 20% more fps in races.
- No more freeze right before the finish line. It was the song change: the music decoder kept decoding packets that were thrown away right after.
- Streets with many cars got lighter: recording the draw commands is cheaper, and geometry that repeats is drawn straight from GPU buffers. Those buffers respect the console's free memory: they stop growing when it gets short and are let go if it gets critical.
- The three heaviest routines of the car physics (box against triangle and segment against triangle collision, and composing transforms) run as native code, with the same results as the original, checked call by call.
- A traffic horn could keep playing nonstop until the menus. Now a sound the game leaves in a released channel stays silent, as on the original console.
- Deleting a profile and creating another with the same name works again.
- The speed blur is softer by default (0.3 in `desfoque.txt`; 1 is the original, 0 turns it off).
- Performance on a real console is in the table below.
- The intro videos at boot (Rockstar, Rockstar San Diego and the game's opening) play, and so do the tutorial videos.
- Saving and loading profiles work on the console. I haven't tested the whole career or replays yet.

## Performance

Measured on my RGH console, 720p, with the default `trafego.txt` and `lod.txt`. The frame rate depends mostly on how much of the city is on screen, so it changes a lot along the same track. Even at a low frame rate, the race runs in real time.

| Where | FPS |
|---|---|
| Menus and boot screens | 25 to 30 |
| Light streets (open areas, little around) | 19 to 23 |
| Medium streets | 15 to 16 |
| Heavy streets (downtown, many buildings and traffic) | 11 to 13 |

The game was made for 30 fps on the original Xbox. Here the CPU is the limit: the translated x86 code runs slower on the 360's PowerPC than the original did on its own CPU. The short physics steps cost a few milliseconds per frame, but they're what keeps the cars stable and the controls right in real time.

## What you need

- An Xbox 360 with RGH or JTAG.
- Your own copy of the game, USA version, extracted from the disc: `default.xbe` and all the other files and folders next to it. The XBE's SHA-1 must be `5bca1cf092edaadf876e8f80129900407a4a07b8`.
- Windows, 64-bit. I build on Windows 11.
- **Visual Studio 2010**. The SDK needs it. I use the Ultimate edition.
- **Xbox 360 SDK 2.0.21256** (XDK), installed after VS 2010. Its installer sets the `XEDK` variable. Check it with `echo %XEDK%`.
- **Visual Studio 2022 Build Tools**, with the "Desktop development with C++" workload. It brings MSVC, CMake and Ninja, used for the PC-side tools.
- **Git**. CMake uses it to download Zydis and toml++.
- **Python 3**. No extra packages.

## Building your own XEX, step by step

1. Install everything in the list above, in that order (VS 2010, then the XDK, then the VS 2022 Build Tools, Git and Python). Open a new command prompt and check that `echo %XEDK%` shows the SDK folder.

2. Get this project: `git clone https://github.com/EduDicaseGameplay/MidnightClub3-DUB-Remix-X360.git`, or download the ZIP from the green **Code** button and extract it. Use a short path without special characters, like `C:\mc3`.

3. Copy your `default.xbe` to `pc-recomp\assets\default.xbe`.

4. Build the PC tools (the XBE analyzer and the recompiler). Run `tools_build.bat`, or open the **x64 Native Tools Command Prompt for VS 2022** in the project folder and run:

   ```
   cmake -S x360/tools -B x360/tools/build -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build x360/tools/build
   ```

5. Compile the runtime (the kernel, Direct3D, audio and the game's fixes) for the 360:

   ```
   powershell -ExecutionPolicy Bypass -File x360\build_runtime.ps1
   ```

6. Translate the game, compile it and link the XEX:

   ```
   python build_all.py
   ```

   This creates `pc-recomp\generated` from your XBE, compiles it into `x360\build\gen` and links `x360\build\default.xex`. If the VS 2010 compiler hits an internal error on some function, or the linker fails on a file during link-time optimization, the script sets it aside and tries again. On my PC the whole build takes about 15 minutes, most of it in the link.

   To link again after changing only the runtime, run `x360\build_runtime.ps1` and then `x360\build_xex.ps1`. If you change `x360\runtime\cpu\x86_ops.h`, also run `x360\build_gen.ps1` before `build_xex.ps1`, because that file goes into all of the translated code.

7. Your XEX is `x360\build\default.xex`. Install it as described below.

## Installing on the console

1. Create a folder on the HDD or a USB drive and copy every file and folder from the game disc into it, `default.xbe` included.
2. Put `default.xex` in the same folder. The XBE has to stay there, because the port reads its data.
3. Launch `default.xex` from Aurora, FreeStyle Dash or XeXMenu.
4. Saves go to `hdd` inside the game folder. The log is saved as `mc3_360.log` in the same folder.

### Five files with names too long for the HDD

The 360's HDD and USB drives accept file names of up to 42 characters. Five loading screens in the game's `flash` folder have longer names, so the copy can fail or skip them. Rename them once, by hand, in the `flash` folder of your copy (on the PC, before copying, is easiest). The port finds them under the short name:

| Original name (in `flash`) | Rename to |
|---|---|
| `loadscreen_career_tournament_AtlDubOne.xbck` | `loadscreen_ca_tournament_AtlDubOne.xbck` |
| `loadscreen_career_tournament_AtlDubTwo.xbck` | `loadscreen_ca_tournament_AtlDubTwo.xbck` |
| `loadscreen_career_tournament_DetMuscle.xbck` | `loadscreen_ca_tournament_DetMuscle.xbck` |
| `loadscreen_career_tournament_SDCompound.xbck` | `loadscreen_ca_tournament_SDCompound.xbck` |
| `loadscreen_career_tokyo_TKSportsBikeClub.xbck` | `loadscreen_ca_tokyo_TKSportsBikeClub.xbck` |

Without them the game still works: only those loading screens don't show.

Back + Start held for 2 seconds returns to the dashboard.

## Option files

Files in the game folder, next to `default.xex`:

| File | Effect |
|---|---|
| `trafego.txt` | Two numbers from 0.2 to 1.0: traffic and pedestrian density. `1.0 1.0` is the original game, `0.7 0.7` is the default, lower numbers mean emptier streets |
| `lod.txt` | One number from 0.4 to 1.0: how far away models switch to their detailed versions and city props are drawn. `1.0` is the original, `0.75` is the default |
| `desfoque.txt` | One number from 0 to 1: the strength of the speed blur. `1` is the original game, `0.3` is the default, `0` turns it off |
| `passo.txt` | One number from 0.034 to 0.134: how much time, in seconds, one frame can move the race forward. `0.1` is the default. Lower makes the car easier to control at a low frame rate, but the race runs a bit slower than real time |
| `subpasso.txt` | One number from 0.033 to 0.067: the largest physics step, in seconds. `0.05` (1/20) is the default, `0.0333` (1/30) is the original Xbox's. Larger gives a little more fps, but at `0.067` the cars shake when stopped |
| `aspect43.txt` | Empty file: tells the game the TV is 4:3 |
| `sem_widescreen.txt` | Empty file: 720p in 4:3 |
| `sem_720p.txt` | Empty file: draws at the original resolution, 720x480. It barely changes the frame rate, because the CPU is the limit |
| `semintro.txt` | Empty file: skips the intro videos at boot |
| `nogamma.txt` | Empty file: keeps the TV's output gamma as it is |
| `debug_buttons.txt` | Empty file: L3 saves a debug capture, Back changes gamma |

## Credits

The runtime comes from my [Jet Set Radio Future](https://github.com/EduDicaseGameplay/JetSetRadioFuture-X360) and [Bloody Roar Extreme](https://github.com/EduDicaseGameplay/BloodyRoarExtreme-X360) ports for the Xbox 360, which use the [XboxXBE-Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool and [BloodyRoarExtremeRecomp](https://github.com/bromurok/BloodyRoarExtremeRecomp). Many fixes follow the Windows port [MidnightClub3-Port](https://github.com/christiand0797/MidnightClub3-Port): the fixed step clock, replays, career events, the depth copy for the headlights, level of detail and traffic density. The WMA music fix, the submix routing of the engine and world sounds, and the way a stopped music stream hands its data back follow mc3port. Details and licenses are in `THIRD_PARTY.txt` and `pc-recomp`.

Midnight Club 3: DUB Edition Remix belongs to Rockstar Games and Take-Two Interactive. This is a fan project with no connection to them.
