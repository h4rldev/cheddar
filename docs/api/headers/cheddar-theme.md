# include/cheddar/theme.h File Reference

    #include <htils/arena.h>
    #include <htils/basictypes.h>
    #include <htils/string.h>
    #include <cheese/types.h>
    #include <cheddar/types.h>

## Functions

- b32 cheddar_theme_load_file (cheese_t \*cheese, arena_t \*arena, const cstr \*path, cheddar_format_t formats, cheddar_theme_t \*out, string \*err)

  Decode a theme file.

- b32 cheddar_theme_parse (cheese_t \*cheese, arena_t \*arena, const u8 \*data, u64 size, cheddar_format_t formats, cheddar_theme_t \*out, string \*err)

  Decode theme bytes with a format mask.

- void cheddar_theme_apply (cheese_t \*cheese, const cheddar_theme_t \*theme)

  Apply the decoded palette once (through `cheese_theme_apply`).

- void cheddar_theme_apply_frame (cheese_t \*cheese, const cheddar_theme_t \*theme)

  Rebuild and apply the decoded rows for the current frame.

## Function Documentation

### cheddar_theme_apply()

`void cheddar_theme_apply (cheese_t * cheese, const cheddar_theme_t * theme)`

Apply the decoded palette once (through `cheese_theme_apply`).

**Parameters**

| Parameter | Description |
|-----------|-------------|
| cheese | The cheese context. |
| theme  | The decoded theme.  |

### cheddar_theme_apply_frame()

`void cheddar_theme_apply_frame (cheese_t * cheese, const cheddar_theme_t * theme)`

Rebuild and apply the decoded rows for the current frame.

Materialises fresh `cheese_theme_rule_t` rows in `cheese->frame_arena` and calls `cheese_theme_apply_rules`. Call after `cheese_begin`, every frame or on a reload trigger.

**Parameters**

| Parameter | Description |
|-----------|-------------|
| cheese | The cheese context. |
| theme  | The decoded theme.  |

### cheddar_theme_load_file()

`b32 cheddar_theme_load_file (cheese_t * cheese, arena_t * arena, const cstr * path, cheddar_format_t formats, cheddar_theme_t * out, string * err)`

Decode a theme file.

Reads `path` and decodes it with cheddar_theme_parse. Files over 1 MiB are rejected.

**Parameters**

| Parameter | Description |
|-----------|-------------|
| cheese | The cheese context (reserved for the property registry). |
| arena | The caller's persistent arena for all decoded storage. |
| path | The theme file path. |
| formats | Format bitmask; zero selects CHEDDAR_FORMAT_V1. |
| out | Receives the decoded theme; zeroed on failure. |
| err | Receives an arena-allocated message on failure, zeroed on success; may be null. |

**Returns**

True when the file was read and parsed, false otherwise.

### cheddar_theme_parse()

`b32 cheddar_theme_parse (cheese_t * cheese, arena_t * arena, const u8 * data, u64 size, cheddar_format_t formats, cheddar_theme_t * out, string * err)`

Decode theme bytes with a format mask.

Tries each format selected by `formats` in the order v1, JSON, KDL and keeps the first success. Zero selects CHEDDAR_FORMAT_V1; an unknown mask bit is an error. All formats cap input at 1 MiB and rows at

1.  When every selected format fails, `err` carries the first error.

**Parameters**

| Parameter | Description |
|-----------|-------------|
| cheese | The cheese context (reserved for the property registry). |
| arena | The caller's persistent arena for all decoded storage. |
| data | The theme bytes. |
| size | The number of bytes in `data`. |
| formats | Format bitmask; zero selects CHEDDAR_FORMAT_V1. |
| out | Receives the decoded theme; zeroed on failure. |
| err | Receives an arena-allocated message on failure, zeroed on success; may be null. |

**Returns**

True when the input parsed, false otherwise.

