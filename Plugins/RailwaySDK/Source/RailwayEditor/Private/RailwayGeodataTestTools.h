#pragma once

// Synthetic geodata for the tests of the import and of the terrain generation.
#if WITH_DEV_AUTOMATION_TESTS
#include "RailwayWizardTestTools.h"
#include "GeoDataRoots.h"
#include "GeoDataSettings.h"
#include "RailwayGeodataSession.h"
#include "SRailwayGeodataPanel.h"

namespace RailwayGeodataTest
{
using namespace RailwayWizardTest;

/** Uncompressed float32 GeoTIFF, pixel is area, NoData -9999. X0/Y0 is the lower left corner. */
inline bool WriteTiff(const FString& Path, double X0, double Y0, int32 W, int32 H, double Step, uint16 Epsg, bool bVertical, TFunctionRef<float(double, double)> Height)
{
	TArray<uint8> Out;
	const auto Put = [&Out](auto Value) { Out.Append(reinterpret_cast<const uint8*>(&Value), sizeof Value); };
	Out.Append({'I', 'I', 42, 0});
	Put(uint32(0));
	for (int32 J = 0; J < H; ++J)
		for (int32 I = 0; I < W; ++I) Put(Height(X0 + (I + .5) * Step, Y0 + (H - J - .5) * Step));
	const uint32 Scale = Out.Num();
	Put(Step); Put(Step); Put(0.);
	const uint32 Tie = Out.Num();
	Put(0.); Put(0.); Put(0.); Put(X0); Put(Y0 + H * Step); Put(0.);
	const uint32 KeysAt = Out.Num();
	TArray<uint16> Keys = {1, 1, 0, uint16(2 + (Epsg != 0) + bVertical), 1024, 0, 1, 1, 1025, 0, 1, 1};
	if (Epsg) Keys.Append({3072, 0, 1, Epsg});
	if (bVertical) Keys.Append({4096, 0, 1, 7837});
	for (const uint16 Key : Keys) Put(Key);
	const uint32 NoData = Out.Num();
	Out.Append({'-', '9', '9', '9', '9', 0});
	const uint32 Directory = Out.Num();
	FMemory::Memcpy(Out.GetData() + 4, &Directory, 4);
	const auto Tag = [&Put](uint16 Id, uint16 Type, uint32 Count, uint32 Value) { Put(Id); Put(Type); Put(Count); Put(Value); };
	Put(uint16(14));
	Tag(256, 4, 1, W); Tag(257, 4, 1, H); Tag(258, 3, 1, 32); Tag(259, 3, 1, 1); Tag(262, 3, 1, 1); Tag(273, 4, 1, 8); Tag(277, 3, 1, 1);
	Tag(278, 4, 1, H); Tag(279, 4, 1, uint32(W) * H * 4); Tag(339, 3, 1, 3); Tag(33550, 12, 3, Scale); Tag(33922, 12, 6, Tie); Tag(34735, 3, Keys.Num(), KeysAt); Tag(42113, 2, 6, NoData);
	Put(uint32(0));
	return FFileHelper::SaveArrayToFile(Out, *Path);
}

inline float Plane(double E, double N) { return float(250 + .01 * (E - 648000)); }

inline FString Kml(const TArray<TPair<FString, TArray<FVector2D>>>& Lines)
{
	FString Text = TEXT("<?xml version=\"1.0\" encoding=\"UTF-8\"?><kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document>");
	for (const auto& Line : Lines)
	{
		Text += FString::Printf(TEXT("<Placemark id=\"%s\"><name>%s</name><LineString><coordinates>"), *Line.Key, *Line.Key);
		for (const auto& P : Line.Value) Text += FString::Printf(TEXT("%.9f,%.9f "), P.X, P.Y);
		Text += TEXT("</coordinates></LineString></Placemark>");
	}
	return Text + TEXT("</Document></kml>");
}

/** West to east through the origin of Gernrode(). */
inline const TArray<FVector2D> Course = {{11.145, 51.730031}, {11.154, 51.730031}};

/** Length on the GRS 80 parallel; independent of the code under test. */
inline double CourseLength()
{
	const double Lat = FMath::DegreesToRadians(51.730031), S = FMath::Sin(Lat);
	return 6378137. / FMath::Sqrt(1 - .00669438002290 * S * S) * FMath::Cos(Lat) * FMath::DegreesToRadians(.009);
}
/** A place in EPSG:25832, by the series for the transverse Mercator projection (Snyder 1987, 8-9 and 8-10). */
inline FVector2D Utm(double LatDegrees, double LonDegrees)
{
	const double A = 6378137., E2 = .00669438002290, Ep = E2 / (1 - E2), Lat = FMath::DegreesToRadians(LatDegrees), S = FMath::Sin(Lat), C = FMath::Cos(Lat);
	const double N = A / FMath::Sqrt(1 - E2 * S * S), T = FMath::Square(S / C), K = Ep * C * C, L = C * FMath::DegreesToRadians(LonDegrees - 9);
	const double M = A * ((1 - E2 / 4 - 3 * E2 * E2 / 64 - 5 * E2 * E2 * E2 / 256) * Lat - (3 * E2 / 8 + 3 * E2 * E2 / 32 + 45 * E2 * E2 * E2 / 1024) * FMath::Sin(2 * Lat)
		+ (15 * E2 * E2 / 256 + 45 * E2 * E2 * E2 / 1024) * FMath::Sin(4 * Lat) - 35 * E2 * E2 * E2 / 3072 * FMath::Sin(6 * Lat));
	const double L2 = L * L;
	return {500000 + .9996 * N * (L + (1 - T + K) * L * L2 / 6 + (5 - 18 * T + T * T + 72 * K - 58 * Ep) * L * L2 * L2 / 120),
		.9996 * (M + N * S / C * (L2 / 2 + (5 - T + 9 * K + 4 * K * K) * L2 * L2 / 24 + (61 - 58 * T + T * T + 600 * K - 330 * Ep) * L2 * L2 * L2 / 720))};
}
/** The origin of Gernrode(). */
inline FVector2D OriginUtm() { return Utm(51.730031, 11.149353); }

struct FData
{
	FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RailwayEditor/GeodataTest") / FGuid::NewGuid().ToString());
	FRailwayGeodataInputs Inputs;
	TSharedRef<FRailwayGeodataSession> Session = MakeShared<FRailwayGeodataSession>(Inputs);
	FText Error;

