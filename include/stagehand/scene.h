#ifndef STAGEHAND_SCENE_H
#define STAGEHAND_SCENE_H

#include <stdbool.h>

typedef struct Stagehand Stagehand;

typedef union SDL_Event SDL_Event;

/**
 * @brief What a game scene should implement
 *
 * If a scene doesn't use some of the functions in the API (e.g., a main menu
 * scene with no use for `update()`), it may leave their pointers `NULL` at
 * construction. The framework checks if a scene function exists before calling
 * it, so leaving function pointers `NULL` is safe.
 */
typedef struct StagehandScene StagehandScene;
struct StagehandScene
{
    /**
     * @brief Initializes the scene's resources
     * @param self The scene this was called on
     * @return Whether the scene initialized successfully
     *
     * Use this for acquiring the scene's resources (e.g., text objects). Data
     * injected from outside, however (like the coordinates of a context menu
     * scene, say), should be initialized in the scene's constructor. `enter()`
     * can't capture that data since it has no parameters for it, and it should
     * be reserved for fallible, complex resource initialization.
     *
     * This is only called once, when the scene's been pushed onto the
     * framework's scene stack. Returning `false` signals that setup failed. The
     * framework will unwind the push (discarding the scene, meaning it never
     * becomes live). Crucially, the framework will NOT call `exit()` on a scene
     * whose `enter()` failed. A scene that fails partway is therefore
     * responsible for cleaning up whatever it already allocated before it
     * returns `false` in this function. In the case of non-singleton scenes
     * that live on the heap, that includes freeing themselves.
     */
    bool (*enter)(StagehandScene* self, Stagehand* sh);

    /**
     * @brief Advances the scene's simulation logic by one fixed timestep
     * @param self The scene this was called on
     * @param dt The fixed timestep in seconds (not wall-clock frame time, so
     * that the simulation advances deterministically)
     *
     * This is called once per fixed step, zero or more times per frame, while
     * the scene is within the "live band" of scenes receiving updates (i.e., if
     * it's the top scene or if every scene above it allows updates of the scene
     * below).
     */
    void (*update)(StagehandScene* self, Stagehand* sh, double dt);

    /**
     * @brief Draws the scene to a frame
     * @param self The scene this was called on
     * @param alpha The interpolation factor in [0, 1) between the previous and
     * current fixed-update states, optionally allowing smooth rendering for
     * continuous motion (e.g., camera pans) regardless of the display's refresh
     * rate
     *
     * This is called once per frame to draw the scene.
     *
     * Scenes are rendered bottom-to-top, so this scene draws over whatever is
     * beneath it.
     *
     * To use the `alpha`, your moving objects have to remember both their
     * previous and current simulated positions:
     * ```
     * typedef struct
     * {
     *     float prev_x, prev_y;   // where it was last tick
     *     float x, y;             // where it is this tick
     * } Entity;
     * ```
     * At the start of each fixed update, copy current into previous, then
     * advance:
     * ```
     * // inside `update()`
     * e->prev_x = e->x;
     * e->prev_y = e->y;
     * e->x += e->vx;   // simulate one tick forward
     * ```
     * Then at render time you don't draw `x`; you draw the blend:
     * ```
     * // inside `render()`
     * float draw_x = e->prev_x + (e->x - e->prev_x) * (float) alpha;
     * float draw_y = e->prev_y + (e->y - e->prev_y) * (float) alpha;
     * ```
     * That's a linear interpolation ("lerp"): `prev + (curr - prev) * alpha`.
     * When `alpha` is 0.3, you draw the object 30% of the way from where it was
     * to where it's going. This way, a sprite glides 102, 104, 106, 108 instead
     * of 104, 104, 108, 108, showing smooth motion on a display that's running
     * faster than your simulation, with the simulation still ticking at a
     * rock-steady 60 Hz (or whatever the fixed timestep duration is).
     */
    void (*render)(StagehandScene* self, Stagehand* sh, double alpha);

    /**
     * @brief Allows the scene to handle the given input event
     * @param self The scene this was called on
     * @param e The event to handle
     * @param cx The event's canvas x-coordinate (if applicable; 0 by default)
     * @param cy The event's canvas y-coordinate (if applicable; 0 by default)
     *
     * This is called only for the top (current) scene on receipt of user input.
     *
     * `cx`/`cy` are in canvas coordinates of the cursor (already converted from
     * window pixels so scenes never need to deal with window size or DPI
     * scaling themselves). If the event has no cursor coordinates (for example,
     * if it's a keyboard event), these are (0, 0).
     */
    void (*event)(StagehandScene* self,
                  Stagehand* sh,
                  const SDL_Event* e,
                  float cx,
                  float cy);

