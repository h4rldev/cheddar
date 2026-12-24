/***********************************/

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/string.h>

#include <cheese/types.h>

#include <cheese/core/semantics.h>
#include <cheese/style/prop.h>
#include <cheese/style/theme.h>
#include <cheese/style/value.h>

#include <cheddar/theme.h>
#include <cheddar/types.h>

/***********************************/

/**
 * @brief Parser limits for one decoded theme.
 * @details Input bytes are capped at one MiB and a theme may define at most
 * 4096 non-palette rows.
 */
enum {
  CHEDDAR_MAX_BYTES = 1 << 20,
  CHEDDAR_MAX_ROWS = 4096,
};

//
//
//

/** @brief A borrowed byte slice into the input or a small stack copy. */
typedef struct {
  const u8 *base;
  u64 len;
} tok_t;

//
//
//

/**
 * @brief One decoded class, role, or base row.
 * @details The style and both its plain fields and its property-bag entries
 * live in the caller's arena, so the row can be re-applied on later frames.
 */
struct cheddar_row_t {
  const cstr *class_name;
  cheese_role_t role;
  cheese_style_t style;
};

//
//
//

/** @brief A `[palette]` color key and its byte offset in cheese_theme_t. */
typedef struct {
  const cstr *name;
  u64 offset;
} palette_color_t;

/** @brief Palette color keys in cheese_theme_t order. */
static const palette_color_t g_palette_colors[] = {
    {"background", offsetof(cheese_theme_t, background)},
    {"surface", offsetof(cheese_theme_t, surface)},
    {"surface_variant", offsetof(cheese_theme_t, surface_variant)},
    {"on_surface", offsetof(cheese_theme_t, on_surface)},
    {"on_surface_variant", offsetof(cheese_theme_t, on_surface_variant)},
    {"outline", offsetof(cheese_theme_t, outline)},
    {"primary", offsetof(cheese_theme_t, primary)},
    {"on_primary", offsetof(cheese_theme_t, on_primary)},
    {"primary_container", offsetof(cheese_theme_t, primary_container)},
    {"on_primary_container", offsetof(cheese_theme_t, on_primary_container)},
    {"error", offsetof(cheese_theme_t, error)},
    {"on_error", offsetof(cheese_theme_t, on_error)},
    {"success", offsetof(cheese_theme_t, success)},
    {"warning", offsetof(cheese_theme_t, warning)},
};

//
//
//

/** @brief A `[palette]` metric key and its byte offset in cheese_theme_t. */
typedef struct {
  const cstr *name;
  u64 offset;
} palette_metric_t;

/** @brief Palette metric keys in cheese_theme_t order. */
static const palette_metric_t g_palette_metrics[] = {
    {"radius_sm", offsetof(cheese_theme_t, radius_sm)},
    {"radius_md", offsetof(cheese_theme_t, radius_md)},
    {"radius_lg", offsetof(cheese_theme_t, radius_lg)},
    {"space_xs", offsetof(cheese_theme_t, space_xs)},
    {"space_sm", offsetof(cheese_theme_t, space_sm)},
    {"space_md", offsetof(cheese_theme_t, space_md)},
    {"space_lg", offsetof(cheese_theme_t, space_lg)},
};

//
//
//

/** @brief A universal style color key and the setter that writes it. */
typedef struct {
  const cstr *name;
  void (*set)(cheese_style_t *, cheese_color_t);
} style_color_t;

/** @brief Universal style color keys. */
static const style_color_t g_style_colors[] = {
    {"bg", cheese_style_set_bg_color},
    {"hover", cheese_style_set_hover_color},
    {"pressed", cheese_style_set_pressed_color},
    {"disabled", cheese_style_set_disabled_color},
    {"focus", cheese_style_set_focus_color},
    {"text", cheese_style_set_text_color},
    {"state_layer", cheese_style_set_state_layer_color},
};

//
//
//

/** @brief Which theme section is currently open. */
typedef enum {
  SECTION_NONE,
  SECTION_PALETTE,
  SECTION_BASE,
  SECTION_RULE,
} section_t;

