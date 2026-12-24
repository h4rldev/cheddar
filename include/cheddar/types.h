#ifndef CHEDDAR_TYPES_H
#define CHEDDAR_TYPES_H

/***********************************/

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/string.h>

#include <cheese/types.h>

/***********************************/

/**
 * @brief One decoded theme row.
 * @details Opaque; owned by the @ref cheddar_theme_t that carries it.
 */
typedef struct cheddar_row_t cheddar_row_t;

//
//
//

/**
 * @brief A hot-reload watcher for one theme file.
 * @details Opaque; created by @ref cheddar_reload_new and released with
 * @ref cheddar_reload_free.
 */
typedef struct cheddar_reload_t cheddar_reload_t;

//
//
//

/**
 * @brief A decoded theme: palette plus ordered class/role rows.
 * @details Filled by @ref cheddar_theme_parse or @ref cheddar_theme_load_file.
 * All storage lives in the caller's arena; clear that arena to release it.
 * Palette tokens the file omits keep the @c cheese_theme_dark defaults.
 */
typedef struct {
  cheese_theme_t palette;    /**< The decoded palette. */
  const cheddar_row_t *rows; /**< Ordered rows; later rows win. */
  u32 row_count;             /**< Number of rows in @c rows. */
} cheddar_theme_t;

#endif // !CHEDDAR_TYPES_H
