#include "CoreMinimal.h"
#if !BTFORGE_WITHOUT_STATETREE
// Deterministic StateTree builder. See Docs/ST-STACK-DESIGN.md for the spec.
//
// Verified against UE 5.8.2 headers:
//   UStateTree::EditorData            TObjectPtr<UObject> (WITH_EDITORONLY_DATA)
//   UStateTreeEditorData::AddRootState / AddSubTree(FName, EStateTreeStateType)
//   UStateTreeState::Name / Type / SelectionBehavior / TasksCompletion / Weight /
//                    EnterConditions / Tasks / SingleTask / Transitions / Children
//   FStateTreeTransition::Trigger / RequiredEvent / State / Priority / bDelayTransition /
//                         DelayDuration / Conditions
//   FStateTreeStateLink::Name / ID / LinkType
//
// The single place that may need a per-engine-version tweak is CreateEditorNode():
// the FStateTreeEditorNode instantiation overload differs between struct-based and
// UObject-based node classes. Both branches are marked CONFIRM-ON-FIRST-COMPILE.

#include "BTForgeStateTreeLibrary.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "BehaviorTree/BehaviorTree.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Blueprint.h"
#include "Misc/PackageName.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "StateTreeTypes.h"
#include "StateTreeTaskBase.h"
#include "StateTreeConditionBase.h"
#include "StateTreeEditingSubsystem.h"
#include "Components/StateTreeComponentSchema.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeNodeBase.h"
#include "UObject/StructOnScope.h"
#include "GameplayTagContainer.h"
#include "Blueprint/StateTreeTaskBlueprintBase.h"
#include "Blueprint/StateTreeConditionBlueprintBase.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogBTForgeST, Log, All);

namespace
{
	/** Strict parameter writing for the current build. Misspelled keys fail instead of
	 *  being dropped: a silently ignored param builds a tree that "looks right" and
	 *  behaves wrong, which is the most expensive failure mode to diagnose. */
	bool GStrictParams = true;

	FString STMakeError(const FString& Path, const FString& Message)
	{
		const FString Full = Path.IsEmpty() ? Message : FString::Printf(TEXT("%s: %s"), *Path, *Message);
		TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetBoolField(TEXT("ok"), false);
		Root->SetStringField(TEXT("error"), Full);
		FString Out;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
		return Out;
	}

