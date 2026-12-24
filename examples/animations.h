#ifndef EXAMPLES_ANIMATIONS_H
#define EXAMPLES_ANIMATIONS_H

/**
 * @brief Consumer-owned animation presets for the shared gallery.
 * @details Reference compositions over the public draw seams only: custom
 * `"bg/paint"`, the `"text/glyph"` hook, transforms, and the toast stack.
 * Nothing in this file is core; each preset is a small struct plus a callback
 * that a consumer can copy, replace, or ignore.
 *
 * Reduced motion is consumer policy, not a core switch: not applying a preset
 * is the whole mechanism. Widgets keep their static state colors and toasts
 * keep their fade, so the UI stays legible without movement. The gallery's
 * "Reduce motion" toggle is the reference.
 */

/***********************************/

#include "cheese/core/input.h"
#include <math.h>

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/math.h>
#include <htils/string.h>

#include <cheese.h>

/***********************************/

/**
 * @brief Scale a color's alpha channel by @p alpha.
 * @details @p alpha is clamped to 0..1; RGB is unchanged.
 *
 * @param color The source color (`0xAARRGGBB`).
 * @param alpha The alpha multiplier.
 *
 * @return The color with scaled alpha.
 */
static inline cheese_color_t cheese_anim_with_alpha(cheese_color_t color,
                                                    f32 alpha) {
  alpha = f32_clamp(alpha, 0.0f, 1.0f);

  u32 a = (u32)((f32)((color >> 24) & 0xFFu) * alpha);
  return (color & 0x00FFFFFFu) | (a << 24);
}

//
//
//

/**
 * @brief Hover fade state: a smoothed mix between two fill colors.
 * @details The mix is retargeted from the widget's published hover state and
 * advanced by the frame delta inside the paint callback, so the fade is
 * independent of widget internals.
 */
typedef struct {
  cheese_anim_f32_t mix; /**< 0 = @c from, 1 = @c to. */
  cheese_color_t from;   /**< Resting fill color. */
  cheese_color_t to;     /**< Hovered fill color. */
} cheese_anim_hover_fade_t;

//
//
//

/**
 * @brief Initialise a hover fade.
 *
 * @param fade The state to initialise.
 * @param from The resting fill color.
 * @param to The hovered fill color.
 */
static inline void cheese_anim_hover_fade_init(cheese_anim_hover_fade_t *fade,
                                               cheese_color_t from,
                                               cheese_color_t to) {
  if (!fade)
    return;

  *fade = (cheese_anim_hover_fade_t){0};
  fade->from = from;
  fade->to = to;
  cheese_anim_f32_init(&fade->mix, 0.0f, 12.0f);
}

//
//
//

/**
 * @brief Custom `"bg/paint"` callback: crossfade the fill on hover.
 * @details Reads the widget's state from the paint context, retargets the mix,
 * advances it, and draws a flat rounded rect. Returning True suppresses the
 * default fill.
 *
 * @param cheese The cheese context.
 * @param ctx The paint context (logical rect, radius, state, alpha).
 * @param userdata The \ref cheese_anim_hover_fade_t.
 *
 * @return True, always (this callback draws the fill).
 */
static b32 cheese_anim_hover_fade_paint(cheese_t *cheese,
                                        const cheese_paint_ctx_t *ctx,
                                        void *userdata) {
  cheese_anim_hover_fade_t *fade = userdata;
  if (!cheese || !ctx || !fade)
    return false;

  f32 target = (ctx->state & CHEESE_STATE_HOVERED) ? 1.0f : 0.0f;
  cheese_anim_f32_to(&fade->mix, target);
  cheese_anim_f32_tick(cheese, &fade->mix, cheese_delta_time(cheese));

  cheese_color_t color =
      cheese_color_lerp(fade->from, fade->to, fade->mix.current);
  color = cheese_anim_with_alpha(color, ctx->alpha);
  cheese_draw_rect_solid(cheese, ctx->radius, ctx->x, ctx->y, ctx->w, ctx->h,
                         color);
  return true;
}

//
//
//

/**
 * @brief Apply a hover fade as the style's `"bg/paint"`.
 *
 * @param cheese The cheese context.
 * @param style The style to write.
 * @param fade The persistent fade state.
 */
static inline void
cheese_anim_hover_fade_apply(cheese_t *cheese, cheese_style_t *style,
                             cheese_anim_hover_fade_t *fade) {
  if (!cheese || !style || !fade)
    return;

  cheese_style_set_paint(
      cheese, style, cheese_paint_custom(cheese_anim_hover_fade_paint, fade));
}

//
//
//

/**
 * @brief Press scale state: a smoothed uniform scale around a rect's centre.
 * @details Use with an explicit widget rect; auto-layout widgets only publish
 * their rect during drawing, which is too late to wrap the draw in a
 * transform.
 */
typedef struct {
  cheese_anim_f32_t scale; /**< Current scale; 1 = resting. */
  f32 pressed;             /**< Scale target while pressed, e.g. 0.96. */
} cheese_anim_press_scale_t;

//
//
//

/**
 * @brief Initialise a press scale.
 *
 * @param press The state to initialise.
 * @param pressed_scale The scale while pressed, e.g. 0.96.
 */
static inline void
cheese_anim_press_scale_init(cheese_anim_press_scale_t *press,
                             f32 pressed_scale) {
  if (!press)
    return;

  *press = (cheese_anim_press_scale_t){0};
  press->pressed = pressed_scale;
  cheese_anim_f32_init(&press->scale, 1.0f, 18.0f);
}

//
//
//

/**
 * @brief Begin a press-scaled widget: retarget the scale and push a transform.
 * @details Tests the pointer against the caller-provided logical rect, so the
 * transform must wrap an explicit-rect widget. The matching
 * \ref cheese_anim_press_scale_end pops it.
 *
 * @param cheese The cheese context.
 * @param press The persistent press state.
 * @param x,y The widget rect's top-left, in logical space.
 * @param w,h The widget rect's size, in logical space.
 */
static inline void
cheese_anim_press_scale_begin(cheese_t *cheese,
                              cheese_anim_press_scale_t *press, f32 x, f32 y,
                              f32 w, f32 h) {
  if (!cheese || !press)
    return;

  f32 mx = 0.0f, my = 0.0f;
  cheese_mouse_local(cheese, &mx, &my);

  b32 hovered = mx >= x && mx < x + w && my >= y && my < y + h;
  b32 down = cheese_mouse_down(cheese, CHEESE_MOUSE_LEFT);

  cheese_anim_f32_to(&press->scale, hovered && down ? press->pressed : 1.0f);
  cheese_anim_f32_tick(cheese, &press->scale, cheese_delta_time(cheese));

  f32 s = press->scale.current;
  cheese_push_transform(cheese,
                        cheese_transform_around(cheese_transform_scale(s, s),
                                                x + w * 0.5f, y + h * 0.5f));
}

//
//
//

/**
 * @brief End a press-scaled widget, popping the transform it pushed.
 *
 * @param cheese The cheese context.
 */
static inline void cheese_anim_press_scale_end(cheese_t *cheese) {
  if (!cheese)
    return;

  cheese_pop_transform(cheese);
}

//
//
//

/**
 * @brief One in-flight press ripple.
 * @details The origin is stored as a fraction of the widget rect, so a ripple
 * keeps its place when the rect moves.
 */
typedef struct {
  f32 u;        /**< Origin x inside the rect. 0..1 of its width. */
  f32 v;        /**< Origin y inside the rect, 0..1 of its height. */
  f32 progress; /**< 0 at spawn, 1 when the ripple is spent. */
} cheese_anim_ripple_drop_t;

//
//
//

/**
 * @brief Press ripple state: expanding rings from the press point.
 * @details The preset tests the pointer against a caller-provided rect, so it
 * wraps an explicit-rect widget like \ref cheese_anim_press_scale_t. Ripples
 * are bounded slots overwritten round-robin; a spent slot is static, so an
 * idle button draws no motion.
 */
typedef struct {
  cheese_anim_ripple_drop_t drops[4]; /**< Bounded concurrent ripples. */
  u32 next;                           /**< Round-robin spawn index. */
  b32 was_down;         /**< Previous frame's pointer button state. */
  f32 duration;         /**< Seconds a ripple lives. */
  f32 thickness;        /**< Ring width in logical pixels at spawn. */
  cheese_color_t color; /**< Ring color; its alpha fades to zero. */
  cheese_paint_t base;  /**< Paint this preset composes over, per frame. */
} cheese_anim_ripple_t;

//
//
//

/**
 * @brief Initialise press ripple state.
 * @details Every slot starts spent, so nothing draws until a press.
 *
 * @param ripple The state to initialise.
 * @param duration Seconds a ripple lives.
 * @param thickness Ring width in logical pixels at spawn.
 * @param color Ring color.
 */
static inline void cheese_anim_ripple_init(cheese_anim_ripple_t *ripple,
                                           f32 duration, f32 thickness,
                                           cheese_color_t color) {
  if (!ripple)
    return;

  for (u32 i = 0; i < 4; i++) {
    ripple->drops[i] = (cheese_anim_ripple_drop_t){0};
    ripple->drops[i].progress = 1.0f;
  }
  ripple->next = 0;
  ripple->was_down = false;
  ripple->duration = duration;
  ripple->thickness = thickness;
  ripple->color = color;
}

