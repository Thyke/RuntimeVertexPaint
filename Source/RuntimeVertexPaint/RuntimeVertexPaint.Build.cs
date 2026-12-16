// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

using UnrealBuildTool;

public class RuntimeVertexPaint : ModuleRules
{
	public RuntimeVertexPaint(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"NetCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"RenderCore",
			"RHI"
		});
	}
}
