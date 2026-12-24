/***********************************/

#include <math.h>

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/math.h>
#include <htils/string.h>

#include <butter/graphics.h>
#include <butter/render.h>
#include <butter/shader.h>
#include <butter/texture.h>
#include <butter/types.h>

#include <cheese/log.h>
#include <cheese/types.h>

#include <cheese/render/draw.h>
#include <cheese/render/font.h>

#include <renderers/butter.h>

/***********************************/

typedef struct {
  f32 x, y;
  f32 u, v;
  f32 r, g, b, a;
} vertex_t;

//
//
//

/**
 * @brief Emit context for one shaped text run drawn by butter.
 */
typedef struct {
  butter_renderer_t *renderer;
  butter_pipeline_t *pipe;
  vertex_t *batch; /**< Contiguous strip while emitting, null while counting. */
  u32 write;       /**< Vertex write cursor into batch. */
  u32 glyphs;      /**< Quads counted or written so far. */
  vertex_t last;   /**< Last vertex written, for the strip join. */
  u32 texture_id;  /**< Atlas texture of the run's first quad. */
} butter_text_emit_t;

//
//
//

#define SRGB_TOE 0.04045f
#define SRGB_SLOPE 12.92f
#define SRGB_OFFSET 0.055f
#define SRGB_SCALE 1.055f
#define SRGB_GAMMA 2.4f

static inline f32 srgb_to_linear(f32 c) {
  return c <= SRGB_TOE ? c / SRGB_SLOPE
                       : powf((c + SRGB_OFFSET) / SRGB_SCALE, SRGB_GAMMA);
}

static inline void unpack_color(u32 color, f32 *r, f32 *g, f32 *b, f32 *a) {
  *r = srgb_to_linear(((color >> 16) & 0xFF) / 255.0f);
  *g = srgb_to_linear(((color >> 8) & 0xFF) / 255.0f);
  *b = srgb_to_linear(((color >> 0) & 0xFF) / 255.0f);
  *a = ((color >> 24) & 0xFF) / 255.0f;
}

typedef struct {
  f32 r, g, b, a;
} butter_rgba_t;

//
//
//

typedef struct {
  f32 region[4];
  f32 extent[2];
  f32 dir[2];
  f32 blur;
  f32 radius[4];
} blur_push_t;

//
//
//

static void butter_renderer_submit(butter_renderer_t *renderer) {
  if (renderer->draw_cmd_count == 0)
    return;

  butter_submit_draws(renderer->butter, renderer->draw_cmds,
                      renderer->draw_cmd_count);
  renderer->draw_cmd_count = 0;
}

static void butter_renderer_queue(butter_renderer_t *renderer,
                                  butter_draw_cmd_t *cmd) {
  if (!renderer || !cmd)
    return;

  if (renderer->clip_stack_depth > 0) {
    cmd->scissor = renderer->clip_stack[renderer->clip_stack_depth - 1];
    cmd->scissor_enabled = true;
  } else {
    cmd->scissor_enabled = false;
  }

  cmd->push_constants = &renderer->active_push;
  cmd->push_constant_size = sizeof(renderer->active_push);

  if (renderer->draw_cmd_count >= renderer->draw_cmd_cap) {
    u64 new_cap = renderer->draw_cmd_cap * 2;
    butter_draw_cmd_t *grown =
        arena_alloc(renderer->arena, butter_draw_cmd_t, new_cap);
    memcpy(grown, renderer->draw_cmds,
           renderer->draw_cmd_count * sizeof(*grown));
    renderer->draw_cmds = grown;
    renderer->draw_cmd_cap = new_cap;
  }
  renderer->draw_cmds[renderer->draw_cmd_count++] = *cmd;
}

static void screen_to_ndc(butter_t *butter, f32 x, f32 y, f32 w, f32 h, f32 *x0,
                          f32 *y0, f32 *x1, f32 *y1) {
  f32 width = (f32)butter->extent.width;
  f32 height = (f32)butter->extent.height;

  if (width == 0 || height == 0) {
    cheese_log_error("Invalid width or height");
    width = 800;
    height = 600;
  }

  *x0 = (x / width) * 2.0f - 1.0f;
  *x1 = ((x + w) / width) * 2.0f - 1.0f;
  *y0 = -((y / height) * 2.0f - 1.0f); // flip Y
  *y1 = -(((y + h) / height) * 2.0f - 1.0f);
}

static void point_to_ndc(butter_t *butter, f32 x, f32 y, f32 *ndc_x,
                         f32 *ndc_y) {
  f32 width = (f32)butter->extent.width;
  f32 height = (f32)butter->extent.height;
  if (width == 0)
    width = 800;
  if (height == 0)
    height = 600;
  *ndc_x = (x / width) * 2.0f - 1.0f;
  *ndc_y = -((y / height) * 2.0f - 1.0f);
}

//
//
//

/**
 * @brief Transform a device-space rect by the active transform and take its
 * axis-aligned bound.
 *
 * @details Rotation is approximated by the bounding box; translation and
 * scaling are exact.
 *
 * @param renderer The butter adapter.
 * @param x,y The rect's top-left corner in device pixels.
 * @param w,h The rect's size in device pixels.
 * @param out_x,out_y The transformed top-left corner.
 * @param out_w,out_h The transformed size.
 */
static void butter_rect_transform(butter_renderer_t *renderer, f32 x, f32 y,
                                  f32 w, f32 h, f32 *out_x, f32 *out_y,
                                  f32 *out_w, f32 *out_h) {
  const f32 *m = renderer->active_push.transform.m;
  f32 xs[4] = {x, x + w, x + w, x};
  f32 ys[4] = {y, y, y + h, y + h};
  f32 min_x = 0.0f, min_y = 0.0f, max_x = 0.0f, max_y = 0.0f;

  for (u32 i = 0; i < 4; i++) {
    f32 px = m[0] * xs[i] + m[2] * ys[i] + m[4];
    f32 py = m[1] * xs[i] + m[3] * ys[i] + m[5];
    if (i == 0) {
      min_x = max_x = px;
      min_y = max_y = py;
    } else {
      if (px < min_x)
        min_x = px;
      if (px > max_x)
        max_x = px;
      if (py < min_y)
        min_y = py;
      if (py > max_y)
        max_y = py;
    }
  }

  *out_x = min_x;
  *out_y = min_y;
  *out_w = max_x - min_x;
  *out_h = max_y - min_y;
}

//
//
//

