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

    bool const fullscreen_window; // Whether the game is in a fullscreen window
    bool const resizable_window; // Whether the game window is resizable
    bool const vsync_enabled; // Unnecessary when not in a fullscreen window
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
