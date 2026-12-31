# cheddar

A theme loader for the cheese UI stack. Cheddar decodes a theme file into cheese's public theme seam (a palette and ordered style rows) and hands the result to cheese's theme functions. It has no rendering, windowing, widget, or codec dependency, and no global state.

## Theme contract

cheddar_theme_t holds a `cheese_theme_t` palette and an ordered list of decoded rows. cheddar_theme_load_file and cheddar_theme_parse fill it using caller-owned arena storage. Palette tokens a file omits keep the `cheese_theme_dark` defaults.

cheddar_theme_apply applies the palette once through `cheese_theme_apply`. cheddar_theme_apply_frame rebuilds the frame-scoped `cheese_theme_rule_t` rows and applies them through `cheese_theme_apply_rules`; call it after `cheese_begin`, every frame or on a reload.

Formats are selected with the `cheddar_format_t` bitmask passed to cheddar_theme_parse, cheddar_theme_load_file, and cheddar_reload_new; zero selects CHEDDAR_FORMAT_V1. The v1 format is line-oriented ASCII with `[palette]`, `[base]`, and `[rule]` sections. JSON uses `palette` and `base` objects plus an ordered `rules` array. KDL v2 uses top-level `palette`, `base`, and `rule` nodes with one key node per value. Unknown property names, kind mismatches, PTR values, string values, and callback properties fail at load with an error string.

## Hot reload

`cheddar_reload_t` watches one theme file for changes. cheddar_reload_new loads and applies the palette once and owns two private theme arenas. cheddar_reload_poll checks the file stamp before `cheese_begin`, decodes a changed file into the inactive arena, and swaps on success. A failed decode keeps the previous theme active and is not retried until the file changes again.

cheddar_reload_theme returns the active decoded theme. cheddar_reload_free releases the watcher's private arenas; the watcher and its path copy live in the caller's arena.

## Public headers

### Umbrella (cheddar.h)

Include `<cheddar.h>` to pull in every public header. It includes reload.h, theme.h, and types.h.

### Types (cheddar/types.h)

Defines cheddar_theme_t, cheddar_format_t, `cheddar_row_t`, and `cheddar_reload_t`.

### Decoding and applying (cheddar/theme.h)

Decode bytes with cheddar_theme_parse or a file with cheddar_theme_load_file. Apply the palette with cheddar_theme_apply and the class/role rows with cheddar_theme_apply_frame.

### Hot reload (cheddar/reload.h)

Start watching a file with cheddar_reload_new, poll it before `cheese_begin` with cheddar_reload_poll, inspect the active theme with cheddar_reload_theme, and release the watcher's private arenas with cheddar_reload_free.

## API pages

### Headers

- [include/cheddar.h](cheddar)
- [include/cheddar/reload.h](cheddar-reload)
- [include/cheddar/theme.h](cheddar-theme)
- [include/cheddar/types.h](cheddar-types)

### Structs

- [cheddar_theme_t](struct-cheddar-theme-t)
