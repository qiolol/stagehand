# Stagehand

This is an SDL3 game framework! This handles (or is set up to *potentially* handle) all the boring, technical SDL boilerplate so each of your games doesn't have to. That's why it's named "Stagehand": its job is to set up the scenery, lights, sound, and to run the show behind the scenes.

This framework uses the fixed internal resolution approach, with a canvas texture that everything gets rendered to. It converts everything to coordinates on that canvas, it handles high-DPI by scaling the canvas as needed without your game worrying about any of the math, and it runs with a fixed timestep (and optional interpolation for smoothing animations like camera pans). The framework uses SDL's hardware-accelerated 2D renderer. Its architecture is also compatible with heavy duty 3D rendering via SDL's GPU API using shaders (supplied by the game like all of the game's other assets), but that's gonna require more implementation work (GPU and shader programming is no joke).

## Prerequisites

- SDL3 (including its [satellite libraries](https://wiki.libsdl.org/SDL3/FrontPage#satellite-libraries), like SDL3_image, SDL3_ttf, etc.)
- CMake

## Overview

Your game is the "content" that plugs into the framework and is run by the framework. You should never need to touch any of the framework's files; you lay out your game as a set of "scenes" and provide assets, and the framework will do the rest. A codebase will then be split between reusable "framework code" and bespoke "game code":

- Framework code knows about SDL, windows, scaling, timing, the main loop or the callbacks, rendering text, playing audio, writing files with arbitrary content atomically, scheduling scenes defined by game code...
- Game code knows about the game's states, rules, GUI, what scenes it provides and how to render/update them, what inputs matter, and what data to save and load.

If code would look identical across two totally different games, it *should* be framework code; if it captures this game's specific data or rules, it's game code.

## Idealized directory layout

Here's a simplified version of what a codebase would look like:

```
├── stagehand/           # The framework
│   ├── stagehand.c/.h   # `main()` entry point + central framework object
│   ├── game_hooks.h     # Contract your game must implement
│   ├── scene.h          # Contract your scenes must implement + related API
│   ├── graphics.c/.h    # Graphics helpers (texture loading, rendering, etc.)
│   ├── text.c/.h        # Rendering text
│   ├── audio.c/.h       # Playing sound (TODO)
│   └── file_io.c/.h     # Reading/writing files with arbitrary data (TODO)
└── game/                # Your game
    ├── game.h           # Header-only aggregate of global game data
    ├── game_state.c/.h  # Mutable data (e.g., player HP) + related helpers
    ├── assets.c/.h      # Immutable data (e.g., textures) + related helpers
    ├── game_hooks.c     # Implements the `stagehand/game_hooks.h` contract
    ├── scenes.h         # Catalog of scene constructors
    ├── menu_scene.c     # A scene, implementing `stagehand/scene.h`
    ├── level_scene.c    # Another scene
    └── serializer.c/.h  # Save/load logic, using `stagehand/file_io.h`
```

Where's "`main.c`", you ask? It's `stagehand/stagehand.c`! `main()` is provided by the framework (actually, by SDL, via `SDL_main.h`), *not* by the executable of the game using the framework. That's the kind of tyranny (or "inversion of control") that makes this a "framework" instead of a "library".

The stuff in `stagehand/` never `#include`s anything from `game/`. Dependencies point in only one direction: `game/` stuff consumes `stagehand/` stuff. In the actual (non-*idealized*) directory layout, headers are in `stagehand/include/stagehand/`, with the inner `stagehand/` directory there so that the headers can be consumed in a "namespaced" way, like `#include "stagehand/header.h"`, which makes it obvious they belong to the framework and avoids name collisions. Any headers in `stagehand/src/` are private and should *not* be consumed by your game.

A game makes heavy use of the `Stagehand` object defined in `stagehand/stagehand.h`. The framework provides services which come in two forms:

- Stateless subsystems (for these, game code just includes their header and call their functions)
- Stateful subsystems (these have lifetime demands, so game code accesses them through opaque pointers in the `Stagehand` object and calls their functions using those instances)

## What your game needs to tell the framework

When the framework starts up, it needs to ask the game some questions via the hooks in `stagehand/game_hooks.h`:

| Hook                     | Framework asks...                                      |
|--------------------------|--------------------------------------------------------|
| `game_info()`            | What are your high-level details and desired options?  |
| `game_create(Stagehand*)`| What do you need to allocate on startup?               |
| `game_initial_scene()`   | What scene do I start on? (E.g., your main menu)       |
| `game_destroy(void*)`    | What cleanup do you need to do at shutdown?            |

A game must implement these hooks in its own `game/game_hooks.c`.

`game_info()` returns a struct defined in `stagehand/game_hooks.h` that declares, among other things, your game's desired canvas resolution. Throughout your game code, you can simply base all dimensions/coordinates on the canvas resolution that your game defines in that struct. In other words, **your game code never has to worry about any window scaling or coordinate conversions**! The struct can also tell the framework what type of rendering your game wants. Since the framework's renderer can theoretically differ depending on what you pick, you should use the `stagehand/graphics.h` helpers in your rendering code rather than native SDL rendering functions with the renderer in the `Stagehand` object.

`game_create()` returns a `void*` to whatever *you* choose to serve as your game's root data object. This should be where all your *global* resources live -- stuff that many or all of your scenes would need to access, like assets, player state, save data, etc. The framework will store this `void*` in the `Stagehand` object, allowing all of your scenes to access it. (For example, take player HP: the main gameplay scene updates player HP during combat with NPCs, and then a "player stats" dialog scene reads player HP to display it. Both scenes do this by accessing and casting the `void*` in the `Stagehand` object.) The framework also passes the `void*` back via the `game_destroy()` hook to let your game clean all of its data up on shutdown.

NOTE: For manual allocations, it's recommended to use SDL's allocation functions (`SDL_calloc()`, `SDL_free()`). `SDL_free()` is mandatory for raw memory allocated by SDL, like stuff from `SDL_GetBasePath()` or `SDL_LoadFile()`, which you might have in what you return from `game_create()`. They also allow all of your allocations to use the same allocator set via `SDL_SetMemoryFunctions()`. For allocations of non-SDL stuff in your scenes, it's optional, but using the same functions everywhere is also less cognitive overhead.

That's all the high-level paperwork! Everything else is handled in your `game/` code, which should be structured as a series of "scenes".

## Scenes

Broadly, a scene is a "screen" of your game:

- The main menu is a scene.
- An area where the gameplay happens (e.g., a tile map or a platformer level) is a scene.
- A pause overlay is a scene.
- An inventory dialog is a scene.

More specifically, a scene should represent a *mode of interaction* of your game, *not* a way to simply partition the game's data. I love roguelikes, so I'll use that genre as the example here. In a roguelike, does descending the stairs change how the player interacts? No -- you're still walking, bumping into monsters, picking up loot. It's the same mode; only the data behind it changed. So descending the stairs would happen in the same gameplay scene by loading/generating a new map that lives inside that scene (or, better yet, inside your `game/game_state.h` object(s), which the gameplay scene is just a thin view/controller over) rather than creating a new gameplay scene for each level of a dungeon. The modes in a roguelike would be things like:

- Gameplay
- Inventory
- Simple menus or dialogs
- Targeting/look
- Game over screen

These modes are generally the lines along which you should split stuff up into scenes.

Your game defines all of its scenes on the `game/` side. Each is just a struct of function pointers plus some optional per-instance state, implementing the scene API defined in `stagehand/scene.h`:

- `enter(StagehandScene*, Stagehand*)`: Setup/allocation of the scene's data
- `update(StagehandScene*, Stagehand*, double dt)`: Updating the scene's state, like animation coordinates/states
- `render(StagehandScene*, Stagehand*, double alpha)`: Drawing the scene's stuff
- `event(StagehandScene*, Stagehand*, const SDL_Event*, float cx, float cy)`: Making the scene react to input
- `exit(StagehandScene*, Stagehand*)`: Teardown/deallocation of the scene's data
- `void* state`: The scene's data
- `bool update_below`: Whether the scene should freeze the scene(s) below it

These can be "optional" since a scene might not have an update state or any data, for instance, in which case they're left `NULL`.

Your `game/scenes.h` header should be your game's table of contents for all your game's scenes. Every scene's constructor should be declared there so all your other scenes can create each other as needed *and* so that you can return the initial scene's constructor in your implementation of `game_initial_scene()` in `game/game_hooks.c`.

### Creating a scene

All the work to make a scene happens in your `game/` code:

1. Write `game/foo_scene.c`, implementing the API in `stagehand/scene.h`.
2. Declare its constructor in `game/scenes.h` (e.g. `StagehandScene* foo_scene_new(...)`).
3. Push the scene onto the scene stack with `stagehand_scene_push()` when the scene is supposed to start.
4. Similarly, pop the scene off the scene stack with `stagehand_scene_pop()` when the scene is supposed to end.

### How your scenes work together

As a walkthrough example, imagine a main menu scene as the first scene of the game. Because it's the initial scene, you return its `main_menu_new()` constructor call in the the `game_initial_scene()` hook.

The main menu scene pushes the gameplay scene onto the scene stack when a "Play!" button is clicked by calling `stagehand_scene_push()`.

Then the gameplay scene pushes a "pause overlay" scene when you hit Esc.

The pause scene's `render()` draws a translucent rect over the frozen level beneath it. Its `update()` is a no-op (it doesn't even implement it) since nothing's happening. And, because it leaves `update_below` as `false` (the default), the gameplay scene behind it freezes. But the pause scene *does* implement `event()`, which listens for the Esc key to *un*pause, at which point it pops itself off the stack (via `stagehand_scene_pop()`), returning to the gameplay scene (which is now at the top of the scene stack again).

Finally, if you hit Q to quit, the gameplay scene can pop itself off the stack to return to the main menu, or it can explicitly request a quit (via `stagehand_quit()`) to terminate the program without returning to the main menu. Likewise, the main menu itself can use either of these two ways to handle quitting. Because the main menu is the initial scene, it's going to be the only scene in the stack by the time it calls `stagehand_scene_pop()` in its `event()`, which will empty the stack completely, signalling to the framework that it should terminate the program (no `stagehand_quit()` call required).

Every `stagehand_scene_push()` should be matched by an eventual `stagehand_scene_pop()`. Pushing a fresh scene over and over grows the stack without bound, which eventually hits `MAX_SCENES`, overflowing the scene stack.

### Behind the scenes: the scene stack

How does the framework manage all the possible scenes you might have? Which scene gets the user's input when? What scenes get rendered when? It's all handled via scene stack!

Internally, the framework keeps a stack of scenes (up to `MAX_SCENES` big), and scenes receive the main loop's usual functions like this:

- `event()` only goes to the scene at the top of the stack (so user input only affects the current scene, like a raised inventory dialog).
- `update()` goes to the scene(s) in the "live band" (the scene, or scenes, that should be updating at any given time).
- `render()` goes to all scenes in the stack.

Having a "live band" of scenes allows multiple scenes to be "active" at a time. For example, you can have a non-modal inventory dialog that doesn't freeze the world behind it when you bring it up. In this case, the live band has two scenes: the inventory dialog's scene and the world scene. If the inventory *did* freeze the world behind it, the live band would only have the inventory scene.

### Think twice before creating your scenes as static singletons

Static singleton scenes are those whose entire `StagehandScene` object lives in static storage -- e.g., a `static StagehandScene s;` inside the constructor -- rather than being heap-allocated.

Preferring non-static (as in: heap-allocated) scenes is generally recommended, even for scenes you're sure you'd only ever have one of. For example, your main menu scene will certainly be a singleton. But having scenes in static storage binds you in the future and, in the present, introduces surprising differences in how your static scenes work vs. the dynamic ones.

For a surprising difference in the present: static singleton scenes must appear on the stack *at most once* at a time -- never aliased at two indices of the stack. Their constructor must *reinitialize* rather than allocate, so calling it again resets *that single instance*, and it should only be called the scene is not currently live.

And for how that requirement binds you in the future: consider a dialog scene that you think is fine as a static singleton since it dynamically reshapes itself with changing content as needed, so it's not like you need a pile of pre-made dialog scenes sitting around. But, one day, a conversation with an NPC prompts a second instance of the dialog scene mid-conversation ("Are you sure you want to give away your only sword? [Y/N]"). So you make a second instance of it, forgetting that it's static. Now, two dialog scenes are live at the same time, which means the dialog scene now aliases itself, corrupting its contents. Or take the gameplay scene: one day, you decide to let the player enter a vision/flashback by pushing a new gameplay scene onto the stack while the parent level stays underneath. If the gameplay scene is a static singleton, same problem.

## License

Copyright (C) 2026 qiolol. This program is free software under the MIT License; see `LICENSE` for details.

## Third-party licenses

Simple DirectMedia Layer (SDL3) is distributed under the zlib license. The full
SDL license text is included in `third-party-licenses/SDL.txt`.
