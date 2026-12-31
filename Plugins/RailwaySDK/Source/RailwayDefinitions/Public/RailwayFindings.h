#pragma once

#include "CoreMinimal.h"

/** What a check found out. Only the first two make the data unusable. Same meaning as ETurnoutIssueKind in RailwayTurnouts. */
enum class ERailwayCheckKind : uint8
{
	/** Impossible, contradictory or missing. */
	Invalid,
	/** Possible, but not with this version of the SDK. */
	Unsupported,
	/** Usable, but probably not what was wanted. */
	Warning,
	Information,
	/** A check that was not made, because its input is missing. Never the same as passed. */
	NotChecked
};

struct FRailwayFinding
{
	ERailwayCheckKind Kind = ERailwayCheckKind::Invalid;
	/** Stable name of the finding for tests and tools. Not shown. */
	FName Code;
	/** Value or part concerned. */
	FString Field;
	/** Complete sentence for a person. */
	FText Message;
};

struct FRailwayFindings
{
	TArray<FRailwayFinding> Items;

	void Add(ERailwayCheckKind Kind, FName Code, const FString& Field, const FString& Message) { Items.Add({Kind, Code, Field, FText::FromString(Message)}); }
	bool HasErrors() const { return Items.ContainsByPredicate([](const auto& F) { return F.Kind <= ERailwayCheckKind::Unsupported; }); }
	bool Has(FName Code, const FString& Field = {}) const { return Items.ContainsByPredicate([&](const auto& F) { return F.Code == Code && (Field.IsEmpty() || F.Field == Field); }); }
	int32 Num(ERailwayCheckKind Kind) const { int32 N = 0; for (const auto& F : Items) N += F.Kind == Kind; return N; }
};

#if WITH_EDITOR
class FDataValidationContext;
/** Everything but errors: warnings as warnings, information and checks that were not made as messages. */
RAILWAYDEFINITIONS_API void AddRailwayNotes(const FRailwayFindings& Findings, FDataValidationContext& Context);
#endif