//
//
//

/**
 * @brief A line cursor over the theme bytes.
 * @details @c line is one-based and used in parse errors.
 */
typedef struct {
  const u8 *data;
  u64 size;
  u64 pos;
  u64 line;
} cursor_t;

//
//
//

/** @brief Trim leading and trailing ASCII whitespace from @p t. */
static tok_t tok_trim(tok_t t) {
  while (t.len && isspace((unsigned char)t.base[0])) {
    t.base++;
    t.len--;
  }

  while (t.len && isspace((unsigned char)t.base[t.len - 1]))
    t.len--;

  return t;
}

//
//
//

/** @brief Compare @p t with the terminated string @p s for equality. */
static b32 tok_eq(tok_t t, const cstr *s) {
  u64 n = strlen(s);
  return t.len == n && memcmp(t.base, s, n) == 0;
}

//
//
//

/** @brief Copy @p t into @p buf as a terminated string when it fits. */
static b32 tok_copy(tok_t t, cstr *buf, u64 cap, u64 *out_len) {
  if (t.len >= cap)
    return false;

  memcpy(buf, t.base, t.len);
  buf[t.len] = 0;
  *out_len = t.len;

  return true;
}

//
//
//

/** @brief Record a line-prefixed diagnostic into @p err using @p arena. */
static void set_err(arena_t *arena, string *err, u64 line, const cstr *fmt,
                    ...) {
  if (!err)
    return;

  cstr msg[256];
  u64 len = 0;

  if (line) {
    i32 n = snprintf(msg, sizeof msg, "line %llu: ", (unsigned long long)line);
    if (n > 0)
      len = (u64)n < sizeof msg ? (u64)n : sizeof msg - 1;
  }

  va_list ap;
  va_start(ap, fmt);
  i32 m = vsnprintf(msg + len, sizeof msg - len, fmt, ap);
  va_end(ap);

  if (m > 0)
    len += (u64)m;
  if (len >= sizeof msg)
    len = sizeof msg - 1;

  err->base = arena_alloc(arena, u8, len + 1);
  memcpy(err->base, msg, len);
  err->base[len] = 0;
  err->len = len;
}

//
//
//

/** @brief Parse a decimal u32 without a sign; rejects overflow. */
static b32 parse_u32(tok_t v, u32 *out) {
  if (!v.len || v.len > 10)
    return false;

  u64 acc = 0;
  for (u64 i = 0; i < v.len; i++) {
    u8 c = v.base[i];
    if (!isdigit(c))
      return false;

    acc = acc * 10 + (u64)(c - '0');
    if (acc > 0xFFFFFFFFu)
      return false;
  }

  *out = (u32)acc;
  return true;
}

//
//
//

/** @brief Parse a signed decimal i32 with range checks. */
static b32 parse_i32(tok_t v, i32 *out) {
  if (!v.len)
    return false;

  b32 negative = false;
  u64 i = 0;
  if (v.base[0] == '-') {
    negative = true;
    i = 1;

    if (v.len == 1)
      return false;
  }

  u64 limit = negative ? 2147483648ull : 2147483647ull;
  u64 acc = 0;
  for (; i < v.len; i++) {
    u8 c = v.base[i];
    if (c < '0' || c > '9')
      return false;

    acc = acc * 10 + (u64)(c - '0');
    if (acc > limit)
      return false;
  }

  *out = negative ? (i32)(-(i32)acc) : (i32)acc;
  return true;
}

//
//
//

/** @brief Parse a finite f32 token into @p out. */
static b32 parse_f32(tok_t v, f32 *out) {
  cstr buf[64];
  u64 len;
  if (!tok_copy(v, buf, sizeof buf, &len))
    return false;

  cstr *end = null;
  double d = strtod(buf, &end);
  if (end == buf || *end != 0 || !isfinite(d))
    return false;

  *out = (f32)d;
  return true;
}

//
//
//