//
//
//

/**
 * @brief Advance the ripples and spawn one on a fresh press inside the rect.
 * @details Call before the widget draws (and before any press-scale transform,
 * so the pointer maps to the same space the rect is in). Requests frames while
 * a ripple is alive.
 *
 * @param cheese The cheese context.
 * @param ripple The persistent ripple state.
 * @param x,y The widget rect's top-left, in logical space.
 * @param w,h The widget rect's size, in logical space.
 */
static inline void cheese_anim_ripple_begin(cheese_t *cheese,
                                            cheese_anim_ripple_t *ripple, f32 x,
                                            f32 y, f32 w, f32 h) {
  if (!cheese || !ripple)
    return;

  f32 step = ripple->duration > 0.0f
                 ? cheese_delta_time(cheese) / ripple->duration
                 : 1.0f;

  for (u32 i = 0; i < 4; i++) {
    if (ripple->drops[i].progress >= 1.0f)
      continue;

    ripple->drops[i].progress += step;
    if (ripple->drops[i].progress >= 1.0f)
      ripple->drops[i].progress = 1.0f;
    else
      cheese_request_frame(cheese);
  }

  f32 mx = 0.0f, my = 0.0f;
  cheese_mouse_local(cheese, &mx, &my);

  b32 hovered = mx >= x && mx < x + w && my >= y && my < y + h;
  b32 down = cheese_mouse_down(cheese, CHEESE_MOUSE_LEFT);

  if (down && !ripple->was_down && hovered && w > 0.0f && h > 0.0f) {
    cheese_anim_ripple_drop_t *drop = &ripple->drops[ripple->next % 4];
    ripple->next++;
    drop->u = (mx - x) / w;
    drop->v = (my - y) / h;
    drop->progress = 0.0f;
    cheese_request_frame(cheese);
  }

  ripple->was_down = down;
}

//
//
//

/**
 * @brief Custom `"bg/paint"` callback: the base fill plus expanding rings.
 * @details Draws whatever paint the style already carried (so the preset
 * composes with a hover fade), then each live ripple as a ring clipped to the
 * rounded rect. Ring radius reaches the farthest rect corner and its width and
 * alpha fade with progress.
 *
 * @param cheese The cheese context.
 * @param ctx The paint context.
 * @param userdata The \ref cheese_anim_ripple_t.
 *
 * @return True, always (this callback draws the fill).
 */
static b32 cheese_anim_ripple_paint(cheese_t *cheese,
                                    const cheese_paint_ctx_t *ctx,
                                    void *userdata) {
  cheese_anim_ripple_t *ripple = userdata;
  if (!cheese || !ctx || !ripple)
    return false;

  b32 drew = false;
  if (ripple->base.kind == CHEESE_PAINT_CUSTOM && ripple->base.custom)
    drew = ripple->base.custom(cheese, ctx, ripple->base.userdata);

  if (!drew) {
    cheese_gradient_t g = ctx->gradient;
    if (!(g.top_left || g.top_right || g.bottom_right || g.bottom_left))
      g = cheese_gradient_solid(ctx->flat);
    cheese_draw_rect(cheese, ctx->radius, ctx->x, ctx->y, ctx->w, ctx->h, g);
  }

  cheese_push_clip_rounded(cheese, ctx->x, ctx->y, ctx->w, ctx->h, ctx->radius);

  for (u32 i = 0; i < 4; i++) {
    f32 t = ripple->drops[i].progress;
    if (t >= 1.0f)
      continue;

    f32 px = ctx->x + ripple->drops[i].u * ctx->w;
    f32 py = ctx->y + ripple->drops[i].v * ctx->h;
    f32 dx = fmaxf(px - ctx->x, ctx->x + ctx->w - px);
    f32 dy = fmaxf(py - ctx->y, ctx->y + ctx->h - py);
    f32 reach = sqrtf(dx * dx + dy * dy);

    f32 thickness = ripple->thickness * (1.0f - t);
    if (thickness < 1.0f)
      thickness = 1.0f;

    f32 radius = reach * cheese_ease_apply(CHEESE_EASE_OUT_QUAD, t);
    if (radius < thickness)
      radius = thickness;

    cheese_draw_arc(
        cheese, px, py, radius, 0.0f, 6.2831853f, thickness,
        cheese_anim_with_alpha(ripple->color, (1.0f - t) * ctx->alpha));
  }

  cheese_pop_clip(cheese);
  return true;
}

//
//
//

/**
 * @brief Compose the press ripple over the style's current `"bg/paint"`.
 * @details Captures the existing paint as the base fill, then installs the
 * ripple callback. Call after any other paint preset and before pushing the
 * style.
 *
 * @param cheese The cheese context.
 * @param style The style to write.
 * @param ripple The persistent ripple state.
 */
static inline void cheese_anim_ripple_apply(cheese_t *cheese,
                                            cheese_style_t *style,
                                            cheese_anim_ripple_t *ripple) {
  if (!cheese || !style || !ripple)
    return;

  ripple->base = cheese_style_prop_get_paint(style, cheese->core_props.bg_paint,
                                             (cheese_paint_t){0});

  cheese_style_set_paint(cheese, style,
                         cheese_paint_custom(cheese_anim_ripple_paint, ripple));
}

//
//
//

/**
 * @brief Error shake state: a one-shot decaying horizontal wobble.
 * @details Triggered from any consumer event (an invalid action, a rejected
 * input); \ref cheese_anim_shake_begin wraps the widget in the resulting
 * transform and \ref cheese_anim_shake_end pops it. Idle state pushes the
 * identity transform, so an untriggered widget draws and hit-tests normally.
 */
typedef struct {
  f32 elapsed;   /**< Seconds since the trigger; >= duration is idle. */
  f32 duration;  /**< Total shake time in seconds. */
  f32 amplitude; /**< Peak horizontal offset in logical pixels. */
  f32 frequency; /**< Wobble rate in radians per second. */
} cheese_anim_shake_t;

//
//
//

/**
 * @brief Initialise error shake state.
 * @details The state starts idle; call \ref cheese_anim_shake_start to trigger.
 *
 * @param shake The state to initialise.
 * @param amplitude Peak horizontal offset in logical pixels.
 * @param duration Total shake time in seconds.
 * @param frequency Wobble rate in radians per second.
 */
static inline void cheese_anim_shake_init(cheese_anim_shake_t *shake,
                                          f32 amplitude, f32 duration,
                                          f32 frequency) {
  if (!shake)
    return;

  shake->elapsed = duration;
  shake->duration = duration;
  shake->amplitude = amplitude;
  shake->frequency = frequency;
}

//
//
//

/**
 * @brief Retrigger the shake from the beginning.
 *
 * @param shake The state to retrigger.
 */
static inline void cheese_anim_shake_start(cheese_anim_shake_t *shake) {
  if (!shake)
    return;

  shake->elapsed = 0.0f;
}

//
//
//

/**
 * @brief Advance the shake and push its transform.
 * @details The offset is a sine that starts at zero and decays linearly, so the
 * widget never jumps on trigger or on settle. Requests frames while it moves.
 * The transform moves hit testing with the draw, so a consumer must not rely on
 * the widget's rect while it is shaking.
 *
 * @param cheese The cheese context.
 * @param shake The persistent shake state.
 */
static inline void cheese_anim_shake_begin(cheese_t *cheese,
                                           cheese_anim_shake_t *shake) {
  if (!cheese)
    return;

  f32 dx = 0.0f;
  if (shake && shake->duration > 0.0f && shake->elapsed < shake->duration) {
    shake->elapsed += cheese_delta_time(cheese);
    if (shake->elapsed >= shake->duration)
      shake->elapsed = shake->duration;
    else
      cheese_request_frame(cheese);

    f32 t = shake->elapsed / shake->duration;
    dx =
        sinf(shake->elapsed * shake->frequency) * shake->amplitude * (1.0f - t);
  }

  cheese_push_transform(cheese, cheese_transform_translate(dx, 0.0f));
}

//
//
//

/**
 * @brief Pop the transform pushed by \ref cheese_anim_shake_begin.
 *
 * @param cheese The cheese context.
 */
static inline void cheese_anim_shake_end(cheese_t *cheese) {
  if (!cheese)
    return;

  cheese_pop_transform(cheese);
}

//
//
//

/**
 * @brief Rect transition state: eases a color-keyed draw rect when it jumps.
 * @details Installs a `"draw/filter"` hook that matches solid rects painted in
 * @c key and, when the rect the widget asks for differs from what it asked for
 * last frame, eases the drawn rect from the last drawn geometry to the new
 * one. An idle rect draws unchanged, so an untriggered widget is untouched.
 * Draw-only: it moves neither layout, hit testing nor semantics, and the corner
 * radius is not scaled with the rect.
 *
 * shortcut: a rect is identified by its color, so two rects sharing @c key
 * animate together; give the animated part a color no other rect uses.
 */
