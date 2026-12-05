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
    // Load the CPU-side surface.
    SDL_Surface* surf = IMG_Load(path);
    if (!surf) { return false; }

    // Make the GPU-side texture.
    SDL_Texture* tex = SDL_CreateTextureFromSurface(sh->ren_, surf);
    if (!tex)
    {
        SDL_DestroySurface(surf);
        return false;
    }
    SDL_SetTextureScaleMode(tex, sh->scale_mode);

    /*
     * Allocate the mask's bitfield, holding one bit per texel
     *
     * Adding 7 is essentially a cheap `ceil(w * h) / 8`, to round up the number
     * of texels (`w * h`) -- bits -- to whole bytes; without it, we truncate
     * toward zero; with it, we bump up to the next byte no matter what. Using
     * `ceil((double)(w * h) / 8.0)` would be clearer, but that pulls in
     * `math.h`, casts to `double` and back, and loses exactness on huge sizes.
     * So... just adding 7 is the common idiom.
     */
    int const w = surf->w;
    int const h = surf->h;
    size_t const nbytes = ((size_t) w * (size_t) h) + (7 / 8);

    uint8_t* bits = SDL_calloc(nbytes, 1);
    if (!bits)
    {
        SDL_DestroyTexture(tex);
        SDL_DestroySurface(surf);
        return false;
    }

    /*
     * Since `calloc` zeroed the bitfield, every "miss" is already a `0` bit,
     * so we just gotta flip the "hit" bits to `1` if they're opaque enough as
     * we walk it in row-major order.
     */
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            Uint8 a;
            SDL_ReadSurfacePixel(surf, x, y, NULL, NULL, NULL, &a);
            if (a >= threshold)
            {
                /*
                 * Texel is considered "solid"; set its bit to `1`.
                 *     - `i` is the 1D row-major index of the texel at `(x, y)`
                 *     - `i >> 3` picks the byte that the texel's bit lives in
                 *     - `i & 7` picks the texel's bit within that byte
                 *     - `1u << (i & 7)` builds a mask with only that bit set
                 *     - `|=` ORs the mask onto the byte, setting that bit while
                 *       leaving the other seven untouched
                 */
                size_t const i = ((size_t) y * (size_t) w) + (size_t) x;
                bits[i >> 3u] |= (uint8_t) (1u << (i & 7u));
            }
        }
    }

    SDL_DestroySurface(surf);

    *out_texture = tex;
    out_mask->bits = bits;
    out_mask->w = w;
    out_mask->h = h;
    return true;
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
            { r->x, r->y,                      r->w,    t },
            // Bottom
            { r->x, (r->y + r->h - t), r->w,    t },
            // Left
            { r->x, r->y,                      t, r->h },
            // Right
            { (r->x + r->w - t), r->y, t, r->h },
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
    if (flip & SDL_FLIP_HORIZONTAL) { lx = region_w - 1 - lx; }
    if (flip & SDL_FLIP_VERTICAL)   { ly = region_h - 1 - ly; }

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
