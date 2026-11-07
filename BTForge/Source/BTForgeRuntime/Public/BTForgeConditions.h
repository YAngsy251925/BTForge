// Minimal built-in conditions. They exist so a spec can be exercised end to end
// (and so verify runs have a condition that needs no context binding): every
// project-authored or engine condition with a Context/Input property requires a
// manual binding, which the builder cannot author yet.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeConditionBase.h"
#include "StateTreeExecutionContext.h"
#include "BTForgeConditions.generated.h"

/** Always passes. Useful as a transition guard while authoring. */
USTRUCT()
struct FBTForgeCondition_AlwaysTrueInstanceData
{
	GENERATED_BODY()
};

USTRUCT(meta = (DisplayName = "BT Forge: Always True"))
struct BTFORGERUNTIME_API FBTForgeCondition_AlwaysTrue : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FBTForgeCondition_AlwaysTrueInstanceData;

	// A struct node without instance data is rejected by the compiler
	// ("Malformed node, missing instance value"), so every node owns one - even empty.
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override { return true; }
};

/** Always fails. Useful to prove a transition is NOT taken. */
USTRUCT()
struct FBTForgeCondition_AlwaysFalseInstanceData
{
	GENERATED_BODY()
};

USTRUCT(meta = (DisplayName = "BT Forge: Always False"))
struct BTFORGERUNTIME_API FBTForgeCondition_AlwaysFalse : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FBTForgeCondition_AlwaysFalseInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override { return false; }
};

/** Passes while the owning actor has been alive for at least MinSeconds. */
USTRUCT(meta = (DisplayName = "BT Forge: Elapsed Time"))
struct FBTForgeCondition_ElapsedTimeInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float MinSeconds = 1.0f;

	UPROPERTY(Transient)
	double StartTime = 0.0;
};

USTRUCT(meta = (DisplayName = "BT Forge: Elapsed Time"))
struct BTFORGERUNTIME_API FBTForgeCondition_ElapsedTime : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FBTForgeCondition_ElapsedTimeInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override
	{
		const FInstanceDataType& Data = Context.GetInstanceData(*this);
		return Context.GetWorld() != nullptr && (Context.GetWorld()->GetTimeSeconds() - Data.StartTime) >= Data.MinSeconds;
	}
};