typedef struct {
  cheese_color_t key; /**< Color that identifies the target rect. */
  f32 duration;       /**< Transition time in seconds; @c 0 disables. */
  b32 armed;          /**< A first rect was seen. */
  f32 elapsed;        /**< Seconds into the current transition. */
  f32 sx, sy, sw, sh; /**< Transition start rect. */
  f32 tx, ty, tw, th; /**< The rect the widget last asked for. */
  f32 dx, dy, dw, dh; /**< The rect drawn last frame. */
  b32 animate; /**< Ease a moved rect; False snaps it (a scroll or a resize). */
} cheese_anim_rect_t;

//
//
//

/**
 * @brief Initialise a rect transition.
 *
 * @param rect The state to initialise.
 * @param key The color that identifies the animated rect.
 * @param duration Transition time in seconds; @c 0 disables the transition.
 */
static inline void cheese_anim_rect_init(cheese_anim_rect_t *rect,
                                         cheese_color_t key, f32 duration) {
  if (!rect)
    return;

  *rect =
      (cheese_anim_rect_t){.key = key, .duration = duration, .animate = true};
  rect->elapsed = duration > 0.0f ? duration : 0.0f;
}

//
//
//

/**
 * @brief The `"draw/filter"` hook that eases the keyed rect.
 *
 * @param cheese The cheese context.
 * @param primitive The primitive offered to the filter.
 * @param userdata The \ref cheese_anim_rect_t state.
 *
 * @return Always False: the helper draws the mutated (or untouched) rect.
 */
static inline b32 cheese_anim_rect_filter(cheese_t *cheese,
                                          cheese_primitive_t *primitive,
                                          void *userdata) {
  cheese_anim_rect_t *rect = userdata;
  if (!cheese || !rect || !primitive ||
      primitive->kind != CHEESE_PRIMITIVE_RECT)
    return false;

  const cheese_gradient_t *c = &primitive->rect.colors;
  if (c->top_left != rect->key || c->top_right != rect->key ||
      c->bottom_right != rect->key || c->bottom_left != rect->key)
    return false;

  if (rect->duration <= 0.0f)
    return false;

  f32 x = primitive->rect.x, y = primitive->rect.y;
  f32 w = primitive->rect.w, h = primitive->rect.h;

  if (w <= 0.0f || h <= 0.0f)
    return false;

  if (!rect->armed) {
    rect->armed = true;
    rect->tx = x, rect->ty = y, rect->tw = w, rect->th = h;
    rect->dx = x, rect->dy = y, rect->dw = w, rect->dh = h;
    rect->elapsed = rect->duration;
    return false;
  }

  if (x != rect->tx || y != rect->ty || w != rect->tw || h != rect->th) {
    if (rect->animate) {
      b32 moving = rect->elapsed < rect->duration;
      rect->sx = moving ? rect->dx : rect->tx;
      rect->sy = moving ? rect->dy : rect->ty;
      rect->sw = moving ? rect->dw : rect->tw;
      rect->sh = moving ? rect->dh : rect->th;
      rect->elapsed = 0.0f;
    } else {
      rect->sx = x, rect->sy = y, rect->sw = w, rect->sh = h;
      rect->elapsed = rect->duration;
    }
    rect->tx = x, rect->ty = y, rect->tw = w, rect->th = h;
  }

  if (rect->elapsed < rect->duration) {
    rect->elapsed += cheese_delta_time(cheese);
    if (rect->elapsed < rect->duration)
      cheese_request_frame(cheese);
    else
      rect->elapsed = rect->duration;

    f32 t = cheese_ease_apply(CHEESE_EASE_OUT_CUBIC,
                              rect->elapsed / rect->duration);
    x = f32_lerp(rect->sx, rect->tx, t);
    y = f32_lerp(rect->sy, rect->ty, t);
    w = f32_lerp(rect->sw, rect->tw, t);
    h = f32_lerp(rect->sh, rect->th, t);
  }

  primitive->rect.x = x;
  primitive->rect.y = y;
  primitive->rect.w = w;
  primitive->rect.h = h;
  rect->dx = x, rect->dy = y, rect->dw = w, rect->dh = h;
  return false;
}

//
//
//

/**
 * @brief Arm or disarm the transition for this frame.
 * @details A disarmed rect snaps to new bounds instead of easing, so a parent
 * that scrolls or resizes never animates the keyed rect. The caller sets it
 * True on the frame its own state really changed (a tab press) and False
 * otherwise.
 *
 * @param rect The transition state.
 * @param animate True to ease a moved rect, False to snap it.
 */
static inline void cheese_anim_rect_set_animate(cheese_anim_rect_t *rect,
                                                b32 animate) {
  if (!rect)
    return;

  rect->animate = animate;
}

//
//
//

/**
 * @brief Push the style that installs the transition filter.
 * @details Pair with \ref cheese_anim_rect_end around the widget draw.
 *
 * @param cheese The cheese context.
 * @param rect The persistent transition state.
 */
static inline void cheese_anim_rect_begin(cheese_t *cheese,
                                          cheese_anim_rect_t *rect) {
  if (!cheese || !rect)
    return;

  cheese_style_t style = cheese_style_new();
  cheese_style_set_draw_filter(cheese, &style, cheese_anim_rect_filter, rect);
  cheese_push_style(cheese, style);
}

//
//
//

/**
 * @brief Pop the style pushed by \ref cheese_anim_rect_begin.
 *
 * @param cheese The cheese context.
 */
static inline void cheese_anim_rect_end(cheese_t *cheese) {
  if (!cheese)
    return;

  cheese_pop_style(cheese);
}

//
//
//

/**
 * @brief Panel reveal state: slides and scales a panel into place.
 * @details A 0..1 progress drives the effect. \ref cheese_anim_panel_set picks
 * the target, and \ref cheese_anim_panel_begin / \ref cheese_anim_panel_end
 * wrap the panel in a clip and a transform. The panel travels @c offset
 * logical pixels along y and scales from @c scale toward 1; both settle exactly
 * at the identity transform. Frames are requested while it moves. Draw-only:
 * hit testing moves with the transform, so a consumer must not cache the panel
 * rect while it is moving. The wrapper always clips the panel to its rect.
 */
typedef struct {
  cheese_anim_f32_t progress; /**< 0 = hidden, 1 = shown. */
  f32 offset;                 /**< Travel distance in logical pixels. */
  f32 scale;                  /**< Scale at hidden (1 = no scaling). */
} cheese_anim_panel_t;

//
//
//

/**
 * @brief Initialise a panel reveal, shown.
 * @details The panel starts settled at progress 1, so an untouched panel draws
 * at the identity transform.
 *
 * @param panel The state to initialise.
 * @param offset Travel distance in logical pixels along y.
 * @param scale Scale at hidden; 1 draws without scaling.
 * @param duration Transition time in seconds; @c 0 snaps instantly.
 */
static inline void cheese_anim_panel_init(cheese_anim_panel_t *panel,
                                          f32 offset, f32 scale, f32 duration) {
  if (!panel)
    return;

  panel->progress = (cheese_anim_f32_t){
      .current = 1.0f,
      .target = 1.0f,
      .from = 1.0f,
      .duration = duration > 0.0f ? duration : 0.0f,
      .ease = CHEESE_EASE_OUT_CUBIC,
  };
  panel->progress.elapsed = panel->progress.duration;
  panel->offset = offset;
  panel->scale = scale;
}

//
//
//

/**
 * @brief Pick the panel's target; safe to call every frame.
 * @details A call that repeats the current target does nothing, so a consumer
 * can drive it straight from a bound boolean.
 *
 * @param panel The state to update.
 * @param open True to reveal the panel, False to hide it.
 */
static inline void cheese_anim_panel_set(cheese_anim_panel_t *panel, b32 open) {
  if (!panel)
    return;

  f32 target = open ? 1.0f : 0.0f;
  if (target == panel->progress.target)
    return;

  cheese_anim_f32_transition(&panel->progress, target, panel->progress.duration,
                             open ? CHEESE_EASE_OUT_CUBIC
                                  : CHEESE_EASE_IN_CUBIC);
}

//
//
//

/**
 * @brief Advance the reveal and wrap the panel in its clip and transform.
 * @details Pair with \ref cheese_anim_panel_end around the panel's draws.
 *
 * @param cheese The cheese context.
 * @param panel The persistent reveal state.
 * @param x,y,w,h The panel rect in logical space.
 */
static inline void cheese_anim_panel_begin(cheese_t *cheese,
                                           cheese_anim_panel_t *panel, f32 x,
                                           f32 y, f32 w, f32 h) {
  if (!cheese || !panel)
    return;

  cheese_anim_f32_tick(cheese, &panel->progress, cheese_delta_time(cheese));

  f32 t = panel->progress.current;
  f32 s = f32_lerp(panel->scale, 1.0f, t);

  cheese_transform_t transform =
      cheese_transform_translate(0.0f, (1.0f - t) * panel->offset);
  transform = cheese_transform_mul(
      transform, cheese_transform_around(cheese_transform_scale(s, s),
                                         x + w * 0.5f, y + h * 0.5f));

  cheese_push_clip_rounded(cheese, x, y, w, h, (cheese_corners_t){0});
  cheese_push_transform(cheese, transform);
}