static void butter_draw_rect_gradient(void *userdata, cheese_corners_t radius,
                                      f32 x, f32 y, f32 w, f32 h,
                                      cheese_gradient_t colors) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  butter_t *butter = renderer->butter;

  butter_rgba_t tl_c, tr_c, bl_c, br_c;
  unpack_color(colors.top_left, &tl_c.r, &tl_c.g, &tl_c.b, &tl_c.a);
  unpack_color(colors.top_right, &tr_c.r, &tr_c.g, &tr_c.b, &tr_c.a);
  unpack_color(colors.bottom_left, &bl_c.r, &bl_c.g, &bl_c.b, &bl_c.a);
  unpack_color(colors.bottom_right, &br_c.r, &br_c.g, &br_c.b, &br_c.a);

  f32 tl = radius.top_left > 0 ? radius.top_left : 0.0f;
  f32 tr = radius.top_right > 0 ? radius.top_right : 0.0f;
  f32 br = radius.bottom_right > 0 ? radius.bottom_right : 0.0f;
  f32 bl = radius.bottom_left > 0 ? radius.bottom_left : 0.0f;

  f32 sc = 1.0f;
  if (tl + tr > w && tl + tr > 0)
    sc = htils_min(sc, w / (tl + tr));
  if (bl + br > w && bl + br > 0)
    sc = htils_min(sc, w / (bl + br));
  if (tl + bl > h && tl + bl > 0)
    sc = htils_min(sc, h / (tl + bl));
  if (tr + br > h && tr + br > 0)
    sc = htils_min(sc, h / (tr + br));

  tl *= sc;
  tr *= sc;
  bl *= sc;
  br *= sc;

  b32 rounded = tl > 0.0f || tr > 0.0f || br > 0.0f || bl > 0.0f;

  // The opaque twin skips the fragment's coverage alpha, so only a flat,
  // unclipped fill may take it.
  b32 no_blend = !rounded && tl_c.a >= 0.999f && tr_c.a >= 0.999f &&
                 bl_c.a >= 0.999f && br_c.a >= 0.999f &&
                 renderer->active_push.clip.rect[2] <= 0.0f;

  butter_allocation_t alloc =
      butter_alloc_vertices(butter, 4, sizeof(vertex_t));
  if (!alloc.mapped) {
    cheese_log_error("Failed to allocate vertex buffer for draw_rect");
    return;
  }

  if (rounded) {
    // Queued draws read the push block at submit time, so freeze the batch
    // before and after this rect writes the fill slice.
    butter_renderer_submit(renderer);

    f32 tx, ty, tw, th;
    butter_rect_transform(renderer, x, y, w, h, &tx, &ty, &tw, &th);

    const f32 *m = renderer->active_push.transform.m;
    f32 sx = sqrtf(m[0] * m[0] + m[1] * m[1]);
    f32 sy = sqrtf(m[2] * m[2] + m[3] * m[3]);
    f32 scale = sx < sy ? sx : sy;
    f32 limit = htils_min(tw, th) * 0.5f;

    butter_fill_push_t fill = {0};
    fill.rect[0] = tx;
    fill.rect[1] = ty;
    fill.rect[2] = tw;
    fill.rect[3] = th;
    fill.radii[0] = htils_min(tl * scale, limit);
    fill.radii[1] = htils_min(tr * scale, limit);
    fill.radii[2] = htils_min(bl * scale, limit);
    fill.radii[3] = htils_min(br * scale, limit);
    renderer->active_push.fill = fill;
  }

  f32 x0, y0, x1, y1;

  // A quad on the exact bounds drops the outward half of an edge's coverage
  // ramp, so a rounded fill is drawn 1 px larger and the SDF discards the rest.
  f32 pad = rounded ? 1.0f : 0.0f;
  screen_to_ndc(butter, x - pad, y - pad, w + pad * 2.0f, h + pad * 2.0f, &x0,
                &y0, &x1, &y1);
  vertex_t *v = alloc.mapped;
  v[0] = (vertex_t){x0, y0, 0, 0, tl_c.r, tl_c.g, tl_c.b, tl_c.a};
  v[1] = (vertex_t){x1, y0, 1, 0, tr_c.r, tr_c.g, tr_c.b, tr_c.a};
  v[2] = (vertex_t){x0, y1, 0, 1, bl_c.r, bl_c.g, bl_c.b, bl_c.a};
  v[3] = (vertex_t){x1, y1, 1, 1, br_c.r, br_c.g, br_c.b, br_c.a};

  butter_draw_cmd_t cmd = {0};
  cmd.pipeline =
      no_blend ? renderer->solid_opaque_pipeline : renderer->solid_pipeline;
  cmd.vertex_count = 4;
  cmd.vertex_buffer = alloc.buffer;
  cmd.vertex_offset = alloc.offset;
  butter_renderer_queue(renderer, &cmd);

  if (rounded) {
    butter_renderer_submit(renderer);
    renderer->active_push.fill = (butter_fill_push_t){0};
  }
}

static void butter_draw_rect(void *userdata, cheese_corners_t radius, f32 x,
                             f32 y, f32 w, f32 h, cheese_color_t color) {
  butter_draw_rect_gradient(userdata, radius, x, y, w, h,
                            (cheese_gradient_t){color, color, color, color});
}

//
//
//

static void butter_draw_rect_stroke(void *userdata, f32 x, f32 y, f32 w, f32 h,
                                    cheese_corners_t radius, f32 width,
                                    cheese_color_t color) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  butter_t *butter = renderer->butter;

  if (width <= 0.0f || w <= 0.0f || h <= 0.0f)
    return;

  f32 r, g, b, a;
  unpack_color(color, &r, &g, &b, &a);

  butter_allocation_t alloc =
      butter_alloc_vertices(butter, 4, sizeof(vertex_t));
  if (!alloc.mapped) {
    cheese_log_error("Failed to allocate vertex buffer for draw_rect_stroke");
    return;
  }

  butter_renderer_submit(renderer);

  f32 tx, ty, tw, th;
  butter_rect_transform(renderer, x, y, w, h, &tx, &ty, &tw, &th);

  const f32 *m = renderer->active_push.transform.m;
  f32 sx = sqrtf(m[0] * m[0] + m[1] * m[1]);
  f32 sy = sqrtf(m[2] * m[2] + m[3] * m[3]);
  f32 scale = sx < sy ? sx : sy;
  f32 limit = (tw < th ? tw : th) * 0.5f;

  butter_fill_push_t fill = {0};
  fill.rect[0] = tx;
  fill.rect[1] = ty;
  fill.rect[2] = tw;
  fill.rect[3] = th;
  fill.radii[0] = htils_min(radius.top_left * scale, limit);
  fill.radii[1] = htils_min(radius.top_right * scale, limit);
  fill.radii[2] = htils_min(radius.bottom_left * scale, limit);
  fill.radii[3] = htils_min(radius.bottom_right * scale, limit);
  fill.params[0] = 3.0f;
  fill.params[1] = width * scale;
  renderer->active_push.fill = fill;

  f32 x0, y0, x1, y1;

  // The quad has to reach past the box or the outer edge's coverage ramp has
  // no pixels to land in; the SDF discards everything outside the ring.
  screen_to_ndc(butter, tx - 1.0f, ty - 1.0f, tw + 2.0f, th + 2.0f, &x0, &y0,
                &x1, &y1);

  vertex_t *v = alloc.mapped;
  v[0] = (vertex_t){x0, y0, 0, 0, r, g, b, a};
  v[1] = (vertex_t){x1, y0, 1, 0, r, g, b, a};
  v[2] = (vertex_t){x0, y1, 0, 1, r, g, b, a};
  v[3] = (vertex_t){x1, y1, 1, 1, r, g, b, a};

  butter_draw_cmd_t cmd = {0};
  cmd.pipeline = renderer->solid_pipeline;
  cmd.vertex_count = 4;
  cmd.vertex_buffer = alloc.buffer;
  cmd.vertex_offset = alloc.offset;
  butter_renderer_queue(renderer, &cmd);

  butter_renderer_submit(renderer);
  renderer->active_push.fill = (butter_fill_push_t){0};
}

//
//
//

/**
 * @brief Draw a soft shadow as one quad through the shadow shader.
 *
 * @details For an outer shadow the quad covers the surface box expanded by
 * the blur and spread, and the fragment stage evaluates the box's rounded-rect
 * distance to fade the alpha over the blur width with a Gaussian profile,
 * discarding the interior. For an inset shadow the quad covers the surface box
 * itself and the shader's rect is the eroded, offset hole whose interior fades
 * to clear toward the centre; the core's rounded clip trims the outside. The
 * transform is applied to the SDF box and folded into the radius/blur scale,
 * matching the rect path.
 *
 * @param userdata The butter adapter.
 * @param x,y The box's top-left corner in device pixels.
 * @param w,h The box's size in device pixels.
 * @param radius The box's corner radii.
 * @param color The shadow color, already alpha-scaled by the frame.
 * @param blur The falloff width in device pixels.
 * @param spread The outer box growth or inset hole erosion, device pixels.
 * @param offset_x,offset_y The shadow's offset from the box.
 * @param mode Outer or inset.
 */
