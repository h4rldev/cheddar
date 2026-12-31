/***********************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

#include <htils/arena.h>
#include <htils/atomic_types.h>
#include <htils/basictypes.h>
#include <htils/string.h>
#include <htils/thread.h>

#include <bread/event.h>
#include <bread/input.h>
#include <bread/types.h>
#include <bread/window.h>

#include <butter/render.h>
#include <butter/texture.h>
#include <butter/types.h>

#include <cheese.h>

#include <renderers/butter.h>

#include <cheddar.h>

#include "animations.h"
#include "apps/clicker.h"

/***********************************/

#define use_validation false
#define DEBUG_ARENAS_MAX 8

typedef struct {
  bread_window_t *window;
  butter_t *butter;
  arena_t *arena;
  arena_t *frame_arena;

  cheese_renderer_t renderer;
  cheese_t cheese;
  cheese_app_t app;
  cheese_font_t *font;

  f32 mouse_x, mouse_y;
  u32 mouse_buttons;
  f32 scroll_h, scroll_v;
  u32 key_mods;
  f32 delta_time;
  atomic_i32 cursor_request;
  i32 cursor_applied;

  f32 window_w, window_h;

  f32 pending_w, pending_h;
  b32 resize_dirty;
  b32 resize_frame;

  htils_mutex_t ime_lock;
  char preedit[256];
  u32 preedit_len;
  u32 preedit_cursor_begin;
  u32 preedit_cursor_end;

  char commit[1024];
  u32 commit_len;

  u32 delete_before, delete_after;
  u32 render_delete_before, render_delete_after;

  char render_preedit[256];
  u32 render_preedit_len;
  u32 render_preedit_cursor_begin;
  u32 render_preedit_cursor_end;

  char render_commit[1024];
  u32 render_commit_len;

  b32 ime_active;
  cheese_rect_t ime_rect;
  b32 ime_dirty;
  b32 ime_enabled;
  b32 ime_applied_active;
  cheese_rect_t ime_applied_rect;

  cstr surrounding[4001];
  u32 surrounding_cursor, surrounding_anchor;
  u64 surrounding_hash;
  b32 surrounding_dirty;

  f64 last_cpu_s;
  f64 last_wall_s;
  f64 last_metrics_s;
  f64 last_frame_request_s;
  cheese_debug_metrics_t metrics;
  cheese_debug_arena_t debug_arenas[DEBUG_ARENAS_MAX];
  u32 debug_arena_count;
  cheese_debug_page_t debug_page;

  cheese_key_event_t key_events[CHEESE_MAX_KEY_EVENTS];
  u32 key_event_count;

  example_clicker_t *clicker;
  cheddar_reload_t *reload;
  cheese_anim_palette_t palette_anim;
  cheese_state_t *focus_gate;
} app_state_t;

//
//
//

static void print_rss(const char *tag) {
  FILE *f = fopen("/proc/self/smaps_rollup", "r");
  if (!f) {
    cheese_log_warning("Could not open smaps_rollup");
    return;
  }
  char line[128];
  unsigned long rss = 0, pss = 0;
  while (fgets(line, sizeof line, f)) {
    if (sscanf(line, "Rss: %lu kB", &rss) == 1)
      continue;
    if (sscanf(line, "Pss: %lu kB", &pss) == 1)
      continue;
  }
  fclose(f);
  cheese_log_info("\n\n%s: Rss=%.2f MiB Pss=%.2f MiB\n\n", tag, rss / 1024.0,
                  pss / 1024.0);
}

//
//
//

static __attribute__((unused)) void dump_tree(cheese_t *cheese) {
  for (u64 i = 0; i < cheese_semantics_count(cheese); i++) {
    cheese_semantics_node_t *n = cheese_semantics_at(cheese, i);
    cheese_log_info("%*s%s %s  [%d,%d %ux%u] state=0x%x",
                    (int)(n->parent >= 0 ? 2 : 0), "",
                    cheese_semantics_role_name(n->role),
                    n->name ? n->name : (n->key ? n->key : ""), n->bounds.x,
                    n->bounds.y, n->bounds.w, n->bounds.h, n->state);
  }
}

//
//
//

static u32 cheese_mods(bread_window_t *window) {
  u32 mods = bread_input_get_mods(window);
  u32 out = 0;
  if (mods & BREAD_MOD_SHIFT)
    out |= CHEESE_MOD_SHIFT;
  if (mods & BREAD_MOD_CTRL)
    out |= CHEESE_MOD_CTRL;
  if (mods & BREAD_MOD_META)
    out |= CHEESE_MOD_ALT;
  if (mods & BREAD_MOD_SUPER)
    out |= CHEESE_MOD_SUPER;
  return out;
}