//
//
//

/**
 * @brief Pop the clip and transform pushed by \ref cheese_anim_panel_begin.
 *
 * @param cheese The cheese context.
 */
static inline void cheese_anim_panel_end(cheese_t *cheese) {
  if (!cheese)
    return;

  cheese_pop_transform(cheese);
  cheese_pop_clip(cheese);
}

//
//
//

/**
 * @brief Spinner state: a rotating arc drawn with the core arc primitive.
 * @details The consumer advances the angle with \ref cheese_anim_spinner_tick
 * and paints with \ref cheese_anim_spinner_draw. Not calling @c tick keeps the
 * arc still, which is the reduced-motion path.
 */
typedef struct {
  f32 angle;            /**< Head angle in radians. */
  f32 speed;            /**< Radians per second. */
  f32 sweep;            /**< Visible arc length in radians. */
  f32 thickness;        /**< Band width in logical pixels. */
  cheese_color_t color; /**< Arc color. */
  cheese_color_t track; /**< Track ring color; alpha 0 draws none. */
} cheese_anim_spinner_t;

//
//
//

/**
 * @brief Initialize a spinner.
 *
 * @param spinner The state to initialise.
 * @param speed Rotation speed in radians per second.
 * @param sweep Visible arc length in radians.
 * @param thickness Band width in logical pixels.
 * @param color Arc color.
 * @param track Full-right track color; alpha 0 draws no track.
 */
static inline void cheese_anim_spinner_init(cheese_anim_spinner_t *spinner,
                                            f32 speed, f32 sweep, f32 thickness,
                                            cheese_color_t color,
                                            cheese_color_t track) {
  if (!spinner)
    return;

  spinner->angle = 0.0f;
  spinner->speed = speed;
  spinner->sweep = sweep > 0.0f ? sweep : 0.0f;
  spinner->thickness = thickness > 0.0f ? thickness : 1.0f;
  spinner->color = color;
  spinner->track = track;
}

//
//
//

/**
 * @brief Advance the spinner's angle and keep the frame loop awake.
 * @details Wraps the angle at a full turn and requests a frame only while the
 * speed is non-zero. Skip the call to keep the spinner static.
 *
 * @param cheese The cheese context.
 * @param spinner The persistent spinner state.
 * @param delta_time Seconds since the previous frame.
 */
static inline void cheese_anim_spinner_tick(cheese_t *cheese,
                                            cheese_anim_spinner_t *spinner,
                                            f32 delta_time) {
  if (!cheese || !spinner || spinner->speed == 0.0f)
    return;

  spinner->angle =
      fmodf(spinner->angle + spinner->speed * delta_time, 6.2831853f);
  if (spinner->angle < 0.0f)
    spinner->angle += 6.2831853f;

  cheese_request_frame(cheese);
}

//
//
//

/**
 * @brief Draw the spinner's track ring and arc.
 * @details Pure draw; the caller advances the angle with \ref
 * cheese_anim_spinner_tick. The arc never collapses below its own band width,
 * which keeps ever backend's arc validation happy.
 *
 * @param cheese The cheese context.
 * @param spinner The spinner state.
 * @param cx,cy The centre in logical space.
 * @param radius The outer radius in logical pixels.
 */
static inline void
cheese_anim_spinner_draw(cheese_t *cheese, const cheese_anim_spinner_t *spinner,
                         f32 cx, f32 cy, f32 radius) {
  if (!cheese || !spinner || radius <= 0.0f)
    return;

  f32 thickness = spinner->thickness;
  if (thickness > radius)
    thickness = radius;

  if (spinner->track & 0xFF000000u)
    cheese_draw_arc(cheese, cx, cy, radius, 0.0f, 6.2831853f, thickness,
                    spinner->track);

  if (spinner->sweep > 0.0f)
    cheese_draw_arc(cheese, cx, cy, radius, spinner->angle,
                    spinner->angle + spinner->sweep, thickness, spinner->color);
}

//
//
//

/**
 * @brief Wave text state: a travelling sine offset applied to every glyph.
 * @details @c amplitude is logical pixels; the hook multiplies by content-scale
 * because glyph quads are device pixels. The wave is silent unless the last
 * begun widget is pressed (or holds pointer capture);
 * @c mix smooths that gate so the text eases into and out of the wave.
 */
typedef struct {
  f32 amplitude;         /**< Logical-pixel vertical amplitude. */
  f32 frequency;         /**< Radians added per glyph index. */
  f32 speed;             /**< Radians per second. */
  cheese_anim_f32_t mix; /**< 0 = still, 1 = full amplitude. */
} cheese_anim_wave_text_t;

//
//
//

/**
 * @brief Initialise a wave text preset.
 *
 * @param wave The state to initialise.
 * @param amplitude The vertical amplitude in logical pixels.
 * @param frequency The per-glyph phase step in radians.
 * @param speed The per-second phase speed in radians.
 */
static inline void cheese_anim_wave_text_init(cheese_anim_wave_text_t *wave,
                                              f32 amplitude, f32 frequency,
                                              f32 speed) {
  if (!wave)
    return;

  wave->amplitude = amplitude;
  wave->frequency = frequency;
  wave->speed = speed;
  cheese_anim_f32_init(&wave->mix, 0.0f, 18.0f);
}

//
//
//

/**
 * @brief `"text/glyph"` hook: offset each glyph by a travelling sine wave.
 * @details Mutates only the quad's device-space position; layout, measurement,
 * hit testing, and semantics stay untouched. The wave is driven by the last
 * begun widget's pressed/held state, and @c mix eases the amplitude in and out.
 * Requests frames only while the wave is active or settling.
 *
 * @param cheese The cheese context.
 * @param quad The glyph quad, in device pixels.
 * @param index The glyph index within the run.
 * @param count The number of glyphs in the run.
 * @param userdata The \ref cheese_anim_wave_text_t.
 */
static void cheese_anim_wave_text_glyph(cheese_t *cheese,
                                        cheese_glyph_quad_t *quad, u32 index,
                                        u32 count, void *userdata) {
  cheese_anim_wave_text_t *wave = userdata;
  if (!cheese || !quad || !wave)
    return;

  (void)count;

  if (index == 0) {
    cheese_interaction_t it = cheese_interaction(cheese);
    b32 active = it.pressed || it.held;
    cheese_anim_f32_to(&wave->mix, active ? 1.0f : 0.0f);
    cheese_anim_f32_tick(cheese, &wave->mix, cheese_delta_time(cheese));
    if (active || wave->mix.current > 0.001f)
      cheese_request_frame(cheese);
  }

  f32 amplitude = wave->amplitude * wave->mix.current;
  if (fabsf(amplitude) <= 0.0001f)
    return;

  f32 phase = cheese_time(cheese) * wave->speed + (f32)index * wave->frequency;
  quad->y += sinf(phase) * amplitude * cheese_content_scale(cheese);
}

//
//
//

/**
 * @brief Apply a wave preset as the style's `"text/glyph"` hook.
 *
 * @param cheese The cheese context.
 * @param style The style to write.
 * @param wave The persistent wave state.
 */
static inline void cheese_anim_wave_text_apply(cheese_t *cheese,
                                               cheese_style_t *style,
                                               cheese_anim_wave_text_t *wave) {
  if (!cheese || !style || !wave)
    return;

  cheese_style_set_text_glyph(cheese, style, cheese_anim_wave_text_glyph, wave);
}

//
//
//

/**
 * @brief Moving gradient state: a looping palette scrolled across the rect.
 * @details The paint callback samples a four-stop palette at
 * `u + time*speed`, so the colors travel horizontally at a constant rate
 * instead of crossfading in place. @c speed is palette cycles per second.
 */
typedef struct {
  cheese_color_t a; /**< First palette stop. */
  cheese_color_t b; /**< Second palette stop. */
  cheese_color_t c; /**< Third palette stop. */
  cheese_color_t d; /**< Fourth palette stop. */
  f32 speed;        /**< Palette cycles per second. */
} cheese_anim_moving_gradient_t;

//
//
//

/**
 * @brief Initialise a moving gradient preset.
 *
 * @param grad The state to initialise.
 * @param a First palette stop.
 * @param b Second palette stop.
 * @param c Third palette stop.
 * @param d Fourth palette stop.
 * @param speed Palette cycles per second.
 */
static inline void cheese_anim_moving_gradient_init(
    cheese_anim_moving_gradient_t *grad, cheese_color_t a, cheese_color_t b,
    cheese_color_t c, cheese_color_t d, f32 speed) {
  if (!grad)
    return;

  grad->a = a;
  grad->b = b;
  grad->c = c;
  grad->d = d;
  grad->speed = speed;
}

//
//
//

/**
 * @brief Sample the looping four-stop palette at a wrapped position.
 * @details @p t wraps at 1; each quarter of the cycle lerps between two
 * adjacent stops, so the palette loops continuously from the first stop to
 * the last and back.
 *
 * @param grad The gradient state.
 * @param t The palette position; only the fractional part is used.
 *
 * @return The sampled color.
 */