static void butter_draw_shadow(void *userdata, f32 x, f32 y, f32 w, f32 h,
                               cheese_corners_t radius, cheese_color_t color,
                               f32 blur, f32 spread, f32 offset_x, f32 offset_y,
                               cheese_shadow_mode_t mode) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  butter_t *butter = renderer->butter;

  if (!butter_pipeline_valid(renderer->shadow_pipeline))
    return;

  // Queued draws point at the shared push block, so freeze them before the
  // shadow slice changes. Submitting the shadow at once keeps a later shadow
  // from overwriting its push data.
  butter_renderer_submit(renderer);

  const f32 *m = renderer->active_push.transform.m;
  f32 sx = sqrtf(m[0] * m[0] + m[1] * m[1]);
  f32 sy = sqrtf(m[2] * m[2] + m[3] * m[3]);
  f32 scale = sx < sy ? sx : sy;

  butter_shadow_push_t shadow = {0};
  f32 qx, qy, qw, qh;

  if (mode == CHEESE_SHADOW_INSET) {
    f32 hw = w - spread * 2.0f;
    f32 hh = h - spread * 2.0f;
    if (hw > 0.0f && hh > 0.0f) {
      f32 hx = x + spread + offset_x;
      f32 hy = y + spread + offset_y;
      butter_rect_transform(renderer, hx, hy, hw, hh, &shadow.rect[0],
                            &shadow.rect[1], &shadow.rect[2], &shadow.rect[3]);
      shadow.radii[0] = htils_max(radius.top_left - spread, 0.0f) * scale;
      shadow.radii[1] = htils_max(radius.top_right - spread, 0.0f) * scale;
      shadow.radii[2] = htils_max(radius.bottom_left - spread, 0.0f) * scale;
      shadow.radii[3] = htils_max(radius.bottom_right - spread, 0.0f) * scale;
      shadow.mode = 1.0f;
    } else {
      // The spread consumed the whole box, so it is shadow edge to edge.
      butter_rect_transform(renderer, x, y, w, h, &shadow.rect[0],
                            &shadow.rect[1], &shadow.rect[2], &shadow.rect[3]);
      shadow.mode = 2.0f;
    }
    shadow.blur = blur * scale;
    shadow.spread = 0.0f;
    qx = x - 1.0f;
    qy = y - 1.0f;
    qw = w + 2.0f;
    qh = h + 2.0f;
  } else {
    // The SDF box is the surface's own rect, so the discard removes the shadow
    // under the surface; the offset shifts the quad instead, which reads as an
    // offset shadow without a dead band between the surface and its shadow.
    butter_rect_transform(renderer, x, y, w, h, &shadow.rect[0],
                          &shadow.rect[1], &shadow.rect[2], &shadow.rect[3]);
    shadow.radii[0] = htils_max(radius.top_left, 0.0f) * scale;
    shadow.radii[1] = htils_max(radius.top_right, 0.0f) * scale;
    shadow.radii[2] = htils_max(radius.bottom_left, 0.0f) * scale;
    shadow.radii[3] = htils_max(radius.bottom_right, 0.0f) * scale;
    shadow.blur = blur * scale;
    shadow.spread = spread * scale;
    shadow.mode = 0.0f;
    f32 pad = blur + (spread > 0.0f ? spread : 0.0f) + 2.0f;
    qx = x + offset_x - pad;
    qy = y + offset_y - pad;
    qw = w + pad * 2.0f;
    qh = h + pad * 2.0f;
  }
  renderer->active_push.shadow = shadow;

  butter_allocation_t alloc =
      butter_alloc_vertices(butter, 4, sizeof(vertex_t));
  if (!alloc.mapped) {
    cheese_log_error("Failed to allocate vertex buffer for draw_shadow");
    return;
  }

  f32 x0, y0, x1, y1;
  screen_to_ndc(butter, qx, qy, qw, qh, &x0, &y0, &x1, &y1);

  butter_rgba_t c;
  unpack_color(color, &c.r, &c.g, &c.b, &c.a);
  vertex_t *v = alloc.mapped;
  v[0] = (vertex_t){x0, y0, 0, 0, c.r, c.g, c.b, c.a};
  v[1] = (vertex_t){x1, y0, 1, 0, c.r, c.g, c.b, c.a};
  v[2] = (vertex_t){x0, y1, 0, 1, c.r, c.g, c.b, c.a};
  v[3] = (vertex_t){x1, y1, 1, 1, c.r, c.g, c.b, c.a};

  butter_draw_cmd_t cmd = {0};
  cmd.pipeline = renderer->shadow_pipeline;
  cmd.vertex_count = 4;
  cmd.vertex_buffer = alloc.buffer;
  cmd.vertex_offset = alloc.offset;
  butter_renderer_queue(renderer, &cmd);

  butter_renderer_submit(renderer);
}

//
//
//

static void butter_draw_triangles(void *userdata,
                                  const cheese_vertex_t *vertices, u32 count) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  if (!renderer || !vertices || count == 0)
    return;

  butter_allocation_t alloc =
      butter_alloc_vertices(renderer->butter, count, sizeof(vertex_t));
  if (!alloc.mapped) {
    cheese_log_error("Failed to allocate vertices for triangle batch");
    return;
  }

  vertex_t *v = alloc.mapped;
  for (u32 i = 0; i < count; i++) {
    f32 nx, ny, r, g, b, a;
    point_to_ndc(renderer->butter, vertices[i].x, vertices[i].y, &nx, &ny);
    unpack_color(vertices[i].color, &r, &g, &b, &a);
    v[i] = (vertex_t){nx, ny, 0, 0, r, g, b, a};
  }

  butter_draw_cmd_t cmd = {0};
  cmd.pipeline = renderer->triangle_pipeline;
  cmd.vertex_count = count;
  cmd.vertex_buffer = alloc.buffer;
  cmd.vertex_offset = alloc.offset;
  butter_renderer_queue(renderer, &cmd);
}

static void butter_draw_quad_textured(void *userdata, f32 x, f32 y, f32 w,
                                      f32 h, f32 u0, f32 v0, f32 u1, f32 v1,
                                      u32 texture_id, cheese_color_t color,
                                      butter_pipeline_t *pipeline) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  butter_t *butter = renderer->butter;

  f32 r, g, b, a;
  unpack_color(color, &r, &g, &b, &a);

  butter_allocation_t alloc =
      butter_alloc_vertices(butter, 4, sizeof(vertex_t));
  if (!alloc.mapped) {
    cheese_log_error("Failed to allocate vertex buffer for draw_quad_textured");
    return;
  }

  f32 x0, y0, x1, y1;
  screen_to_ndc(butter, x, y, w, h, &x0, &y0, &x1, &y1);

  vertex_t *vertices = alloc.mapped;
  vertices[0] = (vertex_t){x0, y0, u0, v0, r, g, b, a};
  vertices[1] = (vertex_t){x1, y0, u1, v0, r, g, b, a};
  vertices[2] = (vertex_t){x0, y1, u0, v1, r, g, b, a};
  vertices[3] = (vertex_t){x1, y1, u1, v1, r, g, b, a};

  butter_draw_cmd_t cmd = {0};
  cmd.pipeline = pipeline ? pipeline : renderer->textured_pipeline;
  cmd.vertex_buffer = alloc.buffer;
  cmd.vertex_offset = alloc.offset;
  cmd.vertex_count = 4;
  cmd.texture_id = texture_id;

  butter_renderer_queue(renderer, &cmd);
}

static void butter_draw_texture(void *userdata, f32 x, f32 y, f32 w, f32 h,
                                u32 texture_id, cheese_color_t color) {
  // cheese_log_debug("Drawing texture with id %d", texture_id);
  butter_draw_quad_textured(userdata, x, y, w, h, 0, 0, 1, 1, texture_id, color,
                            null);
}

static void butter_draw_line(void *userdata, f32 x1, f32 y1, f32 x2, f32 y2,
                             f32 thickness, cheese_color_t color) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  butter_t *butter = renderer->butter;

  f32 r, g, b, a;
  unpack_color(color, &r, &g, &b, &a);

  f32 len = sqrtf((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1));
  if (len < 0.0001f) {
    cheese_log_error("Degenerate draw_line");
    return;
  }

  f32 half_thickness = htils_max(thickness * 0.5f, 0.5f);
  f32 pad = half_thickness + 1.0f;

  butter_allocation_t alloc =
      butter_alloc_vertices(butter, 4, sizeof(vertex_t));
  if (!alloc.mapped) {
    cheese_log_error("Failed to allocate vertex buffer for draw_line");
    return;
  }

  butter_renderer_submit(renderer);

  f32 ax, ay, bx, by, aw, ah;
  butter_rect_transform(renderer, x1, y1, 0.0f, 0.0f, &ax, &ay, &aw, &ah);
  butter_rect_transform(renderer, x2, y2, 0.0f, 0.0f, &bx, &by, &aw, &ah);

  const f32 *m = renderer->active_push.transform.m;
  f32 sx = sqrtf(m[0] * m[0] + m[1] * m[1]);
  f32 sy = sqrtf(m[2] * m[2] + m[3] * m[3]);
  f32 scale = sx < sy ? sx : sy;

  butter_fill_push_t fill = {0};
  fill.rect[0] = ax;
  fill.rect[1] = ay;
  fill.rect[2] = bx;
  fill.rect[3] = by;
  fill.radii[0] = half_thickness * scale;
  fill.params[0] = 1.0f;
  renderer->active_push.fill = fill;

  f32 left = htils_min(x1, x2) - pad;
  f32 top = htils_min(y1, y2) - pad;
  f32 right = htils_max(x1, x2) + pad;
  f32 bottom = htils_max(y1, y2) + pad;

  f32 x0, y0, x3, y3;
  screen_to_ndc(butter, left, top, right - left, bottom - top, &x0, &y0, &x3,
                &y3);

  vertex_t *v = alloc.mapped;
  v[0] = (vertex_t){x0, y0, 0, 0, r, g, b, a};
  v[1] = (vertex_t){x3, y0, 1, 0, r, g, b, a};
  v[2] = (vertex_t){x0, y3, 0, 1, r, g, b, a};
  v[3] = (vertex_t){x3, y3, 1, 1, r, g, b, a};

  butter_draw_cmd_t cmd = {0};
  cmd.pipeline = renderer->solid_pipeline;
  cmd.vertex_count = 4;
  cmd.vertex_buffer = alloc.buffer;
  cmd.vertex_offset = alloc.offset;
  butter_renderer_queue(renderer, &cmd);

  butter_renderer_submit(renderer);
  renderer->active_push.fill = (butter_fill_push_t){0};
}

//
//
//