    /**
     * @brief Terminates the scene
     * @param self The scene this was called on
     *
     * This is called once, when the scene's been popped off of the framework's
     * scene stack.
     *
     * Use this to release the scene's resources and/or persist any scene state
     * that shouldn't be lost. A heap-allocated scene must free its own `state`
     * and then also free itself from within this function, but a `static` scene
     * must only free its `state`.
     */
    void (*exit)(StagehandScene* self, Stagehand* sh);

    /**
     * @brief Whether the scene below this one can also get `update()`s
     *
     * For example, a "pause scene" sets this to `false` so that everything
     * beneath it freezes, whereas a "non-modal inventory scene" sets it to
     * `true` so that the world keeps animating behind it (torches flicker,
     * monsters pace, particles fall)... if you like inventory management with
     * time pressure. Input (`event()`) still only goes to the top (current)
     * scene, as you'd expect, however -- this is only for updates, allowing the
     * scene immediately beneath this scene in the framework's scene stack to be
     * in the "live band" and receive updates before this scene does.
     */
    bool update_below;

    /**
     * @brief The opaque pointer to a scene's local data
     *
     * For example, if only the combat scene cares about some transient combat
     * data that doesn't need to outlive the scene (doesn't need to get saved or
     * loaded or passed to other scenes), it would go in here. Then the combat
     * scene can access it via the `self` parameter throughout the functions in
     * the scene API. Other examples are a menu's cursor position or a gameplay
     * scene's camera offset -- stuff nobody else should need. Such data can be
     * given to the scene via its constructor (the function that creates the
     * scene BEFORE the scene's `enter()` function runs).
     */
    void* state;
};

/**
 * @brief The scene stack API
 *
 * NOTE: Stack edits (both pushes and pops) are deferred: they are not applied
 * immediately but recorded as a pending command (a push also stores its scene
 * in `pending_scene`), then carried out by `scene_apply_pending()`. The main
 * loop applies pending edits at two points: at the top of each frame (honoring
 * edits requested during the previous events) and after each fixed-timestep
 * update pass (honoring edits requested during `update()`). Either way, the
 * stack is never mutated mid-iteration, so a scene can safely request an edit
 * from its own `update()` or `event()` without invalidating the scene the
 * framework is iterating upon.
 *
 * @warning Make sure only the current scene (at the top of the scene stack)
 * requests pushes or pops. Otherwise, since the framework allows multiple
 * scenes to update simultaneously, and because the framework has only one
 * pending command slot, the last scene to fill that slot with a request will
 * "win" while earlier requests will be lost. (In practice, this is unlikely
 * since flow-control -- as in: scene change -- decisions normally belong to the
 * top scene anyway, and the top scene's request will always win.) To fix this
 * limitation, the pending command slot should be made into a small FIFO queue.
 *
 * @{
 */
/**
 * @brief Pushes the given scene onto the stack at the start of the next frame
 *
 * When pushed, the scene becomes the top (active) scene, at which point its
 * `enter()` hook (if any) will be run.
 *
 * Scene ownership follows the scene's own lifetime contract: heap-allocated
 * scenes free themselves (and their state) in `exit()`; static singleton scenes
 * do not.
 *
 * NOTE: Only the active/top scene should request stack edits.
 *
 * NOTE: If `enter()` returns false, the push is aborted: the scene is not
 * added, and it is responsible for having freed itself (and its state).
 */
void stagehand_scene_push(Stagehand* sh, StagehandScene* s);

/**
 * @brief Pops the top scene from the scene stack at the start of the next frame
 *
 * When popped, the scene's `exit()` hook (if any) runs, giving it a chance to
 * release resources or persist its state before it is removed.
 *
 * Popping the last remaining scene empties the stack, which the main loop
 * treats as a signal to begin a clean shutdown of the program.
 *
 * NOTE: Only the active/top scene should request stack edits.
 */
void stagehand_scene_pop(Stagehand* sh);

/**
 * @return The current top (active) scene or `NULL` if the stack is empty
 *
 * NOTE: Pending push/pop requests won't be reflected here until they are
 * applied, which is either after the current update pass for edits made in
 * `update()` or at the top of the next frame for edits made in `event()`.
 */
StagehandScene* stagehand_scene_top(Stagehand* sh);
/** @} */

#endif
