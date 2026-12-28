#include "stagehand/graphics.h"
#include "stagehand/stagehand.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <stddef.h> // `size_t`
#include <stdint.h> // `uint8_t`

SDL_Texture* stagehand_load_texture(Stagehand* sh,
                                    char const* path,
                                    SDL_Color const* key)
{
    // Load the CPU-side surface.
    SDL_Surface* surf = IMG_Load(path);
    if (!surf) { return NULL; }

    if (key)
    {
        // If given a key color, apply it.
        Uint32 key_color_pixel =
        SDL_MapRGB(SDL_GetPixelFormatDetails(surf->format),
                   NULL, key->r, key->g, key->b);
        SDL_SetSurfaceColorKey(surf, true, key_color_pixel);
    }

    // Make the GPU-side texture.
    SDL_Texture* tex = SDL_CreateTextureFromSurface(sh->ren_, surf);
    SDL_DestroySurface(surf);
    if (!tex) { return NULL; }
    SDL_SetTextureScaleMode(tex, sh->scale_mode);

    return tex;
}

bool stagehand_load_texture_masked(Stagehand* sh,
                                   char const* path,
                                   Uint8 threshold,
                                   SDL_Texture** out_texture,
                                   StagehandAtlasMask* out_mask)
{
    SDL_assert(sh);
    SDL_assert(path && *path);
    SDL_assert(out_texture);
    SDL_assert(out_mask);

    /*
     * Every resource we might need to clean up starts as `NULL`, so the single
     * cleanup block at `done` can release whatever was acquired before a
     * failure. Resources handed off to the caller get set back to `NULL` so
     * that cleanup leaves them alone.
     */
    bool ok = false;
    SDL_Surface* surf = NULL;
    SDL_Texture* tex = NULL;
    SDL_Surface* rgba = NULL;
    uint8_t* bits = NULL;

    // Load the CPU-side surface.
    surf = IMG_Load(path);
    if (!surf) { goto done; } // See `SDL_GetError()`

    // Make the GPU-side texture.
    tex = SDL_CreateTextureFromSurface(sh->ren_, surf);
    if (!tex) { goto done; } // See `SDL_GetError()`
    SDL_SetTextureScaleMode(tex, sh->scale_mode);

    /*
     * Make an RGBA32 copy of the surface for reading alpha values directly.
     *
     * `SDL_PIXELFORMAT_RGBA32` always means bytes R, G, B, A in memory order
     * (whatever the machine's endianness), so each texel is 4 bytes and its
     * alpha is at byte offset 3. That lets us read alpha straight out of the
     * pixel buffer instead of calling `SDL_ReadSurfacePixel()` per texel,
     * which looks up the pixel format on every call (so a large atlas would
     * mean millions of calls at load time).
     */
    rgba = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_RGBA32);
    if (!rgba) { goto done; } // See `SDL_GetError()`

    /*
     * Allocate the mask's bitfield, holding one bit per texel.
     *
     * `(nbits + 7) / 8` is integer `ceil(nbits / 8)`; adding 7 before dividing
     * rounds any partial byte up to a whole one. (Doing it in floating point
     * would mean casting to `double` and back, and it loses exactness on huge
     * sizes.)
     */
    int const w = rgba->w;
    int const h = rgba->h;
    size_t const nbits = (size_t) w * (size_t) h;
    bits = SDL_calloc((nbits + 7) / 8, 1); // Zero-initialized
    if (!bits) { goto done; } // See `SDL_GetError()`

    /*
     * Most surfaces don't need locking, but locking is always allowed, and
     * doing it always covers surfaces that do need it (e.g., RLE-encoded ones).
     *
     * Nothing between the lock and unlock can fail, so there's no way to jump
     * past the unlock.
     */
    if (!SDL_LockSurface(rgba)) { goto done; } // See `SDL_GetError()`

    size_t const bytes_per_texel = 4;
    size_t const alpha_offset = 3;

    /*
     * Rows can have padding at the end, so we step between rows by `pitch`
     * (the row length in bytes), not by `w * bytes_per_texel`. SDL may pad rows
     * for alignment, so a row can be longer than `w * 4` bytes. Stepping by
     * `pitch` keeps each row lined up.
     */
    Uint8 const* const pixels = rgba->pixels;
    size_t const pitch = (size_t) rgba->pitch;

    /*
     * The bitfield starts zeroed, so every "miss" is already a `0` bit. We
     * just flip the "hit" bits to `1` where texels are opaque enough, walking
     * in row-major order.
     */
    size_t i = 0; // 1D row-major index of the current texel
    for (size_t y = 0; y < (size_t) h; ++y)
    {
        Uint8 const* const row = pixels + (y * pitch);
        for (size_t x = 0; x < (size_t) w; ++x, ++i)
        {
            Uint8 const a = row[(x * bytes_per_texel) + alpha_offset];
            if (a >= threshold)
            {
                /*
                 * Texel is considered "solid"; set its bit to `1`.
                 *     - `i >> 3` picks the byte that the texel's bit lives in
                 *     - `i & 7` picks the texel's bit within that byte
                 *     - `1u << (i & 7)` builds a mask with only that bit set
                 *     - `|=` ORs the mask onto the byte, setting that bit while
                 *       leaving the other seven untouched
                 */
                bits[i >> 3u] |= (uint8_t) (1u << (i & 7u));
            }
        }
    }

    SDL_UnlockSurface(rgba);

    // Hand off ownership to the caller (only now that everything succeeded).
    *out_texture = tex;
    tex = NULL;
    out_mask->bits = bits;
    bits = NULL;
    out_mask->w = w;
    out_mask->h = h;
    ok = true;

