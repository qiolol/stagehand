#ifndef STAGEHAND_H
#define STAGEHAND_H

#include <SDL3/SDL_surface.h> // `SDL_ScaleMode`

#include <stdint.h>

#define MAX_SCENES 32

typedef struct StagehandScene StagehandScene;
typedef struct StagehandTextSubsystem StagehandTextSubsystem;

typedef struct SDL_Window SDL_Window;
typedef struct SDL_Renderer SDL_Renderer;
typedef struct SDL_Texture SDL_Texture;
typedef uint64_t Uint64;

/**
 * @brief The owner of the framework's core state, automatically created by the
 * framework itself and handed to the game's scene callbacks for use
 *
 * More specifically, this object owns generic, low-level machinery whose
 * lifetime is synonymous with the program's.
 *
 * Only stateful subsystems (with lifetime demands) live behind opaque pointers
 * in this object and must be accessed through this object. Stateless subsystems
 * can be used merely by including their header and calling their functions.
 *
 * This also has an opaque pointer member for convenient access to the game's
 * main data object.
 */
typedef struct Stagehand
{
    SDL_Window* win;

    /*
     * The renderer should NOT be used directly by users of the framework!
     * Scenes should draw exclusively through the `stagehand_*` helpers so the
     * render backend (`SDL_Renderer` today, possibly `SDL_GPUDevice` tomorrow)
     * stays swappable. If a scene needs something new, add a `stagehand_*`
     * helper instead of using this pointer.
     */
    SDL_Renderer* ren_;

    // Fixed internal resolution render target
    SDL_Texture* canvas;
    int canvas_w;
    int canvas_h;

    // How the game wants to scale the canvas with the window
    bool fractional_scaling;

    // How the game wants the GPU to scale textures
    SDL_ScaleMode scale_mode;

    // Scale factor from converting canvas space to window space
    float scale; // Uniform scale factor (in window pixels per canvas pixel)
    float offset_x; // Horizontal letterbox offset in window pixels
    float offset_y; // Vertical letterbox offset in window pixels

    // Fixed timestep handling
    Uint64 fixed_timestep_ns; // Simulated time per `update()` tick
    Uint64 last_ns; // Timestamp of previous iteration
    Uint64 accum_ns; // Leftover time not yet stepped

    // FPS counting
    Uint64 fps_acc_ns; // Accumulator for when to report FPS
    Uint64 fps_acc; // Frames counted so far this second
    Uint64 fps; // Current FPS

    // Stateful subsystems' opaque pointers
    StagehandTextSubsystem* text;

    // Scene stack (index 0 is the bottom, and `scene_count - 1` is the top)
    StagehandScene* scenes[MAX_SCENES];
    int scene_count;

    /**
     * @brief Whether a request was made to terminate the program
     */
    bool quit_requested;

    /*
     * Deferred stack edits (applied at a safe point each frame)
     *
     * NOTE: Per the warning in `scene.h`, since we only support one pending
     * command at a time, only one scene command can be pending per frame. A
     * second scene push/pop before `scene_apply_pending()` runs overwrites the
     * first, and, if the overwritten command carried a heap-allocated scene,
     * that scene leaks. Likewise, pushing onto a full stack drops (and leaks)
     * the scene.
     */
    enum { CMD_NONE, CMD_PUSH, CMD_POP } pending_cmd;
    StagehandScene* pending_scene;

    /**
     * @brief A pointer to the game's root data object that the framework knows
     * nothing about and that your game uses to store its stuff
     *
     * This should point to all of the data that your game needs to share
     * game-wide (cross-scene info like player data or world state, assets,
     * config, save data, etc.). For example, the main gameplay scene would
     * write changes to the player's HP somewhere in the root data object as the
     * player fights NPCs. Then the scene for the player's stats screen would
     * access that HP value from the root data object. If the root data object's
     * struct is named `Game`, for instance:
     * ```
     * // `stats_screen_scene.c`
     * Game* g = (Game*) sh->user_data;
     * int hp = g->state.player_hp;
     * ```
     */
    void* user_data;
} Stagehand;

/**
 * @brief Asks the framework to terminate the program on the next iteration of
 * its main loop
 *
 * Call this in your main menu scene's `event()` implementation when the user
 * clicks the quit button or hits the quit key, for example, or even earlier, in
 * response to a "fast quit" input of your gameplay scene.
 *
 * This is a more explicit way to terminate the program than having your first
 * scene pop itself off the stack in its `event()`, and it's faster than
 * unwinding the stack, scene by scene, popping each one all the way down to the
 * first scene.
 */
void stagehand_quit(Stagehand* sh);

#endif
