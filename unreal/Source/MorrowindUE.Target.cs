// Copyright (c) Morrowind UE5 Contributors. See LICENSE.

using UnrealBuildTool;

public class MorrowindUETarget : TargetRules
{
	public MorrowindUETarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("MorrowindUE");
	}
}