//
//
//

static cheese_key_t cheese_key_from_bread(bread_key_t key) {
  if (key >= BREAD_KEY_A && key <= BREAD_KEY_Z)
    return (cheese_key_t)(CHEESE_KEY_A + (key - BREAD_KEY_A));
  if (key >= BREAD_KEY_0 && key <= BREAD_KEY_9)
    return (cheese_key_t)(CHEESE_KEY_0 + (key - BREAD_KEY_0));

  switch (key) {
  case BREAD_KEY_TAB:
    return CHEESE_KEY_TAB;
  case BREAD_KEY_ENTER:
  case BREAD_KEY_KP_ENTER:
    return CHEESE_KEY_ENTER;
  case BREAD_KEY_SPACE:
    return CHEESE_KEY_SPACE;
  case BREAD_KEY_ESCAPE:
    return CHEESE_KEY_ESCAPE;
  case BREAD_KEY_BACKSPACE:
    return CHEESE_KEY_BACKSPACE;
  case BREAD_KEY_DELETE:
    return CHEESE_KEY_DELETE;
  case BREAD_KEY_LEFT:
    return CHEESE_KEY_LEFT;
  case BREAD_KEY_RIGHT:
    return CHEESE_KEY_RIGHT;
  case BREAD_KEY_UP:
    return CHEESE_KEY_UP;
  case BREAD_KEY_DOWN:
    return CHEESE_KEY_DOWN;
  case BREAD_KEY_HOME:
    return CHEESE_KEY_HOME;
  case BREAD_KEY_END:
    return CHEESE_KEY_END;
  case BREAD_KEY_PAGE_UP:
    return CHEESE_KEY_PAGE_UP;
  case BREAD_KEY_PAGE_DOWN:
    return CHEESE_KEY_PAGE_DOWN;
  default:
    return CHEESE_KEY_UNKNOWN;
  }
}

//
//
//

static void push_key_event(app_state_t *state, cheese_key_t key, u32 codepoint,
                           u32 mods, b32 repeat) {
  if (state->key_event_count >= CHEESE_MAX_KEY_EVENTS)
    return;
  state->key_events[state->key_event_count++] =
      (cheese_key_event_t){key, codepoint, mods, repeat};
}

//
//
//

static u32 map_preedit(const cstr *src, u32 len, u32 cursor_begin,
                       u32 cursor_end, char *out, u32 cap, u32 *out_begin,
                       u32 *out_end) {
  u32 oi = 0;
  u32 ob = 0;
  u32 oe = 0;
  b32 ob_set = false;
  b32 oe_set = false;

  for (u32 i = 0; i < len;) {
    u8 c = (u8)src[i];
    u32 n = 1;
    u32 cp = c;

    if ((c & 0xE0) == 0xC0 && i + 1 < len) {
      n = 2;
      cp = ((u32)(c & 0x1F) << 6) | ((u8)src[i + 1] & 0x3F);
    } else if ((c & 0xF0) == 0xE0 && i + 2 < len) {
      n = 3;
      cp = ((u32)(c & 0x0F) << 12) | ((u32)((u8)src[i + 1] & 0x3F) << 6) |
           ((u8)src[i + 2] & 0x3F);
    } else if ((c & 0xF8) == 0xF0 && i + 3 < len) {
      n = 4;
      cp = ((u32)(c & 0x07) << 18) | ((u32)((u8)src[i + 1] & 0x3F) << 12) |
           ((u32)((u8)src[i + 2] & 0x3F) << 6) | ((u8)src[i + 3] & 0x3F);
    }

    if (!ob_set && i >= cursor_begin) {
      ob = oi;
      ob_set = true;
    }
    if (!oe_set && i >= cursor_end) {
      oe = oi;
      oe_set = true;
    }

    if (cp >= 0xFF01 && cp <= 0xFF5E)
      cp -= 0xFEE0;

    char enc[4];
    u32 en = cheese_utf8_encode(cp, enc);
    if (oi + en > cap)
      break;

    memcpy(out + oi, enc, en);
    oi += en;
    i += n;
  }

  if (!ob_set)
    ob = oi;
  if (!oe_set)
    oe = oi;

  *out_begin = ob;
  *out_end = oe;
  return oi;
}

//
//
//

