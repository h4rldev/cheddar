# include/cheddar/reload.h File Reference

    #include <htils/arena.h>
    #include <htils/basictypes.h>
    #include <htils/string.h>
    #include <cheese/types.h>
    #include <cheddar/types.h>

## Functions

- cheddar_reload_t \* cheddar_reload_new (cheese_t \*cheese, arena_t \*arena, const cstr \*path, cheddar_format_t formats, string \*err)

  Start watching a theme file for changes.

- b32 cheddar_reload_poll (cheddar_reload_t \*reload, string \*err)

  Poll the watched theme file and reload when its metadata changed.

- const cheddar_theme_t \* cheddar_reload_theme (const cheddar_reload_t \*reload)

  The watcher's current decoded theme.

- void cheddar_reload_free (cheddar_reload_t \*reload)

  Release a watcher's private theme arenas.

## Function Documentation

### cheddar_reload_free()

`void cheddar_reload_free (cheddar_reload_t * reload)`

Release a watcher's private theme arenas.

Does not free the watcher struct or its path copy, which live in the caller arena passed to cheddar_reload_new.

**Parameters**

| Parameter | Description |
|-----------|-------------|
| reload | The watcher; may be null. |

### cheddar_reload_new()

`cheddar_reload_t * cheddar_reload_new (cheese_t * cheese, arena_t * arena, const cstr * path, cheddar_format_t formats, string * err)`

Start watching a theme file for changes.

Decodes the file into a private active arena and applies its palette once through cheddar_theme_apply. The watcher owns two private arenas, one for the active theme and one for the next decode, so a reload never invalidates the active theme until a new one parses successfully.

**Parameters**

| Parameter | Description |
|-----------|-------------|
| cheese | The cheese context; must outlive the watcher. |
| arena | The caller's persistent arena for the watcher and the path copy; must not be cleared while the watcher is alive. |
| path | The theme file path; copied into `arena`. |
| formats | Format bitmask; zero selects CHEDDAR_FORMAT_V1. |
| err | Receives an arena-allocated message on failure, zeroed on success; may be null. |

**Returns**

The watcher, or null when the file cannot be read or parsed.

### cheddar_reload_poll()

`b32 cheddar_reload_poll (cheddar_reload_t * reload, string * err)`

Poll the watched theme file and reload when its metadata changed.

Call once per frame before `cheese_begin`. Compares the file's size, modification time, and inode (where available) with the last seen stamp. When anything differs, the file is decoded into the inactive arena; on success the new palette is applied through cheddar_theme_apply, the new theme becomes active, and the old active arena is cleared. On failure the previous theme stays active and its palette stays applied. A failed stamp is recorded, so the same broken file is not retried until it changes again.

**Parameters**

| Parameter | Description |
|-----------|-------------|
| reload | The watcher. |
| err | Receives a message backed by the watcher's internal buffer on failure, zeroed when unchanged or reloaded; valid until the next poll or cheddar_reload_free. May be null. |

**Returns**

True when a changed file decoded and its palette was applied, false when unchanged or on failure.

### cheddar_reload_theme()

`const cheddar_theme_t * cheddar_reload_theme (const cheddar_reload_t * reload)`

The watcher's current decoded theme.

Valid until the next successful cheddar_reload_poll or cheddar_reload_free. Apply its rows with cheddar_theme_apply_frame after `cheese_begin`.

**Parameters**

| Parameter | Description |
|-----------|-------------|
| reload | The watcher. |

**Returns**

The active theme, or null when `reload` is null.

