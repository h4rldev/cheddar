/***********************************/

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/string.h>

#include <cheese/types.h>

#include <cheddar/reload.h>
#include <cheddar/theme.h>
#include <cheddar/types.h>

/***********************************/

/** @brief Private arena reserves and error buffer sizes for a watcher. */
enum {
  CHEDDAR_RELOAD_ARENA_RESERVE = 1 << 24,
  CHEDDAR_RELOAD_ARENA_COMMIT = 1 << 20,
  CHEDDAR_RELOAD_ERR_BUF = 256,
};

//
//
//

/** @brief File identity used to detect a rewrite without reading bytes. */
typedef struct {
  u64 size;       /**< File size in bytes. */
  i64 mtime_sec;  /**< Modification time seconds. */
  i64 mtime_nsec; /**< Modification time nanoseconds. */
  u64 inode;      /**< File inode on POSIX, or 0 when unavailable. */
  b32 valid;      /**< True when a stamp was read successfully. */
} file_stamp_t;

//
//
//

/**
 * @brief A hot-reload watcher for one theme file.
 * @details The struct and path live in the caller arena; both decoded theme
 * versions live in two private arenas that swap on a successful reload.
 */
struct cheddar_reload_t {
  cheese_t *cheese;      /**< The cheese context to re-apply to. */
  arena_t *arenas[2];    /**< Active and next-decode theme arenas. */
  u32 active;            /**< Index of the active theme arena. */
  cheddar_theme_t theme; /**< The active decoded theme. */
  cheddar_format_t formats; /**< Format mask used for every decode. */
  const cstr *path;      /**< Watched file path. */
  file_stamp_t stamp;    /**< Last successfully seen file stamp. */
  b32 missing;           /**< True after a failed stat was reported. */
  cstr err_buf[CHEDDAR_RELOAD_ERR_BUF]; /**< Backing store for poll errors. */
};

//
//
//

/** @brief Duplicate @p path into @p arena as a terminated string. */
static const cstr *dup_path(arena_t *arena, const cstr *path) {
  u64 len = strlen(path);
  cstr *copy = arena_alloc(arena, cstr, len + 1);
  memcpy(copy, path, len + 1);
  return copy;
}

//
//
//

/** @brief Copy @p src into a new @p arena allocation in @p err. */
static void copy_error(arena_t *arena, string *err, const string *src) {
  if (!err)
    return;

  u64 len = src && src->base ? src->len : 0;
  u8 *buf = arena_alloc(arena, u8, len + 1);
  if (len)
    memcpy(buf, src->base, len);

  buf[len] = 0;
  *err = (string){.base = buf, .len = len};
}

//
//
//

/**
 * @brief Read the current file metadata stamp for @p path.
 *
 * @return True when the file could be stat-ed, false otherwise.
 */
static b32 read_stamp(const cstr *path, file_stamp_t *out) {
  *out = (file_stamp_t){0};

#if defined(__linux__) || defined(__APPLE__)
  struct stat sb;
  if (stat(path, &sb) != 0)
    return false;

  out->size = (u64)sb.st_size;
#if defined(__APPLE__)
  out->mtime_sec = (i64)sb.st_mtimespec.tv_sec;
  out->mtime_nsec = (i64)sb.st_mtimespec.tv_nsec;
#else
  out->mtime_sec = (i64)sb.st_mtim.tv_sec;
  out->mtime_nsec = (i64)sb.st_mtim.tv_nsec;
#endif
  out->inode = (u64)sb.st_ino;
  out->valid = true;
  return true;
#elif defined(_WIN32)
  struct _stat64 sb;
  if (_stat64(path, &sb) != 0)
    return false;

  // shortcut: Windows st_mtime has one-second resolution, so a same-size
  // rewrite within one second can be missed; add ChangeNotify or a content
  // hash if that matters.
  out->size = (u64)sb.st_size;
  out->mtime_sec = (i64)sb.st_mtime;
  out->mtime_nsec = 0;
  out->inode = 0;
  out->valid = true;
  return true;
#else
#error "Unsupported platform."
#endif
}

//
//
//