static void event_callback(bread_event_t *event, void *userdata) {
  app_state_t *state = (app_state_t *)userdata;
  switch (event->type) {
  case BREAD_EVENT_KEY_PRESS: {
    bread_key_t bk = event->data.key.key;
    state->key_mods = cheese_mods(state->window);

    b32 repeat = event->data.key.repeat;

    cheese_key_t ck = cheese_key_from_bread(bk);
    u32 cp = bread_event_key_to_unicode(state->window, event);

    htils_mutex_lock(&state->ime_lock);
    b32 preedit_active = state->preedit_len > 0;
    htils_mutex_unlock(&state->ime_lock);

    if (preedit_active)
      break;

    if (bk == BREAD_KEY_F2 && !repeat) {
      state->debug_page = state->debug_page == CHEESE_DEBUG_PAGE_OVERVIEW
                              ? CHEESE_DEBUG_PAGE_ARENAS
                              : CHEESE_DEBUG_PAGE_OVERVIEW;
      break;
    }

    if (ck == CHEESE_KEY_SPACE)
      push_key_event(state, ck, ' ', state->key_mods, repeat);
    else if (ck != CHEESE_KEY_UNKNOWN)
      push_key_event(state, ck, 0, state->key_mods, repeat);

    if (cp && cp != ' ' && cp >= 32 && cp != 127)
      push_key_event(state, CHEESE_KEY_UNKNOWN, cp, state->key_mods, repeat);
  } break;

  case BREAD_EVENT_KEY_RELEASE:
    state->key_mods = cheese_mods(state->window);
    break;

  case BREAD_EVENT_MOUSE_MOVE:
    state->mouse_x = event->data.mouse_move.x;
    state->mouse_y = event->data.mouse_move.y;
    break;

  case BREAD_EVENT_MOUSE_PRESS: {
    b32 composing = false;
    if (state->ime_enabled) {
      htils_mutex_lock(&state->ime_lock);
      composing = state->preedit_len > 0;
      htils_mutex_unlock(&state->ime_lock);
    }
    if (composing) {
      bread_window_text_input_disable(state->window);
      htils_mutex_lock(&state->ime_lock);
      state->preedit_len = 0;
      state->preedit_cursor_begin = 0;
      state->preedit_cursor_end = 0;
      state->preedit[0] = '\0';
      htils_mutex_unlock(&state->ime_lock);
      state->ime_enabled = false;
      state->ime_applied_active = false;
    }

    u32 mask = 0;
    switch (event->data.mouse_button.button) {
    case BREAD_MOUSE_BUTTON_LEFT:
      mask = CHEESE_MOUSE_LEFT;
      break;
    case BREAD_MOUSE_BUTTON_RIGHT:
      mask = CHEESE_MOUSE_RIGHT;
      break;
    case BREAD_MOUSE_BUTTON_MIDDLE:
      mask = CHEESE_MOUSE_MIDDLE;
      break;
    default:
      break;
    }
    state->mouse_buttons |= mask;
  } break;

  case BREAD_EVENT_MOUSE_RELEASE: {
    u32 mask = 0;
    switch (event->data.mouse_button.button) {
    case BREAD_MOUSE_BUTTON_LEFT:
      mask = CHEESE_MOUSE_LEFT;
      break;
    case BREAD_MOUSE_BUTTON_RIGHT:
      mask = CHEESE_MOUSE_RIGHT;
      break;
    case BREAD_MOUSE_BUTTON_MIDDLE:
      mask = CHEESE_MOUSE_MIDDLE;
      break;
    default:
      break;
    }
    state->mouse_buttons &= ~mask;
  } break;

  case BREAD_EVENT_MOUSE_SCROLL:
    state->scroll_h += event->data.mouse_scroll.dx;
    state->scroll_v += event->data.mouse_scroll.dy;
    break;

  case BREAD_EVENT_WINDOW_RESIZE:
    state->pending_w = event->data.resize.width;
    state->pending_h = event->data.resize.height;
    state->resize_dirty = true;
    break;

  case BREAD_EVENT_TEXT_PREEDIT: {
    const cstr *text = event->data.text_preedit.text;

    u32 len = text ? (u32)strlen(text) : 0;
    u32 begin = event->data.text_preedit.cursor_begin < len
                    ? event->data.text_preedit.cursor_begin
                    : len;
    u32 end = event->data.text_preedit.cursor_end < len
                  ? event->data.text_preedit.cursor_end
                  : len;
    if (begin > end)
      begin = end;

    htils_mutex_lock(&state->ime_lock);
    u32 mapped_begin = 0;
    u32 mapped_end = 0;
    u32 mapped_len =
        map_preedit(text ? text : "", len, begin, end, state->preedit,
                    sizeof state->preedit - 1, &mapped_begin, &mapped_end);

    state->preedit[mapped_len] = '\0';
    state->preedit_len = mapped_len;
    state->preedit_cursor_begin = mapped_begin;
    state->preedit_cursor_end = mapped_end;

    htils_mutex_unlock(&state->ime_lock);
    cheese_request_frame(&state->cheese);
  } break;

  case BREAD_EVENT_TEXT_COMMIT: {
    const cstr *text = event->data.text_commit.text;

    u32 len = text ? (u32)strlen(text) : 0;
    if (len >= sizeof state->commit)
      len = sizeof state->commit - 1;

    htils_mutex_lock(&state->ime_lock);
    if (len)
      memcpy(state->commit, text, len);

    state->commit[len] = '\0';
    state->commit_len = len;
    state->preedit_len = 0;
    state->preedit_cursor_begin = 0;
    state->preedit_cursor_end = 0;
    state->preedit[0] = '\0';

    htils_mutex_unlock(&state->ime_lock);
    cheese_request_frame(&state->cheese);
  } break;

  case BREAD_EVENT_TEXT_DELETE:
    htils_mutex_lock(&state->ime_lock);
    state->delete_before = event->data.text_delete.before_length;
    state->delete_after = event->data.text_delete.after_length;
    htils_mutex_unlock(&state->ime_lock);

    cheese_request_frame(&state->cheese);
    break;

  default:
    break;
  }
}

