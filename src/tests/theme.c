/***********************************/

#include <assert.h>
#include <string.h>

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/string.h>

#include <cheese/types.h>

#include <cheese/core/init.h>
#include <cheese/style/prop.h>
#include <cheese/style/resolve.h>
#include <cheese/style/theme.h>

#include <cheddar.h>

/***********************************/

static const cstr g_theme[] = "# sample theme\n"
                              "[palette]\n"
                              "background = 0xFF111111\n"
                              "radius_md = 4.5\n"
                              "\n"
                              "[base]\n"
                              "text = 0xFFDDDDDD\n"
                              "font_size = 15\n"
                              "opacity = 0.5\n"
                              "\n"
                              "[rule]\n"
                              "class = card\n"
                              "bg = 0xFFD0BCFF\n"
                              "text = 0xFF381E72\n"
                              "padding = 12\n"
                              "radius = 6\n"
                              "font_size = 17\n"
                              "border/color = 0xFFABCDEF\n"
                              "border/width = 2.5\n"
                              "border/sides = 15\n"
                              "cursor = -1\n"
                              "\n"
                              "[rule]\n"
                              "class = consumer/button\n"
                              "role = button\n"
                              "bg = 0xFF654321\n"
                              "\n"
                              "[rule]\n"
                              "class = row\n"
                              "role = list-item\n"
                              "bg = 0xFF0000AA\n"
                              "\n"
                              "[rule]\n"
                              "class = first\n"
                              "bg = 0xFF111111\n"
                              "\n"
                              "[rule]\n"
                              "class = first\n"
                              "bg = 0xFF222222\n";

static void stub(void *userdata) { (void)userdata; }

static cheese_renderer_t g_renderer = {
    .flush_deferred = stub,
    .flush_draws = stub,
};

//
//
//

static void parse_errors(cheese_t *cheese, arena_t *arena) {
  static const cstr bad_key[] = "[base]\nbogus = 1\n";
  static const cstr bad_color[] = "[palette]\nbackground = 0xGGGGGGGG\n";
  static const cstr bad_role[] = "[rule]\nrole = wizard\n";
  static const cstr bad_section[] = "[nope]\n";
  static const cstr bad_base_class[] = "[base]\nclass = x\n";
  static const cstr bad_prop[] = "[rule]\nclass = card\nmissing/property = 1\n";
  static const cstr bad_prop_color[] =
      "[rule]\nclass = card\nborder/color = 12\n";
  static const cstr bad_prop_f32[] =
      "[rule]\nclass = card\nborder/width = wide\n";
  static const cstr bad_prop_i32[] = "[rule]\nclass = card\ntext/align = 1.5\n";
  static const cstr bad_prop_u32[] =
      "[rule]\nclass = card\nborder/sides = -1\n";
  static const cstr bad_prop_ptr[] = "[rule]\nclass = card\nbg/gradient = 1\n";
  static const cstr bad_prop_cb[] =
      "[rule]\nclass = card\nborder/painter = 1\n";

  const cstr *inputs[] = {bad_key,        bad_color,      bad_role,
                          bad_section,    bad_base_class, bad_prop,
                          bad_prop_color, bad_prop_f32,   bad_prop_i32,
                          bad_prop_u32,   bad_prop_ptr,   bad_prop_cb};
  const cstr *needles[] = {
      "line 2",
      "line 2",
      "line 2",
      "line 1",
      "line 2",
      "line 3: unknown key 'missing/property'",
      "line 3: invalid color for 'border/color'",
      "line 3: invalid number for 'border/width'",
      "line 3: invalid i32 for 'text/align'",
      "line 3: invalid u32 for 'border/sides'",
      "line 3: property 'bg/gradient' has PTR kind",
      "line 3: property 'border/painter' is a callback",
  };

  for (u64 i = 0; i < sizeof inputs / sizeof inputs[0]; i++) {
    cheddar_theme_t out;
    string err = {0};
    b32 ok = cheddar_theme_parse(cheese, arena, (const u8 *)inputs[i],
                                 strlen(inputs[i]), &out, &err);
    assert(!ok && "invalid theme must fail to parse");
    assert(err.len > 0 && "a parse error must fill err");
    assert(strstr((const cstr *)err.base, needles[i]) != null &&
           "the parse error names the line and reason");
  }
}

