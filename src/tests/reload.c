/***********************************/

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/string.h>

#include <cheese/types.h>

#include <cheese/core/init.h>
#include <cheese/style/resolve.h>
#include <cheese/style/theme.h>

#include <cheddar.h>

/***********************************/

static const cstr *g_path = "/tmp/cheddar-reload-test.theme";

static const cstr g_v1[] = "[palette]\n"
                           "background = 0xFF101010\n"
                           "[rule]\n"
                           "class = card\n"
                           "bg = 0xFF112233\n";

static const cstr g_v2[] = "[palette]\n"
                           "background = 0xFF202020\n"
                           "[rule]\n"
                           "class = card\n"
                           "bg = 0xFF445566\n"
                           "text = 0xFFDDDDDD\n";

static const cstr g_bad[] = "[palette]\n"
                            "background = 0xFF999999\n"
                            "[rule]\n"
                            "class = card\n"
                            "missing/key = 1\n";

static const cstr g_v3[] = "[palette]\n"
                           "background = 0xFF303030\n"
                           "[rule]\n"
                           "class = card\n"
                           "bg = 0xFF778899\n";

static const cstr g_json_v1[] =
    "{\"palette\":{\"background\":\"0xFF404040\"},\"rules\":"
    "[{\"class\":\"card\",\"bg\":\"0xFF123456\"}]}";

static const cstr g_json_v2[] =
    "{\"palette\":{\"background\":\"0xFF505050\"},\"rules\":"
    "[{\"class\":\"card\",\"bg\":\"0xFF654321\"}]}";

static void stub(void *userdata) { (void)userdata; }

static cheese_renderer_t g_renderer = {
    .flush_deferred = stub,
    .flush_draws = stub,
};

//
//
//

/** @brief Write @p text to the fixed temporary theme path. */
static void write_theme(const cstr *text) {
  FILE *file = fopen(g_path, "wb");
  assert(file != null);
  size_t len = strlen(text);
  assert(fwrite(text, 1, len, file) == len);
  assert(fclose(file) == 0);
}

//
//
//

/** @brief Resolve @p class on a fresh frame with @p theme applied. */
static cheese_style_t frame_style(cheese_t *cheese, arena_t *frame,
                                  const cheddar_theme_t *theme,
                                  const cstr *class_name) {
  cheese_input_t input = {.window_w = 800.0f, .window_h = 600.0f};
  arena_clear(frame);
  cheese_begin(cheese, frame, null, &g_renderer, input, 0.016f);
  cheddar_theme_apply_frame(cheese, theme);
  cheese_style_t got;
  cheese_style_resolve(cheese, &got, class_name);
  return got;
}

//
//
//

int main(void) {
  arena_t *persistent = arena_new(MiB(16), MiB(1));
  arena_t *frame = arena_new(MiB(16), MiB(1));
  arena_t *watcher_arena = arena_new(MiB(16), MiB(1));

  cheese_t cheese = cheese_default(persistent);

  write_theme(g_v1);
  string err = {0};
  cheddar_reload_t *reload =
      cheddar_reload_new(&cheese, watcher_arena, g_path, 0, &err);
  assert(reload != null && err.len == 0 && "a valid theme starts watching");
  assert(cheese_theme_palette(&cheese)->background == 0xFF101010 &&
         "the initial palette is applied");
  const cheddar_theme_t *theme = cheddar_reload_theme(reload);
  assert(theme != null && theme->row_count == 1);
  assert(frame_style(&cheese, frame, theme, "card").bg_color == 0xFF112233);

  assert(!cheddar_reload_poll(reload, &err) && err.len == 0 &&
         "an unchanged file reports no reload and no error");

  write_theme(g_v2);
  assert(cheddar_reload_poll(reload, &err) && err.len == 0 &&
         "a changed file reloads and applies its palette");
  assert(cheese_theme_palette(&cheese)->background == 0xFF202020);
  theme = cheddar_reload_theme(reload);
  assert(theme->row_count == 1);
  cheese_style_t got = frame_style(&cheese, frame, theme, "card");
  assert(got.bg_color == 0xFF445566 && got.text_color == 0xFFDDDDDD &&
         "the reloaded rows replace the old rows");

  write_theme(g_bad);
  assert(!cheddar_reload_poll(reload, &err) && err.len > 0 &&
         "an invalid edit is rejected");
  assert(strstr((const cstr *)err.base, "missing/key") != null &&
         "the reload error names the bad key");
  assert(cheese_theme_palette(&cheese)->background == 0xFF202020 &&
         "a failed reload keeps the active palette");
  got = frame_style(&cheese, frame, cheddar_reload_theme(reload), "card");
  assert(got.bg_color == 0xFF445566 && "a failed reload keeps the active rows");

  assert(!cheddar_reload_poll(reload, &err) && err.len == 0 &&
         "a broken file is not retried until it changes");

  write_theme(g_v3);
  assert(cheddar_reload_poll(reload, &err) && err.len == 0 &&
         "a fixed file reloads after a failure");
  assert(cheese_theme_palette(&cheese)->background == 0xFF303030);
  got = frame_style(&cheese, frame, cheddar_reload_theme(reload), "card");
  assert(got.bg_color == 0xFF778899);

  assert(remove(g_path) == 0);
  assert(!cheddar_reload_poll(reload, &err) && err.len > 0 &&
         "a missing file is reported once");
  assert(!cheddar_reload_poll(reload, &err) && err.len == 0 &&
         "a still-missing file is not reported again");
  assert(cheese_theme_palette(&cheese)->background == 0xFF303030);

  cheddar_reload_free(reload);

  write_theme(g_json_v1);
  err = (string){0};
  reload = cheddar_reload_new(&cheese, watcher_arena, g_path,
                              CHEDDAR_FORMAT_JSON, &err);
  assert(reload != null && err.len == 0 &&
         "a JSON watcher loads with an explicit format mask");
  assert(cheese_theme_palette(&cheese)->background == 0xFF404040);
  got = frame_style(&cheese, frame, cheddar_reload_theme(reload), "card");
  assert(got.bg_color == 0xFF123456);

  write_theme(g_json_v2);
  assert(cheddar_reload_poll(reload, &err) && err.len == 0 &&
         "poll keeps the JSON format mask");
  assert(cheese_theme_palette(&cheese)->background == 0xFF505050);
  got = frame_style(&cheese, frame, cheddar_reload_theme(reload), "card");
  assert(got.bg_color == 0xFF654321);
  cheddar_reload_free(reload);
  assert(remove(g_path) == 0);

  err = (string){0};
  assert(cheddar_reload_new(&cheese, watcher_arena, "/definitely/not/here", 0,
                            &err) == null &&
         err.len > 0 && "a missing initial file fails with an error");

  arena_free(watcher_arena);
  arena_free(frame);
  arena_free(persistent);
  return 0;
}
