#include "stagehand/text.h"
#include "stagehand/stagehand.h"
#include "stagehand/graphics.h"

#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_error.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <assert.h>

typedef struct StagehandTextSubsystem
{
    TTF_TextEngine* eng;
} StagehandTextSubsystem;

StagehandTextSubsystem* stagehand_text_subsystem_init_(SDL_Renderer* r)
{
    if (!TTF_Init())
    {
        SDL_Log("SDL_ttf initialization failed: %s", SDL_GetError());
        return NULL;
    }

    StagehandTextSubsystem* ts = SDL_calloc(1, sizeof(*ts));
    if (!ts) { return NULL; }

    ts->eng = TTF_CreateRendererTextEngine(r);

    return ts;
}

void stagehand_text_subsystem_destroy_(StagehandTextSubsystem* ts)
{
    TTF_DestroyRendererTextEngine(ts->eng);
    SDL_free(ts);

    TTF_Quit();
}

TTF_Text* stagehand_text_create(StagehandTextSubsystem* ts,
                                TTF_Font* f,
                                const char* s)
{
    TTF_Text* text = TTF_CreateText(ts->eng, f, s, 0);

    if (!text)
    {
        SDL_Log("Text creation failed: %s", SDL_GetError());
        return NULL;
    }

    return text;
}

void stagehand_text_destroy(TTF_Text* t)
{
    TTF_DestroyText(t);
}

void stagehand_text_set_string(TTF_Text* t, const char* s)
{
    TTF_SetTextString(t, s, 0);
}

void stagehand_text_set_color(TTF_Text* t, SDL_Color* c)
{
    TTF_SetTextColor(t, c->r, c->g, c->b, c->a);
}

SDL_FRect stagehand_text_get_dimensions(TTF_Text* t)
{
    int x;
    int y;
    int w;
    int h;

    TTF_GetTextSize(t, &w, &h);
    TTF_GetTextPosition(t, &x, &y);

    return (SDL_FRect) { (float) x, (float) y, (float) w, (float) h };
}

SDL_FRect stagehand_text_centered(TTF_Text* t, SDL_FRect* centered_upon)
{
    // Get the text's rectangle, center it, and return it.
    int w;
    int h;
    TTF_GetTextSize(t, &w, &h);
    SDL_FRect text_rect = { 0, 0, (float) w, (float) h };
    text_rect = stagehand_centered_rect(&text_rect, centered_upon);

    return text_rect;
}

SDL_FRect stagehand_text_canvas_centered(Stagehand* sh, TTF_Text* t)
{
    return stagehand_text_centered(t,
                                   &(SDL_FRect)
                                   {
                                       0,
                                       0,
                                       (float) sh->canvas_w,
                                       (float) sh->canvas_h,
                                   });
}

void stagehand_text_draw(TTF_Text* t, float cx, float cy)
{
    // Make sure `TTF_SetTextPosition()` hasn't been called on the text object.
    int set_x;
    int set_y;
    TTF_GetTextPosition(t, &set_x, &set_y);
    assert(set_x == 0);
    assert(set_y == 0);

    // Draw the text object.
    bool const drawn = TTF_DrawRendererText(t, cx, cy);
    assert(drawn);
}

void stagehand_text_draw_easy(StagehandTextSubsystem* ts,
                              TTF_Font* f,
                              SDL_Color* c,
                              const char* s,
                              float cx,
                              float cy)
{
    TTF_Text* text = stagehand_text_create(ts, f, s);
    if (!text) { return; }
    stagehand_text_set_color(text, c);
    stagehand_text_draw(text, cx, cy);
    stagehand_text_destroy(text);
}