/**
 * @brief Draw one convex arc segment through the solid shader's arc mode.
 *
 * @details The sweep must stay inside a half turn: the fragment stage clips it
 * with two half-planes, which can only select the short way round. The caller
 * normalizes the angles and owns the chunking; this function only scales the
 * center, radius and thickness into device space and emits one quad.
 *
 * @param renderer The butter renderer.
 * @param cx,cy The arc's center in logical pixels.
 * @param radius The arc's outer radius in logical pixels.
 * @param start_angle The sweep's start, in radians.
 * @param end_angle The sweep's end, in radians.
 * @param thickness The ring thickness in logical pixels; zero fills the sector.
 * @param r,g,b,a The color, already unpacked.
 */
static void butter_draw_arc_segment(butter_renderer_t *renderer, f32 cx, f32 cy,
                                    f32 radius, f32 start_angle, f32 end_angle,
                                    f32 thickness, f32 r, f32 g, f32 b, f32 a) {
  butter_t *butter = renderer->butter;

  f32 reach = radius + thickness + 1.0f;
  butter_allocation_t alloc =
      butter_alloc_vertices(butter, 4, sizeof(vertex_t));
  if (!alloc.mapped) {
    cheese_log_error("Failed to allocate vertex buffer for draw_arc");
    return;
  }

  butter_renderer_submit(renderer);

  f32 dcx, dcy, dw, dh;
  butter_rect_transform(renderer, cx, cy, 0.0f, 0.0f, &dcx, &dcy, &dw, &dh);

  const f32 *m = renderer->active_push.transform.m;
  f32 sx = sqrtf(m[0] * m[0] + m[1] * m[1]);
  f32 sy = sqrtf(m[2] * m[2] + m[3] * m[3]);
  f32 scale = sx < sy ? sx : sy;

  butter_fill_push_t fill = {0};
  fill.rect[0] = dcx;
  fill.rect[1] = dcy;
  fill.rect[2] = radius * scale;
  fill.rect[3] = thickness * scale;
  fill.radii[0] = start_angle;
  fill.radii[1] = end_angle;
  fill.params[0] = 2.0f;
  renderer->active_push.fill = fill;

  f32 x0, y0, x1, y1;
  screen_to_ndc(butter, cx - reach, cy - reach, reach * 2.0f, reach * 2.0f, &x0,
                &y0, &x1, &y1);

  vertex_t *v = alloc.mapped;
  v[0] = (vertex_t){x0, y0, 0, 0, r, g, b, a};
  v[1] = (vertex_t){x1, y0, 1, 0, r, g, b, a};
  v[2] = (vertex_t){x0, y1, 0, 1, r, g, b, a};
  v[3] = (vertex_t){x1, y1, 1, 1, r, g, b, a};

  butter_draw_cmd_t cmd = {0};
  cmd.pipeline = renderer->solid_pipeline;
  cmd.vertex_count = 4;
  cmd.vertex_buffer = alloc.buffer;
  cmd.vertex_offset = alloc.offset;
  butter_renderer_queue(renderer, &cmd);

  butter_renderer_submit(renderer);
  renderer->active_push.fill = (butter_fill_push_t){0};
}

//
//
//

static void butter_draw_arc(void *userdata, f32 cx, f32 cy, f32 radius,
                            f32 start_angle, f32 end_angle, f32 thickness,
                            cheese_color_t color) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;

  f32 r, g, b, a;
  unpack_color(color, &r, &g, &b, &a);

  const f32 tau = 6.28318530718f;
  start_angle = fmodf(start_angle, tau);
  end_angle = fmodf(end_angle, tau);
  while (start_angle >= end_angle)
    end_angle += tau;

  f32 sweep = end_angle - start_angle;
  if (sweep <= 0.0f || radius <= 0.0f) {
    cheese_log_error("Invalid draw_arc");
    return;
  }

  // The shader's two half-planes select the short way round, so a wide sweep
  // goes out as quarter-turn segments that overlap a hair to hide their caps.
  const f32 chunk = tau * 0.25f;
  if (sweep <= chunk || sweep >= tau - 0.001f) {
    butter_draw_arc_segment(renderer, cx, cy, radius, start_angle, end_angle,
                            thickness, r, g, b, a);
    return;
  }

  u32 parts = (u32)ceilf(sweep / chunk);
  f32 step = sweep / (f32)parts;
  for (u32 i = 0; i < parts; i++) {
    f32 from = start_angle + step * (f32)i;
    f32 to = from + step + (i + 1 < parts ? 0.02f : 0.0f);
    butter_draw_arc_segment(renderer, cx, cy, radius, from, to, thickness, r, g,
                            b, a);
  }
}

//
//
//

static void butter_count_glyph(void *userdata,
                               const cheese_glyph_quad_t *quad) {
  butter_text_emit_t *emit = (butter_text_emit_t *)userdata;
  (void)quad;
  emit->glyphs++;
}

//
//
//

static void butter_batch_glyph(void *userdata,
                               const cheese_glyph_quad_t *quad) {
  butter_text_emit_t *emit = (butter_text_emit_t *)userdata;

  f32 r, g, b, a;
  unpack_color(quad->color, &r, &g, &b, &a);

  f32 x0, y0, x1, y1;
  screen_to_ndc(emit->renderer->butter, quad->x, quad->y, quad->w, quad->h, &x0,
                &y0, &x1, &y1);

  vertex_t v0 = {x0, y0, quad->u0, quad->v0, r, g, b, a};
  vertex_t v1 = {x1, y0, quad->u1, quad->v0, r, g, b, a};
  vertex_t v2 = {x0, y1, quad->u0, quad->v1, r, g, b, a};
  vertex_t v3 = {x1, y1, quad->u1, quad->v1, r, g, b, a};

  if (emit->glyphs == 0)
    emit->texture_id = quad->texture_id;
  else {
    emit->batch[emit->write++] = emit->last;
    emit->batch[emit->write++] = v0;
  }

  vertex_t *out = emit->batch + emit->write;
  out[0] = v0;
  out[1] = v1;
  out[2] = v2;
  out[3] = v3;
  emit->write += 4;
  emit->last = v3;
  emit->glyphs++;
}

static void butter_draw_text(void *userdata, f32 x, f32 y, const string *text,
                             cheese_font_t *font, cheese_color_t color,
                             f32 scale) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  if (!font || !text || text->len == 0) {
    cheese_log_error("Invalid text or font");
    return;
  }

  b32 sdf = false;
  if (!cheese_font_active_atlas(font, null, &sdf)) {
    cheese_log_info("Font atlas not ready or dirty, rebuilding next frame");
    return;
  }

  butter_text_emit_t emit = {
      .renderer = renderer,
      .pipe = sdf ? renderer->sdf_pipeline : null,
  };

  cheese_font_shape_run(font, text, x, y, scale, color, butter_count_glyph,
                        &emit);
  if (emit.glyphs == 0)
    return;

  u32 vcount = emit.glyphs * 6 - 2;
  butter_allocation_t alloc =
      butter_alloc_vertices(renderer->butter, vcount, sizeof(vertex_t));
  if (!alloc.mapped) {
    cheese_log_error("Failed to allocate vertex buffer for draw_text");
    return;
  }

  emit.batch = alloc.mapped;
  emit.write = 0;
  emit.glyphs = 0;
  cheese_font_shape_run(font, text, x, y, scale, color, butter_batch_glyph,
                        &emit);
  if (emit.glyphs == 0)
    return;

  butter_draw_cmd_t cmd = {0};
  cmd.pipeline = emit.pipe ? emit.pipe : renderer->textured_pipeline;
  cmd.vertex_buffer = alloc.buffer;
  cmd.vertex_offset = alloc.offset;
  cmd.vertex_count = emit.write;
  cmd.texture_id = emit.texture_id;

  butter_renderer_queue(renderer, &cmd);
}

/**
 * @brief Intersect a clip rect with the current scissor and store the result.
 *
 * @param renderer The butter adapter.
 * @param rect The rect to intersect in place.
 */
static void butter_clip_intersect(butter_renderer_t *renderer,
                                  vk_rect2d_t *rect) {
  if (renderer->clip_stack_depth == 0)
    return;

  vk_rect2d_t parent = renderer->clip_stack[renderer->clip_stack_depth - 1];
  i32 x1 = htils_max(rect->offset.x, parent.offset.x);
  i32 y1 = htils_max(rect->offset.y, parent.offset.y);
  i32 x2 = htils_min(rect->offset.x + (i32)rect->extent.width,
                     parent.offset.x + (i32)parent.extent.width);
  i32 y2 = htils_min(rect->offset.y + (i32)rect->extent.height,
                     parent.offset.y + (i32)parent.extent.height);

  if (x1 >= x2 || y1 >= y2) {
    *rect = (vk_rect2d_t){0};
  } else {
    rect->offset.x = x1;
    rect->offset.y = y1;
    rect->extent.width = (u32)(x2 - x1);
    rect->extent.height = (u32)(y2 - y1);
  }
}

//
//
//