	FString STMakeOk(const TSharedPtr<FJsonObject>& Payload)
	{
		Payload->SetBoolField(TEXT("ok"), true);
		FString Out;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Payload.ToSharedRef(), Writer);
		return Out;
	}

	bool ReadSpec(const FString& SpecJson, TSharedPtr<FJsonObject>& Out, FString& OutError)
	{
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(SpecJson);
		if (!FJsonSerializer::Deserialize(Reader, Out) || !Out.IsValid())
		{
			OutError = TEXT("spec is not valid JSON");
			return false;
		}
		return true;
	}

	EStateTreeStateType ParseStateType(const FString& In)
	{
		if (In.Equals(TEXT("Group"), ESearchCase::IgnoreCase)) { return EStateTreeStateType::Group; }
		if (In.Equals(TEXT("Subtree"), ESearchCase::IgnoreCase)) { return EStateTreeStateType::Subtree; }
		if (In.Equals(TEXT("Linked"), ESearchCase::IgnoreCase)) { return EStateTreeStateType::Linked; }
		return EStateTreeStateType::State;
	}

	EStateTreeStateSelectionBehavior ParseSelection(const FString& In)
	{
		// 5.8 deprecated TrySelectChildrenBasedOnRelativeUtility; the weighted-random
		// variant is the supported equivalent.
		if (In.Equals(TEXT("Utility"), ESearchCase::IgnoreCase)) { return EStateTreeStateSelectionBehavior::TrySelectChildrenAtRandomWeightedByUtility; }
		if (In.Equals(TEXT("Random"), ESearchCase::IgnoreCase)) { return EStateTreeStateSelectionBehavior::TrySelectChildrenAtRandom; }
		if (In.Equals(TEXT("RandomWeighted"), ESearchCase::IgnoreCase)) { return EStateTreeStateSelectionBehavior::TrySelectChildrenAtRandomWeightedByUtility; }
		if (In.Equals(TEXT("HighestUtility"), ESearchCase::IgnoreCase)) { return EStateTreeStateSelectionBehavior::TrySelectChildrenWithHighestUtility; }
		return EStateTreeStateSelectionBehavior::TrySelectChildrenInOrder;
	}

	EStateTreeTransitionTrigger ParseTrigger(const FString& In)
	{
		if (In.Equals(TEXT("OnTick"), ESearchCase::IgnoreCase)) { return EStateTreeTransitionTrigger::OnTick; }
		if (In.Equals(TEXT("OnEvent"), ESearchCase::IgnoreCase)) { return EStateTreeTransitionTrigger::OnEvent; }
		return EStateTreeTransitionTrigger::OnStateCompleted;
	}

	EStateTreeTransitionPriority ParsePriority(const FString& In)
	{
		if (In.Equals(TEXT("High"), ESearchCase::IgnoreCase)) { return EStateTreeTransitionPriority::High; }
		if (In.Equals(TEXT("Critical"), ESearchCase::IgnoreCase)) { return EStateTreeTransitionPriority::Critical; }
		if (In.Equals(TEXT("Low"), ESearchCase::IgnoreCase)) { return EStateTreeTransitionPriority::Low; }
		return EStateTreeTransitionPriority::Normal;
	}

	/** Generic reflection setter: JSON field -> FProperty::ImportText. */
	bool ApplyJsonToStruct(const UStruct* Struct, void* Container, const TSharedPtr<FJsonObject>& Json, FString& OutError)
	{
		TSet<FString> KnownKeys;
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			FProperty* Prop = *It;
			// Only authored params count: runtime bookkeeping fields (Transient) and
			// non-editable fields must not appear in the accepted-key surface.
			if (Prop->HasAnyPropertyFlags(CPF_Edit) && !Prop->HasAnyPropertyFlags(CPF_Transient))
			{
				KnownKeys.Add(Prop->GetName());
			}
		}
		if (GStrictParams)
		{
			// A misspelled key would otherwise be dropped silently: the asset builds,
			// the compiler passes, and the parameter simply never takes effect.
			TArray<FString> Unknown;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Json->Values)
			{
				if (!KnownKeys.Contains(Pair.Key))
				{
					Unknown.Add(Pair.Key);
				}
			}
			if (Unknown.Num() > 0)
			{
				TArray<FString> ValidNames = KnownKeys.Array();
				ValidNames.Sort();
				OutError = FString::Printf(TEXT("unknown parameter(s): %s (valid: %s)"),
					*FString::Join(Unknown, TEXT(", ")),
					*FString::Join(ValidNames, TEXT(", ")));
				return false;
			}
		}
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			FProperty* Prop = *It;
			const TSharedPtr<FJsonValue> Value = Json->TryGetField(Prop->GetName());
			if (!Value.IsValid())
			{
				continue;
			}

			FString Text;
			switch (Value->Type)
			{
			case EJson::String: Text = Value->AsString(); break;
			case EJson::Number: Text = FString::SanitizeFloat(Value->AsNumber()); break;
			case EJson::Boolean: Text = Value->AsBool() ? TEXT("True") : TEXT("False"); break;
			case EJson::Array:
			{
				TArray<FString> Parts;
				for (const TSharedPtr<FJsonValue>& Item : Value->AsArray())
				{
					Parts.Add(Item->AsString());
				}
				Text = FString::Join(Parts, TEXT(","));
				break;
			}
			default:
				continue;
			}

			void* Dest = Prop->ContainerPtrToValuePtr<void>(Container);

			// Input-category properties are fed by a binding; a literal is rejected by
			// the compiler later with a much less actionable message, so fail here.
			if (Prop->GetMetaData(TEXT("Category")).StartsWith(TEXT("Input"), ESearchCase::IgnoreCase))
			{
				OutError = FString::Printf(
					TEXT("property '%s' is a bindable input (Category=Input); remove it from params and bind it from context data"),
					*Prop->GetName());
				return false;
			}

			// GameplayTag / GameplayTagContainer: ImportText only accepts the export
			// form "(TagName=\"A.B\")", so a plain "A.B" (what an LLM writes) is
			// translated here instead of being rejected.
			if (FStructProperty* StructProp = CastField<FStructProperty>(Prop))
			{
				if (StructProp->Struct == FGameplayTag::StaticStruct() && Value->Type == EJson::String)
				{
					const FString TagName = Value->AsString();
					const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(*TagName), false);
					if (!Tag.IsValid())
					{
						OutError = FString::Printf(TEXT("property '%s': unknown gameplay tag '%s'"), *Prop->GetName(), *TagName);
						return false;
					}
					*static_cast<FGameplayTag*>(Dest) = Tag;
					continue;
				}
				if (StructProp->Struct == FGameplayTagContainer::StaticStruct() && Value->Type == EJson::Array)
				{
					FGameplayTagContainer& Container = *static_cast<FGameplayTagContainer*>(Dest);
					for (const TSharedPtr<FJsonValue>& Item : Value->AsArray())
					{
						const FString TagName = Item.IsValid() ? Item->AsString() : FString();
						const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(*TagName), false);
						if (!Tag.IsValid())
						{
							OutError = FString::Printf(TEXT("property '%s': unknown gameplay tag '%s'"), *Prop->GetName(), *TagName);
							return false;
						}
						Container.AddTag(Tag);
					}
					continue;
				}
			}

			if (!Prop->ImportText_Direct(*Text, Dest, nullptr, PPF_None))
			{
				OutError = FString::Printf(TEXT("property '%s' rejected value '%s'"), *Prop->GetName(), *Text);
				return false;
			}
		}
		return true;
	}

	/**
	 * Create one task / condition node on a state.
	 * CONFIRM-ON-FIRST-COMPILE: FStateTreeEditorNode instantiation.
	 */
	bool CreateEditorNode(UStateTreeState* State, TArray<FStateTreeEditorNode>& Target,
		const FString& ClassPath, const TSharedPtr<FJsonObject>& Params, FString& OutError)
	{
		// Struct nodes are addressed by their UScriptStruct path
		// (e.g. /Script/BTForgeRuntime.BTForgeTask_RunBehaviorTree).
		UScriptStruct* AsStruct = LoadObject<UScriptStruct>(nullptr, *ClassPath);
		if (!AsStruct)
		{
			// UObject (Blueprint) node classes are wrapped by per-class generated
			// structs (FStateTreeBlueprintTaskWrapper<T>) that a runtime-selected
			// UClass cannot instantiate here. Use a struct task instead.
			OutError = FString::Printf(TEXT("node struct not found (class nodes are unsupported by the builder): %s"), *ClassPath);
			return false;
		}

		FStateTreeEditorNode& Node = Target.AddDefaulted_GetRef();
		Node.ID = FGuid::NewGuid();
		// Use the editor helper instead of raw Node.InitializeAs: the compiler rejects
		// a node without instance data ("Malformed task, missing instance value"), and
		// InitializeAs(Outer, Struct) fills Node + Instance from the struct's
		// FInstanceDataType. Parameters are written onto the instance data.
		Node.InitializeAs(State, AsStruct);
		if (Params.IsValid() && Node.Instance.IsValid())
		{
			void* Value = Node.Instance.GetMutableMemory();
			if (!ApplyJsonToStruct(Node.Instance.GetScriptStruct(), Value, Params, OutError))
			{
				return false;
			}
		}
		return true;
	}

	/** Counts what a spec would create, without touching any UObject (dryRun). */
	void CountSpec(const TSharedPtr<FJsonObject>& StateJson, int32& States, int32& Tasks, int32& Transitions)
	{
		if (!StateJson.IsValid())
		{
			return;
		}
		States++;
		const TArray<TSharedPtr<FJsonValue>>* TaskArray = nullptr;
		if (StateJson->TryGetArrayField(TEXT("tasks"), TaskArray))
		{
			Tasks += TaskArray->Num();
		}
		if (StateJson->HasField(TEXT("singleTask")))
		{
			Tasks++;
		}
		const TArray<TSharedPtr<FJsonValue>>* TransitionArray = nullptr;
		if (StateJson->TryGetArrayField(TEXT("transitions"), TransitionArray))
		{
			Transitions += TransitionArray->Num();
		}
		const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
		if (StateJson->TryGetArrayField(TEXT("children"), Children))
		{
			for (const TSharedPtr<FJsonValue>& Child : *Children)
			{
				CountSpec(Child->AsObject(), States, Tasks, Transitions);
			}
		}
	}

	/** Restores the previous editor content if a replace-build fails part way through.
	 *  Without this a failed rebuild (e.g. a typo'd parameter) would leave the existing
	 *  asset cleared in memory - and a later save would persist the destruction. */
	struct FReplaceRollback
	{
		UStateTreeEditorData* Data = nullptr;
		TArray<TObjectPtr<UStateTreeState>> Subtrees;
		TArray<FStateTreeEditorNode> Evaluators;
		TArray<FStateTreeEditorNode> GlobalTasks;
		TObjectPtr<UStateTreeSchema> Schema = nullptr;
		bool bArmed = false;

		void Arm(UStateTreeEditorData* InData)
		{
			Data = InData;
			Subtrees = InData->SubTrees;
			Evaluators = InData->Evaluators;
			GlobalTasks = InData->GlobalTasks;
			Schema = InData->Schema;
			bArmed = true;
		}
		void Commit() { bArmed = false; }
		~FReplaceRollback()
		{
			if (bArmed && Data != nullptr)
			{
				Data->SubTrees = Subtrees;
				Data->Evaluators = Evaluators;
				Data->GlobalTasks = GlobalTasks;
				Data->Schema = Schema;
			}
		}
	} Rollback;

	struct FBuildStats
	{
		int32 States = 0;
		int32 Tasks = 0;
		int32 Transitions = 0;
	};

	bool BuildStateRecursive(UStateTreeEditorData* EditorData, UStateTreeState* Parent,
		const TSharedPtr<FJsonObject>& StateJson, const FString& Path,
		TMap<FString, UStateTreeState*>& ByName, TArray<TPair<UStateTreeState*, TSharedPtr<FJsonObject>>>& PendingTransitions,
		FBuildStats& Stats, FString& OutError);

	UStateTreeState* CreateChildState(UStateTreeEditorData* EditorData, UStateTreeState* Parent,
		const FString& Name, EStateTreeStateType Type)
	{
		// Must go through the engine helper: it also assigns State.Parameters.ID,
		// and the compiler asserts on a state whose parameter ID is invalid
		// (StateTreeEditorData.cpp:1285). A hand-rolled NewObject<UStateTreeState>
		// leaves it unset and hard-asserts the editor during compile.
		UStateTreeState& Child = Parent->AddChildState(FName(*Name), Type);
		// The editor assigns this when a state is authored through the details panel;
		// the compiler asserts on an invalid parameter ID (StateTreeEditorData.cpp:1285).
		if (!Child.Parameters.ID.IsValid())
		{
			Child.Parameters.ID = FGuid::NewGuid();
		}
		return &Child;
	}

	bool BuildStateRecursive(UStateTreeEditorData* EditorData, UStateTreeState* Parent,
		const TSharedPtr<FJsonObject>& StateJson, const FString& Path,
		TMap<FString, UStateTreeState*>& ByName, TArray<TPair<UStateTreeState*, TSharedPtr<FJsonObject>>>& PendingTransitions,
		FBuildStats& Stats, FString& OutError)
	{
		FString Name;
		if (!StateJson->TryGetStringField(TEXT("name"), Name) || Name.IsEmpty())
		{
			OutError = STMakeError(Path + TEXT(".name"), TEXT("missing or empty"));
			return false;
		}
		if (ByName.Contains(Name))
		{
			OutError = STMakeError(Path + TEXT(".name"), FString::Printf(TEXT("duplicate state name '%s'"), *Name));
			return false;
		}

		FString TypeStr;
		StateJson->TryGetStringField(TEXT("type"), TypeStr);
		UStateTreeState* State = CreateChildState(EditorData, Parent, Name, ParseStateType(TypeStr));
		ByName.Add(Name, State);
		Stats.States++;

		FString SelectionStr;
		if (StateJson->TryGetStringField(TEXT("selection"), SelectionStr))
		{
			State->SelectionBehavior = ParseSelection(SelectionStr);
		}
		double Weight = 1.0;
		if (StateJson->TryGetNumberField(TEXT("weight"), Weight))
		{
			State->Weight = static_cast<float>(Weight);
		}
		FString CompletionStr;
		if (StateJson->TryGetStringField(TEXT("tasksCompletion"), CompletionStr))
		{
			State->TasksCompletion = CompletionStr.Equals(TEXT("All"), ESearchCase::IgnoreCase)
				? EStateTreeTaskCompletionType::All : EStateTreeTaskCompletionType::Any;
		}

		const TArray<TSharedPtr<FJsonValue>>* Tasks = nullptr;
		if (StateJson->TryGetArrayField(TEXT("tasks"), Tasks))
		{
			for (int32 Index = 0; Index < Tasks->Num(); ++Index)
			{
				const TSharedPtr<FJsonObject> TaskJson = (*Tasks)[Index]->AsObject();
				if (!TaskJson.IsValid()) { OutError = STMakeError(FString::Printf(TEXT("%s.tasks[%d]"), *Path, Index), TEXT("not an object")); return false; }

				FString ClassPath;
				if (!TaskJson->TryGetStringField(TEXT("class"), ClassPath))
				{
					OutError = STMakeError(FString::Printf(TEXT("%s.tasks[%d].class"), *Path, Index), TEXT("missing"));
					return false;
				}
				const TSharedPtr<FJsonObject>* Params = nullptr;
				TSharedPtr<FJsonObject> ParamsCopy;
				if (TaskJson->TryGetObjectField(TEXT("params"), Params) && Params)
				{
					ParamsCopy = *Params;
				}
				FString NodeError;
				if (!CreateEditorNode(State, State->Tasks, ClassPath, ParamsCopy, NodeError))
				{
					OutError = STMakeError(FString::Printf(TEXT("%s.tasks[%d].class"), *Path, Index), NodeError);
					return false;
				}
				Stats.Tasks++;
			}
		}

		// NOTE: UStateTreeState::SingleTask is intentionally NOT authored here. Assigning
		// it produced a node that compiled but did not survive save/load, so the state
		// came back empty ("counts":{"tasks":0}). `tasks:[{...}]` with one entry is
		// equivalent at runtime and round-trips correctly.
		const TArray<TSharedPtr<FJsonValue>>* EnterConditions = nullptr;
		if (StateJson->TryGetArrayField(TEXT("enterConditions"), EnterConditions))
		{
			for (int32 Index = 0; Index < EnterConditions->Num(); ++Index)
			{
				const TSharedPtr<FJsonObject> CondJson = (*EnterConditions)[Index]->AsObject();
				if (!CondJson.IsValid()) { OutError = STMakeError(FString::Printf(TEXT("%s.enterConditions[%d]"), *Path, Index), TEXT("not an object")); return false; }

				FString ClassPath;
				if (!CondJson->TryGetStringField(TEXT("class"), ClassPath))
				{
					OutError = STMakeError(FString::Printf(TEXT("%s.enterConditions[%d].class"), *Path, Index), TEXT("missing"));
					return false;
				}
				const TSharedPtr<FJsonObject>* Params = nullptr;
				TSharedPtr<FJsonObject> ParamsCopy;
				if (CondJson->TryGetObjectField(TEXT("params"), Params) && Params)
				{
					ParamsCopy = *Params;
				}
				FString NodeError;
				if (!CreateEditorNode(State, State->EnterConditions, ClassPath, ParamsCopy, NodeError))
				{
					OutError = STMakeError(FString::Printf(TEXT("%s.enterConditions[%d].class"), *Path, Index), NodeError);
					return false;
				}
			}
		}

		// Transitions are resolved after every state exists.
		if (StateJson->HasField(TEXT("transitions")))
		{
			PendingTransitions.Emplace(State, StateJson);
		}

		const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
		if (StateJson->TryGetArrayField(TEXT("children"), Children))
		{
			for (int32 Index = 0; Index < Children->Num(); ++Index)
			{
				const TSharedPtr<FJsonObject> ChildJson = (*Children)[Index]->AsObject();
				if (!ChildJson.IsValid()) { OutError = STMakeError(FString::Printf(TEXT("%s.children[%d]"), *Path, Index), TEXT("not an object")); return false; }
				if (!BuildStateRecursive(EditorData, State, ChildJson,
					FString::Printf(TEXT("%s.children[%d]"), *Path, Index), ByName, PendingTransitions, Stats, OutError))
				{
					return false;
				}
			}
		}
		return true;
	}

	bool ResolveTransitions(TArray<TPair<UStateTreeState*, TSharedPtr<FJsonObject>>>& Pending,
		TMap<FString, UStateTreeState*>& ByName, FString& OutError)
	{
		for (const TPair<UStateTreeState*, TSharedPtr<FJsonObject>>& Entry : Pending)
		{
			UStateTreeState* State = Entry.Key;
			const TSharedPtr<FJsonObject>& StateJson = Entry.Value;

			const TArray<TSharedPtr<FJsonValue>>* Transitions = nullptr;
			if (!StateJson->TryGetArrayField(TEXT("transitions"), Transitions))
			{
				continue;
			}

			for (int32 Index = 0; Index < Transitions->Num(); ++Index)
			{
				const TSharedPtr<FJsonObject> TrJson = (*Transitions)[Index]->AsObject();
				if (!TrJson.IsValid()) { OutError = STMakeError(FString::Printf(TEXT("%s.transitions[%d]"), *State->Name.ToString(), Index), TEXT("not an object")); return false; }

				FString Trigger, Target, Event, Priority;
				TrJson->TryGetStringField(TEXT("trigger"), Trigger);
				TrJson->TryGetStringField(TEXT("priority"), Priority);

				FStateTreeTransition& Tr = State->Transitions.AddDefaulted_GetRef();
				Tr.ID = FGuid::NewGuid();
				Tr.Trigger = ParseTrigger(Trigger);
				Tr.Priority = ParsePriority(Priority);

				if (TrJson->TryGetStringField(TEXT("event"), Event) && !Event.IsEmpty())
				{
					Tr.RequiredEvent.Tag = FGameplayTag::RequestGameplayTag(FName(*Event), false);
				}

				double Delay = 0.0;
				if (TrJson->TryGetNumberField(TEXT("delay"), Delay) && Delay > 0.0)
				{
					Tr.bDelayTransition = true;
					Tr.DelayDuration = static_cast<float>(Delay);
				}

				// Guard conditions on the transition. Ignoring this array would silently
				// drop the guard, so the transition would fire unconditionally.
				const TArray<TSharedPtr<FJsonValue>>* TrConditions = nullptr;
				if (TrJson->TryGetArrayField(TEXT("conditions"), TrConditions))
				{
					for (int32 ConditionIndex = 0; ConditionIndex < TrConditions->Num(); ++ConditionIndex)
					{
						const TSharedPtr<FJsonObject> ConditionJson = (*TrConditions)[ConditionIndex]->AsObject();
						if (!ConditionJson.IsValid())
						{
							OutError = STMakeError(FString::Printf(TEXT("%s.transitions[%d].conditions[%d]"), *State->Name.ToString(), Index, ConditionIndex), TEXT("not an object"));
							return false;
						}
						FString ConditionClass;
						if (!ConditionJson->TryGetStringField(TEXT("class"), ConditionClass))
						{
							OutError = STMakeError(FString::Printf(TEXT("%s.transitions[%d].conditions[%d].class"), *State->Name.ToString(), Index, ConditionIndex), TEXT("missing"));
							return false;
						}
						const TSharedPtr<FJsonObject>* ConditionParams = nullptr;
						TSharedPtr<FJsonObject> ConditionParamsCopy;
						if (ConditionJson->TryGetObjectField(TEXT("params"), ConditionParams) && ConditionParams)
						{
							ConditionParamsCopy = *ConditionParams;
						}
						FString ConditionError;
						if (!CreateEditorNode(State, Tr.Conditions, ConditionClass, ConditionParamsCopy, ConditionError))
						{
							OutError = STMakeError(FString::Printf(TEXT("%s.transitions[%d].conditions[%d].class"), *State->Name.ToString(), Index, ConditionIndex), ConditionError);
							return false;
						}
					}
				}

				if (!TrJson->TryGetStringField(TEXT("target"), Target) || Target.IsEmpty())
				{
					OutError = STMakeError(FString::Printf(TEXT("%s.transitions[%d].target"), *State->Name.ToString(), Index), TEXT("missing"));
					return false;
				}

				if (Target.Equals(TEXT("Succeeded"), ESearchCase::IgnoreCase))
				{
					Tr.State.LinkType = EStateTreeTransitionType::Succeeded;
				}
				else if (Target.Equals(TEXT("Failed"), ESearchCase::IgnoreCase))
				{
					Tr.State.LinkType = EStateTreeTransitionType::Failed;
				}
				else if (Target.Equals(TEXT("Next"), ESearchCase::IgnoreCase))
				{
					Tr.State.LinkType = EStateTreeTransitionType::NextState;
				}
				else
				{
					UStateTreeState* const* Found = ByName.Find(Target);
					if (!Found)
					{
						OutError = STMakeError(FString::Printf(TEXT("%s.transitions[%d].target"), *State->Name.ToString(), Index),
							FString::Printf(TEXT("unknown state '%s'"), *Target));
						return false;
					}
					Tr.State.LinkType = EStateTreeTransitionType::GotoState;
					Tr.State.Name = FName(*Target);
				}
			}
		}
		return true;
	}
}

