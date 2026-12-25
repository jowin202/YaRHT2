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
  --data                 Export the PBS data (pokemon, berry_plants, trainers, trainer_types) and the item icons.
  --replace-pbs          Ignored (the PBS files are always merged into PBS/).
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
│   ├── encounters.dat, map_metadata.dat, town_map.dat, berry_plants.dat,
│   │   trainer_types.dat, trainers.dat   compiled from PBS/ (Essentials format)
│   └── Actors.rxdata ...          empty placeholders, existing files are never overwritten
├── Graphics/
│   ├── Tilesets/                  one tileset per primary/secondary combination
│   ├── Characters/char000.png ... overworld sprites as 4x4 RPG Maker character sheets
│   ├── Pokemon/                   Front, Back, Front shiny, Back shiny, Icons (BULBASAUR.png ...)
│   ├── Items/                     item icons (POTION.png ..., 000.png, back.png), 48x48
│   ├── UI/Town Map/mapRegionN.png town map of every region, drawn from the maps
│   └── Trainers/                  trainer_0.png ... and <TRAINERTYPE>.png
├── Audio/
│   ├── BGM/song_XXX.mid           music (music player 0)
│   ├── SE/se_XXX.mid              sound effects
│   └── SE/Cries/<SPECIES>.wav
├── soundfont_gba.sf2              the instruments of the ROM, one bank per voice set
├── PBS/                           encounters.txt, map_connections.txt, map_metadata.txt, town_map.txt,
│                                  pokemon.txt, berry_plants.txt, trainers.txt, trainer_types.txt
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
- **Events:** event scripts are decoded with the command layout of the decompilation projects
  (`asm/macros/event.inc` of pokefirered / pokeemerald) and converted into RPG Maker XP / Essentials v21 commands.
  Everything that has no equivalent is kept as a comment with the original command (e.g. `special 0x0187`,
  `setmetatile`, `multichoice`). See [Event scripts](#event-scripts).
- **Music:** the MIDI files reference the SoundFont `soundfont_gba.sf2` (bank select + program change). Loops are
  marked with CC #111 for mkxp-z / RPG Maker. Maps play their song automatically.
- **PBS data:** if the output folder already contains an Essentials project (`PBS/moves.txt` exists), the IDs are
  checked against it. Moves, abilities, items and types that are missing in the project are defined from the ROM
  data and listed in `missing_ids.txt`. The files are always merged into the `PBS/` folder (sections with the
  same ID are replaced, everything else is kept), so exporting into an existing Essentials project keeps its
  other data.
- **Compiled data (`.dat`):** `encounters.txt`, `map_metadata.txt`, `town_map.txt`, `berry_plants.txt`,
  `trainer_types.txt` and `trainers.txt` are also compiled into the Essentials v21 data files
  (`Data/encounters.dat`, ...: Ruby Marshal of `GameData::Encounter`, `GameData::MapMetadata`,
  `GameData::TownMap`, `GameData::BerryPlant`, `GameData::TrainerType`, `GameData::Trainer`), with the same
  rules as the Essentials compiler (`PBS/<name>_*.txt` files are included). They are compiled from the PBS files
  as they are on disk (after merging, so in an Essentials project they contain its own trainers as well) and are
  written to the normal `Data/` folder.
  The dats get the modification time of their PBS files, so Essentials in debug mode still recompiles the PBS
  files itself (it compiles when a PBS file is not older than the newest dat). `pokemon.txt` is not compiled.
  The only difference to Essentials' own output: encounter slots with the same probability and species are
  kept in file order (Ruby's sort is not stable, its order depends on the platform).
- **Map metadata:** besides `Name` and `Outdoor`, `map_metadata.txt` gets `ShowArea` (the map header's
  show-map-name flag), `Bicycle` (indoor maps that allow cycling), `Weather` (rain, snow, thunderstorm,
  sandstorm, fog, drought; the alternating rain of Route 119/123 becomes a 50% chance), `DarkMap` (Flash
  needed), `DiveMap` (dive / emerge connections), `Environment` (`Cave` for underground, `Underwater`),
  `HealingSpot` (the Pokémon Center map → town map id and the position in front of its door, from the heal
  location table) and `MapPosition` / `MapSize` (see Town map).
- **Town map:** the region map layout is read from the ROM: Ruby/Sapphire/Emerald have one rectangle per map
  section in the map name table (`gRegionMapEntries`), FireRed/LeafGreen have byte grids of map section ids per
  region (`sRegionMapSections_*`, map and dungeon layer). Every region becomes a section of `town_map.txt`
  (`Point = x,y,Name[,dungeon,heal map,x,y]`, the heal points come from the heal location table) and an
  image `Graphics/UI/Town Map/mapRegionN.png` (480x320, 16x16 pixels per square): the routes and towns are
  drawn from the average colors of their maps (arranged by their connections), towns and cities get a red border,
  dungeons a brown marker. Routes and towns that cover several squares get a `MapSize` and a proportional
  `MapPosition` per map, so the player marker moves along long routes.
- **pokemon.txt:** besides the base data, learnsets, evolutions and Pokédex entries it contains `TutorMoves`
  (TM/HM moves from the TM learnsets plus the move tutor moves), `EggMoves`, `Habitat` (FireRed/LeafGreen
  Pokédex categories) and `Generation` (from the national dex number). The TM/HM move list is also used for the
  `FieldUse` / `Move` of TM and HM items that are added to `items.txt`.
- **Berries:** `berry_plants.txt` gets the growth time (`HoursPerStage`) and yield of every berry of `gBerries`
  whose `<NAME>BERRY` item exists (`DryingPerHour` is the Essentials default, generation III has no drying).
- **Item icons:** `Graphics/Items/<ITEM>.png` for every item (2x scaled to the Essentials size of 48x48,
  `--no-scale` keeps 24x24), `000.png` is the icon of "no item" and `back.png` the return arrow.
- **Structural search:** all these tables (TM/HM moves, TM and tutor learnsets, egg moves, Pokédex categories,
  berries, item icons, heal locations, region map grids) are found by their structure, not by fixed addresses,
  so they are also found in hacks that moved or extended them. Tables that are not found are skipped.
- **LoseText:** the text a trainer says after losing is taken from the trainer's first `trainerbattle` script
  and written as `LoseText` into `trainers.txt` (only when maps and data are exported together).
- **Names:** species, items, moves etc. use Essentials internal names (`NIDORANfE`, `MRMIME`, `POKEBALL`); names
  that changed after generation III are renamed (`HIJUMPKICK` → `HIGHJUMPKICK`, `STICK` → `LEEK`, ...).

## Event scripts

GBA flags and variables are mapped to fixed RPG Maker switches and variables:

| GBA | RPG Maker |
|---|---|
| flag `f` (`0x000`–`0xFFF`, trainer flags `0x500 + trainer`) | switch `1000 + f` |
| var `0x4000 + k` | variable `1000 + k` |
| special var `0x8000 + k` (`VAR_RESULT` = `0x800D`) | variable `1300 + k` (`VAR_RESULT` = 1313) |
| `STR_VAR_1` … `STR_VAR_3` | variables 1400–1402, used as `\v[1400]` in texts |

| GBA command | RPG Maker XP / Essentials |
|---|---|
| `message`, `msgbox` (`loadword 0` + `callstd`) | Show Text (`[STR_VAR_n]` → `\v[…]`) |
| `yesnobox`, `msgbox MSGBOX_YESNO` | Show Choices Yes/No that sets `VAR_RESULT` |
| `checkflag`, `checktrainerflag`, `compare_var_to_value/var` + `goto_if`/`call_if` | Conditional Branch (switch / variable) |
| `goto`, `call`, `return`, `end` | inlined; loops and jumps to converted code become Label / Jump to Label, `end` → Exit Event Processing |
| `setflag`, `clearflag`, `settrainerflag`, `cleartrainerflag` | Control Switches |
| `setvar`, `addvar`, `subvar`, `copyvar`, `setorcopyvar`, `random`, `getplayerxy` | Control Variables |
| `applymovement`, `waitmovement`, `faceplayer`, `turnobject` | Set Move Route / Wait for Move's Completion |
| `setobjectxy`, `removeobject` | `moveto` script / the hide flag switch of the event (or Erase Event) |
| `warp`, `warpsilent`, `warpdoor`, `warpteleport`, … | Transfer Player |
| `giveitem`, `finditem`, `additem`, `removeitem`, `checkitem`, `checkitemspace` | `pbReceiveItem`, `pbItemBall`, `$bag.add/remove/has?/can_add?` |
| `givemon`, `giveegg`, `setmonmove`, `checkpartymove`, `getpartysize`, `checkplayergender` | `pbAddPokemon`, `pbGenerateEgg`, `$player…` scripts |
| `trainerbattle` | Essentials trainer: `pbTrainerIntro`, intro text, `TrainerBattle.start(:TYPE, "Name")` (same IDs as `trainers.txt`), trainer switch, `pbTrainerEnd` |
| `setwildbattle` + `dowildbattle` | `WildBattle.start(:SPECIES, level)` |
| `pokemart` | `pbPokemonMart([...])` |
| `addmoney`, `removemoney`, `checkmoney`, coin commands | Change Gold, `$player.money` / `$player.coins` |
| `buffer…name`, `buffernumberstring`, `bufferstring` | `pbSet(1400 + n, …)` |
| `playbgm`, `fadenewbgm`, `playse`, `playfanfare`, `fadeoutbgm`, `playmoncry` | Play BGM / Play SE / `Audio.me_play`, Fade Out BGM, `Pokemon.play_cry` |
| `delay`, `fadescreen`, `setweather` | Wait (60 → 20 per second), Change Screen Color Tone, Set Weather Effects |
| `special HealPlayerParty` | `$player.heal_party` |
| `lock`, `release`, `waitmessage`, `closemessage`, `waitbuttonpress` | nothing (RPG Maker does this) |

Event pages:

- **Persons** with a hide flag get an extra empty page that is active while the flag switch is ON
  (`removeobject` and picked up item balls set it).
- **Trainers** are named `Trainer(<sight range>)` and use "Event Touch" while the trainer switch is OFF; a second
  page with "Action Button" runs the after-battle text. The lose text is added as a `LoseText = …` comment and
  written into `trainers.txt`.
- **Trigger events** (coord events) exit immediately if their variable has not the required value.

The movement tables differ between FRLG and Ruby/Sapphire/Emerald; movements that have no move route command become
script comments (`# movement action 0x68`) inside the move route.

## Project structure (C++)

| Folder | Content |
|---|---|
| `ROM/` | ROM access, table search (`offsetfinder`), analysis and all exporters |
| `RXIO2/` | RPG Maker XP data files (Ruby Marshal reader/writer) |
| `GUI/` | viewer windows of the GUI |