/**
 * @brief Transform a device-space rect by the active transform and take its
 * axis-aligned bound.
 *
 * @details The result is floored/ceiled to whole device pixels. Rotation is
 * approximated by the bounding box; translation and scaling are exact.
 *
 * @param renderer The butter adapter.
 * @param x,y The rect's top-left corner in device pixels.
 * @param w,h The rect's size in device pixels.
 * @param out_x,out_y The transformed top-left corner.
 * @param out_w,out_h The transformed size.
 */
static void butter_clip_transform(butter_renderer_t *renderer, f32 x, f32 y,
                                  f32 w, f32 h, f32 *out_x, f32 *out_y,
                                  f32 *out_w, f32 *out_h) {
  f32 tx, ty, tw, th;
  butter_rect_transform(renderer, x, y, w, h, &tx, &ty, &tw, &th);

  *out_x = floorf(tx);
  *out_y = floorf(ty);
  *out_w = ceilf(tx + tw) - *out_x;
  *out_h = ceilf(ty + th) - *out_y;
}

//
//
//

/**
 * @brief Push a rectangular clip (scissor).
 * @details Rounded clipping is off for this entry; the fragment stage sees a
 * zeroed clip block.
 *
 * @param userdata The butter adapter.
 * @param x,y The clip rect's top-left corner in device pixels.
 * @param w,h The clip rect's size in device pixels.
 */
static void butter_push_clip(void *userdata, f32 x, f32 y, f32 w, f32 h) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  if (renderer->clip_stack_depth >= 32) {
    cheese_log_error("Maximum clip stack depth reached");
    return;
  }

  f32 tx, ty, tw, th;
  butter_clip_transform(renderer, x, y, w, h, &tx, &ty, &tw, &th);

  vk_rect2d_t rect = {0};
  rect.offset.x = (i32)tx;
  rect.offset.y = (i32)ty;
  rect.extent.width = (u32)(tw > 0.0f ? tw : 0.0f);
  rect.extent.height = (u32)(th > 0.0f ? th : 0.0f);
  butter_clip_intersect(renderer, &rect);

  renderer->clip_stack[renderer->clip_stack_depth] = rect;
  renderer->clip_rounded[renderer->clip_stack_depth] = false;
  renderer->clip_stack_depth++;
}

//
//
//

/**
 * @brief Push a rounded clip.
 * @details The scissor is the intersected bounding rect; the fragment shaders
 * discard fragments outside the rounded rect. The innermost rounded clip is
 * the active one, so nested rounded clips approximate rather than combine.
 * Queued draws are submitted first because they carry a pointer to the active
 * push block.
 *
 * @param userdata The butter adapter.
 * @param x,y The clip rect's top-left corner in device pixels.
 * @param w,h The clip rect's size in device pixels.
 * @param radius The per-corner radii in device pixels.
 */
static void butter_push_clip_rounded(void *userdata, f32 x, f32 y, f32 w, f32 h,
                                     cheese_corners_t radius) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  if (renderer->clip_stack_depth >= 32) {
    cheese_log_error("Maximum clip stack depth reached");
    return;
  }

  butter_renderer_submit(renderer);

  f32 tx, ty, tw, th;
  butter_clip_transform(renderer, x, y, w, h, &tx, &ty, &tw, &th);

  vk_rect2d_t rect = {0};
  rect.offset.x = (i32)tx;
  rect.offset.y = (i32)ty;
  rect.extent.width = (u32)(tw > 0.0f ? tw : 0.0f);
  rect.extent.height = (u32)(th > 0.0f ? th : 0.0f);
  butter_clip_intersect(renderer, &rect);

  const f32 *m = renderer->active_push.transform.m;
  f32 sx = sqrtf(m[0] * m[0] + m[1] * m[1]);
  f32 sy = sqrtf(m[2] * m[2] + m[3] * m[3]);
  f32 radius_scale = sx < sy ? sx : sy;

  butter_clip_push_t push = {0};
  push.rect[0] = tx;
  push.rect[1] = ty;
  push.rect[2] = tw;
  push.rect[3] = th;
  push.radii[0] = htils_max(radius.top_left, 0.0f) * radius_scale;
  push.radii[1] = htils_max(radius.top_right, 0.0f) * radius_scale;
  push.radii[2] = htils_max(radius.bottom_left, 0.0f) * radius_scale;
  push.radii[3] = htils_max(radius.bottom_right, 0.0f) * radius_scale;

  u32 depth = renderer->clip_stack_depth;
  renderer->clip_stack[depth] = rect;
  renderer->clip_rounded[depth] = true;
  renderer->clip_push_stack[depth] = push;
  renderer->active_push.clip = push;
  renderer->clip_stack_depth++;
}

//
//
//

/**
 * @brief Pop the current clip.
 * @details Rectangular clips only pop the scissor. A rounded clip submits the
 * queued draws first, then restores the nearest rounded clip below it (or
 * clears the clip block).
 *
 * @param userdata The butter adapter.
 */
static void butter_pop_clip(void *userdata) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  if (renderer->clip_stack_depth == 0)
    return;

  u32 top = renderer->clip_stack_depth - 1;
  if (!renderer->clip_rounded[top]) {
    renderer->clip_stack_depth--;
    return;
  }

  butter_renderer_submit(renderer);
  renderer->clip_stack_depth--;

  renderer->active_push.clip = (butter_clip_push_t){0};
  for (u32 i = renderer->clip_stack_depth; i > 0; i--) {
    if (renderer->clip_rounded[i - 1]) {
      renderer->active_push.clip = renderer->clip_push_stack[i - 1];
      break;
    }
  }
}

//
//
//

/**
 * @brief Publish a transform for subsequent geometry.
 *
 * @details Queued draws are submitted first because they carry a pointer to
 * the active push block. The matrix is in device pixels; the core already
 * scaled its translation by the content scale. Blur and composite passes are
 * screen-space and ignore it.
 *
 * @param userdata The butter adapter.
 * @param transform The device-space 2x3 affine.
 */
static void butter_set_transform(void *userdata, cheese_transform_t transform) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  if (!renderer)
    return;

  butter_renderer_submit(renderer);

  renderer->active_push.transform.m[0] = transform.a;
  renderer->active_push.transform.m[1] = transform.b;
  renderer->active_push.transform.m[2] = transform.c;
  renderer->active_push.transform.m[3] = transform.d;
  renderer->active_push.transform.m[4] = transform.e;
  renderer->active_push.transform.m[5] = transform.f;

  f32 width = renderer->butter ? (f32)renderer->butter->extent.width : 0.0f;
  f32 height = renderer->butter ? (f32)renderer->butter->extent.height : 0.0f;
  if (width <= 0.0f)
    width = 800.0f;
  if (height <= 0.0f)
    height = 600.0f;
  renderer->active_push.transform.viewport[0] = width;
  renderer->active_push.transform.viewport[1] = height;
}

//
//
//

static butter_sampler_desc_t
butter__filter_sampler_desc(cheese_texture_filter_t filter) {
  butter_sampler_desc_t desc = butter_sampler_desc_nearest_clamp();
  desc.mag_filter = filter.mag_filter == CHEESE_TEXTURE_FILTER_LINEAR
                        ? VK_FILTER_LINEAR
                        : VK_FILTER_NEAREST;
  desc.min_filter = filter.min_filter == CHEESE_TEXTURE_FILTER_LINEAR
                        ? VK_FILTER_LINEAR
                        : VK_FILTER_NEAREST;
  if (filter.mip_filter == CHEESE_TEXTURE_MIP_NONE) {
    desc.mipmap_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    desc.max_lod = 0.0f;
  } else {
    desc.mipmap_mode = filter.mip_filter == CHEESE_TEXTURE_MIP_LINEAR
                           ? VK_SAMPLER_MIPMAP_MODE_LINEAR
                           : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    desc.max_lod = VK_LOD_CLAMP_NONE;
  }

  desc.max_anisotropy = filter.anisotropy > 1 ? (f32)filter.anisotropy : 0.0f;
  return desc;
}

static vk_sampler_t
butter__create_filter_sampler(butter_renderer_t *renderer,
                              cheese_texture_filter_t filter) {
  butter_sampler_desc_t desc = butter__filter_sampler_desc(filter);
  return butter_create_sampler(renderer->butter, &desc);
}

static void butter__set_texture_filter(void *userdata, u32 texture_id,
                                       cheese_texture_filter_t filter) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  butter_t *butter = renderer->butter;
  butter_texture_t *tex = butter_texture_get(butter, (i32)texture_id);
  if (!tex)
    return;

  vk_sampler_t sampler = butter__create_filter_sampler(renderer, filter);
  if (sampler == VK_NULL_HANDLE)
    return;

  vk_sampler_t old = tex->sampler;
  if (!butter_texture_set_sampler(butter, tex, sampler)) {
    butter_destroy_sampler(butter, sampler);
    return;
  }

  if (old)
    butter_destroy_sampler(butter, old);
}

