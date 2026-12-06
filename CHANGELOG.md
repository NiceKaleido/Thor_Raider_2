# Changelog

All notable changes to Thor Raider IV-VI. Versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Fixed
- The lower screen now closes when the app goes to the background (Home or app switcher) and comes back with the game; before, it stayed on the second screen.

### Added
- Status strip on the lower screen for TR4 and TR5: health, air while diving, and the weapon in Lara's hands. It is hidden on the title screens. TR6 follows once its Lara data is mapped.
- Own look for IV-VI: a launcher icon and launcher colours in night blue, silver and turquoise, the title "Remastered IV V VI", and lower-screen themes for each game with colours taken from its main menu (IV sandstone and gold with stepped pyramids, V grave stone and gold with gothic arches, VI navy and silver with clockwork).
- First port of Tomb Raider IV-VI Remastered (Steam build 19923088), based on the Thor Raider I-III translator and runtime. IV, V and VI boot and play in the macOS harness.
- Separate Android app (`dev.thorraider.tr456`) that installs next to Thor Raider I-III, with Steam sign-in, download of build 19923088, the optional achievements tab and achievement sync, playing status on Steam (playtime), and Steam Cloud save download and upload.
- Runs on the AYN Thor: IV, V and VI reach gameplay at 60 fps.

### Fixed
- TR6 no longer crashes when you open the pause menu (and in one other `switch`): two jump tables where the compiler loads the image base into a different register for the table read than for the final `add` were not recognised. Translator version is now `xlate-5`, so the first start after updating translates the games again.

### Translator and runtime
- `rcl`/`rcr`, register-bounded jump tables, condition variables, `RtlUnwind` stub, and the GL calls the IV-VI renderer needs.
- Heap blocks get 64 zeroed bytes of tail slack, like Windows' heap. TR6 reads 8 bytes past the end of a `.TMT` file buffer when it starts a level; Android's allocator places large blocks against a guard page, so this crashed on the Thor.
- Paths inside the install folder resolve through cached directory listings instead of `access()`/`readdir` calls. On the Thor's FUSE-backed `/sdcard` this cut the freeze when switching games in the menu from about 2.1 s to 0.5 s.
- The dispatch table behind every indirect call and jump is now read without a lock (a flat open-addressing table written only under the existing mutex). libc++'s `shared_mutex` takes an internal mutex even for readers; with TR5's four video-decoder threads running, that lock used ~40% of CPU.
- Frame pacing: when the frame limit divides the display refresh (60 fps on 60 Hz, or 60 on 120 Hz), vsync alone paces the game (swap interval 1 or 2) instead of a software timer on top of vsync. The app reports display mode changes to native code.
- Frame pacing is logged every 2 s (`frames: … fps, worst … ms` plus a frame-time histogram). Frames over 30 ms log a `hitch:` line with the time spent in file I/O, shader translation/compilation and texture uploads during that frame. The app is `profileable` from adb for `simpleperf`.

### Known limitations
- The lower screen has the status strip (TR4, TR5), Options and Trophies; inventory, map, saves and stats are not ported yet. Ammo counts are not mapped yet.
- The lower screen uses a plain typeface instead of the game's fonts: the IV-VI font atlases share one layout (`!`…`~` in rows of 19, 16, 14, 15, 18, 12 after a HUD-icon row and an accent row), but TR6's handwritten glyphs cross row boundaries, so the I-III glyph finder cannot cut them reliably yet.
- Save files are recognised by size only (4,049,412 bytes in this build); the slot layout is not decoded yet.
