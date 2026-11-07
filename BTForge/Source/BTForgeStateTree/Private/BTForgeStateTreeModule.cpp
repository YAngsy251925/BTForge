#include "CoreMinimal.h"
#if !BTFORGE_WITHOUT_STATETREE
#include "Modules/ModuleManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "BTForgeStateTreeLibrary.h"

DEFINE_LOG_CATEGORY_STATIC(LogBTForgeSTCmd, Log, All);

namespace
{
	void ExecValidateFromFile(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogBTForgeSTCmd, Error, TEXT("BTForge.ST.ValidateFromFile <path-to-spec.json>"));
			return;
		}
		FString Spec;
		if (!FFileHelper::LoadFileToString(Spec, *Args[0]))
		{
			UE_LOG(LogBTForgeSTCmd, Error, TEXT("cannot read %s"), *Args[0]);
			return;
		}
		UE_LOG(LogBTForgeSTCmd, Display, TEXT("BTFORGE_ST_VALIDATE %s"),
			*UBTForgeStateTreeLibrary::ValidateStateTree(Spec));
	}

	void ExecBuildFromFile(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogBTForgeSTCmd, Error, TEXT("BTForge.ST.BuildFromFile <path-to-spec.json>"));
			return;
		}
		FString Spec;
		if (!FFileHelper::LoadFileToString(Spec, *Args[0]))
		{
			UE_LOG(LogBTForgeSTCmd, Error, TEXT("cannot read %s"), *Args[0]);
			return;
		}
		UE_LOG(LogBTForgeSTCmd, Display, TEXT("BTFORGE_ST_BUILD %s"),
			*UBTForgeStateTreeLibrary::BuildStateTree(Spec));
	}

	void ExecCatalog(const TArray<FString>& Args)
	{
		UE_LOG(LogBTForgeSTCmd, Display, TEXT("BTFORGE_ST_CATALOG %s"),
			*UBTForgeStateTreeLibrary::GetStateTreeCatalog(TEXT("")));
	}

	/** Headless regression harness: build -> inspect -> assert, then clean up.
	 *  Runs in an editor session (`-ExecCmds="BTForge.ST.SelfTest"`), so it needs no
	 *  MCP client and can be wired into CI. */
	void ExecSelfTest(const TArray<FString>& Args)
	{
		const FString AssetPath = TEXT("/Game/__BTForgeTests/ST_SelfTest");
		const FString Spec = FString::Printf(TEXT(R"json({
			"assetPath": "%s",
			"replace": true,
			"root": { "name": "Root", "children": [
				{ "name": "Idle",
				  "tasks": [ { "class": "/Script/BTForgeRuntime.BTForgeTask_RunBehaviorTree",
				               "params": { "bLogTransitions": false } } ],
				  "transitions": [ { "trigger": "OnStateCompleted", "target": "Succeeded",
				                     "conditions": [ { "class": "/Script/BTForgeRuntime.BTForgeCondition_AlwaysTrue" } ] } ] } ] }
		})json"), *AssetPath);

		bool bPass = true;
		int32 Steps = 0;

		const FString BuildResult = UBTForgeStateTreeLibrary::BuildStateTree(Spec);
		Steps++;
		if (!BuildResult.Contains(TEXT("\"ok\": true")))
		{
			bPass = false;
			UE_LOG(LogBTForgeSTCmd, Error, TEXT("SELFTEST build failed: %s"), *BuildResult);
		}

		const FString InspectResult = UBTForgeStateTreeLibrary::InspectStateTree(AssetPath);
		Steps++;
		if (!InspectResult.Contains(TEXT("BTForgeTask_RunBehaviorTree")))
		{
			bPass = false;
			UE_LOG(LogBTForgeSTCmd, Error, TEXT("SELFTEST inspect did not see the task: %s"), *InspectResult);
		}
		if (!InspectResult.Contains(TEXT("BTForgeCondition_AlwaysTrue")))
		{
			bPass = false;
			UE_LOG(LogBTForgeSTCmd, Error, TEXT("SELFTEST inspect did not see the transition condition"));
		}

		const FString DryRunSpec = Spec.Replace(TEXT("\"replace\": true"), TEXT("\"replace\": true, \"dryRun\": true"));
		const FString DryRunResult = UBTForgeStateTreeLibrary::BuildStateTree(DryRunSpec);
		Steps++;
		if (!DryRunResult.Contains(TEXT("\"wouldReplace\": true")))
		{
			bPass = false;
			UE_LOG(LogBTForgeSTCmd, Error, TEXT("SELFTEST dryRun did not report the planned replace: %s"), *DryRunResult);
		}

		const FString StrictSpec = Spec.Replace(TEXT("\"bLogTransitions\": false"), TEXT("\"bLogTransitionsTypo\": false"));
		const FString StrictResult = UBTForgeStateTreeLibrary::BuildStateTree(StrictSpec);
		Steps++;
		if (!StrictResult.Contains(TEXT("unknown parameter")))
		{
			bPass = false;
			UE_LOG(LogBTForgeSTCmd, Error, TEXT("SELFTEST strict params did not reject a typo: %s"), *StrictResult);
		}

		UE_LOG(LogBTForgeSTCmd, Display, TEXT("BTFORGE_ST_SELFTEST %s (%d steps)"),
			bPass ? TEXT("PASS") : TEXT("FAIL"), Steps);
	}

	IConsoleCommand* GValidateCmd = nullptr;
	IConsoleCommand* GBuildCmd = nullptr;
	IConsoleCommand* GCatalogCmd = nullptr;
	IConsoleCommand* GSelfTestCmd = nullptr;
}

