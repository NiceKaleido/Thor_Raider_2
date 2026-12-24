# Changelog

All notable changes to Thor Raider IV-VI. Versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

## [1.2.0] - 2026-12-24

### Changed
- The lower screen follows the Thor's second display while the app runs: switching the lower screen off (or a device with one screen) closes it and brings the game's own HUD and menus back to the upper screen; switching it on again reopens it. Only the built-in lower screen counts, and only while it is on.

## [1.1.0] - 2026-12-19

### Added
- IV and V: keys, puzzle items, pickups, quest items, the crowbar and the waterskins have a Use button on the lower screen. It hands the item to Lara as the game's inventory does, so a keyhole or puzzle slot takes it while she stands at it (elsewhere she says "no").
- VI's map shows doors, switches and pickups. They come from the level's own object list (doors, portcullises and shutters; buttons, levers and wheel switches; every item lying about), and a pickup disappears from the map once it is taken. Keys, passes and quest items use the key marker. The map file does not say whether a door is open, so VI's doors have one neutral marker.

### Fixed
- VI: "Hide the game's bars on the upper screen" now works in VI too. The health, air and grip bars are left out; the action hand and the button prompts still show.
- IV and V: pickups the game keeps in place after they are taken (it only hides them, e.g. some ammo on shelves) no longer stay on the map, also after loading a save.
- Accented letters (é, ü, ñ, č, å, …) are drawn in the games' fonts, built as the games do from the base letter and the font's loose accents. Letters with marks below (ą, ę, ģ, ķ, ļ) and the dotless ı come from the extra rows of the font; Ł and ł are drawn as L and l (the fonts have no glyph for them). The last row of IV's and V's font no longer loses a glyph.

### Changed
- VI in classic graphics: the lower screen keeps VI's handwriting font, which is what the game itself draws in both modes (its menus and texts look the same in classic and remastered). The packed classic sheet (`FONT0_OG.DDS`) is not what the game's text uses, so it is no longer listed as a limitation.

## [1.0.0] - 2026-12-18

### Fixed
- Lower-screen text no longer turns into garbled glyphs while the game is downloading (the game font was read from half-written files).
- Inventory items face the front the way the game's ring shows them at rest (medipack crosses, binocular lenses, labels and engravings); before, most showed their back.
- Long item names (e.g. "Shotgun Normal Ammo") wrap on the highlighted card instead of being cut off.
- The lower screen now closes when the app goes to the background (Home or app switcher) and comes back with the game; before, it stayed on the second screen.

### Added
- VI on the lower screen:
  - Status strip with Lara's (or Kurtis') health, air and grip in VI's own bar colours (red, orange, light blue), the equipped weapon as its 3D model with clips and rounds, and the health items (tap to use).
  - Inventory: what the character carries with the game's own names, descriptions (in the game's language) and counts, sorted into weapons and ammo, key items, and health items, as 3D models from the game's inventory file (`INVENT.GMX`, remastered textures) turned the way the game's ring shows them. Health items (bandages, herbs, pills, chocolate, health packs) can be used from the lower screen through the game's own use function.
  - Saves: the game's save slots with level and play time, numbered as in the game's list; save to any slot and load any slot in a level, through the game's own save and load routines. The quick box uses VI's own quick-save slot.
  - Stats: the rows of VI's statistics screen (time, distance, ammo used, hits, health restored, pickups, health items found, chocolate bars found, kills), with Kurtis' totals when he is playing.
  - Photo: enter and leave the game's photo mode, set its options on the lower screen (roll, field of view, colour filter and intensity, blur, noise, target lines and colour; Lara's pose, face, outfit, weapon and light) and take screenshots of the upper screen. The changes go through the game's own menu, so they take effect as in the game.
  - Map: the floor plan of the loaded map file (e.g. `PARIS1A.GMX`), drawn from its room floors in the same ink-on-parchment style as I-V, with Lara's floor highlighted, other storeys hatched, her position and heading, and the up/down buttons to look at other storeys. Doors, switches and pickups are not marked.