/** @brief Parse a `0x`-prefixed hex color into @p out. */
static b32 parse_color(tok_t v, cheese_color_t *out) {
  if (v.len < 3 || v.len > 10 || v.base[0] != '0' ||
      (v.base[1] != 'x' && v.base[1] != 'X'))
    return false;

  u64 acc = 0;
  for (u64 i = 2; i < v.len; i++) {
    u8 c = v.base[i];
    u64 d;
    if (c >= '0' && c <= '9')
      d = (u64)(c - '0');
    else if (c >= 'a' && c <= 'f')
      d = (u64)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F')
      d = (u64)(c - 'A' + 10);
    else
      return false;

    acc = (acc << 4) | d;
  }

  *out = (cheese_color_t)acc;
  return true;
}

//
//
//

/** @brief Compare a role token with @p name, folding '-' to '_'. */
static b32 tok_role_eq(tok_t t, const cstr *name) {
  u64 i = 0;
  while (i < t.len && name[i]) {
    u8 a = t.base[i];
    if (a == '-')
      a = '_';
    if (a != (u8)name[i])
      return false;

    i++;
  }

  return i == t.len && name[i] == 0;
}

//
//
//

/** @brief Map a role token to its cheese_role_t value. */
static b32 parse_role(tok_t v, cheese_role_t *out) {
  for (u32 r = CHEESE_ROLE_ROOT; r < CHEESE_ROLE_MAX; r++) {
    const cstr *name = cheese_semantics_role_name((cheese_role_t)r);
    if (name && tok_role_eq(v, name)) {
      *out = (cheese_role_t)r;
      return true;
    }
  }

  return false;
}

//
//
//

/** @brief Copy @p v as a terminated string into @p arena. */
static const cstr *arena_dup_tok(arena_t *arena, tok_t v) {
  cstr *s = arena_alloc(arena, cstr, v.len + 1);
  memcpy(s, v.base, v.len);
  s[v.len] = 0;
  return s;
}

//
//
//

/**
 * @brief Set one palette token from a value.
 *
 * @return True on success, false after recording an error in @p err.
 */
static b32 palette_set(cheese_theme_t *palette, tok_t key, tok_t val,
                       arena_t *arena, string *err, u64 line) {
  for (u64 i = 0; i < sizeof g_palette_colors / sizeof g_palette_colors[0];
       i++) {
    if (!tok_eq(key, g_palette_colors[i].name))
      continue;

    cheese_color_t color;
    if (!parse_color(val, &color)) {
      set_err(arena, err, line, "invalid color for '%s'",
              g_palette_colors[i].name);
      return false;
    }

    *(cheese_color_t *)((u8 *)palette + g_palette_colors[i].offset) = color;
    return true;
  }

  for (u64 i = 0; i < sizeof g_palette_metrics / sizeof g_palette_metrics[0];
       i++) {
    if (!tok_eq(key, g_palette_metrics[i].name))
      continue;

    f32 value;
    if (!parse_f32(val, &value)) {
      set_err(arena, err, line, "invalid number for '%s'",
              g_palette_metrics[i].name);
      return false;
    }

    *(f32 *)((u8 *)palette + g_palette_metrics[i].offset) = value;
    return true;
  }

  set_err(arena, err, line, "unknown palette key '%.*s'", (i32)key.len,
          (const char *)key.base);
  return false;
}

//
//
//

/**
 * @brief Set one property-bag entry from a value.
 *
 * @details Resolves the key against cheese's process-wide property registry,
 * parses the value according to its registered kind, replaces any earlier
 * entry with the same id, and stores the plain entry in the caller's arena.
 * Callback and pointer-valued properties are rejected.
 *
 * @return True on success, false after recording an error in @p err.
 */
