#ifndef STAGEHAND_TEXT_H
#define STAGEHAND_TEXT_H

/**
 * @brief Provides text services
 *
 * This owns the `TTF_TextEngine` used for text rendering and manages the
 * `SDL_ttf` library's lifetime. Since this is a stateful subsystem, it lives as
 * an opaque handle in the framework object.
 *
 * Game scenes are expected to own the text objects created via this service,
 * which they update, render, and dispose of via this subsystem as needed. Also,
 * the game is expected to own the font assets and to have opened them before
 * passing them to this subsystem and to close them when it's done with them.
 */
typedef struct StagehandTextSubsystem StagehandTextSubsystem;

typedef struct Stagehand Stagehand;

typedef struct SDL_Renderer SDL_Renderer;
typedef struct SDL_Color SDL_Color;
typedef struct SDL_FRect SDL_FRect;
typedef struct TTF_Text TTF_Text;
typedef struct TTF_Font TTF_Font;

/**
 * @brief The constructor and destructor for the entire text subsystem
 *
 * @warning These should NOT be used by game code! They're only used by the
 * framework to store the text subsystem inside the framework object at the
 * start of the program and destroy it at the end of the program.
 * @{
 */
StagehandTextSubsystem* stagehand_text_subsystem_init_(SDL_Renderer*);
void stagehand_text_subsystem_destroy_(StagehandTextSubsystem*);
/**
 * @}
 */

/**
 * @return An owning handle to a text object with the given null-terminated
 * string and font
 *
 * NOTE: The game is expected to have already called `TTF_OpenFontIO()` on the
 * given font before passing it to this function. Also, the game is expected to
 * eventually pass the returned text object to `stagehand_text_destroy()` when
 * it's done with it.
 */
TTF_Text* stagehand_text_create(StagehandTextSubsystem*,
                                TTF_Font*,
                                const char*);

/**
 * @brief Destroys the given text object
 */
void stagehand_text_destroy(TTF_Text*);

/**
 * @brief Updates the given text to the given null-terminated string
 *
 * @warning Stored text sizes and centered positions should be recomputed after
 * calling this function! (When the text changes, its size naturally does too.)
 */
void stagehand_text_set_string(TTF_Text*, const char*);

/**
 * @brief Updates the given text to the given color
 */
void stagehand_text_set_color(TTF_Text*, SDL_Color*);

/**
 * @return The size and position of the given text
 *
 * NOTE: Since `TTF_Text` only stores `int` coordinates, it's at risk of being
 * slightly off by half a pixel or so relative to the `float` coordinates
 * initially stored in the given text.
 */
SDL_FRect stagehand_text_get_dimensions(TTF_Text*);

/**
 * @return The position and size of the given text's bounding rectangle when
 * centered within the given rectangle
 * @param centered_upon What to center the text upon
 */
SDL_FRect stagehand_text_centered(TTF_Text*, SDL_FRect* centered_upon);

/**
 * @return The position and size of the given text's bounding rectangle when
     * centered within the entire canvas (i.e., the entire window)
 */
SDL_FRect stagehand_text_canvas_centered(Stagehand*, TTF_Text*);

/**
 * @brief Draws the given text object with its top-left corner at the given
 * canvas coordinates
 *
 * @warning Do not call `TTF_SetTextPosition()` on text objects passed here!
 * `SDL_ttf` stores that value as an OFFSET (not a position!) applied at draw
 * time, which interacts badly with this function's positioning. Drawing at
 * (0, 0) to compensate doesn't seem to help, which may be due to an SDL bug at
 * time of writing: https://github.com/libsdl-org/SDL_ttf/issues/626
 */
void stagehand_text_draw(TTF_Text*, float cx, float cy);

/**
 * @brief Immediately draws the given null-terminated string (in the given font
 * and color, at the given canvas coordinates) without user code having to
 * manage a `TTF_Text` object
 *
 * @warning This should be used sparingly (e.g., for debug/one-shot text) since
 * it involves an allocation of an internal `TTF_Text` on every single draw!
 */
void stagehand_text_draw_easy(StagehandTextSubsystem*,
                              TTF_Font*,
                              SDL_Color*,
                              const char*,
                              float cx,
                              float cy);

#endif