static cheese_color_t
cheese_anim_moving_gradient_sample(const cheese_anim_moving_gradient_t *grad,
                                   f32 t) {
  t -= floorf(t);
  f32 s = t * 4.0f;
  u32 i = (u32)s;
  f32 f = s - (f32)i;
  switch (i & 3u) {
  case 0:
    return cheese_color_lerp(grad->a, grad->b, f);
  case 1:
    return cheese_color_lerp(grad->b, grad->c, f);
  case 2:
    return cheese_color_lerp(grad->c, grad->d, f);
  default:
    return cheese_color_lerp(grad->d, grad->a, f);
  }
}

//
//
//

/**
 * @brief Custom `"bg/paint"` callback: a horizontally scrolling gradient.
 * @details Subdivides the rect into short vertical segments and emits them as
 * one per-vertex-colored triangle list, clipped to the rounded rect. The
 * palette position advances linearly with `cheese_time(cheese)`, so the bands
 * travel at a constant speed. Requests a frame every painted frame while @c
 * speed is non-zero.
 *
 * @param cheese The cheese context.
 * @param ctx The paint context.
 * @param userdata The \ref cheese_anim_moving_gradient_t.
 *
 * @return True, always (this callback draws the fill).
 */
static b32 cheese_anim_moving_gradient_paint(cheese_t *cheese,
                                             const cheese_paint_ctx_t *ctx,
                                             void *userdata) {
  cheese_anim_moving_gradient_t *grad = userdata;
  if (!cheese || !ctx || !grad || ctx->w <= 0.0f || ctx->h <= 0.0f)
    return false;

  if (grad->speed != 0.0f)
    cheese_request_frame(cheese);

  enum { SEGMENTS = 24 };
  cheese_vertex_t verts[SEGMENTS * 6];
  u32 n = 0;
  f32 phase = cheese_time(cheese) * grad->speed;
  f32 bottom = ctx->y + ctx->h;

  cheese_push_clip_rounded(cheese, ctx->x, ctx->y, ctx->w, ctx->h, ctx->radius);

  for (u32 i = 0; i < (u32)SEGMENTS; i++) {
    f32 u0 = (f32)i / (f32)SEGMENTS;
    f32 u1 = (f32)(i + 1) / (f32)SEGMENTS;
    f32 x0 = ctx->x + ctx->w * u0;
    f32 x1 = ctx->x + ctx->w * u1;
    cheese_color_t c0 = cheese_anim_with_alpha(
        cheese_anim_moving_gradient_sample(grad, u0 + phase), ctx->alpha);
    cheese_color_t c1 = cheese_anim_with_alpha(
        cheese_anim_moving_gradient_sample(grad, u1 + phase), ctx->alpha);

    verts[n++] = (cheese_vertex_t){x0, ctx->y, c0};
    verts[n++] = (cheese_vertex_t){x1, ctx->y, c1};
    verts[n++] = (cheese_vertex_t){x1, bottom, c1};
    verts[n++] = (cheese_vertex_t){x0, ctx->y, c0};
    verts[n++] = (cheese_vertex_t){x1, bottom, c1};
    verts[n++] = (cheese_vertex_t){x0, bottom, c0};
  }

  cheese_draw_triangles(cheese, verts, n);
  cheese_pop_clip(cheese);
  return true;
}

//
//
//

/**
 * @brief Apply a moving gradient as the style's `"bg/paint"`.
 *
 * @param cheese The cheese context.
 * @param style The style to write.
 * @param grad The persistent gradient state.
 */
static inline void
cheese_anim_moving_gradient_apply(cheese_t *cheese, cheese_style_t *style,
                                  cheese_anim_moving_gradient_t *grad) {
  if (!cheese || !style || !grad)
    return;

  cheese_style_set_paint(
      cheese, style,
      cheese_paint_custom(cheese_anim_moving_gradient_paint, grad));
}

//
//
//

/**
 * @brief One consumer-owned per-toast animation slot.
 */
typedef struct {
  u64 id;                         /**< Stable toast identity. */
  u64 seen_epoch;                 /**< Last draw epoch that used this slot. */
  b32 seeded;                     /**< First-sight target captured. */
  f32 target_x;                   /**< Last pattern target x. */
  f32 target_y;                   /**< Last pattern target y. */
  cheese_anim_transform_t reflow; /**< Offset from target, easing to zero. */
} cheese_anim_toast_slot_t;

/**
 * @brief Consumer-owned toast animation state.
 * @details Bounded slots keyed by toast id; the toast pattern supplies target
 * geometry through \ref cheese_toast_transform_fn, and this state owns all
 * easing. Slots not seen in a draw epoch are pruned.
 */
typedef struct {
  cheese_anim_toast_slot_t slots[8]; /**< Bounded per-toast animators. */
  u64 epoch;        /**< Draw epoch; unseen slots are pruned. */
  f32 slide_in;     /**< Seconds of entry motion. */
  f32 entry_x;      /**< Entry offset, fraction of width. */
  f32 entry_y;      /**< Entry offset, fraction of height. */
  f32 exit_x;       /**< Exit offset, fraction of width. */
  f32 exit_y;       /**< Exit offset, fraction of height. */
  f32 reflow_speed; /**< Exponential stack-reflow speed. */
  f32 roll;         /**< Unroll amount 0..1; 0 keeps the plain slide. */
} cheese_anim_toast_state_t;

//
//
//

/**
 * @brief Initialise consumer-owned toast animation state.
 * @details Entry/exit offsets are fractions of the panel size: `(0, 1)` slides
 * from below, `(0, -1)` from above, `(1, 0)` from the right, and so on.
 *
 * @param state The state.
 * @param slide_in Seconds of entry motion; `<= 0` disables it.
 * @param entry_x Entry x offset as a fraction of panel width.
 * @param entry_y Entry y offset as a fraction of panel height.
 * @param exit_x Exit x offset as a fraction of panel width.
 * @param exit_y Exit y offset as a fraction of panel height.
 * @param reflow_speed Exponential speed for stack reflow.
 */
static inline void
cheese_anim_toast_state_init(cheese_anim_toast_state_t *state, f32 slide_in,
                             f32 entry_x, f32 entry_y, f32 exit_x, f32 exit_y,
                             f32 reflow_speed) {
  if (!state)
    return;

  for (u32 i = 0; i < 8; i++)
    state->slots[i] = (cheese_anim_toast_slot_t){0};
  state->slide_in = slide_in;
  state->entry_x = entry_x;
  state->entry_y = entry_y;
  state->exit_x = exit_x;
  state->exit_y = exit_y;
  state->reflow_speed = reflow_speed;
  state->roll = 0.0f;
  state->epoch = 0;
}

//
//
//

/**
 * @brief Find or create the animation slot for a toast id.
 * @details Reuses an empty slot, or overwrites slot 0 when the bounded pool is
 * full, so the example cannot grow without limit.
 *
 * @param state The animation state.
 * @param id The toast id.
 *
 * @return The slot.
 */
static cheese_anim_toast_slot_t *
cheese_anim_toast_slot(cheese_anim_toast_state_t *state, u64 id) {
  for (u32 i = 0; i < 8; i++)
    if (state->slots[i].id == id)
      return &state->slots[i];

  for (u32 i = 0; i < 8; i++)
    if (state->slots[i].id == 0) {
      cheese_anim_toast_slot_t *slot = &state->slots[i];
      slot->id = id;
      cheese_anim_transform_init(&slot->reflow, cheese_transform_identity(),
                                 state->reflow_speed);

      return slot;
    }

  cheese_anim_toast_slot_t *slot = &state->slots[0];
  slot->id = id;
  slot->seeded = false;

  cheese_anim_transform_init(&slot->reflow, cheese_transform_identity(),
                             state->reflow_speed);
  return slot;
}

//
//
//

/**
 * @brief Consumer transform hook for toast panels.
 * @details Eases each panel from its previous target to the pattern's new
 * target, then composes the entry/exit slide. The motion uses the universal
 * transform animator, not a toast-specific animation API.
 *
 * @param cheese The cheese context.
 * @param toast The toast being drawn.
 * @param x Target left edge.
 * @param y Target top edge.
 * @param w Panel width.
 * @param h Panel height.
 * @param alpha Fade alpha.
 * @param userdata The \ref cheese_anim_toast_state_t.
 *
 * @return The panel transform.
 */