static i32 butter__create_texture(void *userdata, u32 width, u32 height,
                                  cheese_texture_format_t format,
                                  const u8 *data, b32 mipmaps) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  butter_t *butter = renderer->butter;

  if (!data || width == 0 || height == 0) {
    cheese_log_error("Invalid texture upload arguments");
    return 0;
  }

  vk_format_t vk_format = VK_FORMAT_R8G8B8A8_SRGB;
  u64 bytes_per_pixel = 4;
  cheese_texture_filter_t filter = cheese_texture_filter_point();
  if (format == CHEESE_TEXTURE_R8) {
    vk_format = VK_FORMAT_R8_UNORM;
    bytes_per_pixel = 1;
    filter = cheese_texture_filter_linear();
  }

  vk_sampler_t sampler = butter__create_filter_sampler(renderer, filter);
  if (sampler == VK_NULL_HANDLE) {
    cheese_log_error("Failed to create texture sampler");
    return 0;
  }

  butter_texture_t *tex = butter_submit_texture_upload(
      butter, width, height, vk_format, data,
      (u64)width * height * bytes_per_pixel, sampler, mipmaps);
  if (!tex) {
    butter_destroy_sampler(butter, sampler);
    cheese_log_error("Failed to create texture");
    return 0;
  }

  while (!butter_texture_is_ready(tex))
    ;

  if (tex->image == VK_NULL_HANDLE) {
    butter_destroy_sampler(butter, sampler);
    cheese_log_error("Failed to create texture");
    return 0;
  }

  i32 id = butter_texture_register(butter, tex);
  cheese_log_debug("Registered texture: %d", id);
  return id;
}

static void butter__destroy_texture(void *userdata, u32 texture_id) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  if (renderer->deferred_count < 64)
    renderer->deferred_ids[renderer->deferred_count++] = texture_id;
}

static void butter__update_texture_region(void *userdata, u32 texture_id, i32 x,
                                          i32 y, u32 w, u32 h, const void *data,
                                          u64 data_size) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  butter_texture_t *tex = butter_texture_get(renderer->butter, texture_id);

  if (!tex) {
    cheese_log_error("butter__update_texture_region: Unknown texture id %u",
                     texture_id);
    return;
  }

  butter_update_texture_region(renderer->butter, tex, x, y, w, h, data,
                               data_size);
}

//
//
//

/**
 * @brief Device-pixel scissor for a blurred rect, clamped and optionally grown.
 * @details The blur passes are fullscreen triangles, so they need a scissor;
 * the gaussian also reads @c ceil(blur) pixels of neighbourhood, so the two
 * blur passes need the rect grown by that much or they sample the black the
 * render targets clear to.
 *
 * @param butter The butter instance, for the frame extent.
 * @param x,y,w,h The rect in device pixels.
 * @param pad Extra pixels on every side.
 *
 * @return The clamped scissor; a zero extent means there is nothing to shade.
 */
static vk_rect2d_t butter_blur_scissor(butter_t *butter, f32 x, f32 y, f32 w,
                                       f32 h, i32 pad) {
  i32 sx = (i32)floorf(x) - pad;
  i32 sy = (i32)floorf(y) - pad;
  i32 ex = (i32)ceilf(x + w) + pad;
  i32 ey = (i32)ceilf(y + h) + pad;

  sx = htils_max(sx, 0);
  sy = htils_max(sy, 0);
  ex = htils_min(ex, (i32)butter->extent.width);
  ey = htils_min(ey, (i32)butter->extent.height);

  if (ex <= sx || ey <= sy)
    return (vk_rect2d_t){0};

  return (vk_rect2d_t){
      .offset = {sx, sy},
      .extent = {(u32)(ex - sx), (u32)(ey - sy)},
  };
}

static void butter_draw_backdrop_blur(void *userdata, f32 x, f32 y, f32 w,
                                      f32 h, cheese_corners_t radius,
                                      f32 blur) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  butter_t *butter = renderer->butter;

  if (!butter_pipeline_valid(renderer->blur_pipeline) ||
      !butter_pipeline_valid(renderer->blur_composite_pipeline) ||
      !renderer->blur_a || !renderer->blur_b) {
    cheese_log_error("Missing valid pipelines, or blur targets");
    return;
  }

  vk_rect2d_t scissor = butter_blur_scissor(butter, x, y, w, h, 0);
  if (scissor.extent.width == 0)
    return;

  // The chain runs once per frame and serves every blurred rect, so it covers
  // the whole frame: the render targets clear to black, and a rect outside the
  // blurred area would composite that black. The composite's own scissor still
  // cuts each rect exactly, so only the work grows, not the look.
  vk_rect2d_t quarter = {
      .offset = {0, 0},
      .extent = {renderer->blur_a->width, renderer->blur_a->height},
  };

  // The frame pass hold everything drawn so far only once it's submitted, so
  // flush the queue before snapshotting the backdrop.
  butter_renderer_submit(renderer);

  // The passes write at quarter resolution, where one texel is a 4x4 block of
  // screen, so the extent is the quarter one and the radius scales with it to
  // keep the same screen-space blur.
  blur_push_t push = {0};
  push.extent[0] = (f32)renderer->blur_a->width;
  push.extent[1] = (f32)renderer->blur_a->height;
  push.blur = blur * 0.25f;

  butter_effect_t effect = {
      .pipeline = renderer->blur_pipeline,
      .push_constants = &push,
      .push_constant_size = sizeof(push),
      .scissor = quarter,
      .scissor_enabled = true,
  };

  // The chain is captured and blurred once per frame: a later rect reuses the
  // same blur and only composites it, so the cost stops scaling with the count
  // of blurred rects. shortcut: the first rect's backdrop and blur radius win
  // for the whole frame; re-capture per radius when a screen mixes them.
  if (!renderer->blur_frame_cached) {
    butter_texture_t *input =
        butter_snapshot(butter, renderer->blur_a, 0, 0, 0, 0);
    if (!input) {
      cheese_log_fatal("Failed to capture snapshot");
      return;
    }

    butter_pass_end(butter);

    effect.inputs = &input;
    effect.input_count = 1;

    push.dir[0] = 1.0f;
    butter_pass_begin(butter, renderer->blur_b, false, false);
    butter_submit_effect(butter, &effect);
    butter_pass_end(butter);

    input = butter_target_texture(renderer->blur_b);
    push.dir[0] = 0.0f;
    push.dir[1] = 1.0f;

    butter_pass_begin(butter, renderer->blur_a, false, false);
    butter_submit_effect(butter, &effect);
    butter_pass_end(butter);

    // Reopen the fram pass so the rest of the frame composites over the blur.
    butter_pass_begin(butter, null, true, true);
    renderer->blur_frame_cached = true;
  }

  butter_texture_t *blurred = butter_target_texture(renderer->blur_a);
  push.extent[0] = (f32)butter->extent.width;
  push.extent[1] = (f32)butter->extent.height;
  push.region[0] = x;
  push.region[1] = y;
  push.region[2] = w;
  push.region[3] = h;
  push.radius[0] = radius.top_left;
  push.radius[1] = radius.top_right;
  push.radius[2] = radius.bottom_left;
  push.radius[3] = radius.bottom_right;
  push.dir[0] = 0.0f;
  push.dir[1] = 0.0f;

  effect.pipeline = renderer->blur_composite_pipeline;
  effect.scissor = scissor;
  effect.inputs = &blurred;
  effect.input_count = 1;
  butter_submit_effect(butter, &effect);
}

//
//
//

static void butter_renderer_destroy_pipelines(butter_renderer_t *renderer) {
  butter_t *butter = renderer->butter;

  if (butter_pipeline_valid(renderer->solid_pipeline))
    butter_destroy_pipeline(butter, renderer->solid_pipeline);
  if (butter_pipeline_valid(renderer->solid_opaque_pipeline))
    butter_destroy_pipeline(butter, renderer->solid_opaque_pipeline);
  if (butter_pipeline_valid(renderer->shadow_pipeline))
    butter_destroy_pipeline(butter, renderer->shadow_pipeline);
  if (butter_pipeline_valid(renderer->triangle_pipeline))
    butter_destroy_pipeline(butter, renderer->triangle_pipeline);
  if (butter_pipeline_valid(renderer->textured_pipeline))
    butter_destroy_pipeline(butter, renderer->textured_pipeline);
  if (butter_pipeline_valid(renderer->sdf_pipeline))
    butter_destroy_pipeline(butter, renderer->sdf_pipeline);
  if (butter_pipeline_valid(renderer->blur_pipeline))
    butter_destroy_pipeline(butter, renderer->blur_pipeline);
  if (butter_pipeline_valid(renderer->blur_composite_pipeline))
    butter_destroy_pipeline(butter, renderer->blur_composite_pipeline);

  renderer->solid_pipeline = null;
  renderer->solid_opaque_pipeline = null;
  renderer->shadow_pipeline = null;
  renderer->triangle_pipeline = null;
  renderer->textured_pipeline = null;
  renderer->sdf_pipeline = null;
  renderer->blur_pipeline = null;
  renderer->blur_composite_pipeline = null;
}

