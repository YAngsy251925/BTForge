// BT Forge StateTree layer: deterministic UStateTree builder from JSON specs.
//
// Same contract as UBTForgeLibrary:
//  - the agent produces an STSpec (JSON); this library is the only writer;
//  - everything is validated before any UObject is created;
//  - every call returns JSON: {"ok":true,...} or {"ok":false,"error":"<json path>: msg"}.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "BTForgeStateTreeLibrary.generated.h"

UCLASS()
class BTFORGESTATETREE_API UBTForgeStateTreeLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Build a StateTree asset from a spec.
	 *
	 * Spec shape (see Docs/ST-STACK-DESIGN.md):
	 * {
	 *   "assetPath": "/Game/AI/ST_Guard",
	 *   "schema": "ai" | "component",
	 *   "contextActorClass": "/Script/AIModule.AIController",
	 *   "root": { "name":"Root", "type":"State", "selection":"Utility", "children":[...] }
	 * }
	 *
	 * Refuses to overwrite an existing asset.
	 *
	 * @return {"ok":true,"stateTree":path,"states":N,"tasks":N,"transitions":N}
	 *         or {"ok":false,"error":"$.root.children[0].name: ..."}
	 */
	UFUNCTION(BlueprintCallable, Category = "BTForge|StateTree")
	static FString BuildStateTree(const FString& SpecJson);

	/**
	 * Validate a spec without creating anything. Same checks as BuildStateTree.
	 * @return {"ok":true,"states":N,"warnings":[...]} or {"ok":false,"error":...}
	 */
	UFUNCTION(BlueprintCallable, Category = "BTForge|StateTree")
	static FString ValidateStateTree(const FString& SpecJson);

	/**
	 * Read a StateTree asset back as JSON (states, tasks, params, transitions, compile
	 * state). Mirrors inspect_behavior_tree: without it an agent can build but never
	 * check what it built.
	 *
	 * @param AssetPath e.g. /Game/AI/ST_Guard
	 * @return {"ok":true,"assetPath":..,"states":[..],"counts":{..},"editorDataDirty":bool}
	 */
	UFUNCTION(BlueprintCallable, Category = "BTForge|StateTree")
	static FString InspectStateTree(const FString& AssetPath);

	/**
	 * Machine-readable inventory for StateTree authoring.
	 *
	 * Every task/condition entry is {path, displayName, params:[{name,type,elementType?}]},
	 * where params lists the exact keys the builder accepts under
	 * tasks[].params / enterConditions[].params (editable, non-transient fields of the
	 * node's instance data). A name that is not listed is silently ignored by the
	 * reflection writer, so an agent must read this before authoring a spec.
	 *
	 * @param SectionJson optional {"section":"tasks"|"conditions"|"bt"|"all"}
	 * @return {"ok":true,"tasks":[...],"conditions":[...],"behaviorTrees":[...],"selectionModes":[...]}
	 */
	UFUNCTION(BlueprintCallable, Category = "BTForge|StateTree")
	static FString GetStateTreeCatalog(const FString& SectionJson);
};

