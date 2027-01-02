/**
 * @file
 * @brief Application entry point and main driver
 *
 * This file has no `main()`. It defines `SDL_MAIN_USE_CALLBACKS` before
 * including `SDL_main.h`, which supplies `main()` and calls into the SDL
 * callbacks implemented here. We use the callback architecture because it's a
 * better fit for games than a handrolled main loop (e.g., it lets SDL drive the
 * main loop, which works on platforms where a blocking loop isn't allowed, like
 * Emscripten).
 *
 * Since this targets a game interface, graphics (GUI or otherwise) are scaled
 * with the window. We render to a canvas texture, so the dimensions and
 * coordinates used everywhere are in "canvas units" (relative to the canvas).
 * This is also known as a "fixed internal resoution" approach. As a result, the
 * canvas texture is the only thing we have to scale up to the window size,
 * right before rendering it. Since that means everything scales with the
 * window, DPI scaling isn't needed. We also don't use
 * `SDL_SetRenderLogicalPresentation()` since we're rendering everything to the
 * canvas texture (as opposed to directly to the window).
 */
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h> // WARNING: Only include in THIS source file!

#include "stagehand/stagehand.h"
#include "stagehand/game_hooks.h"
#include "stagehand/scene.h"
#include "stagehand/text.h"

#include <math.h>

static const SDL_Color s_color_black = { 0, 0, 0, 255 };

void stagehand_quit(Stagehand* sh)
{
    sh->quit_requested = true;
}

void stagehand_scene_push(Stagehand* sh, StagehandScene* s)
{
    SDL_assert_release(s &&
                       "Attempted to push a null scene!");
    SDL_assert_release(sh &&
                       "Attempted to push with a null framework object!");
    SDL_assert_release(sh->pending_cmd == CMD_NONE &&
               "A stack edit is already queued this step! See `scene.h` note.");
    if (!s || !sh) { return; }
    sh->pending_cmd = CMD_PUSH;
    sh->pending_scene = s;
}

void stagehand_scene_pop(Stagehand* sh)
{
    SDL_assert_release(sh &&
                       "Attempted to pop with a null framework object!");
    SDL_assert_release(sh->pending_cmd == CMD_NONE &&
               "A stack edit is already queued this step! See `scene.h` note.");
    if (!sh) { return; }
    sh->pending_cmd = CMD_POP;
}

/**
 * @return The current top (active) scene or `NULL` if the stack is empty
 *
 * NOTE: Pending push/pop requests won't be reflected here until they are
 * applied, which is either after the current update pass for edits made in
 * `update()` or at the top of the next frame for edits made in `event()`.
 */
static StagehandScene* scene_top(Stagehand* sh)
{
    SDL_assert_release(sh &&
                "Attempted to get the top scene from a null framework object!");
    if (!sh) { NULL; }
    return sh->scene_count ? sh->scenes[sh->scene_count - 1] : NULL;
}

/**
 * @brief Applies a deferred scene-stack command (if one is pending)
 *
 * This is called at the top of each frame (and again after each fixed-timestep
 * update that may have queued a command) to carry out a pending scene push or
 * pop. Deferring edits to this one point keeps the stack stable while scenes
 * are being iterated upon in the main loop/`SDL_AppIterate()`.
 *
 * @return Whether the framework should continue running or proceed to shutdown
 */
