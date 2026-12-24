# cheddar_theme_t Struct Reference

A decoded theme: palette plus ordered class/role rows.

`#include <types.h>`

## Data Fields

- cheese_theme_t palette

- const cheddar_row_t \* rows

- u32 row_count

## Detailed Description

A decoded theme: palette plus ordered class/role rows.

Filled by cheddar_theme_parse or cheddar_theme_load_file. All storage lives in the caller's arena; clear that arena to release it. Palette tokens the file omits keep the `cheese_theme_dark` defaults.

## Field Documentation

### palette

`cheese_theme_t cheddar_theme_t::palette`

The decoded palette.

### row_count

`u32 cheddar_theme_t::row_count`

Number of rows in `rows`.

### rows

`const cheddar_row_t* cheddar_theme_t::rows`

Ordered rows; later rows win.

The documentation for this struct was generated from the following file:

include/cheddar/types.h
