#ifndef CHEDDAR_THEME_H
#define CHEDDAR_THEME_H

/***********************************/

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/string.h>

#include <cheese/types.h>

#include <cheddar/types.h>

/***********************************/

/**
 * @brief Decode a theme file.
 * @details Reads @p path and decodes it with @ref cheddar_theme_parse. Files
 * over 1 MiB are rejected.
 *
 * @param cheese The cheese context (reserved for the property registry).
 * @param arena The caller's persistent arena for all decoded storage.
 * @param path The theme file path.
 * @param formats Format bitmask; zero selects @ref CHEDDAR_FORMAT_V1.
 * @param out Receives the decoded theme; zeroed on failure.
 * @param err Receives an arena-allocated message on failure, zeroed on
 * success; may be null.
 *
 * @return True when the file was read and parsed, false otherwise.
 */
b32 cheddar_theme_load_file(cheese_t *cheese, arena_t *arena, const cstr *path,
                            cheddar_format_t formats, cheddar_theme_t *out,
                            string *err);

//
//
//

/**
 * @brief Decode theme bytes with a format mask.
 * @details Tries each format selected by @p formats in the order v1, JSON,
 * KDL and keeps the first success. Zero selects @ref CHEDDAR_FORMAT_V1; an
 * unknown mask bit is an error. All formats cap input at 1 MiB and rows at
 * 4096. When every selected format fails, @p err carries the first error.
 *
 * @param cheese The cheese context (reserved for the property registry).
 * @param arena The caller's persistent arena for all decoded storage.
 * @param data The theme bytes.
 * @param size The number of bytes in @p data.
 * @param formats Format bitmask; zero selects @ref CHEDDAR_FORMAT_V1.
 * @param out Receives the decoded theme; zeroed on failure.
 * @param err Receives an arena-allocated message on failure, zeroed on
 * success; may be null.
 *
 * @return True when the input parsed, false otherwise.
 */
b32 cheddar_theme_parse(cheese_t *cheese, arena_t *arena, const u8 *data,
                        u64 size, cheddar_format_t formats,
                        cheddar_theme_t *out, string *err);

//
//
//

/**
 * @brief Apply the decoded palette once (through @c cheese_theme_apply).
 *
 * @param cheese The cheese context.
 * @param theme The decoded theme.
 */
void cheddar_theme_apply(cheese_t *cheese, const cheddar_theme_t *theme);

//
//
//

/**
 * @brief Rebuild and apply the decoded rows for the current frame.
 * @details Materialises fresh @c cheese_theme_rule_t rows in
 * @c cheese->frame_arena and calls @c cheese_theme_apply_rules. Call after
 * @c cheese_begin, every frame or on a reload trigger.
 *
 * @param cheese The cheese context.
 * @param theme The decoded theme.
 */
void cheddar_theme_apply_frame(cheese_t *cheese, const cheddar_theme_t *theme);

#endif // !CHEDDAR_THEME_H
