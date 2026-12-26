#ifndef STAGEHAND_GRAPHICS_H
#define STAGEHAND_GRAPHICS_H

#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_surface.h> // `SDL_FlipMode`

typedef struct Stagehand Stagehand;

typedef struct SDL_Texture SDL_Texture;
typedef struct SDL_Color SDL_Color;

/**
 * @brief A "sprite" as a subregion in a sprite atlas
 *
 * Use this for dealing with non-animated, individual sprites.
 */
typedef struct StagehandSprite
{
    SDL_Texture* spritesheet; // Non-owning handle to shared sprite atlas
    SDL_FRect region; // Where the sprite is in the spritesheet/atlas
} StagehandSprite;

/**
 * @brief A spritesheet-based animation clip with discrete animation timing
 *
 * Conceptually, a "spritesheet" can be a subregion (a contiguous horizontal
 * strip or rectangular grid block) of a sprite atlas, defined by the atlas
 * offset coordinates and the frame dimensions in this object.
 *
 * This accommodates grid layout spritesheets (so that you don't need to lay out
 * animation sprites -- i.e., frames -- in a long 1×N strip) by keeping a column
 * count (frames per row) along with a count of the total number of frames. So
 * the number of rows in the spritesheet is implied: `ceil(frame_count / cols)`.
 * For example, a 2-row by 4-column spritesheet has a total frame count of 8 and
 * a `cols` of 4. A partially-filled last row in a spritesheet is fine as long
 * as `frame_count` is initialized correctly. For example, if the 2-row by 4-col
 * spritesheet doesn't have the last two sprites, `frame_count` just needs to be
 * initialized to 6 instead of 8. And, if the spritesheet were a 1×8 strip
 * instead of a grid, `cols` and `frame_count` would both just have to be 8.
 *
 * These should be a shared, immutable asset; initialize and store these where
 * you load and keep your game assets, to be shared by multiple
 * `StagehandAnimPlayer`s of animated entities that use the sprites in this
 * sheet.
 */
typedef struct StagehandAnimClip
{
    SDL_Texture* spritesheet; // Non-owning handle to shared sprite atlas
    int    atlas_x, atlas_y; // Top-left corner of the clip's block in the atlas
    int    frame_w, frame_h; // Dimensions of a single frame, in pixels
    int    cols; // Frames per row, greater than 1 for grid layout spritesheets
    int    frame_count; // Total frames in the animation
    double frame_duration; // Seconds per frame
} StagehandAnimClip;

/**
 * @brief A discrete animation "playback cursor" of an entity in a scene
 *
 * These are per-instance runtime state; one of these would live in an animated
 * entity in some scene of your game, and it'd be initialized in the `enter()`
 * of that scene, along with its owning entity. It shares its spritesheet clip
 * with other playback cursors of other entities that use the same sprites.
 *
 * For a player character with an animated standing state and an animated
 * crouching state, you'd have two `StagehandAnimClip`s, and you'd simply pick
 * the clip that matches the player's current state based on input. Optionally,
 * when switching clips like this, you can retarget the `StagehandAnimPlayer`
 * and reset its frame and timer to avoid briefly indexing into the wrong frame
 * or overrunning a shorter clip:
 * ```
 * // When player presses Down
 * player.clip  = crouch_clip;
 * player.frame = 0;   // Reset
 * player.timer = 0.0; // Reset
 * ```
 */
typedef struct StagehandAnimPlayer
{
    const StagehandAnimClip* clip; // Non-owning pointer to shared clip
    int    frame; // Current frame index, in [0, clip->frame_count)
    double timer; // Time accumulated in current frame (seconds)
} StagehandAnimPlayer;

/**
 * @brief A row-major bit mask of a sprite atlas
 *
 * This facilitates hit-testing (detecting whether clicks land on) sprites. It
 * should be built on load for each sprite atlas whose sprites get hit-test, and
 * it should be stored alongside your assets. Every `StagehandSprite` and
 * `StagehandAnimPlayer` that uses a given atlas will use that atlas's mask for
 * hit-testing.
 *
 * It contains 1 bit per texel of the atlas texture in row-major order, so its
 * size is `ceil(w * h / 8)` bytes for a sprite atlas of `w×h` pixels.
 */
typedef struct StagehandAtlasMask
{
    uint8_t* bits;
    int w, h; // Dimensions of the whole atlas in texels
} StagehandAtlasMask;

/**
 * @return A texture loaded from the file at the given path (or `NULL` on
 * failure)
 * @param key An optional "key color" to treat as transparent when blitting
 * (e.g., so a BMP spritesheet's background color won't appear behind sprites)
 */
SDL_Texture* stagehand_load_texture(Stagehand* sh,
                                    char const* path,
                                    SDL_Color const* key);

/**
 * @brief Like `stagehand_load_texture()` but returns a texture as well as its
 * bit mask via the given null pointer out parameters (both unset on failure)
 * @param threshold The alpha cutoff for what the mask should consider "solid"
 * (e.g., `1` for "any non-transparent sprite texel is solid"; `128` to ignore
 * sprites' soft anti-aliased fringes)
 * @param out_texture The address of a null pointer to store the texture
 * @param out_mask The address of a caller-owned mask which this function
 * allocates the members of
 * @return Whether the texture could be loaded
 *
 * Use this to load sprite atlases whose sprites need hit testing.
 *
 * @warning Unlike `stagehand_load_texture()`, this ONLY supports sprite atlases
 * with alpha channels (e.g., PNGs)!
 */
