/***********************************/

#include <math.h>
#include <stdio.h>

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/math.h>
#include <htils/string.h>

#include <cheese.h>

#include "clicker.h"

/***********************************/

/**
 * @brief The cost of the next autoclicker when @c autos are already owned.
 *
 * @param autos The owned autoclicker count.
 *
 * @return The next autoclicker's cost in points.
 */
static f32 clicker_cost(i32 autos) {
  return CLICKER_BASE_COST * (f32)(autos + 1);
}

//
//
//

/**
 * @brief The click surface's shared press channel.
 * @details Created on demand in the clicker's persistent animation state, so
 * the custom fill and the score glyph hook read the same 0..1 value.
 *
 * @param c The clicker.
 *
 * @return The `"click/press"` animator.
 */
static cheese_anim_f32_t *clicker_press(example_clicker_t *c) {
  return cheese_anim_state_f32(&c->anims, "click/press");
}

//
//
//

/**
 * @brief Paint the click surface, brightening it by the held press.
 * @details Installed as the style's `"bg/paint"`, so the fill is one custom
 * recipe the widget itself would otherwise draw. @c ctx->flat already carries
 * the interaction tint, so only the press is added here; the raw rect helper
 * is used because @ref cheese_draw_bg would re-enter this callback.
 *
 * @param cheese The active frame.
 * @param ctx The resolved fill.
 * @param userdata The clicker.
 *
 * @return True, replacing the default fill.
 */
static b32 clicker_click_paint(cheese_t *cheese, const cheese_paint_ctx_t *ctx,
                               void *userdata) {
  example_clicker_t *c = userdata;
  if (!cheese || !ctx || !c)
    return false;

  u8 alpha = (u8)(ctx->flat >> 24);
  cheese_color_t tint = cheese_color_rgba(255, 255, 255, alpha);
  cheese_color_t color =
      cheese_color_lerp(ctx->flat, tint, 0.22f * clicker_press(c)->current);

  cheese_draw_rect_solid(cheese, ctx->radius, ctx->x, ctx->y, ctx->w, ctx->h,
                         color);
  return true;
}

//
//
//

/**
 * @brief Lift the score glyphs in an arc while the click surface is held.
 * @details Installed as the score style's inherited `"text/glyph"`, so the
 * effect is per glyph, draw-only (layout, hit testing, and semantics are
 * untouched) and follows the same press channel as the fill.
 *
 * @param cheese The active frame (supplies the content scale).
 * @param quad The glyph quad, in device pixels.
 * @param index Zero-based glyph index.
 * @param count Number of glyphs in the run.
 * @param userdata The clicker.
 */
static void clicker_score_glyph(cheese_t *cheese, cheese_glyph_quad_t *quad,
                                u32 index, u32 count, void *userdata) {
  example_clicker_t *c = userdata;
  if (!cheese || !quad || !c || count == 0)
    return;

  f32 arc = sinf(3.14159265f * (f32)(index + 1) / (f32)(count + 1));
  quad->y -=
      arc * clicker_press(c)->current * 10.0f * cheese_content_scale(cheese);
}

//
//
//

/**
 * @brief Build the clicker's style table and register its button class.
 * @details Runs after the palette is resolved. The score style carries a
 * `text/glyph` callback, which allocates from the current frame arena, so the
 * table is refreshed each frame before drawing.
 *
 * @param cheese The active frame.
 * @param c The clicker whose table is filled.
 * @param pal The resolved palette.
 */
static void clicker_styles_update(cheese_t *cheese, example_clicker_t *c,
                                  const cheese_theme_t *pal) {
  c->styles.page = (cheese_style_t){.bg_color = pal->background};
  c->styles.heading = (cheese_style_t){.font_size = 26};
  c->styles.score = (cheese_style_t){.font_size = 44};
  cheese_style_set_text_glyph(cheese, &c->styles.score, clicker_score_glyph, c);
  c->styles.small = (cheese_style_t){.font_size = 14};
  c->styles.muted = (cheese_style_t){.bg_color = pal->surface_variant,
                                     .text_color = pal->on_surface_variant};
  cheese_style_set_bg_gradient(
      cheese, &c->styles.muted,
      (cheese_gradient_t){
          .top_left = pal->surface_variant,
          .top_right =
              cheese_color_lerp(pal->surface_variant, pal->outline, 0.25f),
          .bottom_right =
              cheese_color_lerp(pal->surface_variant, pal->outline, 0.25f),
          .bottom_left = pal->surface_variant,
      });
  cheese_style_set_shadow_color(cheese, &c->styles.muted, 0x55000000);
  cheese_style_set_shadow_blur(cheese, &c->styles.muted, 8.0f);
  cheese_style_set_shadow_spread(cheese, &c->styles.muted, 1.0f);
  cheese_style_set_shadow_offset(cheese, &c->styles.muted, 0.0f, 3.0f);
  cheese_style_class_register(cheese, CLICKER_CLASS_MUTED, c->styles.muted);
}

