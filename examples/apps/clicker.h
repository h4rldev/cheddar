#ifndef EXAMPLES_APPS_CLICKER_H
#define EXAMPLES_APPS_CLICKER_H

/**
 * @brief A small idle clicker, one example app among several.
 * @details Backend-neutral: owns its game state in the state store, a
 * backend-neutral tick that earns points from autoclickers, and the draw calls
 * in a fixed order. It is the smallest app that still reaches every layer a
 * real one touches: bound state values, buttons, explicit styles, the palette,
 * text metrics, a transform around a press animation, and a self-waking frame
 * while autoclickers run.
 */

/***********************************/

#include <cheese.h>

/***********************************/

/** @brief Cost of the first autoclicker, in points. */
#define CLICKER_BASE_COST 10.0f
/** @brief Points per second each autoclicker earns. */
#define CLICKER_AUTO_RATE 0.25f
/** @brief Style class for secondary clicker buttons. */
#define CLICKER_CLASS_MUTED "clicker-muted"

//
//
//

/** @brief Named styles for the clicker app, refreshed once per frame. */
typedef struct {
  cheese_style_t page;    /**< Window background. */
  cheese_style_t heading; /**< Title text. */
  cheese_style_t score;   /**< Score text and glyph hook. */
  cheese_style_t small;   /**< Click rate caption. */
  cheese_style_t muted;   /**< Secondary button class. */
} example_clicker_styles_t;

//
//
//

/** @brief Persistent clicker state (caller-owned, one per example). */
typedef struct {
  cheese_font_t *font;
  cheese_state_t *clicks;
  cheese_state_t *score;
  cheese_state_t *autos;
  cheese_anim_state_t anims;       /**< Caller-owned channels; `"click/press"`
                                      squashes the click surface and lifts the score
                                      glyphs. */
  example_clicker_styles_t styles; /**< App-local style table. */
} example_clicker_t;

//
//
//

/**
 * @brief Initialise a clicker from the persistent arena.
 * @details Creates (or adopts) the namespaced state values and initialises the
 * animation channels from @c persistent. Call once per example, before the
 * first frame.
 *
 * @param c The clicker to initialise.
 * @param persistent The persistent arena for the animation channels.
 * @param store The example's state store.
 * @param font The loaded font the app draws with.
 *
 * @pre @c c, @c persistent, @c store, and @c font must be non-null.
 */
void clicker_init(example_clicker_t *c, arena_t *persistent,
                  cheese_state_store_t *store, cheese_font_t *font);

//
//
//

/**
 * @brief Advance the clicker's passive income by one frame.
 * @details Adds the autoclickers' earnings for @c dt; a zero or negative delta
 * is a no-op. Call once per frame before @ref clicker_draw.
 *
 * @param c The clicker to advance.
 * @param dt The frame delta time in seconds.
 *
 * @pre @c c must be non-null.
 */
void clicker_tick(example_clicker_t *c, f32 dt);

//
//
//

/**
 * @brief Draw one clicker frame.
 * @details Must run between `cheese_begin` and `cheese_end`. Applies the dark
 * palette when the backend applied none, then draws the title, score, rate, and
 * the three buttons from the current logical window size.
 *
 * @param cheese The frame's cheese context.
 * @param c The clicker to draw.
 *
 * @pre @c cheese and @c c must be non-null, and a frame must be open.
 */
void clicker_draw(cheese_t *cheese, example_clicker_t *c);

//
//
//
#endif // !EXAMPLES_APPS_CLICKER_H