static bool scene_apply_pending(Stagehand* sh)
{
    switch (sh->pending_cmd)
    {
    case CMD_PUSH:
        /*
         * If the stack has room, push the pending scene onto it and let it
         * initialize itself with its `enter()` hook (if any).
         */
        SDL_assert_release(sh->scene_count < MAX_SCENES &&
                           "Pushing scene exceeded MAX_SCENES!");
        if (sh->scene_count < MAX_SCENES)
        {
            StagehandScene* s = sh->pending_scene;
            sh->scenes[sh->scene_count++] = s;
            if (s->enter && !s->enter(s, sh))
            {
                /*
                 * The scene failed to initialize itself.
                 *
                 * Hopefully, the scene freed whatever resources it allocated
                 * (including itself, if the scene was on the heap) before
                 * returning `false` from its `enter()` hook. (We can't call the
                 * scene's `exit()` hook here since that function has no way to
                 * know what's been initialized so far if the scene only
                 * initialized itself partway.)
                 *
                 * Either way, unwind the push and reject the scene.
                 */
                sh->scene_count--;
                sh->scenes[sh->scene_count] = NULL;
            }
        }
        break;
    case CMD_POP:
        /*
         * If the stack has scenes, remove the top scene and let it free its
         * resources with its `exit()` hook (if any).
         */
        if (sh->scene_count > 0)
        {
            StagehandScene* s = sh->scenes[--sh->scene_count];
            if (s->exit) { s->exit(s, sh); }
        }
        break;
    case CMD_NONE:
        break;
    }
    // Reset pending command info.
    sh->pending_cmd = CMD_NONE;
    sh->pending_scene = NULL;

    /*
     * If the scene stack is now empty after applying the command because the
     * last scene's been popped (e.g., a final "game over" screen dismissed
     * itself in its last `update()`), the framework should proceed to shutdown,
     * so this will return `false`. If the stack's non-empty, the framework
     * should keep running, so this will return `true`.
     */
    return sh->scene_count > 0;
}

/**
 * @brief Calculates how to scale and centrally-position the canvas to fit the
 * current state of the window
 *
 * This is called once, at startup, and then in response each size change (in
 * physical pixels) of the window.
 */
static void calc_canvas_scaling(Stagehand* sh)
{
    /*
     * NOTE: We need to use `SDL_GetWindowSizeInPixels()` to get the real
     * framebuffer size in physical pixels on high-DPI/4K/scaled displays in
     * case we're running on Wayland or macOS, where it's different from what we
     * get from `SDL_GetWindowSize()` or `SDL_GetDisplayBounds()`. (On X11 or
     * Windows, there's no difference.)
     *
     * For example, on Wayland, an 800×600 window will be 800×600 in pixels on a
     * monitor with 100% scale. On the same monitor set to 200% scale, the
     * 800×600 window will be 1600×1200 pixels.
     */
    int win_w = 0;
    int win_h = 0;
    SDL_GetWindowSizeInPixels(sh->win, &win_w, &win_h);

    // Get scale factors:
    float scale_w = (float) win_w / (float) sh->canvas_w;
    float scale_h = (float) win_h / (float) sh->canvas_h;
    /*
     * Keep aspect ratio by scaling both dimensions by the minimum scale factor.
     * For example, picturing the canvas as already centered:
     * ```
     * +-Window----------------------------------------------------------------+
     * |                                   .                                   |
     * |                                   .                                   |
     * |                                   . scale_h                           |
     * |                                   .                                   |
     * |                                   .                                   |
     * |                             +-Canvas----+                             |
     * |                             |           |                             |
     * |                             |           |.............................|
     * |                             |           |           scale_w           |
     * |                             +-----------+                             |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * +-----------------------------------------------------------------------+
     * ```
     * Eyeballing the diagram, say `scale_h` is smaller than `scale_w`. So we'll
     * scale the canvas by `scale_h`. Again, we have to scale by the smallest of
     * the two scale factors -- otherwise, you'll be cropping canvas content,
     * overscaling it outside of the bounds of the window. E.g., we don't want
     * this, produced by scaling by the largest scale factor, `scale_w`:
     * ```
     * +-Canvas----------------------------------------------------------------+
     * |///////////////////////////////////////////////////////////////////////|
     * |///////////////////////////////////////////////////////////////////////|
     * |////////////////////////// Overscaled content /////////////////////////|
     * |////////////////////////// outside the window! ////////////////////////|
     * |///////////////////////////////////////////////////////////////////////|
     * |///////////////////////////////////////////////////////////////////////|
     * +-Window----------------------------------------------------------------+
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * |                                                                       |
     * +-----------------------------------------------------------------------+
     * |///////////////////////////////////////////////////////////////////////|
     * |///////////////////////////////////////////////////////////////////////|
     * |///////////////////////////////////////////////////////////////////////|
     * |///////////////////////////////////////////////////////////////////////|
     * |///////////////////////////////////////////////////////////////////////|
     * |///////////////////////////////////////////////////////////////////////|
     * +-----------------------------------------------------------------------+
     * ```
     * We want this, produced by scaling by the smaller scale factor, `scale_h`:
     * ```
     * +-Window-----+-Canvas---------------------------------------+-----------+
     * |            |                                              |           |
     * |            |                                              |     p     |
     * |            |                                              |     i     |
     * |            |                                              |     l     |
     * |            |                                              |     l     |
     * |            |                                              |     a     |
     * |            |                                              |     r     |
     * |            |                                              |     b     |
     * |            |                                              |     o     |
     * |            |                                              |     x     |
     * |            |                                              |     i     |
     * |            |                                              |     n     |
     * |            |                                              |     g     |
     * |            |                                              |           |
     * |            |                                              |           |
     * +------------+----------------------------------------------+-----------+
     * ```
     * You might also choose to use an `int` for the scale factor instead
     * of a `float` (or, equivalently, floor it down to a whole number) for
     * non-fractional scaling, preserving the fidelity of pixel art. Fractional
     * scaling would scale pixel graphics unevenly (causing "pixel jitter"):
     * https://youtu.be/d6tp43wZqps?t=89
     *
     * If `scale_h` above were a whole number, we'd prevent uneven scaling at
     * the cost of more letterboxing and pillarboxing around the canvas:
     * ```
     * +-Window----------------------------------------------------------------+
     * |                                                                       |
     * |               +-Canvas--------------------------------+        p      |
     * |               |                                       |        i      |
     * |               |                                       |        l      |
     * |               |                                       |        l      |
     * |               |                                       |        a      |
     * |               |                                       |        r      |
     * |               |                                       |        b      |
     * |               |                                       |        o      |
     * |               |                                       |        x      |
     * |               |                                       |        i      |
     * |               |                                       |        n      |
     * |               |                                       |        g      |
     * |               +---------------------------------------+               |
     * |                  l  e  t  t  e  r  b  o  x  i  n  g                   |
     * +-----------------------------------------------------------------------+
     * ```
     *
     * You could also scale the width and the height individually, by whatever
     * scale factor you get by dividing the canvas width and height by the
     * window's width and height, respectively. This way, if you make the window
     * extremely skinny, the graphics would warp to be extremely skinny. But, if
     * you scale both canvas dimensions by one scale factor (the smallest of the
     * two scale factors, specifically), you'll keep the canvas's aspect ratio.
     */
    sh->scale = (scale_w < scale_h) ? scale_w : scale_h;
    if (!sh->fractional_scaling)
    {
        // Floor the scale factor to a whole integer for non-fractional scaling.
        sh->scale = floorf(sh->scale);
    }

    // Center the scaled canvas in the window:
    sh->offset_x = roundf(
        ((float) win_w - ((float) sh->canvas_w * sh->scale)) / 2);
    sh->offset_y = roundf(
        ((float) win_h - ((float) sh->canvas_h * sh->scale)) / 2);
}