//
//
//

/**
 * @brief Draw one line of text centred in a box.
 * @details The label is one line tall, so its line box is the box passed to
 * @ref cheese_draw_text_box and the style is pushed for the draw alone.
 *
 * @param cheese The frame's cheese context.
 * @param c The clicker (supplies the font).
 * @param style The active style of the text.
 * @param x The box's left edge.
 * @param y The box's top edge.
 * @param w The box's width.
 * @param color The text color.
 * @param text The label to draw.
 *
 * @return The style's line height, for stacking the next row.
 */
static f32 clicker_center_text(cheese_t *cheese, example_clicker_t *c,
                               const cheese_style_t *style, f32 x, f32 y, f32 w,
                               cheese_color_t color, const cstr *text) {
  string_slice text_view = HTILS_STR_SLICE(text);
  f32 line_h = cheese_text_line_height(cheese, style, c->font);

  cheese_draw_text_box(cheese, style, x, y, w, line_h, &text_view, c->font,
                       color, CHEESE_ALIGN_CENTER, CHEESE_ALIGN_START);
  return line_h;
}

//
//
//

/**
 * @brief Draw the click surface as a hand-rolled widget and report a click.
 * @details `cheese_widget_begin` publishes the interaction snapshot, the style
 * is resolved and state-tinted like a base button, the fill is replaced
 * through `"bg/paint"`, a click kicks the shared press channel into a one-shot
 * pulse (so the squash never waits on the mouse being lifted), and the press
 * captures the pointer so the held style survives dragging off the surface
 * until release. `cheese_widget_emit` publishes the semantics node.
 *
 * @param cheese The active frame.
 * @param c The clicker (supplies the font and the press channel).
 * @param x The surface's left edge.
 * @param y The surface's top edge.
 * @param w The surface's width.
 * @param h The surface's height.
 *
 * @return True on a click (a left press edge, or Enter/Space while focused).
 */
static b32 clicker_click_button(cheese_t *cheese, example_clicker_t *c, f32 x,
                                f32 y, f32 w, f32 h) {
  cheese_semantics_t semantics = {.name = "click", .role = CHEESE_ROLE_BUTTON};
  cheese_widget_t scope = {0};
  cheese_widget_begin(cheese, semantics, CHEESE_ROLE_BUTTON, x, y, w, h,
                      &scope);

  b32 activated = cheese_widget_activated(cheese, &scope);
  if (activated) {
    cheese_capture(cheese, scope.id);
    cheese_anim_f32_t *press = clicker_press(c);
    press->current = 1.0f;
    cheese_anim_f32_transition(press, 0.0f, 0.18f, CHEESE_EASE_OUT_QUAD);
    cheese_request_frame(cheese);
  }

  cheese_style_t style;
  u32 state =
      cheese_widget_style(cheese, &scope, CHEESE_ROLE_BUTTON, null, 0, &style);
  cheese_style_set_paint(cheese, &style,
                         cheese_paint_custom(clicker_click_paint, c));
  cheese_style_set_shadow_color(cheese, &style, 0x66000000);
  cheese_style_set_shadow_blur(cheese, &style, 14.0f);
  cheese_style_set_shadow_offset(cheese, &style, 0.0f, 5.0f);
  cheese_widget_cursor(cheese, &scope, &style, CHEESE_CURSOR_POINTER);

  cheese_widget_draw_bg(cheese, &scope, &style, style.bg_color, state);
  cheese_widget_draw_border(cheese, &scope, &style);
  cheese_widget_emit(cheese, semantics, CHEESE_ROLE_BUTTON, "Click", null, 0,
                     &scope);

  string_slice label = HTILS_STR_SLICE("Click");
  cheese_draw_text_box(cheese, &style, x, y, w, h, &label, c->font,
                       style.text_color, CHEESE_ALIGN_CENTER,
                       CHEESE_ALIGN_CENTER);

  cheese_widget_draw_focus_ring(cheese, &scope, &style);

  return activated;
}