done:
    /*
     * Release whatever we still own. SDL's destroy functions are null-checked
     * because some of them set the error string when given `NULL`, which
     * would overwrite the message explaining the actual failure.
     */
    SDL_free(bits); // Does nothing when given `NULL`, like `free()`
    if (rgba) { SDL_DestroySurface(rgba); }
    if (tex) { SDL_DestroyTexture(tex); }
    if (surf) { SDL_DestroySurface(surf); }
    return ok;
}

void stagehand_destroy_texture(SDL_Texture* t)
{
    SDL_DestroyTexture(t);
}

void stagehand_destroy_mask(StagehandAtlasMask* m)
{
    if (!m)
    {
        return;
    }

    SDL_free(m->bits);
    m->bits = NULL;
    m->w = m->h = 0;
}

void stagehand_draw_texture(Stagehand* sh, SDL_Texture* t,
                            SDL_FRect const* src, SDL_FRect const* dst)
{
    SDL_RenderTexture(sh->ren_, t, src, dst);
}

SDL_FRect stagehand_anim_src_rect(const StagehandAnimPlayer* a)
{
    /*
     * This turns the linear frame index into a (possibly 2D) grid cell.
     *
     * For example, with a spritesheet with 2 rows and 4 columns, for 8 sprites
     * total (i.e., `cols` of 4 and `frame_count` of 8), we have the following
     * 0-based progression across the 8 frames:
     * ```
     * +---------+---------------------+---------------------+
     * | `frame` | `col` (`frame % 4`) | `row` (`frame / 4`) |
     * +---------+---------------------+---------------------+
     * | 0       | 0                   | 0                   |
     * +---------+---------------------+---------------------+
     * | 1       | 1                   | 0                   |
     * +---------+---------------------+---------------------+
     * | 2       | 2                   | 0                   |
     * +---------+---------------------+---------------------+
     * | 3       | 3                   | 0                   |
     * +---------+---------------------+---------------------+
     * | 4       | 0                   | 1                   |
     * +---------+---------------------+---------------------+
     * | 5       | 1                   | 1                   |
     * +---------+---------------------+---------------------+
     * | 6       | 2                   | 1                   |
     * +---------+---------------------+---------------------+
     * | 7       | 3                   | 1                   |
     * +---------+---------------------+---------------------+
     * ```
     * The column wraps every 4 frames (hence modulo), and the row increments
     * every 4 frames (hence division).
     *
     * If the spritesheet had a partially-filled last row, like if it had two
     * empty sprite slots in the second row (thus a `frame_count` of 6), this
     * would all still work: `frame` would only ever reach 5 (since it wraps at
     * `% frame_count` in `stagehand_anim_update()`), skipping the last two
     * empty cells.
     */
    const StagehandAnimClip* c = a->clip;
    const int col = a->frame % c->cols;
    const int row = a->frame / c->cols;
    SDL_FRect src =
    {
        (float) (c->atlas_x + (col * c->frame_w)),
        (float) (c->atlas_y + (row * c->frame_h)),
        (float) c->frame_w,
        (float) c->frame_h,
    };
    return src;
}