//
//
//

int main(void) {
  arena_t *persistent = arena_new(MiB(16), MiB(1));
  arena_t *frame = arena_new(MiB(16), MiB(1));
  arena_t *theme_arena = arena_new(MiB(16), MiB(1));

  cheese_t cheese = cheese_default(persistent);
  cheese_input_t input = {.window_w = 800.0f, .window_h = 600.0f};
  cheese_theme_t dark = cheese_theme_dark();

  cheddar_theme_t theme;
  string err = {0};
  assert(cheddar_theme_parse(&cheese, theme_arena, (const u8 *)g_theme,
                             strlen(g_theme), &theme, &err) &&
         "the sample theme parses");
  assert(theme.row_count == 6 && "six rows decode");
  assert(theme.palette.background == 0xFF111111 &&
         "a palette color token decodes");
  assert(theme.palette.radius_md == 4.5f && "a palette metric token decodes");
  assert(theme.palette.primary == dark.primary &&
         "omitted palette tokens keep the dark default");

  cheddar_theme_apply(&cheese, &theme);
  assert(cheese_theme_palette(&cheese)->background == 0xFF111111 &&
         "the decoded palette reaches cheese");

  cheese_begin(&cheese, frame, null, &g_renderer, input, 0.016f);
  cheddar_theme_apply_frame(&cheese, &theme);

  cheese_style_t got;
  cheese_style_resolve(&cheese, &got, null);
  assert(got.text_color == 0xFFDDDDDD && got.font_size == 15 &&
         "the [base] row sets the root style");
  assert(cheese_style_prop_get_f32(&got, cheese.core_props.opacity, 0.0f) ==
             0.5f &&
         "a base property-bag entry resolves");

  cheese_style_resolve(&cheese, &got, "card");
  assert(got.bg_color == 0xFFD0BCFF && got.text_color == 0xFF381E72 &&
         got.font_size == 17 && "a class row sets colors and font size");
  assert(got.padding.left.set && got.padding.left.value == 12.0f &&
         "uniform padding decodes");
  assert(got.corner_radius.top_left.set &&
         got.corner_radius.top_left.value == 6.0f && "uniform radius decodes");
  assert(cheese_style_prop_get_color(&got, cheese.core_props.border_color, 0) ==
             0xFFABCDEF &&
         "a color property entry resolves");
  assert(cheese_style_prop_get_f32(&got, cheese.core_props.border_width,
                                   0.0f) == 2.5f &&
         "an f32 property entry resolves");
  assert(cheese_style_prop_get_i32(&got, cheese.core_props.cursor, 0) == -1 &&
         "a signed i32 property entry resolves");
  assert(cheese_style_prop_get_u32(&got, cheese.core_props.border_sides, 0) ==
             15 &&
         "a u32 property entry resolves");

  cheese_style_resolve_scoped(&cheese, &got, CHEESE_ROLE_BUTTON, null, null);
  assert(got.bg_color == 0xFF654321 &&
         "a role row reaches a bare button widget");

  cheese_style_resolve_scoped(&cheese, &got, CHEESE_ROLE_LIST_ITEM, null, null);
  assert(got.bg_color == 0xFF0000AA &&
         "a hyphenated role token maps to its cheese role");

  cheese_style_resolve(&cheese, &got, "first");
  assert(got.bg_color == 0xFF222222 && "a later row for a class wins");

  arena_clear(frame);
  cheese_begin(&cheese, frame, null, &g_renderer, input, 0.016f);
  cheddar_theme_apply_frame(&cheese, &theme);
  cheese_style_resolve(&cheese, &got, "card");
  assert(got.bg_color == 0xFFD0BCFF &&
         cheese_style_prop_get_color(&got, cheese.core_props.border_color, 0) ==
             0xFFABCDEF &&
         "property entries survive a cleared frame arena");

  parse_errors(&cheese, theme_arena);

  arena_free(persistent);
  arena_free(frame);
  arena_free(theme_arena);
  return 0;
}