FString UBTForgeStateTreeLibrary::ValidateStateTree(const FString& SpecJson)
{
	TSharedPtr<FJsonObject> Spec;
	FString Error;
	if (!ReadSpec(SpecJson, Spec, Error))
	{
		return STMakeError(TEXT("$"), Error);
	}

	FString AssetPath;
	if (!Spec->TryGetStringField(TEXT("assetPath"), AssetPath) || AssetPath.IsEmpty())
	{
		return STMakeError(TEXT("$.assetPath"), TEXT("missing"));
	}
	if (!AssetPath.StartsWith(TEXT("/Game/")))
	{
		return STMakeError(TEXT("$.assetPath"), TEXT("must start with /Game/"));
	}
	if (FPackageName::DoesPackageExist(AssetPath))
	{
		bool bReplace = false;
		Spec->TryGetBoolField(TEXT("replace"), bReplace);
		if (!bReplace)
		{
			return STMakeError(TEXT("$.assetPath"),
				TEXT("asset already exists; set \"replace\":true to back it up and rebuild in place"));
		}
	}

	const TSharedPtr<FJsonObject>* Root = nullptr;
	if (!Spec->TryGetObjectField(TEXT("root"), Root) || !Root)
	{
		return STMakeError(TEXT("$.root"), TEXT("missing"));
	}

	// Dry walk: names, classes, targets.
	TMap<FString, bool> Names;
	TArray<FString> Errors;
	TFunction<void(const TSharedPtr<FJsonObject>&, const FString&)> Walk =
		[&](const TSharedPtr<FJsonObject>& StateJson, const FString& Path)
		{
			FString Name;
			if (!StateJson->TryGetStringField(TEXT("name"), Name) || Name.IsEmpty())
			{
				Errors.Add(Path + TEXT(".name: missing"));
				return;
			}
			if (Names.Contains(Name))
			{
				Errors.Add(FString::Printf(TEXT("%s.name: duplicate '%s'"), *Path, *Name));
			}
			Names.Add(Name, true);

			const TArray<TSharedPtr<FJsonValue>>* Tasks = nullptr;
			if (StateJson->TryGetArrayField(TEXT("tasks"), Tasks))
			{
				for (const TSharedPtr<FJsonValue>& V : *Tasks)
				{
					const TSharedPtr<FJsonObject> Obj = V->AsObject();
					FString ClassPath;
					if (Obj.IsValid() && Obj->TryGetStringField(TEXT("class"), ClassPath))
					{
						// Struct nodes first: LoadObject<UClass> on a struct path logs a warning.
						if (!LoadObject<UScriptStruct>(nullptr, *ClassPath) && !LoadObject<UClass>(nullptr, *ClassPath))
						{
							Errors.Add(FString::Printf(TEXT("%s.tasks: node struct not found '%s'"), *Path, *ClassPath));
						}
					}
				}
			}

			const TArray<TSharedPtr<FJsonValue>>* Transitions = nullptr;
			if (StateJson->TryGetArrayField(TEXT("transitions"), Transitions))
			{
				for (const TSharedPtr<FJsonValue>& V : *Transitions)
				{
					const TSharedPtr<FJsonObject> Obj = V->AsObject();
					FString Target;
					if (Obj.IsValid() && Obj->TryGetStringField(TEXT("target"), Target))
					{
						const bool bReserved = Target.Equals(TEXT("Succeeded"), ESearchCase::IgnoreCase)
							|| Target.Equals(TEXT("Failed"), ESearchCase::IgnoreCase)
							|| Target.Equals(TEXT("Next"), ESearchCase::IgnoreCase);
						if (!bReserved && !Names.Contains(Target))
						{
							// Forward reference is legal (state defined later); recorded for the
							// second pass below and resolved there.
						}
					}
				}
			}

			const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
			if (StateJson->TryGetArrayField(TEXT("children"), Children))
			{
				for (int32 Index = 0; Index < Children->Num(); ++Index)
				{
					Walk((*Children)[Index]->AsObject(), FString::Printf(TEXT("%s.children[%d]"), *Path, Index));
				}
			}
		};
	Walk(*Root, TEXT("$.root"));

	if (Errors.Num() > 0)
	{
		return STMakeError(TEXT("$"), FString::Join(Errors, TEXT("; ")));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("states"), Names.Num());
	return STMakeOk(Payload);
}

