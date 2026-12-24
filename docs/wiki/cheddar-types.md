# include/cheddar/types.h File Reference

    #include <htils/arena.h>
    #include <htils/basictypes.h>
    #include <htils/string.h>
    #include <cheese/types.h>

## Data Structures

- struct cheddar_theme_t

  A decoded theme: palette plus ordered class/role rows.

## Typedefs

- typedef struct cheddar_row_t cheddar_row_t

  One decoded theme row.

- typedef struct cheddar_reload_t cheddar_reload_t

  A hot-reload watcher for one theme file.

## Typedef Documentation

### cheddar_reload_t

`typedef struct cheddar_reload_t cheddar_reload_t`

A hot-reload watcher for one theme file.

Opaque; created by cheddar_reload_new and released with cheddar_reload_free.

### cheddar_row_t

`typedef struct cheddar_row_t cheddar_row_t`

One decoded theme row.

Opaque; owned by the cheddar_theme_t that carries it.
