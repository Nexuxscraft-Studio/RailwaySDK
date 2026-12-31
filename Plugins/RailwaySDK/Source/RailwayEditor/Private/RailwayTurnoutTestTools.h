#pragma once

#include "RailwayTrackTestTools.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RailwayTurnoutDefinition.h"
#include "TrackUnreal/RailwayTrackJoints.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "TurnoutUnreal/RailwayTurnoutConversion.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace RailwayTurnoutTest
{
using namespace RailwayTrackTest;
using namespace Railway::Track::Unreal;
using namespace Railway::Turnouts::Unreal;

/** Every value of a property as text, doubles bit by bit. The same text is made by Scripts/SchemaFixtures.cpp. Keep both equal. */
inline void Describe(const FProperty* Property, const void* Value, const FString& Path, TArray<FString>& Out)
{
	if (const auto* Array = CastField<FArrayProperty>(Property))
	{
		FScriptArrayHelper Helper(Array, Value);
		Out.Add(FString::Printf(TEXT("%s.Num=%d"), *Path, Helper.Num()));
		for (int32 I = 0; I < Helper.Num(); ++I) Describe(Array->Inner, Helper.GetRawPtr(I), FString::Printf(TEXT("%s[%d]"), *Path, I), Out);
	}
	else if (const auto* Struct = CastField<FStructProperty>(Property); Struct && Struct->Struct != TBaseStructure<FGuid>::Get())
	{
		for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It) Describe(*It, It->ContainerPtrToValuePtr<void>(Value), Path + TEXT(".") + It->GetName(), Out);
	}
	else if (const auto* Double = CastField<FDoubleProperty>(Property))
	{
		const double Number = Double->GetPropertyValue(Value);
		uint64 Bits;
		FMemory::Memcpy(&Bits, &Number, sizeof(Bits));
		Out.Add(FString::Printf(TEXT("%s=%016llx %.17g"), *Path, Bits, Number));
	}
	else if (const auto* Text = CastField<FTextProperty>(Property)) Out.Add(Path + TEXT("=") + Text->GetPropertyValue(Value).ToString());
	else
	{
		FString String;
		Property->ExportTextItem_Direct(String, Value, nullptr, nullptr, PPF_None);
		Out.Add(Path + TEXT("=") + String);
	}
}

inline TArray<FString> Describe(const URailwayDefinition& Asset)
{
	TArray<FString> Out;
	for (TFieldIterator<FProperty> It(Asset.GetClass()); It; ++It)
		if (!It->HasAnyPropertyFlags(CPF_Transient) && It->GetOwnerClass()->IsChildOf(URailwayDefinition::StaticClass()))
			Describe(*It, It->ContainerPtrToValuePtr<void>(&Asset), It->GetName(), Out);
	if (const auto* Tracks = Cast<URailwayTrackGeometryDefinition>(&Asset))
		for (const auto& Stored : Tracks->Tracks)
		{
			FString Error;
			const auto Track = URailwayTrackGeometryDefinition::BuildTrack(Stored.Data, Error);
			const FString Name = TEXT("Evaluated ") + Stored.Data.SegmentId.ToString();
			if (!Track) { Out.Add(Name + TEXT(": ") + Error); continue; }
			for (int32 I = 0; I <= 100; ++I)
			{
				const auto Frame = Track->EvaluateTrackFrame(Railway::Track::FStation(Track->GetHorizontalLength() * I / 100)).Value;
				uint64 Bits[6];
				const double Values[6] = {Frame.ReferencePoint.X, Frame.ReferencePoint.Y, Frame.ReferencePoint.Z, Frame.Basis.R.X, Frame.Basis.R.Y, Frame.Basis.R.Z};
				FMemory::Memcpy(Bits, Values, sizeof(Bits));
				Out.Add(FString::Printf(TEXT("%s %d=%016llx %016llx %016llx %016llx %016llx %016llx"), *Name, I, Bits[0], Bits[1], Bits[2], Bits[3], Bits[4], Bits[5]));
			}
		}
	return Out;
}

