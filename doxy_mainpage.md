# cheddar

A theme loader for the cheese UI stack. Cheddar decodes a theme file into
cheese's public theme seam (a palette and ordered style rows) and hands the
result to cheese's theme functions. It has no rendering, windowing, widget, or
codec dependency, and no global state.

## Theme contract

\ref cheddar_theme_t holds a `cheese_theme_t` palette and an ordered list of
decoded rows. \ref cheddar_theme_load_file and \ref cheddar_theme_parse fill it
using caller-owned arena storage. Palette tokens a file omits keep the
`cheese_theme_dark` defaults.

\ref cheddar_theme_apply applies the palette once through
`cheese_theme_apply`. \ref cheddar_theme_apply_frame rebuilds the
frame-scoped `cheese_theme_rule_t` rows and applies them through
`cheese_theme_apply_rules`; call it after `cheese_begin`, every frame or
on a reload.

Formats are selected with the `cheddar_format_t` bitmask passed to
\ref cheddar_theme_parse, \ref cheddar_theme_load_file, and
\ref cheddar_reload_new; zero selects \ref CHEDDAR_FORMAT_V1. The v1 format is
line-oriented ASCII with `[palette]`, `[base]`, and `[rule]` sections. JSON uses
`palette` and `base` objects plus an ordered `rules` array. KDL v2 uses
top-level `palette`, `base`, and `rule` nodes with one key node per value.
Unknown property names, kind mismatches, PTR values, string values, and
callback properties fail at load with an error string.

## Hot reload

`cheddar_reload_t` watches one theme file for changes.
\ref cheddar_reload_new loads and applies the palette once and owns two private
theme arenas. \ref cheddar_reload_poll checks the file stamp before
`cheese_begin`, decodes a changed file into the inactive arena, and swaps on
success. A failed decode keeps the previous theme active and is not retried
until the file changes again.

\ref cheddar_reload_theme returns the active decoded theme.
\ref cheddar_reload_free releases the watcher's private arenas; the watcher and
its path copy live in the caller's arena.

## Public headers

### Umbrella (\ref cheddar.h "cheddar.h")

Include `<cheddar.h>` to pull in every public header. It includes
\ref cheddar/reload.h "reload.h", \ref cheddar/theme.h "theme.h", and
\ref cheddar/types.h "types.h".

### Types (\ref cheddar/types.h "cheddar/types.h")

Defines \ref cheddar_theme_t, \ref cheddar_format_t, `cheddar_row_t`, and
`cheddar_reload_t`.

### Decoding and applying (\ref cheddar/theme.h "cheddar/theme.h")

Decode bytes with \ref cheddar_theme_parse or a file with
\ref cheddar_theme_load_file. Apply the palette with \ref cheddar_theme_apply
and the class/role rows with \ref cheddar_theme_apply_frame.

### Hot reload (\ref cheddar/reload.h "cheddar/reload.h")

Start watching a file with \ref cheddar_reload_new, poll it before
`cheese_begin` with \ref cheddar_reload_poll, inspect the active theme with
\ref cheddar_reload_theme, and release the watcher's private arenas with
\ref cheddar_reload_free.
