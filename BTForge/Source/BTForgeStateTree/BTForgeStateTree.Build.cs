using UnrealBuildTool;

/**
 * StateTree decision layer for BT Forge.
 *
 * Editor-only: builds UStateTree assets from a deterministic JSON spec, the
 * same contract BTForgeCore uses for Behavior Trees. The runtime bridge
 * (ST task -> BT) lives in BTForgeRuntime so packaged builds can execute it.
 */
public class BTForgeStateTree : ModuleRules
{
	public BTForgeStateTree(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// Module switch (roadmap #15): StateTree is an engine plugin whose editor API
		// differs before 5.5. On older engines the module compiles to a stub so the rest
		// of BT Forge still builds; the ST tools simply are not registered.
		if (Target.Version.MajorVersion == 5 && Target.Version.MinorVersion < 5)
		{
			PublicDefinitions.Add("BTFORGE_WITHOUT_STATETREE=1");
			PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine" });
			return;
		}
		PublicDefinitions.Add("BTFORGE_WITHOUT_STATETREE=0");

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AIModule",
			"AssetRegistry",
			"AssetTools",
			"BTForgeRuntime",
			"GameplayTags",
			// UStateTreeComponentSchema (default schema for component-hosted trees).
			"GameplayStateTreeModule",
			// FStateTreeCompilerLog transitively needs this at link time.
			"PropertyBindingUtils",
			"Json",
			"JsonUtilities",
			// StateTree 5.8: runtime types (UStateTree, FStateTreeTransition, ...)
			"StateTreeModule",
			// Editor data (UStateTreeEditorData / UStateTreeState) lives here.
			"StateTreeEditorModule",
			"UnrealEd"
		});
	}
}

