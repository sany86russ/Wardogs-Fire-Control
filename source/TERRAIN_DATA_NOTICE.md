# Terrain data sources and verification

## Automatic updates

The application checks Bakurani, Ozeti, Zestafona and Sabatulo on startup. It
reads [the version catalog](https://github.com/sany86russ/Wardogs-Fire-Control/blob/main/source/terrain-catalog.json)
over HTTPS and falls back to the catalog compiled into the app if offline.
Only a higher revision can trigger a replacement. An existing verified WDT
takes priority at equal revision, first embedded, then portable, then per-user.

Missing or outdated numerical grids are fetched from
[Wardogs Zone](https://wardogs.zone/about). The client constructs each URL
from a fixed hostname, map key and digest prefix. The catalog cannot supply
arbitrary URLs. The four source identifiers are `kavkazi`, `europe`,
`northamerica` and `russia`. The client checks the byte count, SHA-256,
2048 × 2048 dimensions, encoding, sample range and missing data before an
atomic save under `%LOCALAPPDATA%/WardogsFireControl/terrain-packs/auto`.
No coordinates, account identifiers or screenshots are sent with these GETs.
Each service can see ordinary connection information such as the IP address.

Each grid has approximately 8 m spacing and 0.25 m height steps. A missing
sample does not represent zero elevation. Ground data excludes roofs, bridge
decks and moving objects. Absolute heights can use a different vertical origin
from the game. Terrain accuracy in every match is not established by a hash.

При запуске программа сверяет четыре карты с каталогом версий. При отсутствии
связи используются встроенные сведения и уже сохранённые карты. Обновление
записывается только после проверки. Кнопка **Повторить** заново проверяет
комплект и загружает только недостающие или устаревшие данные.

## Optional WDT files

A local WDT can be imported from a single-map or multi-map directory. The
importer verifies its digest and map identity, then verifies copied bytes
before committing. WDT blocks have independent CRC checks.

| Map | Ground spacing | WDT SHA-256 |
|---|---|---|
| Bakurani | 1.99 m | `f57c50ff306be475ca87e563146af3dadc55813d5802ef4dac6e8b53a038f29f` |
| Ozeti | 2 m | `f636225e89ffe19111da58466d4db60e4ccff285c3cfa11d8c30b959f544c400` |
| Zestafona | 2 m | `e60f95a6e23791164342fe51b465ac04238f338f1f4293aef664b61513ecc048` |
| Sabatulo | 7.97 m | `f0e408b9a3046ea76cb38567ad8ca26b6ddef9875c3541b76e0abd7adcafa443` |

Bakurani uses the Kavkazi grid from [warpuppies build 26615518](https://github.com/warpuppies/wardogs-data/releases/tag/build-26615518).
Its original 8192 × 8192 grid is retained with 0.1 m height quantization.
The older Bakurani file from the [Rico217 archive](https://github.com/Ricoz217/WarDogs_Distance_Calculator/releases/tag/v1.4.0)
is superseded. The user copy is left untouched when the automatic grid is saved.

Ozeti and Zestafona retain compatible packages derived from Terrain3D data
published by [Apollyon](https://github.com/apollyon-sys/wardogs-calculator).
The [upstream legal notice](https://github.com/apollyon-sys/wardogs-calculator/blob/main/docs/legal.md)
and [CDN policy](https://github.com/apollyon-sys/wardogs-calculator/blob/main/docs/cdn.md)
apply to those materials. The app never downloads from the Apollyon CDN.

Sabatulo uses the same Wardogs Zone elevation grid as the automatic download.
The underlying grid has 2048 × 2048 samples on the 16,320 m game extent.
The WDT preserves the original 0.25 m steps.

## Building and maintaining the catalog

A standard build downloads the pinned libwebp 1.6.0 source and builds only
the decoder. For an offline build, point `FETCHCONTENT_SOURCE_DIR_LIBWEBP`
at an unpacked copy of that version. Licensing files ship in `licenses/libwebp`.

For local data you are entitled to use, the optional offline packer accepts
the original Sabatulo grid and the full Bakurani data archive. Use Python
with NumPy, Pillow and zstandard 0.26.0. The packer checks its inputs.

```powershell
python source/tools/pack_terrain.py --map sabatulo <russia-grid> <output-directory>
python source/tools/pack_terrain.py --map bakurani <full-archive> <output-directory>
```

Local builds may set the CMake cache entry `WARDOGS_TERRAIN_DIRECTORY` to a
directory with the four exact WDT files. The normal `source/build.ps1`
clears this option. Public builds include metadata and code only.

To publish a compatible grid update, verify its geometry and vertical encoding,
advance its revision and replace its byte count and SHA-256 in
`source/terrain-catalog.json`. Changes to the coordinate transform, map key
or encoding require a client update. Keep the existing WDT revision until
a replacement WDT has been independently verified.

## Rights

This unofficial project is independent of BULKHEAD and Team17.
Its code license does not grant rights to the game or third-party datasets.
Public accessibility and integrity checks alone do not establish redistribution
rights. Keep game data out of Git, mirrors and release archives unless the
relevant rights holders permit redistribution.