//
//
//

static cheese_input_t build_input(app_state_t *state, b32 render) {
  cheese_input_t input = {
      .mouse_x = state->mouse_x,
      .mouse_y = state->mouse_y,
      .mouse_buttons = state->mouse_buttons,
      .scroll_x = state->scroll_h,
      .scroll_y = state->scroll_v,
      .key_mods = state->key_mods,
  };

  for (u32 i = 0; i < state->key_event_count; i++)
    input.key_events[i] = state->key_events[i];
  input.key_event_count = state->key_event_count;

  if (render) {
    htils_mutex_lock(&state->ime_lock);

    u32 plen = state->preedit_len;
    if (plen >= sizeof state->render_preedit)
      plen = sizeof state->render_preedit - 1;
    if (plen)
      memcpy(state->render_preedit, state->preedit, plen);

    state->render_preedit[plen] = '\0';
    state->render_preedit_len = plen;
    state->render_preedit_cursor_begin =
        state->preedit_cursor_begin < plen ? state->preedit_cursor_begin : plen;
    state->render_preedit_cursor_end =
        state->preedit_cursor_end < plen ? state->preedit_cursor_end : plen;

    u32 clen = state->commit_len;
    if (clen >= sizeof state->render_commit)
      clen = sizeof state->render_commit - 1;
    if (clen)
      memcpy(state->render_commit, state->commit, clen);

    state->render_commit[clen] = '\0';
    state->render_commit_len = clen;
    state->commit_len = 0;
    state->render_delete_before = state->delete_before;
    state->render_delete_after = state->delete_after;
    state->delete_before = 0;
    state->delete_after = 0;

    htils_mutex_unlock(&state->ime_lock);

    input.preedit = state->render_preedit;
    input.preedit_len = state->render_preedit_len;
    input.preedit_cursor_begin = state->render_preedit_cursor_begin;
    input.preedit_cursor_end = state->render_preedit_cursor_end;

    input.commit = state->render_commit;
    input.commit_len = state->render_commit_len;
    input.delete_before = state->render_delete_before;
    input.delete_after = state->render_delete_after;
  }

  return input;
}

//
//
//

static const cstr *clipboard_get_cb(void *userdata) {
  app_state_t *state = (app_state_t *)userdata;
  return bread_clipboard_get(state->window);
}

//
//
//

static void clipboard_set_cb(void *userdata, const cstr *text) {
  app_state_t *state = (app_state_t *)userdata;
  bread_clipboard_set(state->window, text);
}

//
//
//

static void cursor_callback(void *userdata, cheese_cursor_t cursor) {
  app_state_t *state = (app_state_t *)userdata;
  atomic_store(&state->cursor_request, (i32)cursor);
}

//
// App harness callbacks
//

static cheese_app_result_t app_start(cheese_t *cheese, void *userdata) {
  app_state_t *state = (app_state_t *)userdata;
  state->clicker = arena_alloc_zeroed(state->arena, example_clicker_t, 1);
  if (!state->clicker)
    return CHEESE_FAILURE;
  clicker_init(state->clicker, state->arena, cheese->store, state->font);
  state->focus_gate = cheese_state_b32(cheese->store, "focus_gate", false);
  return CHEESE_CONTINUE;
}

//
//
//

static cheese_app_result_t app_update(cheese_t *cheese, f32 dt,
                                      void *userdata) {
  app_state_t *state = (app_state_t *)userdata;
  clicker_tick(state->clicker, dt);
  cheese_request_frame(cheese);
  return CHEESE_CONTINUE;
}