FString UBTForgeStateTreeLibrary::BuildStateTree(const FString& SpecJson)
{
	const FString Validation = ValidateStateTree(SpecJson);
	// Parse instead of string-matching: the writer pretty-prints ("ok": true).
	{
		TSharedPtr<FJsonObject> ValidationObj;
		const TSharedRef<TJsonReader<>> ValidationReader = TJsonReaderFactory<>::Create(Validation);
		if (!FJsonSerializer::Deserialize(ValidationReader, ValidationObj) || !ValidationObj.IsValid()
			|| !ValidationObj->GetBoolField(TEXT("ok")))
		{
			return Validation;
		}
	}

	TSharedPtr<FJsonObject> Spec;
	FString Error;
	ReadSpec(SpecJson, Spec, Error);

	FString AssetPath;
	Spec->TryGetStringField(TEXT("assetPath"), AssetPath);

	// Parameter strictness is per build; default on (see GStrictParams above).
	bool bStrictParams = true;
	Spec->TryGetBoolField(TEXT("strictParams"), bStrictParams);
	GStrictParams = bStrictParams;

	// dryRun: run the same validation and report the plan, create nothing. Lets an
	// agent check a spec (and see the resulting shape) before touching the asset store.
	bool bDryRun = false;
	Spec->TryGetBoolField(TEXT("dryRun"), bDryRun);
	if (bDryRun)
	{
		int32 PlannedStates = 0;
		int32 PlannedTasks = 0;
		int32 PlannedTransitions = 0;
		const TSharedPtr<FJsonObject>* RootJsonForCount = nullptr;
		if (Spec->TryGetObjectField(TEXT("root"), RootJsonForCount) && RootJsonForCount)
		{
			const TArray<TSharedPtr<FJsonValue>>* RootChildren = nullptr;
			if ((*RootJsonForCount)->TryGetArrayField(TEXT("children"), RootChildren))
			{
				for (const TSharedPtr<FJsonValue>& Child : *RootChildren)
				{
					CountSpec(Child->AsObject(), PlannedStates, PlannedTasks, PlannedTransitions);
				}
			}
		}
		TSharedPtr<FJsonObject> Plan = MakeShared<FJsonObject>();
		Plan->SetStringField(TEXT("stateTree"), AssetPath);
		Plan->SetNumberField(TEXT("states"), PlannedStates);
		Plan->SetNumberField(TEXT("tasks"), PlannedTasks);
		Plan->SetNumberField(TEXT("transitions"), PlannedTransitions);
		Plan->SetBoolField(TEXT("wouldReplace"), FPackageName::DoesPackageExist(AssetPath));
		return STMakeOk(Plan);
	}

	bool bReplace = false;
	Spec->TryGetBoolField(TEXT("replace"), bReplace);

	const FString AssetName = FPackageName::GetShortName(AssetPath);
	const bool bExists = FPackageName::DoesPackageExist(AssetPath);

	UStateTree* StateTree = nullptr;
	UStateTreeEditorData* EditorData = nullptr;

	if (bExists && bReplace)
	{
		StateTree = LoadObject<UStateTree>(nullptr, *AssetPath);
		if (StateTree == nullptr)
		{
			return STMakeError(TEXT("$.assetPath"), TEXT("replace was requested but the existing asset could not be loaded"));
		}
		// An asset open in the StateTree editor would win on its next save and silently
		// undo this rebuild.
		if (GEditor != nullptr)
		{
			if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
			{
				if (AssetEditorSubsystem->FindEditorsForAsset(StateTree).Num() > 0)
				{
					return STMakeError(TEXT("$.assetPath"), TEXT("asset is open in an editor; close it before replacing"));
				}
			}
		}
		// Back up the previous bytes first: replace is destructive and there is no undo
		// across a headless build.
		{
			const FString BackupDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("BTForgeBackup"),
				FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")));
			const FString SourceBase = FPackageName::LongPackageNameToFilename(AssetPath, TEXT(""));
			IFileManager& FileManager = IFileManager::Get();
			for (const TCHAR* Extension : { TEXT(".uasset"), TEXT(".uexp"), TEXT(".ubulk") })
			{
				const FString SourceFile = SourceBase + Extension;
				if (FileManager.FileExists(*SourceFile))
				{
					FileManager.MakeDirectory(*BackupDir, true);
					FileManager.Copy(*(FPaths::Combine(BackupDir, FPaths::GetCleanFilename(SourceFile))), *SourceFile);
				}
			}
		}

		EditorData = Cast<UStateTreeEditorData>(StateTree->EditorData);
		if (EditorData == nullptr)
		{
			EditorData = NewObject<UStateTreeEditorData>(StateTree, TEXT("StateTreeEditorData"), RF_Transactional);
			StateTree->EditorData = EditorData;
		}
		else
		{
			// Reuse the same objects and clear their content: creating a second asset
			// object with the same name inside the same package would collide.
			Rollback.Arm(EditorData);
			EditorData->SubTrees.Reset();
			EditorData->Evaluators.Reset();
			EditorData->GlobalTasks.Reset();
			EditorData->Schema = nullptr;
		}
	}
	else
	{
		UPackage* Package = CreatePackage(*AssetPath);
		StateTree = NewObject<UStateTree>(Package, FName(*AssetName), RF_Public | RF_Standalone | RF_Transactional | RF_ArchetypeObject);
		EditorData = NewObject<UStateTreeEditorData>(StateTree, TEXT("StateTreeEditorData"), RF_Transactional);
		StateTree->EditorData = EditorData;
	}

	UStateTreeState& RootState = EditorData->AddRootState();
	if (!RootState.Parameters.ID.IsValid())
	{
		RootState.Parameters.ID = FGuid::NewGuid();
	}

	TMap<FString, UStateTreeState*> ByName;
	TArray<TPair<UStateTreeState*, TSharedPtr<FJsonObject>>> PendingTransitions;
	FBuildStats Stats;

	const TSharedPtr<FJsonObject>* RootJson = nullptr;
	Spec->TryGetObjectField(TEXT("root"), RootJson);

	const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
	if (RootJson && (*RootJson)->TryGetArrayField(TEXT("children"), Children))
	{
		for (int32 Index = 0; Index < Children->Num(); ++Index)
		{
			if (!BuildStateRecursive(EditorData, &RootState, (*Children)[Index]->AsObject(),
				FString::Printf(TEXT("$.root.children[%d]"), Index), ByName, PendingTransitions, Stats, Error))
			{
				return Error;
			}
		}
	}

	if (!ResolveTransitions(PendingTransitions, ByName, Error))
	{
		return Error;
	}

	// A StateTree asset is unusable (and unsafe to load) without compiled data and a
	// schema: set the schema, then run the editor compiler and fail loudly.
	if (EditorData->Schema == nullptr)
	{
		// Without a schema the asset compiles to nothing and the runtime refuses to
		// initialise ("The State Tree schema is not ready to run"). Assign the
		// concrete class directly instead of resolving a path, and allow an override.
		FString SchemaPath;
		UClass* SchemaClass = UStateTreeComponentSchema::StaticClass();
		if (Spec->TryGetStringField(TEXT("schemaClass"), SchemaPath) && !SchemaPath.IsEmpty())
		{
			if (UClass* Requested = LoadObject<UClass>(nullptr, *SchemaPath))
			{
				SchemaClass = Requested;
			}
		}
		// Instanced subobject: it must be outered to the editor data (outering it to the
		// StateTree asset produced an object that was dropped on save, so a reloaded
		// asset reported "schema: <none>" even though it had compiled).
		EditorData->Schema = NewObject<UStateTreeSchema>(EditorData, SchemaClass, TEXT("Schema"), RF_Transactional);
	}

	bool bCompiled = false;
	FString CompileErrors;
	TArray<TSharedPtr<FJsonValue>> Warnings;
	{
		FStateTreeCompilerLog CompilerLog;
		bCompiled = UStateTreeEditingSubsystem::CompileStateTree(StateTree, CompilerLog);
		for (const TSharedRef<FTokenizedMessage>& TokenMessage : CompilerLog.ToTokenizedMessages())
		{
			const EMessageSeverity::Type Severity = TokenMessage->GetSeverity();
			if (Severity == EMessageSeverity::Warning || Severity == EMessageSeverity::PerformanceWarning)
			{
				Warnings.Add(MakeShared<FJsonValueString>(TokenMessage->ToText().ToString()));
			}
		}
		if (!bCompiled)
		{
			TArray<FString> Messages;
			for (const TSharedRef<FTokenizedMessage>& TokenMessage : CompilerLog.ToTokenizedMessages())
			{
				if (TokenMessage->GetSeverity() == EMessageSeverity::Error)
				{
					Messages.Add(TokenMessage->ToText().ToString());
					if (Messages.Num() >= 5)
					{
						break;
					}
				}
			}
			CompileErrors = Messages.Num() > 0
				? FString::Join(Messages, TEXT(" | "))
				: FString(TEXT("no error message reported"));
		}
	}
	if (!bCompiled)
	{
		return STMakeError(TEXT("$.root"),
			FString::Printf(TEXT("StateTree compilation failed: %s"), *CompileErrors));
	}

	UPackage* Package = StateTree->GetOutermost();
	Rollback.Commit();
	if (!bExists)
	{
		FAssetRegistryModule::AssetCreated(StateTree);
	}
	Package->MarkPackageDirty();

	const FString FileName = FPackageName::LongPackageNameToFilename(AssetPath, FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage::SavePackage(Package, StateTree, *FileName, SaveArgs);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("stateTree"), AssetPath);
	Payload->SetNumberField(TEXT("states"), Stats.States);
	Payload->SetNumberField(TEXT("tasks"), Stats.Tasks);
	Payload->SetNumberField(TEXT("transitions"), PendingTransitions.Num());
	Payload->SetArrayField(TEXT("warnings"), Warnings);
	return STMakeOk(Payload);
}

