# Picture This

Your own pictures on the paintings in your Fallout 4 settlements. Build a blank (Decorations > Picture This), look at it,
press **P** (or activate it), and choose a picture. No Creation Kit, no DDS files, no plugin per picture.

- 76 blanks: 51 of the game's paintings (26 square, 16 landscape, 7 portrait, 2 bare canvases), 3 giant paintings, 10 paper
  posters, 2 lit posters (with the Contraptions DLC), 6 desk photo frames, 2 metal signs, 2 billboards.
  Each holds its own picture, however many you build.
- The game's own paintings of the same models work too, wherever they stand as objects of their own.
- PNG, JPG and WEBP (stills), in `Data\PictureThis` or any folder you name in the INI.
- Any size from 25% to 400%: Shift and the mouse wheel in build mode (holding it or looking at it), or the slider in the window.
- The pictures come up over the game like build mode's own menu, in your HUD's colour, and the painting changes as you go
  through them (or in a plain window, if you'd rather).
- Give each one a name of its own: that's what it says when you look at it.
- The wooden frames come in ten more finishes (ash to ebony, black, white), chosen next to the picture.
- Sorted by shape by themselves (square, landscape, portrait), in every folder: the window opens on the ones that fit the frame.
- The canvas, sides and back too, is the game's old one or clean white (the clean frames and canvases start that way).
- Move it about on its canvas and zoom in.
- Keyboard and mouse or a controller.
- Small frames get small textures: the size you choose is for the museum frames and bigger.
- Fill, whole picture or stretch; quarter turns for paintings hung on their side.
- Kept with the save. Pictures are only in video memory while their painting is loaded.

Needs F4SE, Address Library and F4SE Menu Framework. One DLL for OG (1.10.163), NG and AE.

## How it works

The game's paintings are a frame and an empty canvas with a material of its own. The plugin finds that canvas, measures its
shape and how its texture runs (`src/Canvas.cpp`), gives that one painting its own copy of the material, and points it at
one of 1000 placeholder textures that the finished picture has been put in. Pictures are read with WIC, cropped, resized and
compressed to BC1 on a thread of their own (`src/Files.cpp`, `src/Bake.cpp`), and cached in
`Documents\My Games\Fallout4\PictureThis\Cache`.

| | |
|---|---|
| `src/Gallery` | which painting has what, the save, the textures |
| `src/Frames` | the frames' finishes |
| `src/Ui` | the window, the settings page, the key |
| `tools/make_esl.py` | writes PictureThis.esl (the blanks and the build menu) |
| `tools/make_nif.py` | wrote `dist/Data/Meshes` and `Materials`, from the game's own models |
| `tools/make_lang.py` | writes `Lang/en.json` from `src/Strings.inc` |
| `tests/` | run anywhere: `g++ -std=c++20 -Ithird_party tests/bake_test.cpp src/Bake.cpp src/Frames.cpp src/LangFile.cpp src/Look.cpp` |

Built by GitHub Actions (xmake, [CommonLibF4](https://github.com/Dear-Modding-FO4/commonlibf4)). GPL-3.0.
The frame finishes are from [FRAMED](https://www.nexusmods.com/fallout4/mods/70034) by Glitchfinder, unchanged.
`third_party/stb_dxt.h` is by Fabian Giesen and Sean Barrett (public domain / MIT).