static b32 butter_renderer_build_pipelines(butter_renderer_t *renderer) {
  butter_t *butter = renderer->butter;

  butter_attribute_t attrs[3] = {
      {.location = 0,
       .type = BUTTER_ATTRIB_POSITION_2D,
       .offset = offsetof(vertex_t, x)},
      {.location = 1,
       .type = BUTTER_ATTRIB_UV,
       .offset = offsetof(vertex_t, u)},
      {.location = 2,
       .type = BUTTER_ATTRIB_COLOR,
       .offset = offsetof(vertex_t, r)},
  };

  butter_shader_t solid_shaders[2] = {
      *butter_shader_get(butter, "solid_vert"),
      *butter_shader_get(butter, "solid_frag"),
  };
  butter_shader_t shadow_shaders[2] = {
      *butter_shader_get(butter, "solid_vert"),
      *butter_shader_get(butter, "shadow_frag"),
  };
  butter_shader_t textured_shaders[2] = {
      *butter_shader_get(butter, "solid_vert"),
      *butter_shader_get(butter, "textured_frag"),
  };
  butter_shader_t sdf_shaders[2] = {
      *butter_shader_get(butter, "solid_vert"),
      *butter_shader_get(butter, "sdf_frag"),
  };
  butter_shader_t blur_shaders[2] = {
      *butter_shader_get(butter, "blur_vert"),
      *butter_shader_get(butter, "blur_frag"),
  };
  butter_shader_t composite_shaders[2] = {
      *butter_shader_get(butter, "blur_vert"),
      *butter_shader_get(butter, "composite_frag"),
  };

  vk_push_constant_range_t blur_range = {0};
  blur_range.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  blur_range.offset = 0;
  blur_range.size = sizeof(blur_push_t);

  vk_push_constant_range_t geometry_range = {0};
  geometry_range.stageFlags =
      VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
  geometry_range.offset = 0;
  geometry_range.size = sizeof(butter_push_t);

  cheese_log_debug("Creating solid pipeline");
  butter_pipeline_desc_t solid_desc = butter_pipeline_desc_default();
  butter_pipeline_desc_add_attributes(&solid_desc, attrs, 3);
  butter_pipeline_desc_add_shaders(&solid_desc, solid_shaders, 2);
  butter_pipeline_desc_set_vertex_stride(&solid_desc, sizeof(vertex_t));
  butter_pipeline_desc_add_push_constants(&solid_desc, &geometry_range, 1);
  solid_desc.cull_mode = BUTTER_CULL_NONE;
  solid_desc.topology = BUTTER_TOPOLOGY_TRIANGLE_STRIP;
  solid_desc.blend_mode = BUTTER_BLEND_ALPHA;
  renderer->solid_pipeline = butter_create_pipeline(butter, &solid_desc);
  if (!butter_pipeline_valid(renderer->solid_pipeline)) {
    cheese_log_fatal("Failed to create solid pipeline");
    butter_renderer_destroy_pipelines(renderer);
    return false;
  }

  solid_desc.blend_mode = BUTTER_BLEND_NONE;
  renderer->solid_opaque_pipeline = butter_create_pipeline(butter, &solid_desc);
  if (!butter_pipeline_valid(renderer->solid_opaque_pipeline)) {
    cheese_log_fatal("Failed to create opaque solid pipeline");
    butter_renderer_destroy_pipelines(renderer);
    return false;
  }

  cheese_log_debug("Creating shadow pipeline");
  butter_pipeline_desc_t shadow_desc = butter_pipeline_desc_default();
  butter_pipeline_desc_add_attributes(&shadow_desc, attrs, 3);
  butter_pipeline_desc_add_shaders(&shadow_desc, shadow_shaders, 2);
  butter_pipeline_desc_set_vertex_stride(&shadow_desc, sizeof(vertex_t));
  butter_pipeline_desc_add_push_constants(&shadow_desc, &geometry_range, 1);
  shadow_desc.cull_mode = BUTTER_CULL_NONE;
  shadow_desc.topology = BUTTER_TOPOLOGY_TRIANGLE_STRIP;
  shadow_desc.blend_mode = BUTTER_BLEND_ALPHA;
  renderer->shadow_pipeline = butter_create_pipeline(butter, &shadow_desc);
  if (!butter_pipeline_valid(renderer->shadow_pipeline)) {
    cheese_log_fatal("Failed to create shadow pipeline");
    butter_renderer_destroy_pipelines(renderer);
    return false;
  }

  cheese_log_debug("Creating triangle pipeline");
  butter_pipeline_desc_t triangle_desc = butter_pipeline_desc_default();
  butter_pipeline_desc_add_attributes(&triangle_desc, attrs, 3);
  butter_pipeline_desc_add_shaders(&triangle_desc, solid_shaders, 2);
  butter_pipeline_desc_set_vertex_stride(&triangle_desc, sizeof(vertex_t));
  butter_pipeline_desc_add_push_constants(&triangle_desc, &geometry_range, 1);
  triangle_desc.cull_mode = BUTTER_CULL_NONE;
  triangle_desc.topology = BUTTER_TOPOLOGY_TRIANGLE_LIST;
  triangle_desc.blend_mode = BUTTER_BLEND_ALPHA;
  renderer->triangle_pipeline = butter_create_pipeline(butter, &triangle_desc);
  if (!butter_pipeline_valid(renderer->triangle_pipeline)) {
    cheese_log_fatal("Failed to create triangle pipeline");
    butter_renderer_destroy_pipelines(renderer);
    return false;
  }

  cheese_log_debug("Creating textured pipeline");
  butter_pipeline_desc_t textured_desc = butter_pipeline_desc_default();
  butter_pipeline_desc_add_attributes(&textured_desc, attrs, 3);
  butter_pipeline_desc_add_shaders(&textured_desc, textured_shaders, 2);
  butter_pipeline_desc_set_vertex_stride(&textured_desc, sizeof(vertex_t));
  butter_pipeline_desc_add_push_constants(&textured_desc, &geometry_range, 1);
  textured_desc.cull_mode = BUTTER_CULL_NONE;
  textured_desc.topology = BUTTER_TOPOLOGY_TRIANGLE_STRIP;
  textured_desc.blend_mode = BUTTER_BLEND_ALPHA;
  textured_desc.descriptor_set_layouts = &butter->texture_descriptor_set_layout;
  textured_desc.descriptor_set_layout_count = 1;
  renderer->textured_pipeline = butter_create_pipeline(butter, &textured_desc);
  if (!butter_pipeline_valid(renderer->textured_pipeline)) {
    cheese_log_fatal("Failed to create textured pipeline");
    butter_renderer_destroy_pipelines(renderer);
    return false;
  }

  cheese_log_debug("Creating sdf pipeline");
  butter_pipeline_desc_t sdf_desc = butter_pipeline_desc_default();
  butter_pipeline_desc_add_attributes(&sdf_desc, attrs, 3);
  butter_pipeline_desc_add_shaders(&sdf_desc, sdf_shaders, 2);
  butter_pipeline_desc_set_vertex_stride(&sdf_desc, sizeof(vertex_t));
  butter_pipeline_desc_add_push_constants(&sdf_desc, &geometry_range, 1);
  sdf_desc.cull_mode = BUTTER_CULL_NONE;
  sdf_desc.topology = BUTTER_TOPOLOGY_TRIANGLE_STRIP;
  sdf_desc.blend_mode = BUTTER_BLEND_ALPHA;
  sdf_desc.descriptor_set_layouts = &butter->texture_descriptor_set_layout;
  sdf_desc.descriptor_set_layout_count = 1;
  renderer->sdf_pipeline = butter_create_pipeline(butter, &sdf_desc);
  if (!butter_pipeline_valid(renderer->sdf_pipeline)) {
    cheese_log_fatal("Failed to create sdf pipeline");
    butter_renderer_destroy_pipelines(renderer);
    return false;
  }

  cheese_log_debug("Creating blur pipeline");
  butter_pipeline_desc_t blur_desc = butter_pipeline_desc_default();
  butter_pipeline_desc_add_shaders(&blur_desc, blur_shaders, 2);
  butter_pipeline_desc_add_descriptor_set_layouts(
      &blur_desc, &butter->texture_descriptor_set_layout, 1);
  butter_pipeline_desc_add_push_constants(&blur_desc, &blur_range, 1);

  blur_desc.cull_mode = BUTTER_CULL_NONE;
  blur_desc.topology = BUTTER_TOPOLOGY_TRIANGLE_LIST;
  blur_desc.blend_mode = BUTTER_BLEND_NONE;
  blur_desc.depth_test = false;
  blur_desc.depth_write = false;

  renderer->blur_pipeline = butter_create_pipeline(butter, &blur_desc);
  if (!butter_pipeline_valid(renderer->blur_pipeline)) {
    cheese_log_fatal("Failed to create blur pipeline");
    butter_renderer_destroy_pipelines(renderer);
    return false;
  }

  cheese_log_debug("Creating blur composite pipeline");
  butter_pipeline_desc_t composite_desc = butter_pipeline_desc_default();
  butter_pipeline_desc_add_shaders(&composite_desc, composite_shaders, 2);
  butter_pipeline_desc_add_descriptor_set_layouts(
      &composite_desc, &butter->texture_descriptor_set_layout, 1);
  butter_pipeline_desc_add_push_constants(&composite_desc, &blur_range, 1);

  composite_desc.cull_mode = BUTTER_CULL_NONE;
  composite_desc.topology = BUTTER_TOPOLOGY_TRIANGLE_LIST;
  composite_desc.blend_mode = BUTTER_BLEND_ALPHA;
  composite_desc.depth_test = false;
  composite_desc.depth_write = false;

  renderer->blur_composite_pipeline =
      butter_create_pipeline(butter, &composite_desc);
  if (!butter_pipeline_valid(renderer->blur_composite_pipeline)) {
    cheese_log_fatal("Failed to create blur composite pipeline");
    butter_renderer_destroy_pipelines(renderer);
    return false;
  }

  renderer->aa_samples = butter_get_aa_samples(butter);
  return true;
}