static b32 style_prop_set(cheese_style_t *style, tok_t key, tok_t val,
                          arena_t *arena, string *err, u64 line, u64 *prop_used,
                          u64 prop_cap) {
  cstr name[256];
  u64 name_len;
  if (!tok_copy(key, name, sizeof name, &name_len)) {
    set_err(arena, err, line, "property name is too long");
    return false;
  }

  u32 prop = 0;
  cheese_prop_kind_t kind = CHEESE_PROP_COLOR;
  if (!cheese_style_prop_lookup(name, &prop, &kind)) {
    set_err(arena, err, line, "unknown key '%.*s'", (i32)key.len,
            (const char *)key.base);
    return false;
  }

  cheese_prop_t entry = {.id = prop, .kind = (u8)kind};
  switch (kind) {
  case CHEESE_PROP_COLOR:
    if (!parse_color(val, &entry.color)) {
      set_err(arena, err, line, "invalid color for '%s'", name);
      return false;
    }
    break;

  case CHEESE_PROP_F32:
    if (!parse_f32(val, &entry.f32)) {
      set_err(arena, err, line, "invalid number for '%s'", name);
      return false;
    }
    break;

  case CHEESE_PROP_I32:
    if (!parse_i32(val, &entry.i32)) {
      set_err(arena, err, line, "invalid i32 for '%s'", name);
      return false;
    }
    break;

  case CHEESE_PROP_U32:
    if (!parse_u32(val, &entry.u32)) {
      set_err(arena, err, line, "invalid u32 for '%s'", name);
      return false;
    }
    break;

  case CHEESE_PROP_PTR:
    set_err(arena, err, line, "property '%s' has PTR kind, unsupported", name);
    return false;

  case CHEESE_PROP_CALLBACK:
    set_err(arena, err, line, "property '%s' is a callback, unsupported", name);
    return false;

  default:
    set_err(arena, err, line, "property '%s' has unsupported kind", name);
    return false;
  }

  for (u32 i = 0; i < style->prop_count; i++) {
    if (style->props[i].id == prop) {
      style->props[i] = entry;
      return true;
    }
  }

  if (*prop_used >= prop_cap) {
    set_err(arena, err, line, "theme has too many property entries");
    return false;
  }

  style->props[style->prop_count++] = entry;
  (*prop_used)++;
  return true;
}

//
//
//

/**
 * @brief Set one universal style field or property-bag entry from a value.
 *
 * @return True on success, false after recording an error in @p err.
 */
static b32 style_set(cheese_style_t *style, tok_t key, tok_t val,
                     arena_t *arena, string *err, u64 line, u64 *prop_used,
                     u64 prop_cap) {
  for (u64 i = 0; i < sizeof g_style_colors / sizeof g_style_colors[0]; i++) {
    if (!tok_eq(key, g_style_colors[i].name))
      continue;

    cheese_color_t color;
    if (!parse_color(val, &color)) {
      set_err(arena, err, line, "invalid color for '%s'",
              g_style_colors[i].name);
      return false;
    }

    g_style_colors[i].set(style, color);
    return true;
  }

  if (tok_eq(key, "font_size")) {
    u32 value;
    if (!parse_u32(val, &value)) {
      set_err(arena, err, line, "invalid u32 for 'font_size'");
      return false;
    }

    cheese_style_set_font_size(style, value);
    return true;
  }

  if (tok_eq(key, "padding") || tok_eq(key, "margin") ||
      tok_eq(key, "radius")) {
    f32 value;
    if (!parse_f32(val, &value)) {
      set_err(arena, err, line, "invalid number for '%.*s'", (i32)key.len,
              (const char *)key.base);
      return false;
    }

    if (tok_eq(key, "padding"))
      cheese_style_set_padding_uniform(style, value);
    else if (tok_eq(key, "margin"))
      cheese_style_set_margin_uniform(style, value);
    else
      cheese_style_set_corner_radius_uniform(style, value);

    return true;
  }

  return style_prop_set(style, key, val, arena, err, line, prop_used, prop_cap);
}

//
//
//

/**
 * @brief Parse a `[section]` header line into @p out.
 *
 * @return True when @p line is one of the known section headers.
 */
static b32 parse_section(tok_t line, section_t *out) {
  if (line.len < 3 || line.base[0] != '[' || line.base[line.len - 1] != ']')
    return false;

  tok_t name = tok_trim((tok_t){line.base + 1, line.len - 2});
  if (tok_eq(name, "palette"))
    *out = SECTION_PALETTE;
  else if (tok_eq(name, "base"))
    *out = SECTION_BASE;
  else if (tok_eq(name, "rule"))
    *out = SECTION_RULE;
  else
    return false;

  return true;
}