/**
 * Editor side of the StateTree layer. The console commands exist so a headless
 * editor session (or -ExecCmds) can exercise the JSON builder without going
 * through the MCP HTTP transport - the same path the agent uses, minus the wire.
 */
class FBTForgeStateTreeModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		GValidateCmd = IConsoleManager::Get().RegisterConsoleCommand(
			TEXT("BTForge.ST.ValidateFromFile"),
			TEXT("Validate a StateTree spec file. Argument: path to a .json spec."),
			FConsoleCommandWithArgsDelegate::CreateStatic(&ExecValidateFromFile),
			ECVF_Default);

		GBuildCmd = IConsoleManager::Get().RegisterConsoleCommand(
			TEXT("BTForge.ST.BuildFromFile"),
			TEXT("Build a StateTree asset from a spec file. Argument: path to a .json spec."),
			FConsoleCommandWithArgsDelegate::CreateStatic(&ExecBuildFromFile),
			ECVF_Default);

		GSelfTestCmd = IConsoleManager::Get().RegisterConsoleCommand(
			TEXT("BTForge.ST.SelfTest"),
			TEXT("Run the headless StateTree regression (build -> inspect -> dryRun -> strict). Logs BTFORGE_ST_SELFTEST PASS|FAIL."),
			FConsoleCommandWithArgsDelegate::CreateStatic(&ExecSelfTest),
			ECVF_Default);

		GCatalogCmd = IConsoleManager::Get().RegisterConsoleCommand(
			TEXT("BTForge.ST.Catalog"),
			TEXT("Log the StateTree capability catalog (struct tasks/conditions and BT assets)."),
			FConsoleCommandWithArgsDelegate::CreateStatic(&ExecCatalog),
			ECVF_Default);
	}

	virtual void ShutdownModule() override
	{
		for (IConsoleCommand** Cmd : { &GValidateCmd, &GBuildCmd, &GCatalogCmd, &GSelfTestCmd })
		{
			if (*Cmd)
			{
				IConsoleManager::Get().UnregisterConsoleObject(*Cmd);
				*Cmd = nullptr;
			}
		}
	}
};

IMPLEMENT_MODULE(FBTForgeStateTreeModule, BTForgeStateTree);




#else
IMPLEMENT_MODULE(FDefaultModuleImpl, BTForgeStateTree);
#endif // !BTFORGE_WITHOUT_STATETREE