static cheese_transform_t
cheese_anim_toast_transform(cheese_t *cheese, const cheese_toast_t *toast,
                            f32 x, f32 y, f32 w, f32 h, f32 alpha,
                            void *userdata) {
  cheese_anim_toast_state_t *state = userdata;
  if (!cheese || !toast || !state)
    return cheese_transform_identity();

  cheese_anim_toast_slot_t *slot = cheese_anim_toast_slot(state, toast->id);
  slot->seen_epoch = state->epoch;

  if (!slot->seeded) {
    slot->seeded = true;
    slot->target_x = x;
    slot->target_y = y;
  } else if (fabsf(x - slot->target_x) > 0.01f ||
             fabsf(y - slot->target_y) > 0.01f) {
    cheese_transform_t old = slot->reflow.current;
    f32 ox = old.e - (x - slot->target_x);
    f32 oy = old.f - (y - slot->target_y);
    slot->reflow.current = cheese_transform_translate(ox, oy);
    cheese_anim_transform_transition(&slot->reflow, cheese_transform_identity(),
                                     0.0f, CHEESE_EASE_LINEAR);
    slot->target_x = x;
    slot->target_y = y;
  }

  cheese_anim_transform_tick(cheese, &slot->reflow, cheese_delta_time(cheese));

  f32 age = htils_max(0.0f, toast->duration - toast->remaining);

  f32 in_t = 0.0f;
  if (state->slide_in > 0.0f) {
    f32 t = f32_clamp(age / state->slide_in, 0.0f, 1.0f);
    in_t = 1.0f - cheese_ease_apply(CHEESE_EASE_OUT_CUBIC, t);
  }

  f32 out = f32_clamp(1.0f - alpha, 0.0f, 1.0f);
  f32 out_t = cheese_ease_apply(CHEESE_EASE_IN_CUBIC, out);

  f32 dx = (state->entry_x * in_t + state->exit_x * out_t) * w;
  f32 dy = (state->entry_y * in_t + state->exit_y * out_t) * h;

  cheese_transform_t move = cheese_transform_translate(dx, dy);
  if (state->roll > 0.0f) {
    f32 open = htils_max(0.0f, 1.0f - state->roll * (in_t + out_t));
    move = cheese_transform_mul(
        move, cheese_transform_around(cheese_transform_scale(1.0f, open),
                                      x + dx + w * 0.5f, y + dy));
  }

  return cheese_transform_mul(move, slot->reflow.current);
}

//
//
//

/**
 * @brief Draw a toast stack with consumer-owned reflow and slide animation.
 * @details Marks each live toast's slot during the draw, then clears slots
 * that were not used this frame. Pruning dead slots prevents a live toast's
 * animator from being evicted when the bounded pool fills after churn.
 *
 * @param cheese The cheese context.
 * @param classes Style classes for the toast panel.
 * @param stack The toast stack.
 * @param font The font, or null for panels only.
 * @param layout The placement/stack layout, or null for the default.
 * @param state The caller-owned slot animators.
 */
static inline void cheese_anim_toast_draw(cheese_t *cheese, const cstr *classes,
                                          cheese_toast_stack_t *stack,
                                          cheese_font_t *font,
                                          const cheese_toast_layout_t *layout,
                                          cheese_anim_toast_state_t *state) {
  if (!cheese || !stack || !state)
    return;

  state->epoch++;
  cheese_toast_draw_ex(cheese, classes, stack, font, layout,
                       cheese_anim_toast_transform, state);

  for (u32 i = 0; i < 8; i++) {
    cheese_anim_toast_slot_t *slot = &state->slots[i];
    if (slot->id != 0 && slot->seen_epoch != state->epoch)
      *slot = (cheese_anim_toast_slot_t){0};
  }
}

//
//
//

/**
 * @brief One item tracked by a FLIP offset.
 */
typedef struct {
  u64 id;      /**< Item identity; `0` marks a free slot. */
  b32 seen;    /**< The item has been drawn at least once. */
  u32 last;    /**< Frame index the item was last requested in. */
  b32 moving;  /**< A position transition is running. */
  f32 y;       /**< Target y the item asked for last frame. */
  f32 from;    /**< Offset at the start of the transition. */
  f32 offset;  /**< Offset to add to the target y this frame. */
  f32 elapsed; /**< Seconds into the transition. */
} cheese_anim_flip_slot_t;

/**
 * @brief First-last-invert-play state for a scrolling or reordered list.
 * @details Items are identified by a caller-chosen id. Each frame the item is
 * drawn at its new position, but the returned offset keeps it at the position
 * it was drawn at last frame and eases that offset to zero, so a row slides
 * from where it was to where it now belongs instead of jumping. Draw-only: the
 * caller adds the offset to the draw geometry, so layout, hit testing, and
 * semantics keep the target position.
 *
 * Call \ref cheese_anim_flip_begin once per frame, then
 * \ref cheese_anim_flip_offset for every item. A slot not requested for a full
 * frame is dropped, so a windowed list stays bounded.
 *
 * shortcut: 64 tracked items; past that the oldest slot is reused. Use an
 * arena-backed table keyed by id when a consumer needs more.
 */
typedef struct {
  f32 duration; /**< Transition time in seconds; @c 0 disables the offset. */
  cheese_ease_t ease; /**< Easing curve for the offset. */
  u32 frame;          /**< Frame counter advanced by the begin call. */
  cheese_anim_flip_slot_t slots[64]; /**< Bounded per-item slots. */
} cheese_anim_flip_t;

//
//
//

/**
 * @brief Initialise a FLIP state.
 *
 * @param flip The state to initialise.
 * @param duration Transition time in seconds; @c 0 disables the offset.
 * @param ease The easing curve for the offset.
 */
static inline void cheese_anim_flip_init(cheese_anim_flip_t *flip, f32 duration,
                                         cheese_ease_t ease) {
  if (!flip)
    return;

  *flip = (cheese_anim_flip_t){.duration = duration, .ease = ease};
}

//
//
//

/**
 * @brief Advance the frame and drop items not drawn in the previous frame.
 * @details Call once per frame before the offset calls. Pruning reuses the
 * slot, so a scrolled-out row starts fresh when it scrolls back in.
 *
 * @param cheese The cheese context (unused; kept for call-site symmetry with
 * the other presets).
 * @param flip The state.
 */
static inline void cheese_anim_flip_begin(cheese_t *cheese,
                                          cheese_anim_flip_t *flip) {
  (void)cheese;
  if (!flip)
    return;

  flip->frame++;
  for (u32 i = 0; i < 64; i++) {
    cheese_anim_flip_slot_t *slot = &flip->slots[i];
    if (slot->id != 0 && flip->frame - slot->last > 1)
      *slot = (cheese_anim_flip_slot_t){0};
  }
}

//
//
//

/**
 * @brief Find or claim the slot for an item id.
 * @details Reuses an empty slot, or takes slot 0 when the pool is full, so the
 * state cannot grow without limit.
 *
 * @param flip The state.
 * @param id The item identity; must not be `0`.
 *
 * @return The slot.
 */
static inline cheese_anim_flip_slot_t *
cheese_anim_flip_slot(cheese_anim_flip_t *flip, u64 id) {
  cheese_anim_flip_slot_t *free_slot = null;
  for (u32 i = 0; i < 64; i++) {
    if (flip->slots[i].id == id)
      return &flip->slots[i];
    if (!free_slot && flip->slots[i].id == 0)
      free_slot = &flip->slots[i];
  }

  if (!free_slot)
    free_slot = &flip->slots[0];
  *free_slot = (cheese_anim_flip_slot_t){.id = id};
  return free_slot;
}

//
//
//

/**
 * @brief Report the offset that draws an item at its previous position.
 * @details The first sight of an item returns @c 0. When its target position
 * changes, the item keeps the position it was drawn at and the returned offset
 * eases from that difference to zero over the configured duration; the call
 * wakes the frame loop while the offset moves. A zero duration records the new
 * position and returns @c 0.
 *
 * @param cheese The cheese context.
 * @param flip The state.
 * @param id The stable item identity; `0` is never tracked.
 * @param y The item's target y this frame.
 *
 * @return The y offset to add to the draw geometry.
 */
static inline f32 cheese_anim_flip_offset(cheese_t *cheese,
                                          cheese_anim_flip_t *flip, u64 id,
                                          f32 y) {
  if (!cheese || !flip || id == 0)
    return 0.0f;

  cheese_anim_flip_slot_t *slot = cheese_anim_flip_slot(flip, id);
  slot->last = flip->frame;

  if (!slot->seen) {
    slot->seen = true;
    slot->y = y;
    return 0.0f;
  }

  if (flip->duration <= 0.0f) {
    slot->y = y;
    slot->offset = 0.0f;
    slot->moving = false;
    return 0.0f;
  }

  if (y != slot->y) {
    slot->from = (slot->y + slot->offset) - y;
    slot->offset = slot->from;
    slot->elapsed = 0.0f;
    slot->moving = true;
    slot->y = y;
    cheese_request_frame(cheese);
    return slot->offset;
  }

  if (slot->moving) {
    slot->elapsed += cheese_delta_time(cheese);
    if (slot->elapsed >= flip->duration) {
      slot->elapsed = flip->duration;
      slot->offset = 0.0f;
      slot->moving = false;
    } else {
      f32 t = cheese_ease_apply(flip->ease, slot->elapsed / flip->duration);
      slot->offset = slot->from * (1.0f - t);
      cheese_request_frame(cheese);
    }
  }

  return slot->offset;
}

//
//
//

/**
 * @brief Marquee state: one line of text scrolled inside a clipped box.
 * @details Holds only the motion. The consumer measures the text, ticks the
 * state once per frame, and draws the run with \ref cheese_anim_marquee_draw
 * inside its own clip; the preset draws a second copy `text width + gap` apart
 * while the text overflows, so the wrap is seamless. Layout, measurement, and
 * hit testing never change. Reduced motion is the consumer's call: skip
 * \ref cheese_anim_marquee_tick (or re-\ref cheese_anim_marquee_init) and the
 * text stays still.
 */