//
//
//

/**
 * @brief Read the next trimmed line from @p c.
 *
 * @return True when a line was read, false at the end of input.
 */
static b32 next_line(cursor_t *c, tok_t *out) {
  if (c->pos >= c->size)
    return false;

  u64 start = c->pos;
  while (c->pos < c->size && c->data[c->pos] != '\n')
    c->pos++;

  u64 end = c->pos;
  if (c->pos < c->size)
    c->pos++;

  c->line++;
  *out = tok_trim((tok_t){c->data + start, end - start});
  return true;
}

//
//
//

/**
 * @brief Classify and validate section headers and size the decode pools.
 *
 * @details Counts non-palette sections as rows and counts candidate
 * `key = value` lines outside `[palette]` to reserve the property-bag pool. A
 * line is counted even when it later fails validation, so the second pass can
 * never overrun the pool.
 *
 * @return True on success, false after recording an error in @p err.
 */
static b32 scan_theme(const u8 *data, u64 size, u32 *out_rows, u64 *out_props,
                      arena_t *arena, string *err) {
  cursor_t c = {.data = data, .size = size};
  tok_t line;
  section_t section = SECTION_NONE;
  u32 rows = 0;
  u64 props = 0;

  while (next_line(&c, &line)) {
    if (!line.len || line.base[0] == '#')
      continue;

    if (line.base[0] == '[') {
      if (!parse_section(line, &section)) {
        set_err(arena, err, c.line, "unknown section '%.*s'", (i32)line.len,
                (const char *)line.base);
        return false;
      }

      if (section == SECTION_PALETTE)
        continue;

      if (++rows > CHEDDAR_MAX_ROWS) {
        set_err(arena, err, c.line, "theme has more than %d rows",
                CHEDDAR_MAX_ROWS);
        return false;
      }

      continue;
    }

    if (section == SECTION_PALETTE)
      continue;
    if (memchr(line.base, '=', (size_t)line.len))
      props++;
  }

  *out_rows = rows;
  *out_props = props;
  return true;
}

//
//
//

/**
 * @brief Decode theme bytes into @p out.
 *
 * @return True on success, false after recording an error in @p err.
 */
static b32 parse_theme(arena_t *arena, const u8 *data, u64 size,
                       cheddar_theme_t *out, string *err) {
  if (size > CHEDDAR_MAX_BYTES) {
    set_err(arena, err, 0, "theme is larger than %d bytes", CHEDDAR_MAX_BYTES);
    return false;
  }

  for (u64 i = 0; i < size; i++)
    if (data[i] == 0 || data[i] > 0x7F) {
      set_err(arena, err, 0, "theme must be plain ASCII");
      return false;
    }

  u32 row_count;
  u64 prop_cap;
  if (!scan_theme(data, size, &row_count, &prop_cap, arena, err))
    return false;

  cheddar_row_t *rows = null;
  if (row_count)
    rows = arena_alloc_zeroed(arena, cheddar_row_t, row_count);

  cheese_prop_t *props = null;
  if (prop_cap)
    props = arena_alloc(arena, cheese_prop_t, prop_cap);

  cheese_theme_t palette = cheese_theme_dark();
  cursor_t c = {.data = data, .size = size};
  tok_t line;
  section_t section = SECTION_NONE;
  cheddar_row_t *row = null;
  u32 row_index = 0;
  u64 prop_used = 0;

  while (next_line(&c, &line)) {
    if (!line.len || line.base[0] == '#')
      continue;

    if (line.base[0] == '[') {
      if (!parse_section(line, &section)) {
        set_err(arena, err, c.line, "unknown section '%.*s'", (i32)line.len,
                (const char *)line.base);
        return false;
      }

      if (section == SECTION_PALETTE)
        row = null;
      else {
        row = &rows[row_index++];
        row->class_name = null;
        row->role = CHEESE_ROLE_NONE;
        row->style = cheese_style_new();
        row->style.props = prop_cap ? props + prop_used : null;
      }

      continue;
    }

    if (section == SECTION_NONE) {
      set_err(arena, err, c.line, "key outside a section");
      return false;
    }

    u64 eq = 0;
    while (eq < line.len && line.base[eq] != '=')
      eq++;

    if (eq == line.len) {
      set_err(arena, err, c.line, "expected key = value");
      return false;
    }

    tok_t key = tok_trim((tok_t){line.base, eq});
    tok_t val = tok_trim((tok_t){line.base + eq + 1, line.len - eq - 1});
    if (!key.len || !val.len) {
      set_err(arena, err, c.line, "expected key = value");
      return false;
    }

    if (section == SECTION_PALETTE) {
      if (!palette_set(&palette, key, val, arena, err, c.line))
        return false;

      continue;
    }

    if (tok_eq(key, "class")) {
      if (section == SECTION_BASE) {
        set_err(arena, err, c.line, "'class' is not allowed in [base]");
        return false;
      }

      row->class_name = arena_dup_tok(arena, val);
      continue;
    }

    if (tok_eq(key, "role")) {
      if (!parse_role(val, &row->role)) {
        set_err(arena, err, c.line, "unknown role '%.*s'", (i32)val.len,
                (const char *)val.base);
        return false;
      }

      continue;
    }

    if (!style_set(&row->style, key, val, arena, err, c.line, &prop_used,
                   prop_cap))
      return false;
  }

  out->palette = palette;
  out->rows = rows;
  out->row_count = row_count;
  return true;
}

