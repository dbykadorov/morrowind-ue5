# Step 40: acceptance of the first playable scene and the start screen

Basis: roadmap, section 2 - the "playable" criterion. Steps 1-9 are closed by step 39. Owner decisions of 20.11.2026: acceptance of the first scene by the owner's own hands plus a start screen "like in the original, plus Continue", option A.

## 1. Why

Formally close the first playable scene: the owner, without the console, launches the game and completes Fargost's ring according to the roadmap criterion - exits the office, sees the residents in their places, talks to Fargost, takes the ring from the barrel, hands it over, sees the journal entry, saves and continues. Currently the game starts directly in the world; a "launches the game" experience requires a start screen.

## 2. Goals, non-goals, anti-goals

Goals:
1. A start screen on a normal game launch: background, buttons top to bottom - Continue, New Game, Load, Exit.
2. Manual playthrough by the owner; anything found - a list, fixes in this same step, if they are within the scope of the first scene.

Non-goals: character creation, intro video, "Settings" and "Credits" windows, `.bik` video, combat, movement AI.

Anti-goals:
- quest runs, tests, and `game.py` launches with commands start showing the menu or waiting for a keypress - automation must start in the world, as it does now;
- the world is built behind the menu and then replaced by a load (option B rejected);
- "Continue" silently loads the wrong slot or crashes when there are no slots.

## 3. Approaches

- **A. Separate menu map (chosen).** An empty map with a background and buttons; the world is not built until a choice is made. Like in the original, fast launch. Risk: New Game and Load must start from a map where the world is not yet set up.
- **B. Menu over an already loaded world.** Almost everything is ready from step 39, but the look is not the original one and "Continue"/"Load" load the world twice. Rejected.

## 4. Start screen

```
            [ background: image from Splash, full screen ]

                     [ Continue ]
                     [ New Game ]
                     [ Load     ]
                     [ Exit     ]
```

- Buttons - `menu_*` textures from the BSA, like the Esc menu of step 39 (`menu_newgame`, `menu_loadgame`, `menu_exitgame`). There is no dedicated texture for "Continue" in the original - a text button from step 21 in the same size, or `menu_return`, if it looks suitable (implementer's choice, record it).
- No "Main Menu" window frame: buttons on the background, as in the original. (My choice.)
- Background: one of the `Splash/*.tga` images, random on each launch, the same way as the loading screen (`UI/MwUiHud.cpp`). The `mw_menu.bik` video is not played by UE. (My choice.)
- Music: `Music/Special/morrowind title.mp3` on loop while the start screen is open; fades out when entering the world. (My choice: that is how it is in the original.)
- **Continue** - the most recent slot by real time (`ListSlots()` - the first one), including `quicksave`. No slots - no button (or it is disabled).
- **New Game** - without confirmation (nothing to lose), the new-game path of step 39 (`ResetToWorldStart` + goal after character creation).
- **Load** - the load window of step 39 with the same buttons; Esc/Cancel returns to the start screen. The plugin warning - the same window.
- **Exit** - without confirmation.
- Esc on the start screen does nothing (as in the original).
- The Esc menu in the game does not change (Return/New/Save/Load/Exit of step 39); its "New Game" still asks for confirmation.

## 5. When the start screen is shown

- Shown on a normal launch of the built game and on `game.py run` without commands.
- Not shown if there is `-MWStart`, console commands (`-ExecCmds`), a quest run, tests, or the `-MWNoMenu` flag. How this is decided in code - up to the implementer; the condition is verified by runs: quests 359/3, tests, and `run` with `mw.later` start in the world.

## 6. Owner acceptance

1. I build the package on the MSI and give the owner the launch command (on the MSI or a copy on this machine - whichever is convenient for the owner).
2. The owner completes the criterion of section 2 of the roadmap with mouse and keyboard, without the console, and writes down what was found in their own words.
3. I sort it out: a first-scene bug - fixed in step 40; outside the first scene (combat, AI, etc.) - into the backlog.
4. Repeat until the owner says "playable".

## 7. Automated verification (before the owner)

- A frame of the start screen; a run: launch without commands -> start screen -> "New Game" (via an `mw.menu`-like command for the start screen) -> world at the start point; "Continue" -> the most recent slot is loaded; "Load" -> window -> Cancel -> start screen; "Exit" -> the process terminates with code 0.
- Tests 0 failed, packaging 0, quests 359/3 (normal run) - automation is untouched.

## 8. What the implementer decides

- How the menu map is built (a separate `.umap` or an empty world with a menu mode), and how `Travel` and slot loading proceed from it.
- How the game understands that the launch is "normal".
- Button layout and font size of the text button.