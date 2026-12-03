# Changelog

All notable changes to Thor Raider IV-VI. Versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- First port of Tomb Raider IV-VI Remastered (Steam build 19923088), based on the Thor Raider I-III translator and runtime. IV, V and VI boot and play in the macOS harness.
- Separate Android app (`dev.thorraider.tr456`) that installs next to Thor Raider I-III, with Steam sign-in, download of build 19923088, the optional achievements tab and achievement sync, playing status on Steam (playtime), and Steam Cloud save download and upload.
- Boots on the AYN Thor: translation, GLES rendering and the game's menus run on the device.

### Translator and runtime
- `rcl`/`rcr`, register-bounded jump tables, condition variables, `RtlUnwind` stub, and the GL calls the IV-VI renderer needs.

### Known limitations
- The lower screen has Options and Trophies only; inventory, map, saves and stats are not ported yet.
- The lower screen uses a plain typeface instead of the game's fonts: the IV-VI font atlases share one layout (`!`…`~` in rows of 19, 16, 14, 15, 18, 12 after a HUD-icon row and an accent row), but TR6's handwritten glyphs cross row boundaries, so the I-III glyph finder cannot cut them reliably yet.
- Save files are recognised by size only (4,049,412 bytes in this build); the slot layout is not decoded yet.
