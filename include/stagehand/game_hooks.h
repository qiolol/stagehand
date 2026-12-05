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
    char const* name;        // e.g. "Game Framework Example Game"
    char const* version;     // e.g. "v0.0.1"
    char const* identifier;  // e.g. "com.example.game-framework-example"

    bool const fullscreen_window;
    bool const resizable_window;
    bool const vsync_enabled; // Unnecessary when `fullscreen_window` is `false`
    SDL_ScaleMode const scale_mode;

    // The game's desired fixed internal resolution
    int const canvas_w;
    int const canvas_h;

    /*
     * How much simulated time one `update()` tick advances (in nanoseconds)
     *
     * WARNING: The update loop consumes real elapsed time in chunks of exactly
     * this size, so the simulation runs at this Hz regardless of refresh rate.
     * This is also, in effect, the wall-clock budget per tick: if `update()`
     * routinely takes longer than this to actually run, the time accumulator
     * grows faster than it drains -- the "spiral of death" -- and the program
     * stalls.
     */
    Uint64 const fixed_timestep_ns;
} StagehandGameInfo;

/**
 * @return The game metadata to initialize the framework with
 */
extern StagehandGameInfo const* game_info(void);

/**
 * @brief Initializes the game's core data at startup
 *
 * This includes loading assets and registering post-processing effects (shipped
 * as assets) with the given framework object.
 *
 * @param sh Provides access to the renderer in order to load graphics assets
 * (alternatively, scenes could load each asset on-demand in their `enter()`s,
 * i.e., streaming assets, instead of loading them upfront in this function)
 * @return A pointer to the game's root data object, where it's expected to have
 * allocated all of the resources it needs to share game-wide, between scenes
 * (assets, world state accessed by many scenes, save data, etc.)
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
 */
extern StagehandScene* game_initial_scene(void);

#endif
