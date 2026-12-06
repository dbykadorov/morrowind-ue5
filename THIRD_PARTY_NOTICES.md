# Third-Party Notices

These notices identify third-party components and the files they cover.

## BC1–BC3 DDS decoder (adapted code)

The BC1–BC3 decoder path in `unreal/Source/MorrowindUE/Private/Data/MwDds.cpp` was adapted from Pillow's `src/libImaging/BcnDecode.c` in local project commit `b3edafd`. The exact upstream Pillow revision at the time of adaptation was not recorded.

Pillow applies CC0 1.0 to this upstream file.

- [Pillow 11.0.0 file notice](https://raw.githubusercontent.com/python-pillow/Pillow/11.0.0/src/libImaging/BcnDecode.c)
- [CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/)

## Bundled minimp3

The bundled minimp3 library in `unreal/Source/MorrowindUE/ThirdParty/minimp3` includes its own CC0 1.0 Universal notice: [unreal/Source/MorrowindUE/ThirdParty/minimp3/LICENSE](unreal/Source/MorrowindUE/ThirdParty/minimp3/LICENSE).

## Project-authored content (provenance notes)

These files are original work of this project; the notes record their provenance.

- `config/fallback.cfg` — project-authored settings (colors, speeds, timings, angles). Its resource identifiers (cloud texture file names, ambient loop and thunder sound IDs) are interop identifiers that name user-owned assets in the user's GOTY `Data Files` folder; no asset contents are copied or transformed. A user's local `Morrowind.ini`, optionally placed inside the `Data Files` folder or as a sibling to it, is merged over these values and wins (see `unreal/Source/MorrowindUE/Private/Game/MwGameInstance.cpp`).
- Cloud textures — generated procedurally by `tools/ue/cloud_noise.py` and `tools/ue/cloud_textures.py` (fixed seed, no game assets as input).
- Grass placeholder — `tools/ue/grass_placeholder.png` is a synthetic 16x16 RGBA image: a single RGB color (79, 111, 54) with a 1px transparent border. The UE asset import metadata carries the PNG basename and the matching source hash (controller checked).
- UE Asset Registry check — no active Exterior -> TES3Cache hard or soft dependency was found (controller checked).
