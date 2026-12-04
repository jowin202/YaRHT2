# YaRHT2

YaRHT2 converts a generation III Pokémon GBA ROM (FireRed/LeafGreen, Ruby/Sapphire, Emerald and hacks based on
them) into an RPG Maker XP / Pokémon Essentials (v21) project: maps with events, tilesets, overworld sprites,
Pokémon and trainer graphics, music, cries and PBS data files.

No ROM addresses are hardcoded. All tables are located by code patterns and by the structure layouts known from
the decompilation projects (pokefirered, pokeruby, pokeemerald), so relocated tables in hacks are found as well.

There are two versions with the same export functionality:

| | `YaRHT2` (C++/Qt) | `yarht2.py` (Python) |
|---|---|---|
| GUI with map / Pokémon / trainer / audio viewers | yes | no |
| Command line export | yes | yes (identical options and output) |
| Requirements | Qt 6 (or 5) | Python 3.9+ and Pillow |

## Python version

```sh
pip install pillow
python3 yarht2.py --analyze rom.gba                   # print the found tables
python3 yarht2.py rom.gba output/                     # export everything
python3 yarht2.py -i rom.gba -o output/ --maps --data # export only parts
```

`yarht2.py` is a single file. It produces the same files as the C++ command line mode: binary files
(`.rxdata`, `.mid`, `.sf2`, `.wav`) and PBS text files are byte-identical, PNG files are pixel-identical.

## C++ version

Build with Qt Creator or on the command line:

```sh
qmake YaRHT2.pro && make
```

Started without arguments, `YaRHT2` opens the GUI. With any argument it runs the command line mode, which takes
the same options as the Python script.

## Command line options

```
Usage: yarht2.py [options] [rom] [output]

  -h, --help             Displays help on commandline options.
  --analyze <rom>        Prints the found tables of <rom>.
  --export <rom>         Exports <rom> into the output folder (positional argument).
  -i, --input <rom>      Input ROM file.
  -o, --output <folder>  Output folder.
  --maps                 Export maps, tilesets and events.
  --pokemon              Export Pokemon graphics.
  --trainers             Export trainer graphics.
  --audio                Export songs (MIDI + SoundFont) and cries (WAV).
  --data                 Export pokemon.txt, trainers.txt and trainer_types.txt.
  --replace-pbs          Write the data PBS files into PBS/ instead of PBS_YaRHT2/.
  --combined-layers      Combine bottom and top tile layer (old behaviour).
  --no-scale             Do not scale sprites 2x.
  --rom-names            Use the names from the ROM as file names instead of Essentials IDs.
  --map-preview          Also render every map into map_preview/ (PNG).
```

Without `--maps`, `--pokemon`, `--trainers`, `--audio` or `--data` everything is exported.

## Output

```
output/
├── Game.rxproj
├── Data/
│   ├── Map001.rxdata ...          maps with events (warps, signs, triggers, persons)
│   ├── MapInfos.rxdata            map tree (maps with the same name are grouped)
│   ├── Tilesets.rxdata            passability, priorities and terrain tags
│   ├── map_connections.dat
│   └── Actors.rxdata ...          empty placeholders, existing files are never overwritten
├── Graphics/
│   ├── Tilesets/                  one tileset per primary/secondary combination
│   ├── Characters/char000.png ... overworld sprites as 4x4 RPG Maker character sheets
│   ├── Pokemon/                   Front, Back, Front shiny, Back shiny, Icons (BULBASAUR.png ...)
│   └── Trainers/                  trainer_0.png ... and <TRAINERTYPE>.png
├── Audio/
│   ├── BGM/song_XXX.mid           music (music player 0)
│   ├── SE/se_XXX.mid              sound effects
│   └── SE/Cries/<SPECIES>.wav
├── soundfont_gba.sf2              the instruments of the ROM, one bank per voice set
├── PBS/                           encounters.txt, map_connections.txt, map_metadata.txt
├── PBS_YaRHT2/                    pokemon.txt, trainers.txt, trainer_types.txt
├── map_preview/Map001_NAME.png    every map as one image (only with --map-preview)
└── trainer_classes.txt
```

### Notes

- **Tilesets:** by default the bottom and top metatile layers are placed on RPG Maker layers 1 and 2, so the top
  layer is drawn above the player. GBA collision is stored per map cell, RPG Maker passability per tile:
  every tile gets its most common passability and exceptions are written to layer 3 as invisible blocker/passer
  tiles (the last row of the tileset).
- **Map previews:** `--map-preview` (GUI: "Also render every map into map_preview/") renders every map with
  both tile layers into `map_preview/`. The numbers are the RPG Maker map ids (`Map001_PETALBURG_CITY.png` belongs
  to `Data/Map001.rxdata`). Transparent pixels show the backdrop color like on the GBA (color 0 of the first
  palette of the primary tileset).
- **Events:** event scripts are converted into comments; messages become "Show Text" commands, conditional
  jumps become conditional branches with a `false` script condition that has to be adapted by hand. Items
  (`giveitem`, `finditem`, hidden items) become `pbReceiveItem` / `pbItemBall` calls.
- **Music:** the MIDI files reference the SoundFont `soundfont_gba.sf2` (bank select + program change). Loops are
  marked with CC #111 for mkxp-z / RPG Maker. Maps play their song automatically.
- **PBS data:** if the output folder already contains an Essentials project (`PBS/moves.txt` exists), the IDs are
  checked against it. Moves, abilities, items and types that are missing in the project are defined from the ROM
  data and listed in `missing_ids.txt`. With `--replace-pbs` the files are merged into the project's `PBS/`
  folder (sections with the same ID are replaced, everything else is kept).
- **Names:** species, items, moves etc. use Essentials internal names (`NIDORANfE`, `MRMIME`, `POKEBALL`); names
  that changed after generation III are renamed (`HIJUMPKICK` → `HIGHJUMPKICK`, `STICK` → `LEEK`, ...).

## Project structure (C++)

| Folder | Content |
|---|---|
| `ROM/` | ROM access, table search (`offsetfinder`), analysis and all exporters |
| `RXIO2/` | RPG Maker XP data files (Ruby Marshal reader/writer) |
| `GUI/` | viewer windows of the GUI |