/**
 * @brief Converts the given pixel coordinates to canvas coordinates, writing
 * them to the given out pointers
 */
static void pixel_to_canvas(Stagehand* sh,
                            float const wx, float const wy,
                            float* cx, float* cy)
{
    /*
     * Convert from pixel coords to canvas coords by subtracting the canvas's
     * letterbox offsetting and divide by canvas blit scale.
     */
    *cx = (wx - sh->offset_x) / sh->scale;
    *cy = (wy - sh->offset_y) / sh->scale;
}

/**
 * @brief Called once, before anything else, to do startup work
 *
 * Here, things should be initialized in the following order:
 *     - SDL itself
 *     - The framework object
 *     - Its window
 *     - Its renderer
 *     - Its canvas
 *     - Its stateful subsystems (e.g., text, audio)
 *     - The game (its root data object containing all its stuff)
 *     - The game's initial scene
 * (This is the opposite order of the clean up in that'll happen in
 * `SDL_AppQuit()`.)
 */
SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv)
{
    (void) argc; (void) argv; // Unused

    // Ask the game for its high-level details.
    StagehandGameInfo const gi = game_info();

    // Set metadata before initializing SDL.
    SDL_SetAppMetadata(gi.name, gi.version, gi.identifier);

    // Initialize SDL.
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_Log("SDL initialization failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    Stagehand* sh = SDL_calloc(1, sizeof(*sh));
    if (!sh) { return SDL_APP_FAILURE; }
    *appstate = sh;

    // Use the game's desired values.
    if (gi.canvas_w <= 0 || gi.canvas_h <= 0)
    {
        SDL_Log("Canvas dimensions must be greater than 0!");
        return SDL_APP_FAILURE;
    }
    sh->canvas_w = gi.canvas_w;
    sh->canvas_h = gi.canvas_h;
    if (gi.fixed_timestep_ns <= 0)
    {
        SDL_Log("Fixed timestep must be greater than 0!");
        return SDL_APP_FAILURE;
    }
    sh->fixed_timestep_ns = gi.fixed_timestep_ns;

    /*
     * Create the game window on the primary monitor (except NON-fullscreen
     * windows on Wayland, where only fullscreen windows can be placed on a
     * specific display and non-fullscreen windows typically spawn where the
     * cursor currently is no matter what).
     */
    SDL_DisplayID const primary_display = SDL_GetPrimaryDisplay();
    if (primary_display == 0)
    {
        SDL_Log("Primary monitor detection failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_Rect primary_display_bounds = { 0 };
    if (!SDL_GetDisplayBounds(primary_display, &primary_display_bounds))
    {
        SDL_Log("Primary monitor bound detection failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props,
                          SDL_PROP_WINDOW_CREATE_TITLE_STRING,
                          gi.name);
    SDL_SetNumberProperty(props,
                          SDL_PROP_WINDOW_CREATE_X_NUMBER,
                          primary_display_bounds.x);
    SDL_SetNumberProperty(props,
                          SDL_PROP_WINDOW_CREATE_Y_NUMBER,
                          primary_display_bounds.y);
    /*
     * WARNING: Because we request `HIGH_PIXEL_DENSITY`, we can't assume the
     * window will ACTUALLY have the given width and height here in physical
     * pixels! That's why, later, when we need to figure out our scale factor,
     * we'll still have to call `SDL_GetWindowSizeInPixels()`.
     */
    SDL_SetNumberProperty(props,
                          SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER,
                          sh->canvas_w);
    SDL_SetNumberProperty(props,
                          SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER,
                          sh->canvas_h);
    SDL_SetBooleanProperty(props,
                           SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN,
                           true);
    SDL_SetBooleanProperty(props,
                           SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN,
                           gi.fullscreen_window);
    SDL_SetBooleanProperty(props,
                           SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN,
                           gi.resizable_window);
    /*
     * Hiding the window initially serves as a "flicker guard". It's a purely
     * cosmetic thing. Showing the window when it's created means you might see
     * a few frames of it in an intermediate state, before its properties have
     * been applied. If it's hidden, we use `SDL_SyncWindow()` to wait for the
     * properties to get applied off-screen, and then show the window for the
     * first time in its final state.
     */
    SDL_SetBooleanProperty(props,
                           SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN,
                           true);

    // Create the window.
    sh->win = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    if (!sh->win)
    {
        SDL_Log("Window creation failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    // The window should never be smaller than the canvas:
    SDL_SetWindowMinimumSize(sh->win, sh->canvas_w, sh->canvas_h);

    // Create the renderer:
    sh->ren_ = SDL_CreateRenderer(sh->win, NULL);
    if (!sh->ren_)
    {
        SDL_Log("Renderer creation failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    // Set the blend more to respect alpha values on primitives (e.g., rects).
    SDL_SetRenderDrawBlendMode(sh->ren_, SDL_BLENDMODE_BLEND);

    // Wait for property finalization before dropping the flicker guard.
    SDL_SyncWindow(sh->win);
    SDL_ShowWindow(sh->win);
    // Wait for mapping finalization before querying the window for stuff.
    SDL_SyncWindow(sh->win);

    if (gi.vsync_enabled)
    {
        SDL_SetRenderVSync(sh->ren_, SDL_RENDERER_VSYNC_ADAPTIVE);
    }
    else
    {
        SDL_SetRenderVSync(sh->ren_, SDL_RENDERER_VSYNC_DISABLED);
    }

    // Calculate how we should initially scale the canvas to fit the window.
    calc_canvas_scaling(sh);

    // Create the canvas.
    sh->canvas = SDL_CreateTexture(sh->ren_,
                                   SDL_PIXELFORMAT_RGBA32,
                                   SDL_TEXTUREACCESS_TARGET,
                                   sh->canvas_w, sh->canvas_h);
    if (!sh->canvas)
    {
        SDL_Log("Canvas creation failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    sh->fractional_scaling = gi.fractional_scaling;
    sh->scale_mode = gi.scale_mode;
    SDL_SetTextureScaleMode(sh->canvas, sh->scale_mode);

    // Prime simulation timestep.
    sh->last_ns = SDL_GetTicksNS();

    // Create all stateful subsystems.
    sh->text = stagehand_text_subsystem_init_(sh->ren_);

    // Create the game.
    void* game = game_create(sh);
    if (!game)
    {
        return SDL_APP_FAILURE;
    }
    sh->user_data = game;

    /*
     * Get the game's initial scene.
     *
     * Apply the initial scene here so we can catch a startup failure. We can't
     * defer this to `SDL_AppIterate()` since, in that function, an empty stack
     * means a clean, successful shutdown (not a startup failure shutdown) and,
     * also, SDL might call `SDL_AppEvent()` first, before `SDL_AppIterate()`.
     */
    stagehand_scene_push(sh, game_initial_scene());
    if (!scene_apply_pending(sh)) { return SDL_APP_FAILURE; }

    return SDL_APP_CONTINUE;
}

/**
 * @brief Called over and over to do updates and rendering
 */
SDL_AppResult SDL_AppIterate(void* appstate)
{
    Stagehand* sh = (Stagehand*) appstate;

    /**********
     * Update *
     **********/

    /*
     * Quit on explicit request or if the prior frame empties the stack with its
     * its pending command.
     *
     * Running the pending command BEFORE honoring a quit request is worth it
     * just so any freshly-pushed scenes don't leak right before quitting (so
     * they can be reaped with the rest of the scene stack at shutdown).
     */
    bool const still_have_scenes = scene_apply_pending(sh);
    if (sh->quit_requested || !still_have_scenes) { return SDL_APP_SUCCESS; }

    // Fixed timestep accumulation
    Uint64 now = SDL_GetTicksNS();
    Uint64 frame = now - sh->last_ns;
    sh->last_ns = now;
    // Clamp arbitrarily to avoid the "spiral of death" after a stall.
    if (frame > (Uint64) 250 * SDL_NS_PER_MS)
    {
        frame = (Uint64) 250 * SDL_NS_PER_MS;
    }
    sh->accum_ns += frame;

    // FPS accumulation
    sh->fps_acc_ns += frame;

    // Seconds per fixed update tick (to feed to update/animation math below)
    double const fixed_timestep_s =
        (double) sh->fixed_timestep_ns / (double) SDL_NS_PER_SECOND;

    // Simulate however many ticks of the fixed timestep we've accumulated.
    SDL_assert_release(sh->scene_count > 0); // Guaranteed by shutdown guards
    while (sh->accum_ns >= sh->fixed_timestep_ns)
    {
        /*
         * To allow multiple scenes to update simultaneously (like when a scene
         * allows the scene(s) beneath to keep updating), we update every scene
         * in the "live band".
         *
         * We determine the live band per step (of our fixed timestep), not per
         * frame, so that, in case a scene's `update()` changes the scene stack
         * by pushing or popping, the next step recomputes the band against the
         * edited stack.
         *
         * We need to determine how far down the live band (the contiguous
         * subset of scenes that should keep updating) extends.
         *
         * For example, if we have a stack like this, with 'T' being
         * `update_below = true` and 'F' being `update_below = false`...
         * ```
         * 5: T <-- top
         * 4: T
         * 3: F <-- lowest
         * 2: F
         * 1: T
         * 0: F
         * ```
         * ...scenes 5-to-3 are in the live band. 5-to-3 are the scenes that are
         * going to be updating (3's 'F' just means that 3 doesn't want 2 to
         * keep updating), and 2-to-0 will remain frozen, getting no updates.
         *
         * So find the bottom of the live band, searching downward from the top:
         */
        int top = sh->scene_count - 1;
        int lowest = top; // The lowest scene that lets scenes below update
        while (lowest > 0 && sh->scenes[lowest]->update_below) { lowest--; }

        /*
         * Recalling the example from the scene docs, with the "world scene"
         * producer and the overlaying "nventory scene" consumer, the
         * consumer-above-producer relationship means we want to update scenes
         * bottom-to-top in the stack (so that consumers can reflect the latest
         * state of the producers under them in the current fixed timestep tick,
         * in which all the scenes in the live band update their state).
         *
         * That's why the live band is arranged from bottom-to-top (from
         * `lowest` up through the top of the stack). In other words, the
         * following subspan will be [3, 4, 5] per the diagram above.
         */
        for (int i = lowest; i <= top; ++i)
        {
            StagehandScene* s = sh->scenes[i];
            SDL_assert_release(s);
            if (s->update) { s->update(s, sh, fixed_timestep_s); }
        }

        // So that's another tick of the fixed timestep simulated.
        sh->accum_ns -= sh->fixed_timestep_ns;

        /*
         * An `update()` may have requested a stack edit; honor it before the
         * next step so the following tick sees the new top and band (and, as
         * usual, quit after the last scene's been popped).
         */
        if (sh->pending_cmd != CMD_NONE)
        {
            if (!scene_apply_pending(sh)) { return SDL_APP_SUCCESS; }
        }
    }

    /**********
     * Render *
     **********/

    /*
     * Whatever's left in our accumulator is less than one full tick, so we can
     * divide to get an "alpha" in [0, 1). This is how far we are, in time,
     * between the previous simulation step and the next one:
     *     - alpha ≈ 0.0: "I just finished a simulation tick; almost no time has
     *                    passed since."
     *     - alpha ≈ 0.99: "I'm nearly a full tick past the last update; the
     *                     *next* tick is almost already here."
     * If the game's rendering logic can make use of it, applying the alpha will
     * keep rendering smooth regardless of refresh rate (per the well-known "Fix
     * Your Timestep" pattern) for continuous motion (e.g., camera pans).
     */
    double alpha = (double) sh->accum_ns / (double) sh->fixed_timestep_ns;

    /*
     * Clear the canvas of the previous frame. This is necessary since contents
     * persist across frames, and, unless some bottom scene fully repaints every
     * pixel of the canvas, areas not repainted will have ghosting/smearing.
     */
    SDL_SetRenderTarget(sh->ren_, sh->canvas);
    SDL_SetRenderDrawColor(sh->ren_,
                            s_color_black.r,
                            s_color_black.g,
                            s_color_black.b,
                            s_color_black.a);
    SDL_RenderClear(sh->ren_);
    /*
     * Then render all renderable scenes of the current frame on the canvas from
     * bottom-to-top (so that overlays render on top of stuff). Since the bottom
     * of the stack is at index 0, that's just a simple loop starting from 0:
     */
    for (int i = 0; i < sh->scene_count; ++i)
    {
        StagehandScene* const s = sh->scenes[i];
        if (s->render) { s->render(s, sh, alpha); }
    }

    /*
     * Similarly, we also have to clear the window to clear the previous frame's
     * painted pixels over letterboxed areas, if nothing else.
     */
    SDL_SetRenderTarget(sh->ren_, NULL);
    SDL_SetRenderDrawColor(sh->ren_,
                           s_color_black.r,
                           s_color_black.g,
                           s_color_black.b,
                           s_color_black.a);
    SDL_RenderClear(sh->ren_);

    // Then render the canvas, scaled and centered with letterboxing.
    SDL_FRect dst_scaled_and_letterboxed =
    {
        sh->offset_x, sh->offset_y,
        (float) sh->canvas_w * sh->scale, (float) sh->canvas_h * sh->scale,
    };
    SDL_RenderTexture(sh->ren_, sh->canvas, NULL, &dst_scaled_and_letterboxed);

    SDL_RenderPresent(sh->ren_); // Show current frame!

    // Calculate FPS and report it every second.
    sh->fps_acc++;
    if (sh->fps_acc_ns >= SDL_NS_PER_SECOND)
    {
        sh->fps = sh->fps_acc; // Store last second's FPS
        sh->fps_acc = 0; // Reset for next second
        sh->fps_acc_ns -= SDL_NS_PER_SECOND; // `-=` to count overshoot
    }

    return SDL_APP_CONTINUE;
}

/**
 * @brief Called whenever an SDL event arrives
 */
SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event)
{
    Stagehand* sh = (Stagehand*) appstate;

    /*
     * Convert window coords to pixel coords upfront (for portability).
     *
     * After that, for any events that bear coords, we'll convert those pixel
     * coords to canvas coords.
     */
    SDL_ConvertEventToRenderCoordinates(sh->ren_, event);
    float cx = 0.0F;
    float cy = 0.0F;
    switch (event->type)
    {
        case SDL_EVENT_QUIT:
            return SDL_APP_SUCCESS; // Quit
        case SDL_EVENT_MOUSE_MOTION:
            pixel_to_canvas(sh, event->motion.x, event->motion.y, &cx, &cy);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            pixel_to_canvas(sh, event->button.x, event->button.y, &cx, &cy);
            // switch (event->button.button)
            // {
            //     case SDL_BUTTON_LEFT: // Left click
            //         // Print window coordinates
            //         puts("Clicked @");
            //         printf("\t(%g, %g) window coords\n",
            //                event->button.x, event->button.y);
            //         // Print canvas coordinates
            //         printf("\t(%g, %g) canvas coords\n", cx, cy);
            //         break;
            // }
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            /*
             * Rescale when the window's pixel size changes.
             *
             * NOTE: `SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED` is the only event we
             * actually need to handle because it fires whenever the window's
             * pixel size changes. That means it covers manual resizes of the
             * window (which trigger `SDL_EVENT_WINDOW_RESIZED`) -- since
             * changes of the window's logical size also entail pixel size
             * changes -- and it also handles movements of the window to
             * displays with different pixel densities -- in which case the
             * window's logical size doesn't change but its pixel size still
             * does.
             */
            calc_canvas_scaling(sh);
            break;
        default: break;
    }

    // Pass the event to the current scene to handle it how (or if) it wants to.
    StagehandScene* current_scene = scene_top(sh);
    if (current_scene && current_scene->event)
    {
        current_scene->event(current_scene, sh, event, cx, cy);
    }

    return SDL_APP_CONTINUE;
}

/**
 * @brief Called once, when terminating the app, to do cleanup work
 *
 * Cleanup should happen in reverse order of initialization:
 *     - The game's scene(s)
 *     - The game (its root data object containing all its stuff)
 *     - The framework's stateful subsystems (e.g., text, audio)
 *     - The framework's canvas
 *     - The framework's renderer
 *     - The framework's window
 *     - The framework object
 *     - SDL itself
 *
 * Scenes get cleanup before game data since scenes might hold references to
 * game data.
 *
 * Likewise, cleaning up the game before the framework ensures that things which
 * need to be released by any of the framework's subsystems, like fonts, can be
 * released before those subsystems are killed.
 *
 * Likewise, those framework subsystems may depend on the framework's SDL
 * window, renderer, etc., so they should be killed before the framework and its
 * SDL stuff is cleaned up. That's why the framework and SDL itself are last.
 */
void SDL_AppQuit(void* appstate, SDL_AppResult result)
{
    (void) result; // Unused

    Stagehand* sh = (Stagehand*) appstate;
    if (!sh) { return; } // In case failure happened before app state allocation

    // The game's scene(s)
    while (sh->scene_count > 0)
    {
        StagehandScene* s = sh->scenes[--sh->scene_count];
        if (s->exit) { s->exit(s, sh); }
    }

    // The game (its root data object containing all its stuff)
    game_destroy(sh->user_data);

    // The framework's stateful subsystems (e.g., text, audio)
    stagehand_text_subsystem_destroy_(sh->text);

    // The framework's canvas
    if (sh->canvas) { SDL_DestroyTexture(sh->canvas); }

    // The framework's renderer
    if (sh->ren_) { SDL_DestroyRenderer(sh->ren_); }

    // The framework's window
    if (sh->win) { SDL_DestroyWindow(sh->win); }

    // The framework object
    SDL_free(sh);

    // SDL itself
    SDL_Quit();
}