//
//
//

static void add_debug_arena(app_state_t *state, const cstr *name, u64 used,
                            u64 peak) {
  if (state->debug_arena_count >= DEBUG_ARENAS_MAX)
    return;

  const f32 mib = 1024.0f * 1024.0f;
  state->debug_arenas[state->debug_arena_count++] = (cheese_debug_arena_t){
      .name = name,
      .used_mib = (f32)used / mib,
      .peak_mib = (f32)peak / mib,
  };
}

//
//
//

static void gather_metrics(app_state_t *state, cheese_debug_metrics_t *m) {
  memset(m, 0, sizeof(*m));

  FILE *f = fopen("/proc/self/smaps_rollup", "r");
  if (f) {
    char line[128];
    unsigned long rss = 0, pss = 0;
    while (fgets(line, sizeof(line), f)) {
      if (sscanf(line, "Rss: %lu kB", &rss) == 1)
        continue;
      if (sscanf(line, "Pss: %lu kB", &pss) == 1)
        continue;
    }
    fclose(f);
    m->rss_mib = (f32)rss / 1024.0f;
    m->pss_mib = (f32)pss / 1024.0f;
  }

  struct rusage ru;
  if (getrusage(RUSAGE_SELF, &ru) == 0) {
    f64 cpu = (f64)ru.ru_utime.tv_sec + (f64)ru.ru_utime.tv_usec / 1e6 +
              (f64)ru.ru_stime.tv_sec + (f64)ru.ru_stime.tv_usec / 1e6;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    f64 wall = (f64)now.tv_sec + (f64)now.tv_nsec / 1e9;
    if (state->last_wall_s > 0.0 && wall > state->last_wall_s)
      m->cpu_pct = (f32)((cpu - state->last_cpu_s) /
                         (wall - state->last_wall_s) * 100.0);
    state->last_cpu_s = cpu;
    state->last_wall_s = wall;
  }

  butter_stats_t stats = {0};
  if (butter_get_stats(state->butter, &stats)) {
    m->frame_ms = stats.cpu_frame_ms;
    m->fps = stats.frame_rate;
    m->gpu_ms = stats.gpu_frame_ms;
    m->gpu_pct = stats.gpu_usage_pct;
    m->draws = stats.draws;
    m->vram_used_mib = (f32)stats.vram_used / (1024.0f * 1024.0f);
    m->vram_total_mib = (f32)stats.vram_total / (1024.0f * 1024.0f);
    m->vram_budget_mib = (f32)stats.vram_budget / (1024.0f * 1024.0f);
    m->memory_budget_valid = stats.memory_budget_valid;
  }

  state->debug_arena_count = 0;
  arena_stats_t frame_stats = arena_get_stats(state->frame_arena);
  add_debug_arena(state, "frame", frame_stats.used, frame_stats.peak);
  arena_stats_t persistent_stats = arena_get_stats(state->arena);
  add_debug_arena(state, "persistent", persistent_stats.used,
                  persistent_stats.peak);
  if (state->font) {
    arena_stats_t stats = {0};
    cheese_font_arena_stats(state->font, &stats, null, null);
    add_debug_arena(state, "font", stats.used, stats.peak);
    cheese_font_arena_stats(state->font, null, &stats, null);
    add_debug_arena(state, "font scratch", stats.used, stats.peak);
    cheese_font_arena_stats(state->font, null, null, &stats);
    add_debug_arena(state, "font shape", stats.used, stats.peak);
  }

  butter_memory_stats_t memory = {0};
  if (butter_get_memory_stats(state->butter, &memory)) {
    if (memory.swapchain.valid)
      add_debug_arena(state, "butter swapchain", memory.swapchain.used,
                      memory.swapchain.peak);
    if (memory.attachment.valid)
      add_debug_arena(state, "butter attachment", memory.attachment.used,
                      memory.attachment.peak);
  }
  m->arenas = state->debug_arenas;
  m->arena_count = state->debug_arena_count;
}

//
//
//

static void app_render(cheese_t *cheese, void *userdata) {
  app_state_t *state = (app_state_t *)userdata;
  clicker_draw(cheese, state->clicker);
}

//
//
//

static void app_stop(cheese_t *cheese, void *userdata) {
  (void)cheese;
  (void)userdata;
}

//
//
//