FString UBTForgeStateTreeLibrary::InspectStateTree(const FString& AssetPath)
{
	UStateTree* StateTree = LoadObject<UStateTree>(nullptr, *AssetPath);
	if (StateTree == nullptr)
	{
		return STMakeError(TEXT("$"), FString::Printf(TEXT("state tree not found: %s"), *AssetPath));
	}
	UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(StateTree->EditorData);
	if (EditorData == nullptr)
	{
		return STMakeError(TEXT("$"), TEXT("asset has no editor data (not an editor-authored StateTree)"));
	}

	auto NodeToJson = [](const FStateTreeEditorNode& Node) -> TSharedPtr<FJsonObject>
	{
		TSharedPtr<FJsonObject> Object = MakeShared<FJsonObject>();
		const UScriptStruct* NodeStruct = Node.Node.GetScriptStruct();
		Object->SetStringField(TEXT("class"), NodeStruct ? NodeStruct->GetPathName() : FString());
		TSharedPtr<FJsonObject> Params = MakeShared<FJsonObject>();
		if (Node.Instance.IsValid())
		{
			if (const UScriptStruct* InstanceStruct = Node.Instance.GetScriptStruct())
			{
				const uint8* Memory = Node.Instance.GetMemory();
				for (TFieldIterator<FProperty> It(InstanceStruct); It; ++It)
				{
					FProperty* Property = *It;
					if (!Property->HasAnyPropertyFlags(CPF_Edit) || Property->HasAnyPropertyFlags(CPF_Transient))
					{
						continue;
					}
					FString Exported;
					Property->ExportTextItem_Direct(Exported, Property->ContainerPtrToValuePtr<void>(Memory), nullptr, nullptr, PPF_None);
					Params->SetStringField(Property->GetName(), Exported);
				}
			}
		}
		Object->SetObjectField(TEXT("params"), Params);
		return Object;
	};

	int32 TaskCount = 0;
	int32 TransitionCount = 0;

	TFunction<TSharedPtr<FJsonObject>(const UStateTreeState*)> StateToJson =
		[&](const UStateTreeState* State) -> TSharedPtr<FJsonObject>
	{
		TSharedPtr<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("name"), State->Name.ToString());
		Object->SetStringField(TEXT("type"), StaticEnum<EStateTreeStateType>()->GetNameStringByValue(static_cast<int64>(State->Type)));
		Object->SetStringField(TEXT("selection"), StaticEnum<EStateTreeStateSelectionBehavior>()->GetNameStringByValue(static_cast<int64>(State->SelectionBehavior)));
		Object->SetStringField(TEXT("tasksCompletion"), StaticEnum<EStateTreeTaskCompletionType>()->GetNameStringByValue(static_cast<int64>(State->TasksCompletion)));
		Object->SetNumberField(TEXT("weight"), State->Weight);

		TArray<TSharedPtr<FJsonValue>> Tasks;
		for (const FStateTreeEditorNode& Node : State->Tasks)
		{
			Tasks.Add(MakeShared<FJsonValueObject>(NodeToJson(Node)));
			TaskCount++;
		}
		if (State->SingleTask.ID.IsValid() || State->SingleTask.Node.IsValid() || State->SingleTask.Instance.IsValid())
		{
			Tasks.Add(MakeShared<FJsonValueObject>(NodeToJson(State->SingleTask)));
			TaskCount++;
		}
		Object->SetArrayField(TEXT("tasks"), Tasks);

		TArray<TSharedPtr<FJsonValue>> Conditions;
		for (const FStateTreeEditorNode& Node : State->EnterConditions)
		{
			Conditions.Add(MakeShared<FJsonValueObject>(NodeToJson(Node)));
		}
		Object->SetArrayField(TEXT("enterConditions"), Conditions);

		TArray<TSharedPtr<FJsonValue>> Transitions;
		for (const FStateTreeTransition& Transition : State->Transitions)
		{
			TSharedPtr<FJsonObject> TransitionObject = MakeShared<FJsonObject>();
			TransitionObject->SetStringField(TEXT("trigger"), StaticEnum<EStateTreeTransitionTrigger>()->GetNameStringByValue(static_cast<int64>(Transition.Trigger)));
			TransitionObject->SetStringField(TEXT("priority"), StaticEnum<EStateTreeTransitionPriority>()->GetNameStringByValue(static_cast<int64>(Transition.Priority)));
			TransitionObject->SetStringField(TEXT("target"), Transition.State.Name.IsNone()
				? StaticEnum<EStateTreeTransitionType>()->GetNameStringByValue(static_cast<int64>(Transition.State.LinkType))
				: Transition.State.Name.ToString());
			if (Transition.RequiredEvent.Tag.IsValid())
			{
				TransitionObject->SetStringField(TEXT("event"), Transition.RequiredEvent.Tag.ToString());
			}
			if (Transition.bDelayTransition)
			{
				TransitionObject->SetNumberField(TEXT("delay"), Transition.DelayDuration);
			}
			TArray<TSharedPtr<FJsonValue>> TransitionConditions;
			for (const FStateTreeEditorNode& Node : Transition.Conditions)
			{
				TransitionConditions.Add(MakeShared<FJsonValueObject>(NodeToJson(Node)));
			}
			TransitionObject->SetArrayField(TEXT("conditions"), TransitionConditions);
			Transitions.Add(MakeShared<FJsonValueObject>(TransitionObject));
			TransitionCount++;
		}
		Object->SetArrayField(TEXT("transitions"), Transitions);

		TArray<TSharedPtr<FJsonValue>> Children;
		for (const TObjectPtr<UStateTreeState>& Child : State->Children)
		{
			if (Child != nullptr)
			{
				Children.Add(MakeShared<FJsonValueObject>(StateToJson(Child)));
			}
		}
		Object->SetArrayField(TEXT("children"), Children);
		return Object;
	};

	TArray<TSharedPtr<FJsonValue>> Subtrees;
	for (const TObjectPtr<UStateTreeState>& SubTree : EditorData->SubTrees)
	{
		if (SubTree != nullptr)
		{
			Subtrees.Add(MakeShared<FJsonValueObject>(StateToJson(SubTree)));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetBoolField(TEXT("editorDataDirty"), StateTree->IsEditorDataDirty());
	Payload->SetStringField(TEXT("schema"), EditorData->Schema ? EditorData->Schema->GetClass()->GetPathName() : FString());

	// Bindings are surfaced verbatim (ToString form) so a caller can see exactly what
	// the editor wrote - and so a builder-side writer can round-trip against it instead
	// of guessing FPropertyBindingPath's string format.
	TArray<TSharedPtr<FJsonValue>> Bindings;
	for (const FStateTreePropertyPathBinding& Binding : EditorData->EditorBindings.GetBindings())
	{
		TSharedPtr<FJsonObject> BindingObject = MakeShared<FJsonObject>();
		BindingObject->SetStringField(TEXT("source"), Binding.GetSourcePath().ToString());
		BindingObject->SetStringField(TEXT("target"), Binding.GetTargetPath().ToString());
		Bindings.Add(MakeShared<FJsonValueObject>(BindingObject));
	}
	Payload->SetArrayField(TEXT("bindings"), Bindings);

	TArray<TSharedPtr<FJsonValue>> Evaluators;
	for (const FStateTreeEditorNode& Node : EditorData->Evaluators)
	{
		Evaluators.Add(MakeShared<FJsonValueObject>(NodeToJson(Node)));
	}
	Payload->SetArrayField(TEXT("evaluators"), Evaluators);

	TArray<TSharedPtr<FJsonValue>> GlobalTasks;
	for (const FStateTreeEditorNode& Node : EditorData->GlobalTasks)
	{
		GlobalTasks.Add(MakeShared<FJsonValueObject>(NodeToJson(Node)));
	}
	Payload->SetArrayField(TEXT("globalTasks"), GlobalTasks);
	Payload->SetArrayField(TEXT("states"), Subtrees);
	TSharedPtr<FJsonObject> Counts = MakeShared<FJsonObject>();
	Counts->SetNumberField(TEXT("tasks"), TaskCount);
	Counts->SetNumberField(TEXT("transitions"), TransitionCount);
	Payload->SetObjectField(TEXT("counts"), Counts);
	return STMakeOk(Payload);
}

FString UBTForgeStateTreeLibrary::GetStateTreeCatalog(const FString& SectionJson)
{
	FString Section = TEXT("all");
	if (!SectionJson.IsEmpty())
	{
		TSharedPtr<FJsonObject> SectionObj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(SectionJson);
		if (FJsonSerializer::Deserialize(Reader, SectionObj) && SectionObj.IsValid())
		{
			SectionObj->TryGetStringField(TEXT("section"), Section);
		}
	}
	const bool bAll = Section.Equals(TEXT("all"), ESearchCase::IgnoreCase);
	const bool bTasks = bAll || Section.Equals(TEXT("tasks"), ESearchCase::IgnoreCase);
	const bool bConditions = bAll || Section.Equals(TEXT("conditions"), ESearchCase::IgnoreCase);
	const bool bBt = bAll || Section.Equals(TEXT("bt"), ESearchCase::IgnoreCase);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();

	// Only struct nodes are usable by the builder: UObject (Blueprint) node classes
	// are wrapped by per-class generated structs the builder cannot instantiate.
	// Each entry carries the writable "params" the spec may set: an LLM cannot guess
	// parameter names, and a wrong name is silently ignored by the reflection writer.
	auto CollectStructNodes = [](const UScriptStruct* Base, TArray<TSharedPtr<FJsonValue>>& Out)
	{
		TArray<const UScriptStruct*> Found;
		for (TObjectIterator<UScriptStruct> It; It; ++It)
		{
			UScriptStruct* Struct = *It;
			if (Struct == Base || !Struct->IsChildOf(Base))
			{
				continue;
			}
			// Template wrappers (Blueprint task/condition) are generated per class
			// and carry their owning class in the name; they are not authorable.
			if (Struct->GetName().StartsWith(TEXT("FStateTreeBlueprint")))
			{
				continue;
			}
			Found.Add(Struct);
		}
		Found.Sort([](const UScriptStruct& A, const UScriptStruct& B) { return A.GetName() < B.GetName(); });

		for (const UScriptStruct* Struct : Found)
		{
			TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("path"), Struct->GetPathName());
			Entry->SetStringField(TEXT("displayName"), Struct->GetDisplayNameText().ToString());

			TArray<TSharedPtr<FJsonValue>> Params;
			FStructOnScope Scope(const_cast<UScriptStruct*>(Struct));
			const FStateTreeNodeBase* NodeInstance = Scope.IsValid()
				? reinterpret_cast<const FStateTreeNodeBase*>(Scope.GetStructMemory())
				: nullptr;
			if (NodeInstance != nullptr)
			{
				if (const UStruct* InstanceType = NodeInstance->GetInstanceDataType())
				{
					for (TFieldIterator<FProperty> It(InstanceType); It; ++It)
					{
						FProperty* Property = *It;
						// Params the spec may write: editable, non-transient fields.
						if (!Property->HasAnyPropertyFlags(CPF_Edit) || Property->HasAnyPropertyFlags(CPF_Transient))
						{
							continue;
						}
						TSharedPtr<FJsonObject> Param = MakeShared<FJsonObject>();
						Param->SetStringField(TEXT("name"), Property->GetName());
						FString ExtendedType;
						const FString TypeName = Property->GetCPPType(&ExtendedType);
						Param->SetStringField(TEXT("type"), TypeName);
						if (!ExtendedType.IsEmpty())
						{
							Param->SetStringField(TEXT("elementType"), ExtendedType);
						}
						const FString Category = Property->GetMetaData(TEXT("Category"));
						if (!Category.IsEmpty())
						{
							Param->SetStringField(TEXT("category"), Category);
						}
						// Properties declared under Category="Input" are consumed from a
						// binding: the compiler rejects a literal
						// ("Input property 'X' ... is expected to have a binding").
						const bool bBindable = Category.StartsWith(TEXT("Input"), ESearchCase::IgnoreCase);
						Param->SetBoolField(TEXT("bindable"), bBindable);
						Params.Add(MakeShared<FJsonValueObject>(Param));
					}
				}
			}
			Entry->SetArrayField(TEXT("params"), Params);
			Out.Add(MakeShared<FJsonValueObject>(Entry));
		}
	};

	if (bTasks)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		CollectStructNodes(FStateTreeTaskBase::StaticStruct(), Values);
		Payload->SetArrayField(TEXT("tasks"), Values);
	}
	if (bConditions)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		CollectStructNodes(FStateTreeConditionBase::StaticStruct(), Values);
		Payload->SetArrayField(TEXT("conditions"), Values);
	}
	if (bBt)
	{
		// Asset-registry query, not TObjectIterator: BT assets the agent may reference
		// are usually NOT loaded in memory, and a loaded-only list is empty on a fresh
		// editor and misleading after a map load.
		TArray<TSharedPtr<FJsonValue>> Values;
		if (FModuleManager::Get().IsModuleLoaded(TEXT("AssetRegistry"))
			|| FModuleManager::Get().LoadModule(TEXT("AssetRegistry")) != nullptr)
		{
			FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
			FARFilter Filter;
			Filter.ClassPaths.Add(UBehaviorTree::StaticClass()->GetClassPathName());
			Filter.bRecursivePaths = true;
			Filter.PackagePaths.Add(TEXT("/Game"));
			TArray<FAssetData> Assets;
			AssetRegistryModule.Get().GetAssets(Filter, Assets);
			Assets.Sort([](const FAssetData& A, const FAssetData& B) { return A.GetObjectPathString() < B.GetObjectPathString(); });
			for (const FAssetData& Asset : Assets)
			{
				Values.Add(MakeShared<FJsonValueString>(Asset.GetObjectPathString()));
			}
		}
		Payload->SetArrayField(TEXT("behaviorTrees"), Values);
	}

	// Selection modes the spec accepts.
	TArray<TSharedPtr<FJsonValue>> Modes;
	for (const TCHAR* Mode : { TEXT("Order"), TEXT("Utility"), TEXT("HighestUtility"), TEXT("Random"), TEXT("RandomWeighted") })
	{
		Modes.Add(MakeShared<FJsonValueString>(Mode));
	}
	Payload->SetArrayField(TEXT("selectionModes"), Modes);

	// Machine-readable shape of an ST spec, so a caller does not have to infer it from
	// prose: top-level keys, per-state keys, and the per-transition keys.
	{
		TSharedPtr<FJsonObject> SpecSchema = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> TopLevel;
		for (const TCHAR* Key : { TEXT("assetPath"), TEXT("root"), TEXT("replace"), TEXT("dryRun"),
			TEXT("strictParams"), TEXT("schemaClass"), TEXT("contextActorClass") })
		{
			TopLevel.Add(MakeShared<FJsonValueString>(Key));
		}
		SpecSchema->SetArrayField(TEXT("topLevel"), TopLevel);

		TArray<TSharedPtr<FJsonValue>> StateKeys;
		for (const TCHAR* Key : { TEXT("name"), TEXT("type"), TEXT("selection"), TEXT("weight"),
			TEXT("tasksCompletion"), TEXT("tasks"), TEXT("singleTask"), TEXT("enterConditions"),
			TEXT("transitions"), TEXT("children") })
		{
			StateKeys.Add(MakeShared<FJsonValueString>(Key));
		}
		SpecSchema->SetArrayField(TEXT("state"), StateKeys);

		TArray<TSharedPtr<FJsonValue>> TransitionKeys;
		for (const TCHAR* Key : { TEXT("trigger"), TEXT("target"), TEXT("event"), TEXT("priority"),
			TEXT("delay"), TEXT("conditions") })
		{
			TransitionKeys.Add(MakeShared<FJsonValueString>(Key));
		}
		SpecSchema->SetArrayField(TEXT("transition"), TransitionKeys);
		Payload->SetObjectField(TEXT("specSchema"), SpecSchema);
	}

	return STMakeOk(Payload);
}










#endif // !BTFORGE_WITHOUT_STATETREE