/** Synthetic turnout SYN-T1 of MATHEMATICS 11.1 with parts. No real one. */
inline URailwayTurnoutDefinition* MakeDefinition(UObject* Outer = GetTransientPackage(), FName Name = NAME_None)
{
	auto* D = NewObject<URailwayTurnoutDefinition>(Outer, Name, RF_Public | RF_Standalone | RF_Transactional);
	D->DefinitionId = FName(TEXT("SYNTH_") + D->GetName());
	D->DisplayName = INVTEXT("Synthetic turnout");
	D->GaugeMeters = 1;
	D->LeadLengthMeters = 1;
	D->RadiusMeters = 100;
	D->AngleRadians = 0.12;
	D->ThroughLengthMeters = 20;
	D->DivergingLegMeters = 8;
	D->HeadWidthMeters = 0.06;
	D->BladeLengthMeters = 5;
	D->HeelType = ERailwayBladeHeel::Flexible;
	D->HeelLengthMeters = 1;
	D->TipThicknessMeters = 0.003;
	D->ThrowMeters = 0.1;
	D->BladeFlangewayMeters = 0.03;
	D->FrogBluntWidthMeters = 0.01;
	D->FrogFlangewayMeters = 0.045;
	D->CheckFlangewayMeters = 0.04;
	D->FlangewayDepthMeters = 0.04;
	D->WingRail = {0.6, 0.2, 0.03};
	D->CheckRailThrough = {1, 0.6, 0.3, 0.03};
	D->CheckRailDiverging = {1.1, 0.7, 0.4, 0.02};
	D->TimberOverhangMeters = 0.45;
	return D;
}

inline FTurnoutPlace MakePlace(double Grade = 0.02) { return {{100.0 / 3, -20.0 / 7}, 0.7, 12.3, Grade, 1.065, 0.014}; }

/** In memory, belongs to the route. */
inline URailwayTrackGeometryDefinition* MakeAsset(URailwayRouteDefinition* Route)
{
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>(GetTransientPackage(), NAME_None, RF_Public | RF_Transactional);
	Asset->DefinitionId = FName(TEXT("SYNTH_") + Asset->GetName());
	Asset->DisplayName = INVTEXT("Synthetic tracks");
	Asset->Route = Route;
	return Asset;
}

/** Straight track that begins where the turnout ends. */
inline FName AddTrackAt(URailwayTrackGeometryDefinition& Asset, const FRailwayPortState& Port, double Length = 30)
{
	auto& Track = Asset.Tracks.AddDefaulted_GetRef();
	Track.DisplayName = INVTEXT("Synthetic track");
	auto& D = Track.Data;
	D.SegmentId = URailwayTrackGeometryDefinition::NewTrackId();
	D.GaugeMeters = Port.GaugeMeters;
	D.CantReferenceWidthMeters = Port.CantReferenceWidthMeters;
	D.CantPivot = Port.CantPivot;
	D.GaugeMeasurementDepthMeters = 0.014;
	D.StartPositionMeters = {Port.Leaving.Position.X, Port.Leaving.Position.Y};
	D.StartHeadingRadians = Port.Leaving.Heading;
	auto& E = D.HorizontalElements.AddDefaulted_GetRef();
	E.ElementId = FGuid::NewGuid();
	E.LengthMeters = Length;
	D.ProfilePoints = {{0, Port.Leaving.Elevation, 0}, {Length, Port.Leaving.Elevation + Length * Port.Leaving.Grade, 0}};
	D.CantPoints = {{0, Port.Leaving.Cant}, {Length, Port.Leaving.Cant}};
	return D.SegmentId;
}

inline void Connect(URailwayTrackGeometryDefinition& Asset, FName Turnout, FName Port, FName Track)
{
	auto& C = Asset.TurnoutConnections.AddDefaulted_GetRef();
	C.ConnectionId = FGuid::NewGuid();
	C.A = {Turnout, Port};
	C.Track = Track;
	C.End = ERailwayTrackEnd::Start;
}