typedef struct {
  f32 offset; /**< Current scroll distance, logical pixels. */
  f32 speed;  /**< Scroll speed, logical pixels per second. */
  f32 gap;    /**< Blank space between the two copies, logical pixels. */
  b32 active; /**< The text overflows, so two copies are drawn. */
} cheese_anim_marquee_t;

//
//
//

/**
 * @brief Initialise a marquee preset, also resetting it to a still state.
 *
 * @param marquee The state to initialise.
 * @param speed The scroll speed in logical pixels per second (may be negative).
 * @param gap The blank space between the two copies in logical pixels.
 */
static inline void cheese_anim_marquee_init(cheese_anim_marquee_t *marquee,
                                            f32 speed, f32 gap) {
  if (!marquee)
    return;

  *marquee = (cheese_anim_marquee_t){.speed = speed, .gap = gap};
}

//
//
//

/**
 * @brief Advance a marquee and return its current offset.
 * @details Text that fits inside @p view_w never scrolls: the offset resets to
 * 0 and no frame is requested. Otherwise the offset advances by
 * `speed * delta_time`, wraps at `text_w + gap`, and keeps the frame loop awake
 * while it moves.
 *
 * @param cheese The cheese context.
 * @param marquee The state.
 * @param text_w The measured text width in logical pixels.
 * @param view_w The clip width the text scrolls inside, logical pixels.
 *
 * @return The scroll distance to subtract from the text's x, logical pixels.
 */
static inline f32 cheese_anim_marquee_tick(cheese_t *cheese,
                                           cheese_anim_marquee_t *marquee,
                                           f32 text_w, f32 view_w) {
  if (!cheese || !marquee)
    return 0.0f;

  f32 period = text_w + marquee->gap;
  if (text_w <= view_w || period <= 0.0f || marquee->speed == 0.0f) {
    marquee->offset = 0.0f;
    marquee->active = false;
    return 0.0f;
  }

  marquee->active = true;
  marquee->offset += marquee->speed * cheese_delta_time(cheese);
  marquee->offset = fmodf(marquee->offset, period);
  if (marquee->offset < 0.0f)
    marquee->offset += period;

  cheese_request_frame(cheese);
  return marquee->offset;
}

//
//
//

/**
 * @brief Draw a marquee's text inside the caller's clip.
 * @details Draws the run at `x - offset` and, while the text overflows, the
 * second copy at `x - offset + text_w + gap`. The caller must push a clip of
 * the viewport first and pop it afterwards.
 *
 * @param cheese The cheese context.
 * @param marquee The state (read only).
 * @param x The clip's left edge, logical pixels.
 * @param baseline_y The glyph baseline, logical pixels.
 * @param text The string to draw.
 * @param font The font.
 * @param color The text color.
 * @param text_w The measured text width, logical pixels.
 */
static inline void
cheese_anim_marquee_draw(cheese_t *cheese, const cheese_anim_marquee_t *marquee,
                         f32 x, f32 baseline_y, const string *text,
                         cheese_font_t *font, cheese_color_t color,
                         f32 text_w) {
  if (!cheese || !marquee || !text || !font)
    return;

  f32 pen = x - marquee->offset;
  cheese_draw_text(cheese, pen, baseline_y, text, font, color, 1.0f);
  if (marquee->active)
    cheese_draw_text(cheese, pen + text_w + marquee->gap, baseline_y, text,
                     font, color, 1.0f);
}

//
//
//

/**
 * @brief Palette transition state: an eased crossfade between two themes.
 * @details Holds both palettes, the eased 0..1 progress and the interpolated
 * result. Call \ref cheese_anim_palette_set when the target changes, tick once
 * per frame, and apply the returned palette with \ref cheese_theme_apply. The
 * theme's role classes are registered at \ref cheese_begin, so a palette
 * applied during a frame reaches the widgets on the next one. Reduced motion is
 * the consumer's call: apply \ref cheese_anim_palette_at instead of ticking.
 */
typedef struct {
  cheese_theme_t dark;        /**< Palette at progress 0. */
  cheese_theme_t light;       /**< Palette at progress 1. */
  cheese_theme_t current;     /**< Interpolated palette. */
  f32 duration;               /**< Crossfade seconds; <= 0 snaps. */
  cheese_ease_t ease;         /**< Easing curve. */
  cheese_anim_f32_t progress; /**< Eased 0..1 clock. */
} cheese_anim_palette_t;

//
//
//

/**
 * @brief Interpolate every palette token between two themes.
 *
 * @param out The interpolated palette.
 * @param a The palette at @p t = 0.
 * @param b The palette at @p t = 1.
 * @param t The blend factor, clamped to `0..1`.
 */
static inline void cheese_anim_palette_lerp(cheese_theme_t *out,
                                            const cheese_theme_t *a,
                                            const cheese_theme_t *b, f32 t) {
  out->background = cheese_color_lerp(a->background, b->background, t);
  out->surface = cheese_color_lerp(a->surface, b->surface, t);
  out->surface_variant =
      cheese_color_lerp(a->surface_variant, b->surface_variant, t);
  out->on_surface = cheese_color_lerp(a->on_surface, b->on_surface, t);
  out->on_surface_variant =
      cheese_color_lerp(a->on_surface_variant, b->on_surface_variant, t);
  out->outline = cheese_color_lerp(a->outline, b->outline, t);
  out->primary = cheese_color_lerp(a->primary, b->primary, t);
  out->on_primary = cheese_color_lerp(a->on_primary, b->on_primary, t);
  out->primary_container =
      cheese_color_lerp(a->primary_container, b->primary_container, t);
  out->on_primary_container =
      cheese_color_lerp(a->on_primary_container, b->on_primary_container, t);
  out->error = cheese_color_lerp(a->error, b->error, t);
  out->on_error = cheese_color_lerp(a->on_error, b->on_error, t);
  out->success = cheese_color_lerp(a->success, b->success, t);
  out->warning = cheese_color_lerp(a->warning, b->warning, t);

  out->radius_sm = f32_lerp(a->radius_sm, b->radius_sm, t);
  out->radius_md = f32_lerp(a->radius_md, b->radius_md, t);
  out->radius_lg = f32_lerp(a->radius_lg, b->radius_lg, t);
  out->space_xs = f32_lerp(a->space_xs, b->space_xs, t);
  out->space_sm = f32_lerp(a->space_sm, b->space_sm, t);
  out->space_md = f32_lerp(a->space_md, b->space_md, t);
  out->space_lg = f32_lerp(a->space_lg, b->space_lg, t);
}

//
//
//

/**
 * @brief Initialise a palette transition, starting on the dark palette.
 *
 * @param palette The state to initialise.
 * @param dark The palette at progress 0.
 * @param light The palette at progress 1.
 * @param duration The crossfade time in seconds; <= 0 snaps.
 * @param ease The easing curve.
 */
static inline void cheese_anim_palette_init(cheese_anim_palette_t *palette,
                                            const cheese_theme_t *dark,
                                            const cheese_theme_t *light,
                                            f32 duration, cheese_ease_t ease) {
  if (!palette || !dark || !light)
    return;

  *palette = (cheese_anim_palette_t){.dark = *dark,
                                     .light = *light,
                                     .current = *dark,
                                     .duration = duration,
                                     .ease = ease};
}

//
//
//

/**
 * @brief Point a palette transition at one end.
 * @details Idempotent: calling it every frame with the same target does
 * nothing, so the crossfade is never restarted mid-flight. A target change
 * starts the timed crossfade from the current blend.
 *
 * @param palette The state.
 * @param light True for the light palette, False for the dark one.
 */
static inline void cheese_anim_palette_set(cheese_anim_palette_t *palette,
                                           b32 light) {
  if (!palette)
    return;

  f32 target = light ? 1.0f : 0.0f;
  if (palette->progress.target != target)
    cheese_anim_f32_transition(&palette->progress, target, palette->duration,
                               palette->ease);
}

//
//
//

/**
 * @brief Advance a palette transition and return the interpolated palette.
 *
 * @param cheese The cheese context.
 * @param palette The state.
 *
 * @return The palette to apply with \ref cheese_theme_apply, or null.
 */
static inline const cheese_theme_t *
cheese_anim_palette_tick(cheese_t *cheese, cheese_anim_palette_t *palette) {
  if (!cheese || !palette)
    return null;

  cheese_anim_f32_tick(cheese, &palette->progress, cheese_delta_time(cheese));
  cheese_anim_palette_lerp(&palette->current, &palette->dark, &palette->light,
                           palette->progress.current);
  return &palette->current;
}

//
//
//

/**
 * @brief One of the two palettes, without any blending.
 *
 * @param palette The state.
 * @param light True for the light palette, False for the dark one.
 *
 * @return The requested palette, or null.
 */
