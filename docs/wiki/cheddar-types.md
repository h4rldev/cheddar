# include/cheddar/types.h File Reference

    #include <htils/arena.h>
    #include <htils/basictypes.h>
    #include <htils/string.h>
    #include <cheese/types.h>

## Data Structures

- struct cheddar_theme_t

  A decoded theme: palette plus ordered class/role rows.

## Typedefs

- typedef enum cheddar_format cheddar_format_t

  Theme file format bitmask for parsing and reload dispatch.

- typedef struct cheddar_row_t cheddar_row_t

  One decoded theme row.

- typedef struct cheddar_reload_t cheddar_reload_t

  A hot-reload watcher for one theme file.

## Enumerations

- enum cheddar_format { CHEDDAR_FORMAT_V1 = 1 \<\< 0 , CHEDDAR_FORMAT_JSON = 1 \<\< 1 , CHEDDAR_FORMAT_KDL = 1 \<\< 2 , CHEDDAR_FORMAT_ALL }

  Theme file format bitmask for parsing and reload dispatch.

## Typedef Documentation

### cheddar_format_t

`typedef enum cheddar_format cheddar_format_t`

Theme file format bitmask for parsing and reload dispatch.

Pass zero to select CHEDDAR_FORMAT_V1. Combine bits to try several formats in the order v1, JSON, KDL; the first that decodes wins.

### cheddar_reload_t

`typedef struct cheddar_reload_t cheddar_reload_t`

A hot-reload watcher for one theme file.

Opaque; created by cheddar_reload_new and released with cheddar_reload_free.

### cheddar_row_t

`typedef struct cheddar_row_t cheddar_row_t`

One decoded theme row.

Opaque; owned by the cheddar_theme_t that carries it.

## Enumeration Type Documentation

### cheddar_format

`enum cheddar_format`

Theme file format bitmask for parsing and reload dispatch.

Pass zero to select CHEDDAR_FORMAT_V1. Combine bits to try several formats in the order v1, JSON, KDL; the first that decodes wins.

**Enumerator**

| Enumerator | Description |
|------------|-------------|
| CHEDDAR_FORMAT_V1   | Line-oriented v1 format. |
| CHEDDAR_FORMAT_JSON | JSON theme document.     |
| CHEDDAR_FORMAT_KDL  | KDL v2 theme document.   |
| CHEDDAR_FORMAT_ALL  | Every supported format.  |