//
//
//

b32 cheddar_theme_load_file(cheese_t *cheese, arena_t *arena, const cstr *path,
                            cheddar_theme_t *out, string *err) {
  *out = (cheddar_theme_t){0};
  if (err)
    *err = (string){0};

  FILE *f = fopen(path, "rb");
  if (!f) {
    set_err(arena, err, 0, "cannot open '%s'", path);
    return false;
  }

  b32 ok = false;
  if (fseek(f, 0, SEEK_END) != 0) {
    set_err(arena, err, 0, "cannot seek '%s'", path);
    goto done;
  }

  long end = ftell(f);
  if (end < 0) {
    set_err(arena, err, 0, "cannot size '%s'", path);
    goto done;
  }

  u64 size = (u64)end;
  if (size > CHEDDAR_MAX_BYTES) {
    set_err(arena, err, 0, "theme is larger than %d bytes", CHEDDAR_MAX_BYTES);
    goto done;
  }

  u64 alloc_size = size ? size : 1;
  u8 *data = arena_alloc(arena, u8, alloc_size);
  rewind(f);
  if (size && fread(data, 1, size, f) != size) {
    set_err(arena, err, 0, "cannot read '%s'", path);
    goto done;
  }

  ok = cheddar_theme_parse(cheese, arena, data, size, out, err);

done:
  fclose(f);
  return ok;
}

b32 cheddar_theme_parse(cheese_t *cheese, arena_t *arena, const u8 *data,
                        u64 size, cheddar_theme_t *out, string *err) {
  (void)cheese;

  *out = (cheddar_theme_t){0};
  if (err)
    *err = (string){0};

  return parse_theme(arena, data, size, out, err);
}

void cheddar_theme_apply(cheese_t *cheese, const cheddar_theme_t *theme) {
  cheese_theme_apply(cheese, &theme->palette);
}

void cheddar_theme_apply_frame(cheese_t *cheese, const cheddar_theme_t *theme) {
  if (!theme->row_count)
    return;

  cheese_theme_rule_t *rules =
      arena_alloc(cheese->frame_arena, cheese_theme_rule_t, theme->row_count);
  for (u32 i = 0; i < theme->row_count; i++) {
    rules[i].class_name = theme->rows[i].class_name;
    rules[i].role = theme->rows[i].role;
    rules[i].style = theme->rows[i].style;
  }

  cheese_theme_apply_rules(cheese, rules, theme->row_count);
}