void stagehand_anim_update(StagehandAnimPlayer* a, double dt)
{
    const StagehandAnimClip* c = a->clip;
    SDL_assert(c && "Animation lacks backing spritesheet data!");

    a->timer += dt;
    SDL_assert(c->frame_duration > 0.0 &&
               "Animated frame duration must be greater than zero!");
    while (a->timer >= c->frame_duration)
    {
        a->timer -= c->frame_duration;
        a->frame = (a->frame + 1) % c->frame_count;
    }
}

void stagehand_draw_anim(Stagehand* sh,
                         StagehandAnimPlayer* a,
                         SDL_FRect const* dst)
{
    const StagehandAnimPlayer* p = a;
    const StagehandAnimClip* c = p->clip;

    SDL_FRect src = stagehand_anim_src_rect(p);
    SDL_RenderTexture(sh->ren_, c->spritesheet, &src, dst);
}

void stagehand_fill(Stagehand* sh, SDL_Color const* c)
{
    SDL_SetRenderDrawColor(sh->ren_, c->r, c->g, c->b, c->a);
    SDL_RenderFillRect(sh->ren_, NULL);
}

void stagehand_draw_rect(Stagehand* sh,
                         SDL_FRect const* r,
                         SDL_Color const* c,
                         int const thickness)
{
    SDL_SetRenderDrawColor(sh->ren_, c->r, c->g, c->b, c->a);
    if (thickness > 1)
    {
        /*
         * To draw at a given thickness, we can make four rectangles, one for
         * each side of the final "thick" rectangle, and we can efficiently fill
         * them with the border color via a single `SDL_RenderFillRects()` call.
         */
        float const t = (float) thickness;
        SDL_FRect edges[4] =
        {
            // Top
            { r->x,                    r->y,       r->w, t },
            // Bottom
            { r->x, (r->y + r->h - t),             r->w, t },
            // Left
            { r->x,                    (r->y + t), t,    (r->h - (2 * t)) },
            // Right
            { (r->x + r->w - t),       (r->y + t), t,    (r->h - (2 * t)) },
        };
        SDL_RenderFillRects(sh->ren_, edges, 4);
    }
    else
    {
        SDL_RenderRect(sh->ren_, r);
    }
}

void stagehand_fill_rect(Stagehand* sh,
                         SDL_FRect const* r,
                         SDL_Color const* c)
{
    SDL_SetRenderDrawColor(sh->ren_, c->r, c->g, c->b, c->a);
    SDL_RenderFillRect(sh->ren_, r);
}

SDL_FRect stagehand_centered_rect(SDL_FRect const* to_center,
                                  SDL_FRect const* centered_upon)
{
    SDL_FRect centered = *to_center;

    centered.x = centered_upon->x + ((centered_upon->w - to_center->w) / 2.0f);
    centered.y = centered_upon->y + ((centered_upon->h - to_center->h) / 2.0f);

    return centered;
}

SDL_FRect stagehand_canvas_centered_rect(Stagehand* sh,
                                         SDL_FRect const* to_center)
{
    SDL_FRect canvas_rect =
        (SDL_FRect)
        {
            0, 0, (float) sh->canvas->w, (float) sh->canvas->h,
        };

    return stagehand_centered_rect(to_center, &canvas_rect);
}

SDL_FRect stagehand_pad_rect(SDL_FRect const* to_pad, float const padding)
{
    SDL_FRect padded = *to_pad;

    padded.w += padding;
    padded.x -= (padding / 2.0f);
    padded.h += padding;
    padded.y -= (padding / 2.0f);

    return padded;
}