bool stagehand_load_texture_masked(Stagehand* sh,
                                   char const* path,
                                   Uint8 threshold,
                                   SDL_Texture** out_texture,
                                   StagehandAtlasMask* out_mask);

/**
 * @brief Destroys the given texture
 */
void stagehand_destroy_texture(SDL_Texture*);

/**
 * @brief Destroys the given mask
 */
void stagehand_destroy_mask(StagehandAtlasMask*);

/**
 * @brief Draws the given source region of the given texture to the given
 * destination region (or, if the destination region is null, this draws the
 * given source region over the entire canvas)
 */
void stagehand_draw_texture(Stagehand* sh, SDL_Texture* t,
                            SDL_FRect const* src, SDL_FRect const* dst);

/**
 * @return The subregion of the animation's current sprite (i.e., current frame)
 *
 * The current sprite is the sprite (in the given animation's spritesheet) at
 * the animation's current frame index. This returns the source rectangle
 * encompassing that sprite in the animation's spritesheet.
 *
 * This should mainly be used for hit testing. For rendering animations, you
 * don't need to pull out an animation's current sprite yourself at all; just
 * use the graphics subsystem's animation drawing function.
 */
SDL_FRect stagehand_anim_src_rect(StagehandAnimPlayer const* a);

/**
 * @brief Advances the given discrete animation by the given amount
 * @param dt How much to advance by in seconds
 *
 * Call this in a scene's `update()` to keep your animations... animating!
 */
void stagehand_anim_update(StagehandAnimPlayer* a, double dt);

/**
 * @brief Draws the current frame of the given animation to the given region
 */
void stagehand_draw_anim(Stagehand* sh,
                         StagehandAnimPlayer* a,
                         SDL_FRect const* dst);

/**
 * @brief Fills the entire canvas with the given color
 */
void stagehand_fill(Stagehand* sh, SDL_Color const* c);

/**
 * @brief Rectangle rendering functions
 *
 * Combined, these can be used for buttons. For example, to draw a button with a
 * 2-pixel-thick border:
 * ```
 * stagehand_fill_rect(sh, &button, &bg_color);
 * stagehand_draw_rect(sh, &button, &border_color, 2)
 * ```
 *
 * @{
 */
/**
 * @brief Draws the given rectangle (as in: just its outline, unfilled) with the
 * given color and thickness (or the default of 1 canvas pixel if the given
 * thickness is less than 1)
 */
void stagehand_draw_rect(Stagehand* sh,
                         SDL_FRect const* r,
                         SDL_Color const* c,
                         int const thickness);

/**
 * @brief Draws the given rectangle filled with the given color
 */
void stagehand_fill_rect(Stagehand* sh,
                         SDL_FRect const* r,
                         SDL_Color const* c);
/**
 * @}
 */

/**
 * @brief Centers the given rectangle within the second given rectangle
 * @param to_center The rectangle to center (e.g., a button)
 * @param centered_upon What to center the rectangle upon
 * @return The centered version of the first given rectangle
 */
SDL_FRect stagehand_centered_rect(SDL_FRect const* to_center,
                                  SDL_FRect const* centered_upon);

/**
 * @brief Centers the given rectangle within the canvas
 * @param to_center The rectangle to center (e.g., a button)
 * @return The centered rectangle
 */
SDL_FRect stagehand_canvas_centered_rect(Stagehand* sh,
                                         SDL_FRect const* to_center);

/**
 * @brief Pads the given rectangle by the given amount on all sides
 * @return The padded rectangle
 */
SDL_FRect stagehand_pad_rect(SDL_FRect const* to_pad, float const padding);

/**
 * @return Whether the given canvas coordinates hit the given rectangle
 */
bool stagehand_hit_rect(float const cx, float const cy, SDL_FRect const* r);

/**
 * @brief Pixel-perfect hit test for sprite graphics
 * @param m The bit mask for the atlas containing the sprite being hit test
 * @param src A sprite's source region (e.g., the `region` member of a
 * `StagehandSprite` or the output of `stagehand_anim_src_rect()` for an
 * `StagehandAnimPlayer`)
 * @param dst The region to draw a sprite to (to account for scaling, if any, in
 * case you're rendering a 50×50 sprite at 100×100, for example)
 * @param flip If the sprite is flipped horizontally (`SDL_FLIP_HORIZONTAL`),
 * vertically (`SDL_FLIP_VERTICAL`), both (`SDL_FLIP_HORIZONTAL_AND_VERTICAL`),
 * or not flipped at all (`SDL_FLIP_NONE`)
 * @return Whether the given canvas coordinates hit a solid texel of the sprite
 * drawn via the given rectangles from the atlas with the given mask
 */
bool stagehand_hit_mask(float const cx,
                        float const cy,
                        StagehandAtlasMask const* m,
                        SDL_FRect const* src,
                        SDL_FRect const* dst,
                        SDL_FlipMode const flip);

#endif