static void butter_flush_deferred(void *userdata) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  renderer->blur_frame_cached = false;

  for (u32 i = 0; i < renderer->deferred_count; i++) {
    butter_texture_t *tex =
        butter_texture_get(renderer->butter, (i32)renderer->deferred_ids[i]);
    vk_sampler_t sampler = tex ? tex->sampler : VK_NULL_HANDLE;
    butter_texture_deregister(renderer->butter, renderer->deferred_ids[i]);
    if (sampler)
      butter_destroy_sampler(renderer->butter, sampler);
  }
  renderer->deferred_count = 0;

  u32 samples = butter_get_aa_samples(renderer->butter);
  if (samples != renderer->aa_samples) {
    cheese_log_debug("AA samples changed (%u -> %u), rebuilding pipelines",
                     renderer->aa_samples, samples);
    butter_renderer_destroy_pipelines(renderer);
    if (!butter_renderer_build_pipelines(renderer))
      cheese_log_fatal("Failed to rebuild pipelines after AA change");
  }
}

static void butter_flush_draws(void *userdata) {
  butter_renderer_t *renderer = (butter_renderer_t *)userdata;
  if (!renderer)
    return;

  butter_renderer_submit(renderer);
}

cheese_renderer_t cheese_create_butter_renderer(butter_t *butter,
                                                arena_t *arena) {
  butter_renderer_t *renderer = arena_alloc_zeroed(arena, butter_renderer_t, 1);
  renderer->butter = butter;
  renderer->clip_stack_depth = 0;
  renderer->active_push.transform.m[0] = 1.0f;
  renderer->active_push.transform.m[3] = 1.0f;
  renderer->active_push.transform.viewport[0] =
      butter->extent.width ? (f32)butter->extent.width : 800.0f;
  renderer->active_push.transform.viewport[1] =
      butter->extent.height ? (f32)butter->extent.height : 600.0f;
  renderer->arena = arena;
  renderer->draw_cmd_cap = 64;
  renderer->draw_cmds = arena_alloc_zeroed(renderer->arena, butter_draw_cmd_t,
                                           renderer->draw_cmd_cap);

  butter_shader_t *solid_vert_shader = butter_shader_from_memory(
      butter, arena, "solid_vert", BUTTER_STAGE_VERTEX, solid_vert_spv,
      sizeof(solid_vert_spv), "main");

  butter_shader_t *solid_frag_shader = butter_shader_from_memory(
      butter, arena, "solid_frag", BUTTER_STAGE_FRAGMENT, solid_frag_spv,
      sizeof(solid_frag_spv), "main");

  butter_shader_t *textured_frag_shader = butter_shader_from_memory(
      butter, arena, "textured_frag", BUTTER_STAGE_FRAGMENT, textured_frag_spv,
      sizeof(textured_frag_spv), "main");

  butter_shader_t *sdf_frag_shader = butter_shader_from_memory(
      butter, arena, "sdf_frag", BUTTER_STAGE_FRAGMENT, sdf_frag_spv,
      sizeof(sdf_frag_spv), "main");

  butter_shader_t *blur_vert_shader =
      butter_shader_from_memory(butter, arena, "blur_vert", BUTTER_STAGE_VERTEX,
                                blur_vert_spv, sizeof(blur_vert_spv), "main");

  butter_shader_t *blur_frag_shader = butter_shader_from_memory(
      butter, arena, "blur_frag", BUTTER_STAGE_FRAGMENT, blur_frag_spv,
      sizeof(blur_frag_spv), "main");

  butter_shader_t *composite_frag_shader = butter_shader_from_memory(
      butter, arena, "composite_frag", BUTTER_STAGE_FRAGMENT,
      composite_frag_spv, sizeof(composite_frag_spv), "main");

  butter_shader_t *shadow_frag_shader = butter_shader_from_memory(
      butter, arena, "shadow_frag", BUTTER_STAGE_FRAGMENT, shadow_frag_spv,
      sizeof(shadow_frag_spv), "main");

  if (!solid_vert_shader || !solid_frag_shader || !textured_frag_shader ||
      !sdf_frag_shader || !blur_vert_shader || !blur_frag_shader ||
      !composite_frag_shader || !shadow_frag_shader) {
    cheese_log_error("Failed to load shaders");
    return (cheese_renderer_t){0};
  }

  if (!butter_renderer_build_pipelines(renderer))
    return (cheese_renderer_t){0};

  cheese_log_debug("Creating blur targets");
  butter_target_desc_t blur_quarter_desc = {0};
  blur_quarter_desc.scale = 0.25f;
  renderer->blur_a = butter_target_create(butter, arena, &blur_quarter_desc);
  renderer->blur_b = butter_target_create(butter, arena, &blur_quarter_desc);

  if (!renderer->blur_a || !renderer->blur_b) {
    cheese_log_fatal("Failed to create blur targets");
    if (renderer->blur_a)
      butter_target_destroy(butter, renderer->blur_a);
    if (renderer->blur_b)
      butter_target_destroy(butter, renderer->blur_b);

    butter_renderer_destroy_pipelines(renderer);
    return (cheese_renderer_t){0};
  }

  cheese_log_debug("Creating renderer");
  cheese_renderer_t cheese_renderer = {0};
  cheese_renderer.userdata = renderer;
  cheese_renderer.sdf_text = true;
  cheese_renderer.create_texture = butter__create_texture;
  cheese_renderer.set_texture_filter = butter__set_texture_filter;
  cheese_renderer.delete_texture = butter__destroy_texture;
  cheese_renderer.update_texture_region = butter__update_texture_region;

  cheese_renderer.draw_rect = butter_draw_rect;
  cheese_renderer.draw_rect_gradient = butter_draw_rect_gradient;
  cheese_renderer.draw_triangles = butter_draw_triangles;
  cheese_renderer.draw_texture = butter_draw_texture;
  cheese_renderer.draw_line = butter_draw_line;
  cheese_renderer.draw_arc = butter_draw_arc;
  cheese_renderer.draw_text = butter_draw_text;
  cheese_renderer.set_transform = butter_set_transform;
  cheese_renderer.push_clip = butter_push_clip;
  cheese_renderer.push_clip_rounded = butter_push_clip_rounded;
  cheese_renderer.pop_clip = butter_pop_clip;

  cheese_renderer.flush_deferred = butter_flush_deferred;
  cheese_renderer.flush_draws = butter_flush_draws;

  cheese_renderer.effects.backdrop_blur = butter_draw_backdrop_blur;
  cheese_renderer.effects.draw_shadow = butter_draw_shadow;
  cheese_renderer.effects.draw_rect_stroke = butter_draw_rect_stroke;
  return cheese_renderer;
}

void cheese_destroy_butter_renderer(cheese_renderer_t *renderer) {
  if (!renderer || !renderer->userdata)
    return;

  butter_renderer_t *butter_renderer = (butter_renderer_t *)renderer->userdata;
  renderer->flush_deferred(butter_renderer);

  if (butter_renderer->blur_a)
    butter_target_destroy(butter_renderer->butter, butter_renderer->blur_a);

  if (butter_renderer->blur_b)
    butter_target_destroy(butter_renderer->butter, butter_renderer->blur_b);

  butter_renderer_destroy_pipelines(butter_renderer);
  renderer->userdata = null;
}