/** A turnout with a track at each port. */
inline FName AddConnectedTurnout(FAutomationTestBase& Test, URailwayTrackGeometryDefinition& Asset, const URailwayTurnoutDefinition& Definition, ERailwayTurnoutHand Hand, const FTurnoutPlace& Place)
{
	FRailwayFindings Findings;
	FRailwayStoredTurnout Turnout;
	const bool bMade = MakeStoredTurnout(Definition, Hand, Place, Turnout, Findings);
	for (const auto& F : Findings.Items)
		if (F.Kind <= ERailwayCheckKind::Unsupported) Test.AddError(F.Message.ToString());
	if (!Test.TestTrue(TEXT("Turnout is made"), bMade)) return NAME_None;
	Turnout.DisplayName = INVTEXT("Synthetic turnout");
	Asset.Turnouts.Add(Turnout);
	for (const FName Port : {RailwayTurnoutNames::Toe, RailwayTurnoutNames::Through, RailwayTurnoutNames::Diverging})
		Connect(Asset, Turnout.TurnoutId, Port, AddTrackAt(Asset, PortStates(Turnout, Port)[0]));
	return Turnout.TurnoutId;
}

inline bool Rejects(const URailwayDefinition& Asset, const TCHAR* Part)
{
	TArray<FText> Errors;
	return !Asset.Validate(Errors) && Errors.ContainsByPredicate([Part](const FText& E) { return E.ToString().Contains(Part); });
}

/** Folder that is mounted for the duration of a test. */
struct FFiles
{
	FAutomationTestBase& Test;
	FString Folder, Mount;
	TArray<TStrongObjectPtr<UPackage>> Loaded;

	explicit FFiles(FAutomationTestBase& InTest) : Test(InTest)
	{
		const FString Id = FGuid::NewGuid().ToString();
		Folder = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("RailwayTurnoutFiles") / Id) + TEXT("/");
		Mount = TEXT("/RailwayTurnoutFiles_") + Id + TEXT("/");
		FPackageName::RegisterMountPoint(Mount, Folder);
	}
	~FFiles()
	{
		for (const auto& Package : Loaded) ResetLoaders(Package.Get());
		FPackageName::UnRegisterMountPoint(Mount, Folder);
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
	}
	FString File(const TCHAR* Name) const { return Folder / Name + TEXT(".uasset"); }
	/** The only asset of a file. */
	template<class T>
	T* Load(const TCHAR* Name)
	{
		UPackage* Package = LoadPackage(nullptr, *(Mount + Name), LOAD_None);
		if (!Test.TestNotNull(FString(Name) + TEXT(" loads"), Package)) return nullptr;
		Loaded.Emplace(Package);
		T* Asset = nullptr;
		ForEachObjectWithPackage(Package, [&](UObject* Object) { Asset = Cast<T>(Object); return !Asset; }, EGetObjectsFlags::None);
		Test.TestNotNull(FString(Name) + TEXT(" has the asset"), Asset);
		return Asset;
	}
	template<class T>
	T* LoadCopy(const FString& Source, const TCHAR* Name)
	{
		return Test.TestTrue(TEXT("Copy the file (Git LFS content must be present)"), IFileManager::Get().Copy(*File(Name), *Source) == COPY_OK) ? Load<T>(Name) : nullptr;
	}
	/** Under another name, so that loading makes a new object. */
	bool Save(UObject* Asset, const TCHAR* Name)
	{
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		return Test.TestTrue(TEXT("Save"), UPackage::SavePackage(Asset->GetPackage(), nullptr, *File(Name), Args));
	}
};

inline FRailwayStoredTurnout Make(FAutomationTestBase& Test, const URailwayTurnoutDefinition& D, ERailwayTurnoutHand Hand, const FTurnoutPlace& Place)
{
	FRailwayStoredTurnout T;
	FRailwayFindings F;
	Test.TestTrue(TEXT("Make a turnout"), MakeStoredTurnout(D, Hand, Place, T, F));
	for (const auto& I : F.Items) Test.AddInfo(I.Message.ToString());
	return T;
}
}
#endif
