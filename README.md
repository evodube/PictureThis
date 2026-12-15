# Picture This

Your own pictures on the paintings in your Fallout 4 settlements. Build a blank (Decorations > Picture This), look at it,
press **P** (or activate it), and choose a picture. No Creation Kit, no DDS files, no plugin per picture.

- 51 blanks, all the game's own models: 26 square, 16 landscape, 7 portrait, 2 bare canvases. Each holds its own picture,
  however many you build.
- The game's own paintings of the same models work too, wherever they stand as objects of their own.
- PNG, JPG, BMP, TIFF, GIF, WEBP, in `Data\PictureThis` or any folder you name in the INI.
- Fill, whole picture or stretch; quarter turns for paintings hung on their side.
- Kept with the save. Pictures are only in video memory while their painting is loaded.

Needs F4SE, Address Library and F4SE Menu Framework. One DLL for OG (1.10.163), NG and AE.

## How it works

The game's paintings are a frame and an empty canvas with a material of its own. The plugin finds that canvas, measures its
shape and how its texture runs (`src/Canvas.cpp`), gives that one painting its own copy of the material, and points it at
one of 256 placeholder textures that the finished picture has been put in. Pictures are read with WIC, cropped, resized and
compressed to BC1 on a thread of their own (`src/Files.cpp`, `src/Bake.cpp`), and cached in
`Documents\My Games\Fallout4\PictureThis\Cache`.

| | |
|---|---|
| `src/Gallery` | which painting has what, the save, the textures |
| `src/Ui` | the window, the settings page, the key |
| `tools/make_esl.py` | writes PictureThis.esl (the blanks and the build menu) |
| `tools/make_lang.py` | writes `Lang/en.json` from `src/Strings.inc` |
| `tests/` | run anywhere: `g++ -std=c++20 -Ithird_party tests/bake_test.cpp src/Bake.cpp src/LangFile.cpp` |

Built by GitHub Actions (xmake, [CommonLibF4](https://github.com/Dear-Modding-FO4/commonlibf4)). GPL-3.0.
`third_party/stb_dxt.h` is by Fabian Giesen and Sean Barrett (public domain / MIT).
