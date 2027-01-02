/**
 * @file The things the framework requires to start, run, and terminate the game
 *
 * A game using the framework should create a `game_hooks.c` to implement the
 * `extern` things in this header.
 */
#ifndef STAGEHAND_GAME_HOOKS_H
#define STAGEHAND_GAME_HOOKS_H

#include <SDL3/SDL_surface.h> // `SDL_ScaleMode`
#include <SDL3/SDL_stdinc.h> // `Uint64`

#include <stdbool.h>

typedef struct Stagehand Stagehand;
typedef struct StagehandScene StagehandScene;

/**
 * @brief The vehicle for game-to-framework information
 */
typedef struct StagehandGameInfo
{
    /*
     * Metadata that the framework will pass to `SDL_SetAppMetadata()` before
     * SDL initialization
     *
     * This can be expanded into the richer key/value form for use with
     * `SDL_SetAppMetadataProperty()` if desired.
     */
    char const* name;        // E.g. "Game Framework Example Game"
    char const* version;     // E.g. "v0.0.1"
    char const* identifier;  // E.g. "com.example.game-framework-example"

    /**
     * @brief Whether the game is in a fullscreen window
     *
     * @note This is distinct from a "maximized" window. A maximized window
     * still has its normal frame and can be resized. A fullscreen window covers
     * the whole display, has no frame, and cannot be resized.
     */
    bool const fullscreen_window;

    /**
     * @brief Whether the game window is resizable
     *
     * @note When in a fullscreen window, this does nothing.
     */
    bool const resizable_window;

    /**
     * @brief Whether to use VSync
     *
     * @note When NOT in a fullscreen window, this should be set to `false`
     * since the compositor likely already handles it for windowed applications.
     */
    bool const vsync_enabled;

    /**
     * @brief Whether the game scales graphics with the window precisely (or, if
     * `false`, only in whole integer factors)
     *
     * If `true`, the game scales all graphics with the size of the window using
     * a fractional scale factor. For example, as the window is resized to be
     * larger, the scale factor could be 3.5, then 3.6, then 3.7, and so on.
     * Graphics will scale "smoothly" with the size of the window.
     *
     * If `false`, only integer scale factors are used. For example, as the
     * window is resized to be larger, the scale factor could be 3, then stay 3
     * with increasing letterboxing until the window is scaled large enough to
     * trip the scale factor to 4, and so on. This is best for crisp pixel art
     * graphics because (at the cost of more potential letterboxing) the pixels
     * will scale evenly, preventing uneven pixels (sometimes called "pixel
     * jitter", although there's no animation/movement implied). Basically,
     * picture a pixel, scale it up so that it's now a square of many pixels,
     * and then offset half of the block of pixels ever so slightly. You're now
     * looking at an "uneven pixel" caused by fractional scaling. Setting this
     * to `false` prevents the unevenness from happening.
     *
     * Canvas aspect ratio is always preserved in either case, meaning there can
     * always be letterboxing so that graphics aren't distorted when the window
     * has a different aspect ratio than the canvas.
     */
    bool const fractional_scaling;

    /**
     * @brief How pixels are filtered when scaling
     *
     * Basically, this controls whether your textures' pixels look sharp or
     * blurry when scaled. `SDL_SCALEMODE_NEAREST` keeps pixel art sharp when
     * scaled. Note that this is a distinct concept from fractional scaling!
     *
     * A fractional scale of 3.5 would make some pixels one screen pixel wider
     * than others, causing pixel jitter; it's just that, with this set to
     * `SDL_SCALEMODE_NEAREST`, that jitter (unevenness of the scaled pixels)
     * will look crisp as opposed to blurry.
     *
     * With fractional scaling off, all pixels will scale evenly (no jitter);
     * but, if this is set to `SDL_SCALEMODE_LINEAR`, the evenly-scaled pixels
     * would be blurry as opposed to crisp.
     */
    SDL_ScaleMode const scale_mode;

    /*
     * The game's desired fixed internal resolution in pixels
     *
     * These are just abstract "pixels", which will define what a "canvas pixel"
     * means throughout the rest of the code. To wrap my brain around this, it
     * helped to imagine the canvas as an 800×600-pixel PNG:
     * ```
     * (0, 0)
     * +-Canvas----------------------------------------------------------------+
     * |                                   .                                   |
     * |                                   .                                   |
     * |                                   .                                   |
     * |                                   .                                   |
     * |                                   .                                   |
     * |                                   .                                   |
     * |                                   .                                   |
     * |.......................................................................|
     * |                                   .(400,300)                          |
     * |                                   .                                   |
     * |                                   .                                   |
     * |                                   .                                   |
     * |                                   .                                   |
     * |                                   .                                   |
     * |                                   .                                   |
     * +-----------------------------------------------------------------------+
     *                                                                (800, 600)
     * ```
     * It's 800 pixels wide and 600 pixels tall, but how many screen pixels it
     * takes up is determined by how large it's scaled in the window on-screen.
     * Your game code won't have to worry about that, though; the framework will
     * do all the scaling and coordinate math. All your code has to worry about
     * is drawing in this "canvas coordinate" space, the actual dimensions of
     * which are defined by the variables below.
     */
    int const canvas_w;
    int const canvas_h;

    /*
     * The game's fixed timestep
     *
     * This is how much simulated time one `update()` tick advances (in
     * nanoseconds). For example, `SDL_NS_PER_SECOND / 60` means each `update()`
     * simulates 1/60th of a second; in other words, "the game updates at 60 Hz,
     * regardless of the display's refresh rate".
     *
     * Make sure it's greater than zero. This is also, in effect, the wall-clock
     * budget per tick. If the scenes' `update()`s routinely take LONGER than
     * this to actually run, the simulation can't keep up with real time, and
     * the game runs in slow motion. (The framework caps how far behind it can
     * fall, so it won't freeze -- i.e., it won't enter the infamous "spiral of
     * death".) A smaller timestep means more updates per second, and so a
     * tighter budget for each.
     */
    Uint64 const fixed_timestep_ns;
} StagehandGameInfo;

/**
 * @return The game metadata to initialize the framework with
 */
extern StagehandGameInfo game_info(void);

/**
 * @brief Initializes the game's core data at startup
 *
 * This includes creating your game's root data object, loading assets, seeding
 * your RNG, etc.
 *
 * @param sh Provides access to the renderer in order to load graphics assets
 * (alternatively, scenes could load each asset on-demand in their `enter()`s,
 * i.e., streaming assets, instead of loading them upfront in this function)
 * @return A pointer to the game's root data object (or null on failure)
 */
extern void* game_create(Stagehand* sh);

/**
 * @brief Cleans up the game's core data on exit
 * @param user_data The game's root data object, with all of the game-wide
 * resources it might need to free in this function
 */
extern void game_destroy(void* user_data);

/**
 * @return The very first scene of the game
 *
 * In this, you'd return a call of your game's main menu scene's constructor,
 * for example.
 */
extern StagehandScene* game_initial_scene(void);

#endif
