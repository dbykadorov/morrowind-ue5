#pragma once

#include "CoreMinimal.h"

/* Runtime step 28 portion 2: the executor of the quest routes of tools/tes3tool/quest_routes.py.

   The routes live in runtime/cache/reports/quest_routes.json (the reports folder of the cache, FMwCachePaths).
   Each quest layer 1 called "ready" has a list of steps - `goto`, `talk`, `ask`, `choose`, `activate`, `seed` -
   and the steps that move the journal carry the index the journal must stand at afterwards. The runner plays one
   quest at a time in the running game, with the world reset to the state a new game starts in before each of them
   (decision 5 of docs/design/2026-10-25-runtime-step28-quest-routes-design.md):

   - `goto`     travels to the cell of the reference and puts the pawn next to it (decision 1: teleport, no walking);
   - `seed`     hands over what the route cannot produce itself: an item, a disposition, a rank, the index of
                another quest, a global, a local, the level, the reputation of the player, the cell the filter
                thinks the player is in (decisions 2 and 3);
   - `talk` / `ask` / `choose` go through FMwDialogueSession directly - the logic of a conversation, no window
                (decision 4); `activate` goes through MwActivate with the player as the source;
   - every step with an `expect` compares the index of the journal with the expected one and stops the quest on a
                mismatch, saying the step, the expected index, the index the journal has and the text of the INFO
                that answered.

   One line per step and one line per quest: `quest_run <id>: PASS` or
   `quest_run <id>: FAIL step <n> <op> <reason>`; a batch ends with `quest_batch: <passed>/<total>`. */
namespace MwQuestRun
{
	// mw.quest_run <quest id> [quit] and mw.quest_batch <file of ids> [quit].
	void Start(const TArray<FString>& Args, bool bBatch);
	bool IsRunning();
}
