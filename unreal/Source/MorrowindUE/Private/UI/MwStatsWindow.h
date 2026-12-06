#pragma once

#include "CoreMinimal.h"

class FMwUiTheme;
class SWidget;
struct FMwActorStats;
struct FMwContent;
struct FMwLevelProgress;
struct FMwPlayer;

/* The stats window of runtime step 41 (openmw_stats_window.layout, mwgui_statswindow.cpp of OpenMW 0.48): the
   character on the left - name, level, race, class, birthsign, the three bars, the level progress and the eight
   attributes - and the skills on the right in the three groups of the class (major, minor, misc, each sorted by
   name), then the factions, the reputation and the bounty. The labels are the GMST strings of the load order.
   It opens with the inventory on Tab, to its left, the way the menu mode of the game shows the two together. */
namespace MwStatsWindow
{
	// The content of the window for one player; the window itself is a window of the stack (UMwUiSubsystem).
	TSharedRef<SWidget> Build(const TSharedPtr<const FMwUiTheme>& Theme, const FMwContent& Content, const FMwPlayer& Player,
		const FMwActorStats& Stats, const FMwLevelProgress& Progress);

	// The groups of the skills of a class, in the order the window shows them: the major skills, the minor
	// skills and the rest, each sorted by the name the GMST gives the skill.
	void SkillGroups(const FMwContent& Content, const FString& ClassId, TArray<int32>& OutMajor, TArray<int32>& OutMinor,
		TArray<int32>& OutMisc);
}