	FData()
	{
		IFileManager::Get().MakeDirectory(*(Folder / TEXT("heights")), true);
		Text(TEXT("line.kml"), Kml({{TEXT("course"), Course}}));
	}
	~FData() { IFileManager::Get().DeleteDirectory(*Folder, false, true); }
	void Text(const FString& Name, const FString& Content) const { FFileHelper::SaveStringToFile(Content, *(Folder / Name), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); }
	/** 5 m grid around the origin; the distances are to its edges in metres. */
	bool Heights(const FString& Name, double West, double South, double East, double North, bool bVertical = true, uint16 Epsg = 25832, TFunctionRef<float(double, double)> Height = Plane) const
	{
		const FVector2D O = OriginUtm();
		return WriteTiff(Folder / Name, O.X - West, O.Y - South, FMath::RoundToInt32((West + East) / 5), FMath::RoundToInt32((South + North) / 5), 5, Epsg, bVertical, Height);
	}
	static void Fill(FRailwayGeodataInputs& Q)
	{
		for (auto* P : {&Q.ReferenceProvenance, &Q.ElevationProvenance})
		{
			P->Provider = TEXT("RailwaySDK test");
			P->ProductName = TEXT("Synthetic data");
			P->LicenseId = TEXT("Own work");
			P->Attribution = TEXT("Synthetic");
			P->AcquisitionDate = TEXT("2026");
			P->DownloadDate = P->LicenseReviewDate = TEXT("2026-12-26");
			P->LicenseReviewedBy = TEXT("Test");
		}
		Q.ReferenceSettings.bAcceptWgs84Etrs89Approximation = true;
	}
	/** Everything chosen like a user would, without the dialogs. */
	static bool Choose(FRailwayGeodataSession& Session, const FString& Folder, FText& Error, double Width = 300)
	{
		if (!Session.ChooseReference(Folder / TEXT("line.kml"), Error, false) || !Session.AddElevationFolder(Folder / TEXT("heights"), Error, false)) return false;
		Fill(Session.Inputs);
		Session.Inputs.HalfWidthMeters = Width;
		return true;
	}
	static void Run(FRailwayGeodataSession& Session)
	{
		Session.CheckNow();
		while (Session.Check->Step()) {}
		if (Session.Inputs.FeatureIds.IsEmpty()) Session.Inputs.FeatureIds = Session.Check->FeatureIds();
	}
	bool Has(FName Code, ERailwayGeoDiagnosticSeverity Severity = ERailwayGeoDiagnosticSeverity::Error) const
	{
		return Session->Check->Problems().ContainsByPredicate([&](const auto& P) { return P.Code == Code && P.Severity == Severity && !P.What.IsEmpty(); });
	}
	const FRailwayGeodataFile* File(const FString& Name) const
	{
		return Session->Check->Files().FindByPredicate([&](const auto& F) { return FPaths::GetCleanFilename(F.Path) == Name; });
	}
	bool Is(const FString& Name, ERailwayGeoFileState State) const { const auto* F = File(Name); return F && F->State == State; }
};

inline FRailwayGeodataTarget Target() { auto Draft = Gernrode(); Draft.Geodata.HalfWidthMeters = 300; Draft.Geodata.Reference.DataRoot = TEXT("Any"); return RailwayWizard::GeodataTarget(Draft); }

inline URailwayTerrainCorridorAsset* ManifestOf(FName Route)
{
	const auto All = FRailwayGeodataImport::FindManifests(Route);
	return All.Num() == 1 ? All[0] : nullptr;
}

inline FString HashOf(const UObject& Asset) { return LexToString(FMD5Hash::HashFile(*RailwayWizard::PackageFile(Asset.GetPackage()->GetName(), false))); }

/** What Build 006.5 relies on. */
inline void CheckLinks(FAutomationTestBase& Test, const URailwayRouteDefinition& Route, double Width)
{
	const auto* Manifest = ManifestOf(Route.DefinitionId);
	const auto* Terrain = Route.Terrain.LoadSynchronous();
	if (!Test.TestTrue(TEXT("One manifest"), Manifest && Terrain)) return;
	const auto* Line = Manifest->Corridor.Reference.LoadSynchronous();
	Test.TestTrue(TEXT("The terrain definition names the line"), Line && Terrain->Corridor.CentrelineSource == Line->DefinitionId);
	Test.TestTrue(TEXT("Width"), Manifest->Corridor.HalfWidthMeters == Width && Terrain->Corridor.HalfWidthsMeters == TArray<double>{Width});
	Test.TestTrue(TEXT("No terrain is claimed"), Terrain->RuntimeData.IsNull() && Terrain->Sources.IsEmpty());
	Test.TestTrue(TEXT("Current"), FRailwayTerrainCorridorService::IsCurrent(*Manifest, *Route.Geo.LoadSynchronous()));
	Test.TestTrue(TEXT("Provenance is saved"), Line && Line->Provenance.Provider == TEXT("RailwaySDK test") && Manifest->SourceSets.Num() && Manifest->SourceSets[0].Provenance.LicenseId == TEXT("Own work"));
	for (const auto& File : Manifest->Files) Test.TestTrue(TEXT("Relative path: ") + File.Entry.RelativePath, FPaths::IsRelative(File.Entry.RelativePath) && !File.Entry.RelativePath.Contains(TEXT("..")));
	TArray<uint8> Bytes;
	FFileHelper::LoadFileToArray(Bytes, *RailwayWizard::PackageFile(Manifest->GetPackage()->GetName(), false));
	const FString Private = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const auto Narrow = StringCast<ANSICHAR>(*Private);
	const auto Contains = [&Bytes](const uint8* Needle, int32 Size) { for (int32 I = 0; I + Size <= Bytes.Num(); ++I) if (!FMemory::Memcmp(&Bytes[I], Needle, Size)) return true; return false; };
	Test.TestFalse(TEXT("No local path in the manifest"), Contains(reinterpret_cast<const uint8*>(Narrow.Get()), Narrow.Length()) || Contains(reinterpret_cast<const uint8*>(*Private), Private.Len() * sizeof(TCHAR)));
	FRailwayCorridorRequest Request;
	FText Why;
	Test.TestTrue(TEXT("Ready for the terrain generation: ") + Why.ToString(), FRailwayGeodataImport::MakeCorridorRequest(Route, GEditor->GetEditorWorldContext().World(), Request, Why) && Request.Anchor && Request.Manifest.Get() == Manifest);
}
}
#endif