bool stagehand_hit_rect(float const cx, float const cy, SDL_FRect const* r)
{
    SDL_FPoint p = { cx, cy };
    return SDL_PointInRectFloat(&p, r);
    /*
     * `SDL_PointInRectFloat()` is basically
     * ```
     * x >= r->x &&
     * x < r->x + r->w &&
     * y >= r->y &&
     * y < r->y + r->h;
     * ```
     * with `SDL_FORCE_INLINE` and null checks thrown in.
     */
}

bool stagehand_hit_mask(float const cx,
                        float const cy,
                        StagehandAtlasMask const* m,
                        SDL_FRect const* src,
                        SDL_FRect const* dst,
                        SDL_FlipMode const flip)
{
    // Invariant: `src` is a non-empty region lying entirely within the atlas.
    SDL_assert(src->w >= 1.0f && src->h >= 1.0f);
    SDL_assert(src->x >= 0.0f && src->y >= 0.0f);
    SDL_assert(src->x + src->w <= (float) m->w);
    SDL_assert(src->y + src->h <= (float) m->h);

    // Can we reject with a fast bounding box hit-test?
    if (!stagehand_hit_rect(cx, cy, dst))
    {
        return false;
    }
    // If not, we have to do a slow pixel-perfect hit-test.

    /*
     * Normalize the canvas point to a fraction within `dst`. Note that
     * `SDL_PointInRectFloat` is inclusive on the right/bottom edges, so these
     * land in `[0, 1]`, not `[0, 1)`; we account for that when clamping below.
     *
     * For the `x` coordinate, for example:
     *     - `(cx - dst->x)` translates so the left edge of `dst` becomes 0.
     *       So we have "how many canvas pixels in from the sprite's left edge".
     *     - `/ dst->w`, dividing by the drawn width, confines it to `[0, 1]`,
     *       representing "what % across the sprite am I".
     */
    float const u = (cx - dst->x) / dst->w;
    float const v = (cy - dst->y) / dst->h;

    /*
     * Expand the fraction into a texel column/row *local to the region*.
     * Clamp to the region so an edge click (`u == 1` or `v == 1`) can't spill
     * into the neighboring sprite in the atlas.
     */
    int const region_w = (int) src->w;
    int const region_h = (int) src->h;

    int lx = SDL_clamp((int) (u * (float) region_w), 0, region_w - 1);
    int ly = SDL_clamp((int) (v * (float) region_h), 0, region_h - 1);

    /*
     * Undo any sprite flip (could be both horizontal AND vertical) by mirroring
     * within the region.
     */
    if (flip & (unsigned) SDL_FLIP_HORIZONTAL) { lx = region_w - 1 - lx; }
    if (flip & (unsigned) SDL_FLIP_VERTICAL)   { ly = region_h - 1 - ly; }

    // Shift into whole-atlas coordinates, since `m->bits` spans the atlas.
    int const tx = (int) src->x + lx;
    int const ty = (int) src->y + ly;

    // Defensive backstop in release for the bad `src` invariant above
    if (tx < 0 || ty < 0 || tx >= m->w || ty >= m->h) { return false; }

    /*
     * Finally, we need to flatten the 2D texel coordinates to the 1D bitmap and
     * then unpack the bits symmetrically with how the bitmap was built.
     *
     * Since the mask is row-major, a texel `(tx, ty)` is preceded by `ty` rows
     * of `m->w` texels per row and `tx` into its own row. That gives us the 1D
     * index `i`:
     */
    size_t const i = ((size_t) ty * (size_t) m->w) + (size_t) tx;
    /*
     * The texel at index `i` (i.e., the bit at index `i`) is what we want to
     * sample for the hit test.
     *
     * To pull out the bit at index `i` from the packed byte array, given there
     * are 8 texels per byte:
     *     - `i >> 3` fetches the byte that contains bit `i`
     *     - `>> (i & 7)` shift bit `i` within that byte down to position 0
     *     - `& 1u` masks off the other 7 bits, leaving just a `0` or a `1`
     * That `0` or `1` is the answer to the hit test. `1` means the texel passed
     * the "solid" threshold (hit); `0` means it didn't, so it's considered
     * transparent (miss).
     */
    return (unsigned) (m->bits[i >> 3u] >> (i & 7u)) & 1u;
}