static void render_callback(vk_command_buffer_t cmd,
                            const butter_frame_t *frame, void *userdata) {
  (void)cmd;
  app_state_t *state = (app_state_t *)userdata;

  cheese_input_t input = build_input(state, true);
  input.window_w = (f32)frame->extent.width;
  input.window_h = (f32)frame->extent.height;
  state->window_w = (f32)frame->extent.width;
  state->window_h = (f32)frame->extent.height;
  input.content_scale = bread_window_get_scale(state->window);

  static f32 logged_scale = -1.0f;
  if (input.content_scale != logged_scale) {
    logged_scale = input.content_scale;
    cheese_log_info("content_scale %.2f extent %ux%u", input.content_scale,
                    frame->extent.width, frame->extent.height);
  }

  state->key_event_count = 0;
  state->scroll_h = 0.0f;
  state->scroll_v = 0.0f;

  string reload_err = {0};
  b32 reloaded = cheddar_reload_poll(state->reload, &reload_err);
  if (reloaded) {
    cheese_log_info("cheddar: theme reloaded");
    cheese_theme_t from = state->palette_anim.current;
    const cheddar_theme_t *theme = cheddar_reload_theme(state->reload);
    cheese_anim_palette_init(&state->palette_anim, &from, &theme->palette,
                             0.45f, CHEESE_EASE_IN_OUT_CUBIC);
    cheese_anim_palette_set(&state->palette_anim, true);
  } else if (reload_err.len)
    cheese_log_warning("cheddar: reload failed: %.*s",
                       (int)reload_err.len, (const cstr *)reload_err.base);

  cheese_anim_f32_tick(&state->cheese, &state->palette_anim.progress,
                       state->delta_time);
  cheese_anim_palette_lerp(&state->palette_anim.current,
                           &state->palette_anim.dark,
                           &state->palette_anim.light,
                           state->palette_anim.progress.current);
  cheese_theme_apply(&state->cheese, &state->palette_anim.current);

  cheese_begin(&state->cheese, state->frame_arena, state->font,
               &state->renderer, input, state->delta_time);

  cheddar_theme_apply_frame(&state->cheese,
                            cheddar_reload_theme(state->reload));

  cheese_app_render(&state->cheese, &state->app);

  // dump_tree(&state->cheese);
  cheese_end(&state->cheese);

  htils_mutex_lock(&state->ime_lock);

  state->ime_active = cheese_ime_active(&state->cheese);
  state->ime_rect = cheese_ime_rect(&state->cheese);
  state->ime_dirty = true;
  state->surrounding[0] = '\0';
  u32 edit_len = 0;
  u32 edit_cursor = 0;
  u32 edit_anchor = 0;
  const cstr *edit_text = cheese_edit_active(&state->cheese)
                              ? cheese_edit_text(&state->cheese, &edit_len,
                                                 &edit_cursor, &edit_anchor)
                              : null;
  if (edit_text) {
    u32 n = edit_len;
    if (n > 4000)
      n = 4000;

    if (n > 0)
      memcpy(state->surrounding, edit_text, n);

    state->surrounding[n] = '\0';
    state->surrounding_cursor = edit_cursor < n ? edit_cursor : n;
    state->surrounding_anchor = edit_anchor < n ? edit_anchor : n;

    u64 hash = 1469598103934665603ull;
    for (u32 i = 0; i < n; i++)
      hash = (hash ^ (u8)state->surrounding[i]) * 1099511628211ull;

    hash = (hash ^ state->surrounding_cursor) * 1099511628211ull;
    hash = (hash ^ state->surrounding_anchor) * 1099511628211ull;
    if (hash != state->surrounding_hash) {
      state->surrounding_hash = hash;
      state->surrounding_dirty = true;
    }
  } else
    state->surrounding_hash = 0;

  htils_mutex_unlock(&state->ime_lock);
}

//
//
//