static inline const cheese_theme_t *
cheese_anim_palette_at(const cheese_anim_palette_t *palette, b32 light) {
  if (!palette)
    return null;

  return light ? &palette->light : &palette->dark;
}

//
//
//

/* shortcut: 8 tracked scroll bindings per consumer; raise it when a screen
 * scrolls more views with momentum at once. */
#define CHEESE_ANIM_SCROLL_SLOTS 8

/**
 * @brief Momentum state for one scroll binding.
 * @details One slot eases one binding; the hook claims a slot on first use and
 * the tick releases it two frames after the motion settles.
 */
typedef struct {
  cheese_value_t offset;  /**< The binding this slot drives. */
  b32 used;               /**< Slot holds a binding. */
  u32 last;               /**< Frame the hook last touched it. */
  f32 max;                /**< Largest offset the content allows. */
  f32 written;            /**< The value the tick stored last. */
  cheese_anim_f32_t anim; /**< The eased offset. */
} cheese_anim_scroll_slot_t;

//
//
//

/**
 * @brief Scroll momentum: every scrollable view settles instead of jumping.
 * @details Attach once and tick once per frame. The hook installed on the
 * context records where the wheel or a reveal wants a binding to go and holds
 * the current value, so the motion is drawn by the tick's own ease; a binding
 * written by something else in between (a scrollbar drag, a reveal) snaps the
 * ease to that value instead of fighting it. Reduced motion is the consumer's
 * call: do not attach, and every view jumps as it always did.
 */
typedef struct {
  f32 duration;       /**< Settle time per notch; <= 0 snaps. */
  cheese_ease_t ease; /**< Settle curve. */
  u32 frame;          /**< Frames since the attach. */
  cheese_anim_scroll_slot_t
      slots[CHEESE_ANIM_SCROLL_SLOTS]; /**< Per binding. */
} cheese_anim_scroll_t;

//
//
//

/**
 * @brief Initialise scroll momentum with no tracked bindings.
 *
 * @param scroll The state to initialise.
 * @param duration The settle time in seconds; <= 0 snaps.
 * @param ease The settle curve.
 */
static inline void cheese_anim_scroll_init(cheese_anim_scroll_t *scroll,
                                           f32 duration, cheese_ease_t ease) {
  if (!scroll)
    return;

  *scroll = (cheese_anim_scroll_t){.duration = duration, .ease = ease};
}

//
//
//

/**
 * @brief The slot tracking one binding, claiming a free one if needed.
 *
 * @param scroll The momentum state.
 * @param offset The binding to find.
 *
 * @return The slot, or null when every slot is taken.
 */
static inline cheese_anim_scroll_slot_t *
cheese_anim_scroll_slot(cheese_anim_scroll_t *scroll, cheese_value_t offset) {
  for (u32 i = 0; i < CHEESE_ANIM_SCROLL_SLOTS; i++)
    if (scroll->slots[i].used && scroll->slots[i].offset.state == offset.state)
      return &scroll->slots[i];

  for (u32 i = 0; i < CHEESE_ANIM_SCROLL_SLOTS; i++)
    if (!scroll->slots[i].used)
      return &scroll->slots[i];

  return null;
}

//
//
//

/**
 * @brief The physics hook: record the target and hold the current offset.
 *
 * @param cheese The cheese context.
 * @param offset The binding being driven.
 * @param current The offset the widget displays now.
 * @param desired The offset the wheel asked for.
 * @param max The largest offset the content allows.
 * @param userdata The \ref cheese_anim_scroll_t state.
 *
 * @return The offset to store, which is @p current so the tick owns the motion.
 */
static inline f32 cheese_anim_scroll_hook(cheese_t *cheese,
                                          cheese_value_t offset, f32 current,
                                          f32 desired, f32 max,
                                          void *userdata) {
  cheese_anim_scroll_t *scroll = (cheese_anim_scroll_t *)userdata;
  if (!cheese || !scroll || !offset.state || scroll->duration <= 0.0f)
    return desired;

  cheese_anim_scroll_slot_t *slot = cheese_anim_scroll_slot(scroll, offset);
  if (!slot)
    return desired;

  if (!slot->used) {
    *slot = (cheese_anim_scroll_slot_t){
        .offset = offset, .used = true, .written = current};
    slot->anim.current = current;
    slot->anim.target = current;
  }

  slot->max = max;
  slot->last = scroll->frame;
  slot->anim.current = current;

  if (desired != slot->anim.target)
    cheese_anim_f32_transition(&slot->anim, desired, scroll->duration,
                               scroll->ease);

  return current;
}

//
//
//

/**
 * @brief Install the momentum hook on the context.
 * @details A null state removes the hook, so scrolling jumps again.
 *
 * @param cheese The cheese context.
 * @param scroll The momentum state, or null to detach.
 */
static inline void cheese_anim_scroll_attach(cheese_t *cheese,
                                             cheese_anim_scroll_t *scroll) {
  if (!cheese)
    return;

  cheese_scroll_set_physics(cheese, scroll ? cheese_anim_scroll_hook : null,
                            scroll);
}

//
//
//

/**
 * @brief Advance every tracked binding and store its eased offset.
 * @details Call once per frame before the widgets draw. A binding written by
 * something other than this tick snaps the ease to that value, so a scrollbar
 * drag stays 1:1 and the next wheel notch starts from where the drag ended.
 *
 * @param cheese The cheese context.
 * @param scroll The momentum state.
 */
static inline void cheese_anim_scroll_tick(cheese_t *cheese,
                                           cheese_anim_scroll_t *scroll) {
  if (!cheese || !scroll)
    return;

  scroll->frame++;

  for (u32 i = 0; i < CHEESE_ANIM_SCROLL_SLOTS; i++) {
    cheese_anim_scroll_slot_t *slot = &scroll->slots[i];
    if (!slot->used)
      continue;

    f32 stored = cheese_value_f32(slot->offset);
    if (stored != slot->written) {
      slot->anim.current = stored;
      slot->anim.target = stored;
      slot->anim.elapsed = slot->anim.duration;
      slot->written = stored;
      continue;
    }

    b32 moving =
        cheese_anim_f32_tick(cheese, &slot->anim, cheese_delta_time(cheese));
    f32 value = htils_min(slot->max, htils_max(0.0f, slot->anim.current));
    slot->anim.current = value;
    if (value != slot->written) {
      slot->written = value;
      cheese_value_set_f32(slot->offset, value);
    }

    if (!moving && scroll->frame > slot->last + 2)
      *slot = (cheese_anim_scroll_slot_t){0};
  }
}

//
//
//

/**
 * @brief Overscroll nudge state: a displacement a blocked scroll pushes and the
 * ease pulls back.
 * @details A blocked scroll (a viewport already at its clamp) reports the
 * distance it could not take through \ref cheese_scroll_overscroll. Feeding
 * that into \ref cheese_anim_overscroll_tick moves the content by a fraction of
 * it and eases it back to rest, which is the visible half of the overscroll
 * signal. The motion is a plain translation pushed by the consumer, so it is
 * not layout and not hit testing; it wakes a frame while it moves.
 */
typedef struct {
  cheese_anim_f32_t anim; /**< Displacement in logical px, eased back to 0. */
  f32 gain;               /**< Displacement px per blocked px. */
  f32 limit;              /**< Peak absolute displacement in logical px. */
} cheese_anim_overscroll_t;

//
//
//

/**
 * @brief Initialise overscroll nudge state at rest.
 *
 * @param nudge The state to initialise.
 * @param gain Displacement logical pixels per blocked logical pixels.
 * @param limit Peak absolute displacement in logical pixels.
 * @param speed Exponential ease speed toward rest.
 */
static inline void cheese_anim_overscroll_init(cheese_anim_overscroll_t *nudge,
                                               f32 gain, f32 limit, f32 speed) {
  if (!nudge)
    return;

  cheese_anim_f32_init(&nudge->anim, 0.0f, speed);
  nudge->gain = gain;
  nudge->limit = limit;
}

//
//
//

/**
 * @brief Advance the nudge and return the displacement to draw with.
 * @details A positive @p blocked means the content was pulled past its end, so
 * the displacement goes negative (the content moves up); a negative @p blocked
 * mirrors it. The impulse is added to the current displacement, so holding a
 * scroll against the clamp holds the nudge out. Requests a frame while the
 * nudge moves.
 *
 * @param cheese The cheese context.
 * @param nudge The persistent nudge state.
 * @param blocked Signed distance a clamp refused this frame, logical pixels.
 *
 * @return The displacement in logical pixels to translate the content by.
 */
static inline f32 cheese_anim_overscroll_tick(cheese_t *cheese,
                                              cheese_anim_overscroll_t *nudge,
                                              f32 blocked) {
  if (!cheese || !nudge)
    return 0.0f;

  nudge->anim.target = 0.0f;
  if (blocked != 0.0f) {
    f32 next = nudge->anim.current - blocked * nudge->gain;
    nudge->anim.current = f32_clamp(next, -nudge->limit, nudge->limit);
  }

  cheese_anim_f32_tick(cheese, &nudge->anim, cheese_delta_time(cheese));
  return nudge->anim.current;
}

#endif // !EXAMPLES_ANIMATIONS_H
