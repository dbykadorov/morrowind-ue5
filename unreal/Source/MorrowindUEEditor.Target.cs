// Copyright (c) Morrowind UE5 Contributors. See LICENSE.

using UnrealBuildTool;

public class MorrowindUEEditorTarget : TargetRules
{
	public MorrowindUEEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("MorrowindUE");
	}
}