int main(void) {
  arena_t *perm_arena = arena_new(GiB(1), MiB(1));
  arena_t *frame_arena = arena_new(GiB(1), MiB(1));
  print_rss("perm + frame arena");

  bread_window_t window = {
      .width = 800,
      .height = 600,
      .arena = perm_arena,
  };

  bread_window_set_class(&window, "cheese");
  bread_set_process_name("cheese");
  bread_window_init(&window);
  print_rss("bread window init");

  bread_backend_type_t bread_backend = bread_get_backend_type();
  butter_backend_t butter_backend = (bread_backend == BREAD_BACKEND_X11)
                                        ? BUTTER_BACKEND_XCB
                                        : BUTTER_BACKEND_WAYLAND;
  bread_surface_t surface = bread_window_get_surface(&window);
  butter_surface_info_t surface_info = {
      .backend = butter_backend,
      .handle = surface.handle,
      .display = surface.display,
  };

  butter_init_config_t config = butter_init_config_default();
  config.app_name = "Cheese Test :3";
  config.use_validation_layers = use_validation;
  config.width = window.width;
  config.height = window.height;
  config.aa_mode = BUTTER_AA_NONE;
  config.aa_samples = 2;
  config.max_render_width = 3840;
  config.max_render_height = 2160;
  config.dynamic_vbo_size = MiB(4);

  butter_t *butter = butter_init(perm_arena, &surface_info, &config);
  print_rss("butter");
  if (!butter) {
    cheese_log_error("Failed to initialize butter");
    bread_window_destroy(&window);
    return 1;
  }

  butter_set_clear_color(butter, 0, 0, 0, 1);
  butter_set_frame_clear(butter, true);
  butter_set_vsync(butter, true);
  butter_init_texture_upload(butter, 16);

  bread_cursor_init(&window);

  cheese_renderer_t renderer =
      cheese_create_butter_renderer(butter, perm_arena);
  if (!renderer.draw_rect || !renderer.draw_texture || !renderer.draw_line ||
      !renderer.draw_arc || !renderer.draw_text || !renderer.push_clip ||
      !renderer.pop_clip || !renderer.create_texture ||
      !renderer.delete_texture) {
    butter_end(butter);
    bread_window_destroy(&window);
    cheese_log_error("Failed to create renderer, or its incomplete");
    return 1;
  }

  if (!cheese_font_system_init()) {
    cheese_log_error("Failed to initialize font system");
    butter_end(butter);
    bread_window_destroy(&window);
    return 1;
  }

  const cstr *font_path =
      "/run/current-system/sw/share/X11/fonts/MapleMono-CN-Regular.ttf";
  if (access(font_path, R_OK) != 0) {
    cheese_log_error("Failed to access font path '%s'", font_path);
    butter_end(butter);
    bread_window_destroy(&window);
    cheese_font_system_destroy();
    return 1;
  }

  arena_t *font_arena = arena_new(GiB(1), MiB(1));
  const string *font_path_str = string_from_cstr(font_arena, font_path);
  cheese_log_debug("Loading font with path '%s'", font_path);
  cheese_font_t *font =
      cheese_load_font(&renderer, font_arena, font_path_str, 20);
  print_rss("font");

  if (!font) {
    cheese_log_error("Failed to load font with the path '%s'", font_path);
  }

  cheese_t cheese = cheese_default(perm_arena);

  app_state_t state = {0};
  state.last_frame_request_s = 0.0;
  state.cheese = cheese;
  state.window = &window;
  state.butter = butter;
  state.renderer = renderer;
  state.arena = perm_arena;
  state.frame_arena = frame_arena;
  state.font = font;
  htils_mutex_init(&state.ime_lock);
  state.app = (cheese_app_t){
      .userdata = &state,
      .start = app_start,
      .update = app_update,
      .render = app_render,
      .stop = app_stop,
  };

  const cstr *theme_path = getenv("CHEDDAR_THEME");
  if (!theme_path || !*theme_path)
    theme_path = "/tmp/cheddar-reload.theme";
  string reload_err = {0};
  state.reload =
      cheddar_reload_new(&state.cheese, perm_arena, theme_path, 0,
                         &reload_err);
  if (!state.reload) {
    cheese_log_error("cheddar: failed to load theme '%s': %.*s", theme_path,
                     (int)reload_err.len, (const cstr *)reload_err.base);
    htils_mutex_destroy(&state.ime_lock);
    cheese_font_destroy(font);
    cheese_font_system_destroy();
    cheese_destroy_butter_renderer(&renderer);
    butter_end(butter);
    bread_window_destroy(&window);
    cheese_destroy(&state.cheese);
    arena_free(font_arena);
    arena_free(frame_arena);
    arena_free(perm_arena);
    return 1;
  }

  const cheese_theme_t *initial_palette =
      &cheddar_reload_theme(state.reload)->palette;
  cheese_anim_palette_init(&state.palette_anim, initial_palette,
                           initial_palette, 0.45f,
                           CHEESE_EASE_IN_OUT_CUBIC);

  cheese_set_clipboard(&state.cheese, clipboard_get_cb, clipboard_set_cb,
                       &state);
  cheese_set_cursor_callback(&state.cheese, cursor_callback, &state);
  butter_set_draw_callback(butter, render_callback, &state);
  bread_window_set_event_callback(&window, event_callback, &state);
  bread_window_set_min_size(&window, 400, 300);
  state.cursor_applied = BREAD_CURSOR_DEFAULT;
  atomic_store(&state.cursor_request, BREAD_CURSOR_DEFAULT);

  cheese_app_start(&state.cheese, &state.app);

  butter_start_render_thread(butter, frame_arena);

  b32 frame_in_flight = false;
  b32 focused_last = true;
  struct timespec boot_clock;
  clock_gettime(CLOCK_MONOTONIC, &boot_clock);
  f64 last_s = (f64)boot_clock.tv_sec + (f64)boot_clock.tv_nsec / 1000000000.0;

  while (!bread_window_should_close(&window)) {
    bread_window_poll(&window);

    htils_mutex_lock(&state.ime_lock);
    b32 ime_active = state.ime_active;
    cheese_rect_t ime_rect = state.ime_rect;
    b32 ime_dirty = state.ime_dirty;
    state.ime_dirty = false;
    htils_mutex_unlock(&state.ime_lock);
    state.ime_enabled = ime_active;

    if (ime_dirty && (ime_active != state.ime_applied_active ||
                      ime_rect.x != state.ime_applied_rect.x ||
                      ime_rect.y != state.ime_applied_rect.y ||
                      ime_rect.w != state.ime_applied_rect.w ||
                      ime_rect.h != state.ime_applied_rect.h)) {
      if (ime_active) {
        bread_window_text_input_enable(&window, ime_rect.x, ime_rect.y,
                                       ime_rect.w, ime_rect.h);
        if (!state.ime_applied_active) {
          htils_mutex_lock(&state.ime_lock);
          state.surrounding_dirty = true;
          htils_mutex_unlock(&state.ime_lock);
        }
      } else
        bread_window_text_input_disable(&window);

      state.ime_applied_active = ime_active;
      state.ime_applied_rect = ime_rect;
    }

    if (ime_active) {
      htils_mutex_lock(&state.ime_lock);
      b32 send = state.surrounding_dirty;
      state.surrounding_dirty = false;

      if (send)
        bread_window_text_input_set_surrounding(&window, state.surrounding,
                                                state.surrounding_cursor,
                                                state.surrounding_anchor);

      htils_mutex_unlock(&state.ime_lock);
    }

    if (state.resize_dirty) {
      f32 scale = bread_window_get_scale(state.window);
      butter_set_pending_resize(state.butter, state.pending_w * scale,
                                state.pending_h * scale);
      state.resize_dirty = false;
      state.resize_frame = true;
      cheese_request_frame(&state.cheese);
    }

    i32 want_cursor = atomic_load(&state.cursor_request);
    if (want_cursor != state.cursor_applied) {
      state.cursor_applied = want_cursor;
      bread_set_cursor(&window, (bread_cursor_type_t)want_cursor);
    }

    struct timespec clock_now;
    clock_gettime(CLOCK_MONOTONIC, &clock_now);
    f64 now_s = (f64)clock_now.tv_sec + (f64)clock_now.tv_nsec / 1000000000.0;
    state.delta_time = (f32)(now_s - last_s);
    last_s = now_s;

    cheese_app_update(&state.cheese, &state.app, state.delta_time);
    if (frame_in_flight && butter_frame_completed(butter)) {
      frame_in_flight = false;
      arena_clear(frame_arena);
    }

    cheese_input_t input = build_input(&state, false);
    input.window_w = (f32)state.window->width;
    input.window_h = (f32)state.window->height;
    input.content_scale = bread_window_get_scale(state.window);
    cheese_input(&state.cheese, input);

    b32 focus_gate = cheese_state_get_b32(state.focus_gate);
    b32 focused = !focus_gate || bread_window_has_focus(&window);
    if (focused && !focused_last)
      cheese_request_frame(&state.cheese);
    focused_last = focused;

    // A resize draws even unfocused; the focus gate only stops idle redraws.
    if (!frame_in_flight && (focused || state.resize_frame) &&
        cheese_needs_frame(&state.cheese)) {
      cheese_clear_frame_needed(&state.cheese);
      state.resize_frame = false;
      butter_request_frame(butter);
      frame_in_flight = true;
    }

    if (frame_in_flight)
      butter_wait_for_frame(butter);
    else
      bread_window_wait_events(&window, focused ? 16 : 250);
  }

  cheese_app_stop(&state.cheese, &state.app);
  print_rss("cheese end");

  bread_cursor_cleanup(&window);
  butter_stop_render_thread(butter);
  butter_stop_texture_uploads(butter);

  vkDeviceWaitIdle(butter->device);

  cheddar_reload_free(state.reload);
  cheese_font_destroy(font);
  cheese_font_system_destroy();
  cheese_destroy_butter_renderer(&renderer);

  butter_end(butter);
  bread_window_destroy(&window);

  htils_mutex_destroy(&state.ime_lock);
  cheese_destroy(&state.cheese);

  arena_free(frame_arena);
  arena_free(perm_arena);
  arena_free(font_arena);

  return 0;
}
