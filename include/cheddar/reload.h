#ifndef CHEDDAR_RELOAD_H
#define CHEDDAR_RELOAD_H

/***********************************/

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/string.h>

#include <cheese/types.h>

#include <cheddar/types.h>

/***********************************/

/**
 * @brief Start watching a theme file for changes.
 * @details Decodes the file into a private active arena and applies its
 * palette once through @ref cheddar_theme_apply. The watcher owns two private
 * arenas, one for the active theme and one for the next decode, so a reload
 * never invalidates the active theme until a new one parses successfully.
 *
 * @param cheese The cheese context; must outlive the watcher.
 * @param arena The caller's persistent arena for the watcher and the path
 * copy; must not be cleared while the watcher is alive.
 * @param path The theme file path; copied into @p arena.
 * @param formats Format bitmask; zero selects @ref CHEDDAR_FORMAT_V1.
 * @param err Receives an arena-allocated message on failure, zeroed on
 * success; may be null.
 *
 * @return The watcher, or null when the file cannot be read or parsed.
 */
cheddar_reload_t *cheddar_reload_new(cheese_t *cheese, arena_t *arena,
                                     const cstr *path,
                                     cheddar_format_t formats, string *err);

//
//
//

/**
 * @brief Poll the watched theme file and reload when its metadata changed.
 * @details Call once per frame before @c cheese_begin. Compares the file's
 * size, modification time, and inode (where available) with the last seen
 * stamp. When anything differs, the file is decoded into the inactive arena;
 * on success the new palette is applied through @ref cheddar_theme_apply, the
 * new theme becomes active, and the old active arena is cleared. On failure
 * the previous theme stays active and its palette stays applied. A failed
 * stamp is recorded, so the same broken file is not retried until it changes
 * again.
 *
 * @param reload The watcher.
 * @param err Receives a message backed by the watcher's internal buffer on
 * failure, zeroed when unchanged or reloaded; valid until the next poll or
 * @ref cheddar_reload_free. May be null.
 *
 * @return True when a changed file decoded and its palette was applied, false
 * when unchanged or on failure.
 */
b32 cheddar_reload_poll(cheddar_reload_t *reload, string *err);

//
//
//

/**
 * @brief The watcher's current decoded theme.
 * @details Valid until the next successful @ref cheddar_reload_poll or
 * @ref cheddar_reload_free. Apply its rows with
 * @ref cheddar_theme_apply_frame after @c cheese_begin.
 *
 * @param reload The watcher.
 *
 * @return The active theme, or null when @p reload is null.
 */
const cheddar_theme_t *cheddar_reload_theme(const cheddar_reload_t *reload);

//
//
//

/**
 * @brief Release a watcher's private theme arenas.
 * @details Does not free the watcher struct or its path copy, which live in
 * the caller arena passed to @ref cheddar_reload_new.
 *
 * @param reload The watcher; may be null.
 */
void cheddar_reload_free(cheddar_reload_t *reload);

#endif // !CHEDDAR_RELOAD_H