- Lower-screen tabs for TR4 and TR5:
  - **Inventory**: what Lara carries, rebuilt from her data with the game's own rules (weapons, ammo, medipacks, flares, puzzle pieces, keys, pickups, quest items), with the game's item names (per-level names like "Golden Skull") and the 3D models turned as the game's ring shows them (in IV and V the classic models from the level file in classic graphics, including the root turn of each model's first animation frame, as the ring applies it). Medipacks can be used, weapons drawn or holstered and their ammo type chosen (shotgun, crossbow, grenade gun), and in IV and V flares lit and the binoculars used from the lower screen.
  - **Map**: the level's floor plan drawn from the rooms the game holds (flat and isometric, the area Lara can reach highlighted, water in blue, flip maps followed), with doors (open / closed), locks, puzzle slots, switches and the pickups still in the level. In IV it uses the floor textures of the level file and the same ink-on-parchment style as I-III.
  - **Stats**: the rows of the game's statistics screen (time, distance, ammo, health packs, pickups, kills, secrets, and vessels in IV).
  - **Saves**: the 32 slots per game with level and time; save to any slot in a level, and load any slot in a level, on the title screen or after Lara died (through the game's own load list there).
  - **Photo**: enter and leave the game's photo mode, set its camera, effect, light and Lara options on the lower screen, and take screenshots of the upper screen.
- The game's photo menu (IV, V and VI) is hidden on the upper screen while the lower screen's Photo tab is on. With the Photo tab switched off, or without the lower screen, it shows on the upper screen as usual.
- Status strip above the tabs for TR4 and TR5, as in I-III: the weapon in Lara's hands as its 3D model with its ammo (tap to draw or holster), health, air and sprint in the games' own bar colours, and the medipacks (tap to use). Item models are turned the way the game's inventory ring shows them.
- "Hide the game's bars on the upper screen" (Options → Display) for TR4 and TR5: health, air and sprint bars.
- The lower screen uses the games' own fonts: IV's and V's calligraphy (the pixel version in classic graphics) and VI's handwriting, and follows the game's graphics switch (classic / remastered), also in the menus and the game selection.
- Own look for IV-VI: a launcher icon and launcher colours in night blue, silver and turquoise, the title "Remastered IV V VI", and lower-screen themes for each game (IV sandstone and gold with stepped pyramids; V the night of Lara's memorial, dark slate under the title screen's lightning, with the crimson of her sunglasses; VI the remaster's front-end, steel-blue blueprint lines on navy).
- First port of Tomb Raider IV-VI Remastered (Steam build 19923088), based on the Thor Raider I-III translator and runtime. IV, V and VI boot and play in the macOS harness.
- Separate Android app (`dev.thorraider.tr456`) that installs next to Thor Raider I-III, with Steam sign-in, download of build 19923088, the optional achievements tab and achievement sync, playing status on Steam (playtime), and Steam Cloud save download and upload.
- Runs on the AYN Thor: IV, V and VI reach gameplay at 60 fps.

### Fixed
- TR6 no longer crashes when you open the pause menu (and in one other `switch`): two jump tables where the compiler loads the image base into a different register for the table read than for the final `add` were not recognised. Translator version is now `xlate-5`, so the first start after updating translates the games again.

### Translator and runtime
- V's remastered level files ("TRX5") are read for their models and animation frames (classic item models, item orientation).
- V items whose remastered model keeps its textures in IV's folder (HK, HK ammo, revolver ammo, grappling gun) are textured instead of grey.
- VI's map: room meshes in a map file are in the room's own space; the file's scene chunk places each room (centre and bounds). Lara's position and heading come from her actor, the loaded map file's name from the game.
- VI's item models are read from the remastered inventory file (`INVENT.GMX`: object list, 40-byte vertices, triangle lists and strips, `TEX/INVENT_<n>.DDS` textures) and turned by the angles in `INVENT.DB`.
- Item models with more than one texture or render pass (about a quarter of the IV-VI item models, e.g. the shotgun) load: the TRM header lists its render passes and 16-bit texture numbers, and each vertex names its texture.
- The first start after this update translates the games again (new hooks for photo mode and saves, and in VI for using health items).
- `rcl`/`rcr`, register-bounded jump tables, condition variables, `RtlUnwind` stub, and the GL calls the IV-VI renderer needs.
- Heap blocks get 64 zeroed bytes of tail slack, like Windows' heap. TR6 reads 8 bytes past the end of a `.TMT` file buffer when it starts a level; Android's allocator places large blocks against a guard page, so this crashed on the Thor.
- Paths inside the install folder resolve through cached directory listings instead of `access()`/`readdir` calls. On the Thor's FUSE-backed `/sdcard` this cut the freeze when switching games in the menu from about 2.1 s to 0.5 s.
- The dispatch table behind every indirect call and jump is now read without a lock (a flat open-addressing table written only under the existing mutex). libc++'s `shared_mutex` takes an internal mutex even for readers; with TR5's four video-decoder threads running, that lock used ~40% of CPU.
- Frame pacing: when the frame limit divides the display refresh (60 fps on 60 Hz, or 60 on 120 Hz), vsync alone paces the game (swap interval 1 or 2) instead of a software timer on top of vsync. The app reports display mode changes to native code.
- Frame pacing is logged every 2 s (`frames: … fps, worst … ms` plus a frame-time histogram). Frames over 30 ms log a `hitch:` line with the time spent in file I/O, shader translation/compilation and texture uploads during that frame. The app is `profileable` from adb for `simpleperf`.

### Known limitations
- VI's map shows floors only (no doors, switches or pickups).
- Keys and puzzle items are used from the game's own inventory (the lower screen shows them but cannot hand them to Lara yet).
- VI's classic (pixel) font is a packed atlas without the row layout of the others; VI always uses its remastered handwriting.
- Accented letters (é, ü, …) are not drawn yet: the IV-VI fonts build them from a base letter and a separate accent.