/** @brief True when two valid stamps describe the same file version. */
static b32 stamp_eq(const file_stamp_t *a, const file_stamp_t *b) {
  return a->valid && b->valid && a->size == b->size &&
         a->mtime_sec == b->mtime_sec && a->mtime_nsec == b->mtime_nsec &&
         a->inode == b->inode;
}

//
//
//

/** @brief Copy @p len bytes of @p msg into @p reload->err_buf. */
static string set_poll_err(cheddar_reload_t *reload, const u8 *msg, u64 len) {
  if (len >= CHEDDAR_RELOAD_ERR_BUF)
    len = CHEDDAR_RELOAD_ERR_BUF - 1;

  if (len)
    memcpy(reload->err_buf, msg, len);

  reload->err_buf[len] = 0;
  return (string){.base = (u8 *)reload->err_buf, .len = len};
}

//
//
//

cheddar_reload_t *cheddar_reload_new(cheese_t *cheese, arena_t *arena,
                                     const cstr *path,
                                     cheddar_format_t formats, string *err) {
  if (err)
    *err = (string){0};
  if (!arena || !cheese || !path || !*path)
    return null;

  cheddar_reload_t *reload = arena_alloc(arena, cheddar_reload_t, 1);
  *reload = (cheddar_reload_t){0};
  reload->cheese = cheese;
  reload->formats = formats;
  reload->path = dup_path(arena, path);
  reload->arenas[0] =
      arena_new(CHEDDAR_RELOAD_ARENA_RESERVE, CHEDDAR_RELOAD_ARENA_COMMIT);
  reload->arenas[1] =
      arena_new(CHEDDAR_RELOAD_ARENA_RESERVE, CHEDDAR_RELOAD_ARENA_COMMIT);

  string parse_err = {0};
  if (!cheddar_theme_load_file(cheese, reload->arenas[0], reload->path,
                               reload->formats, &reload->theme, &parse_err)) {
    copy_error(arena, err, &parse_err);

    arena_free(reload->arenas[1]);
    arena_free(reload->arenas[0]);
    reload->arenas[0] = null;
    reload->arenas[1] = null;
    return null;
  }

  read_stamp(reload->path, &reload->stamp);
  cheddar_theme_apply(cheese, &reload->theme);
  return reload;
}

b32 cheddar_reload_poll(cheddar_reload_t *reload, string *err) {
  if (err)
    *err = (string){0};
  if (!reload)
    return false;

  file_stamp_t now;
  if (!read_stamp(reload->path, &now)) {
    if (!reload->missing) {
      reload->missing = true;
      if (err) {
        int n = snprintf(reload->err_buf, sizeof reload->err_buf,
                         "cannot stat '%s'", reload->path);
        u64 len = n > 0 ? (u64)n : 0;
        if (len >= sizeof reload->err_buf)
          len = sizeof reload->err_buf - 1;

        *err = (string){.base = (u8 *)reload->err_buf, .len = len};
      }
    }

    return false;
  }

  reload->missing = false;
  if (stamp_eq(&reload->stamp, &now))
    return false;

  u32 next = reload->active ^ 1;
  arena_t *arena = reload->arenas[next];
  arena_clear(arena);

  cheddar_theme_t theme;
  string parse_err = {0};
  if (!cheddar_theme_load_file(reload->cheese, arena, reload->path,
                               reload->formats, &theme, &parse_err)) {
    reload->stamp = now;
    if (err)
      *err = set_poll_err(reload, parse_err.base, parse_err.len);

    return false;
  }

  u32 old = reload->active;
  reload->active = next;
  reload->theme = theme;
  reload->stamp = now;
  cheddar_theme_apply(reload->cheese, &reload->theme);
  arena_clear(reload->arenas[old]);
  return true;
}

const cheddar_theme_t *cheddar_reload_theme(const cheddar_reload_t *reload) {
  return reload ? &reload->theme : null;
}

void cheddar_reload_free(cheddar_reload_t *reload) {
  if (!reload)
    return;

  if (reload->arenas[1])
    arena_free(reload->arenas[1]);
  if (reload->arenas[0])
    arena_free(reload->arenas[0]);

  reload->arenas[0] = null;
  reload->arenas[1] = null;
}