//
//
//

void clicker_init(example_clicker_t *c, arena_t *persistent,
                  cheese_state_store_t *store, cheese_font_t *font) {
  c->font = font;
  cheese_anim_state_init(&c->anims, persistent);
  c->clicks = cheese_state_u32(store, "clicker/clicks", 0);
  c->score = cheese_state_f32(store, "clicker/score", 0.0f);
  c->autos = cheese_state_i32(store, "clicker/autoclickers", 0);
}

void clicker_tick(example_clicker_t *c, f32 dt) {
  i32 autos = cheese_state_get_i32(c->autos);
  if (autos <= 0 || dt <= 0.0f)
    return;

  cheese_state_set_f32(c->score, cheese_state_get_f32(c->score) +
                                     (f32)autos * CLICKER_AUTO_RATE * dt);
}

void clicker_draw(cheese_t *cheese, example_clicker_t *c) {
  cheese_anim_state_begin(&c->anims);
  cheese_anim_state_tick(cheese, &c->anims, cheese_delta_time(cheese));

  if (!cheese_theme_palette(cheese)) {
    cheese_theme_t dark = cheese_theme_dark();
    cheese_theme_apply(cheese, &dark);
  }

  const cheese_theme_t *pal = cheese_theme_palette(cheese);
  clicker_styles_update(cheese, c, pal);
  f32 win_w = cheese_window_width(cheese);
  f32 win_h = cheese_window_height(cheese);
  f32 col_w = f32_clamp(win_w - 48.0f, 120.0f, 340.0f);

  f32 x = (win_w - col_w) * 0.5f;
  f32 y = htils_max(24.0f, (win_h - 320.0f) * 0.5f);

  cheese_draw_bg(cheese, &c->styles.page, 0.0f, 0.0f, win_w, win_h,
                 pal->background, 0, 1.0f);

  f32 score = cheese_state_bind_f32(c->score);
  u32 clicks = cheese_state_bind_u32(c->clicks);
  i32 autos = cheese_state_bind_i32(c->autos);

  cstr buf[96];
  y += clicker_center_text(cheese, c, &c->styles.heading, x, y, col_w,
                           pal->on_surface, "Clicker") +
       10.0f;

  snprintf(buf, sizeof(buf), "%d", (i32)score);
  y += clicker_center_text(cheese, c, &c->styles.score, x, y, col_w,
                           pal->on_surface, buf) +
       2.0f;

  snprintf(buf, sizeof(buf), "%u clicks   %.2f / s", clicks,
           (f32)autos * CLICKER_AUTO_RATE);
  y += clicker_center_text(cheese, c, &c->styles.small, x, y, col_w,
                           pal->on_surface_variant, buf) +
       22.0f;

  f32 bw = col_w, bh = 64.0f;
  f32 scale = 1.0f - 0.06f * clicker_press(c)->current;
  cheese_push_transform(
      cheese, cheese_transform_around(cheese_transform_scale(scale, scale),
                                      x + bw * 0.5f, y + bh * 0.5f));

  if (clicker_click_button(cheese, c, x, y, bw, bh)) {
    cheese_state_set_u32(c->clicks, clicks + 1);
    cheese_state_set_f32(c->score, score + 1.0f);
  }

  cheese_pop_transform(cheese);
  y += bh + 14.0f;

  f32 cost = clicker_cost(autos);
  b32 afford = score >= cost;
  snprintf(buf, sizeof(buf), "Autoclicker  (%.0f)", cost);
  if (cheese_button(cheese, afford ? null : CLICKER_CLASS_MUTED,
                    (cheese_semantics_t){.name = "buy autoclicker"}, x, y,
                    col_w, 44.0f, cheese_val_str(buf), c->font, 0, 0, 0) &&
      afford) {
    cheese_state_set_f32(c->score, score - cost);
    cheese_state_set_i32(c->autos, autos + 1);
  }

  y += 44.0f + 10.0f;
  if (cheese_button(cheese, CLICKER_CLASS_MUTED,
                    (cheese_semantics_t){.name = "reset"}, x, y, col_w, 36.0f,
                    cheese_val_str("Reset"), c->font, 0, 0, 0)) {
    cheese_state_set_u32(c->clicks, 0);
    cheese_state_set_f32(c->score, 0.0f);
    cheese_state_set_i32(c->autos, 0);
  }

  if (autos > 0)
    cheese_request_frame(cheese);
}
