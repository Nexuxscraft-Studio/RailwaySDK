#include "GeoRasterWindow.h"
#include "GeoVectorImportService.h"
#include "GeoDataSettings.h"
#include "GeoTiffReader.h"
#include "CrsTransformer.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RasterManifest.h"
#include "ImportCore/TextGrid.h"
#include "IGeoAssetWriter.h"
#include "RailwayDefinitions.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopedSlowTask.h"
#include "HAL/FileManager.h"
#include "ScopedTransaction.h"
#include "IStructureDetailsView.h"
#include "PropertyEditorModule.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"

namespace RailwayRaster
{
using namespace Railway::Geo;
using FSource = URailwayGeoSourceDefinition;

static FString Digest(const FString& S)
{
    FTCHARToUTF8 Bytes(*S);
    return Sha256OfBytes({reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length()});
}

static bool Resample(FRailwayRasterRequest& R, const URailwayGeoDefinition& Geo, const FRasterMosaic& Mosaic,
                     FRasterGrid& Grid, FScopedSlowTask& Task, FString& Error)
{
    auto& S=R.Settings;
    FText Reason;
    auto Frame=URailwayGeoSubsystem::MakeGeoFrame(Geo,Reason);
    if (!Frame) { Error=Reason.ToString(); return false; }
    auto Registry=ICrsTransformer::Make();
    const auto Info=Registry->Describe(R.Horizontal);
    if (Info.Status!=EGeoImportStatus::Ok ||
        !((Info.Value.Descriptor.Kind=="Projected" && R.Horizontal.Kind==ERailwayCrsKind::Projected) ||
          (Info.Value.Descriptor.Kind=="Geographic2D" && R.Horizontal.Kind==ERailwayCrsKind::Geographic2D)))
    { Error=TEXT("Horizontal CRS kind does not match registry"); return false; }
    auto Ref=Geo.GeographicCrs;
    Ref.Kind=ERailwayCrsKind::Geographic2D;
    const bool Etrs=Ref.Code==TEXT("4258") || Ref.Code==TEXT("4937");
    Ref.Code=Etrs ? TEXT("4258") : TEXT("4326");
    FCrsOperationPolicy Policy;
    if (S.bAcceptWgs84Etrs89Approximation) Policy.AcceptedWgs84Etrs89AccuracyM=1.0;
    auto XY=Registry->Create(Ref,R.Horizontal,Policy);
    if (!XY.Value) { Error=TEXT("Horizontal transformation unavailable. ")+XY.Detail; return false; }
    TUniquePtr<ICoordinateOperation> Vertical;
    if (Geo.VerticalCrs.Code!=R.Vertical.Code || Geo.VerticalCrs.Authority!=R.Vertical.Authority ||
        Geo.VerticalCrs.HeightKind!=R.Vertical.HeightKind)
    {
        auto From=Ref, To=Ref;
        From.Kind=To.Kind=ERailwayCrsKind::None;
        if (R.Vertical.HeightKind==ERailwayHeightKind::Ellipsoidal)
        {
            From.Code=Etrs ? TEXT("4937") : TEXT("4979");
            if (R.Vertical.Code!=From.Code) { Error=TEXT("Ellipsoid datum mismatch"); return false; }
            From.Kind=ERailwayCrsKind::Geographic3D;
        }
        else From.Code+=TEXT("+")+R.Vertical.Code;
        To.Code+=TEXT("+")+Geo.VerticalCrs.Code;
        Policy.bRequireHeight=true;
        FRailwayVectorSettings Geoid;
        Geoid.GeoidGridDataRoot=S.GeoidGridDataRoot;
        Geoid.GeoidGridRelativePath=S.GeoidGridRelativePath;
        Policy.Gcg2016Path=FGeoVectorImportService::ResolveGeoidGrid(Geoid);
        Policy.Gcg2016Sha256=S.GeoidGridSha256;
        auto Op=Registry->Create(From,To,Policy);
        if (!Op.Value) { Error=TEXT("Vertical transformation unavailable. ")+Op.Detail; return false; }
        Vertical=MoveTemp(Op.Value);
    }
    TOptional<FVectorCorridorRegion> Corridor;
    const double Step=S.StepMeters;
    FVector2D Lo=S.MinRouteMeters, Hi=S.MaxRouteMeters;
    if (S.bClipGeographic && !(S.MinLonLat.X>=-180 && S.MaxLonLat.X<=180 && S.MinLonLat.Y>=-90 &&
        S.MaxLonLat.Y<=90 && S.MinLonLat.X<S.MaxLonLat.X && S.MinLonLat.Y<S.MaxLonLat.Y))
    { Error=TEXT("Invalid geographic bounds"); return false; }
    if (!S.Corridor.IsNull())
    {
        auto* Line=S.Corridor.LoadSynchronous();
        if (!Line || Line->VectorData.OriginGroupHash!=Geo.ComputeOriginGroupHash() ||
            !(S.HalfWidthMeters>0 && S.MarginMeters>=0))
        { Error=TEXT("Invalid corridor or stale route origin"); return false; }
        Corridor=BuildVectorCorridor(Line->VectorData,S.FeatureId,S.HalfWidthMeters+S.MarginMeters,Geo,Error);
        if (!Corridor) return false;
        Lo=Corridor->RouteBoundsMeters.Min;
        Hi=Corridor->RouteBoundsMeters.Max;
    }
    if (!(Step>0 && FMath::IsFinite(Step) && Hi.X>Lo.X && Hi.Y>Lo.Y))
    { Error=TEXT("Invalid route extent or resolution"); return false; }
    Grid.Origin={std::floor(Lo.X/Step)*Step,std::floor(Lo.Y/Step)*Step};
    Grid.Column={Step,0}; Grid.Row={0,Step};
    auto Samples=[Step](double Length){return 1+1020*std::ceil(Length/(1020*Step));};
    const double W=Samples(Hi.X-Grid.Origin.X), H=Samples(Hi.Y-Grid.Origin.Y);
    if (!(W>1 && H>1 && W*H<=16000000)) { Error=TEXT("Target exceeds 16M cells"); return false; }
    Grid.Width=int(W); Grid.Height=int(H);
    auto Geographic=[&](FGeoVec2 P){return Frame->Frame.ToGeographic({P.X,P.Y,0});};
    auto Project=[&](FGeoVec2 P)
    {
        using Result=TGeoResult<FGeoVec2>;
        auto G=Geographic(P);
        if (!G.IsOk()) return Result::Failure(G.Status());
        FGeoVec3 V{FMath::RadiansToDegrees(G.Value().LonRad),FMath::RadiansToDegrees(G.Value().LatRad),0};
        if (XY.Value->TransformInPlace({&V,1})!=EGeoImportStatus::Ok) return Result::Failure(EGeoStatus::OutOfDomain);
        return Result::Success({V.X,V.Y});
    };
    auto Height=[&](FGeoVec2 P,double Z)
    {
        using Result=TGeoResult<double>;
        auto G=Geographic(P);
        if (!G.IsOk()) return Result::Failure(G.Status());
        FGeoVec3 V{FMath::RadiansToDegrees(G.Value().LonRad),FMath::RadiansToDegrees(G.Value().LatRad),Z};
        if (Vertical && Vertical->TransformInPlace({&V,1})!=EGeoImportStatus::Ok)
            return Result::Failure(EGeoStatus::OutOfDomain);
        return Result::Success(V.Z-G.Value().HeightM);
    };
    auto Include=[&](FGeoVec2 P)
    {
        if (P.X<Lo.X || P.Y<Lo.Y || P.X>Hi.X || P.Y>Hi.Y || (Corridor && !Corridor->Contains({P.X,P.Y}))) return false;
        if (!S.bClipGeographic) return true;
        auto G=Geographic(P);
        return G.IsOk() && FBox2D(S.MinLonLat,S.MaxLonLat).IsInsideOrOn(
            {FMath::RadiansToDegrees(G.Value().LonRad),FMath::RadiansToDegrees(G.Value().LatRad)});
    };
    auto Cancel=[&](int Row)
    {
        if (Row%8) return false;
        Task.EnterProgressFrame(8.f/Grid.Height);
        return Task.ShouldCancel();
    };
    auto Status=ResampleRoute(Grid,Mosaic,Project,Height,Include,Cancel);
    if (Status!=EGeoStatus::Ok || !Grid.Range())
    {
        Error=Status==EGeoStatus::Cancelled ? TEXT("Cancelled") : Status==EGeoStatus::InvalidInput ?
            TEXT("Invalid mosaic geometry") : TEXT("No coverage or coordinate transformation failed");
        return false;
    }
    return true;
}

struct FRasterWindow
{
    FRailwayRasterRequest Request;
    TSharedPtr<FStructOnScope> Scope;
    TSharedPtr<IStructureDetailsView> Details;
    TSharedPtr<SMultiLineEditableTextBox> Output;
    TWeakPtr<SButton> ProbeButton;
    FRasterGrid Preview;
    FString LastMessage;
    FReply Show(const FString& Message)
    {
        LastMessage=Message;
        if (Output) Output->SetText(FText::FromString(Message));
        return FReply::Handled();
    }
    FReply Query()
    {
        auto P=Request.QueryMeters;
        auto V=Preview.Sample(P.X,P.Y);
        return Show(V.IsOk() ? FString::Printf(TEXT("Route Z %.6f m"),V.Value()) :
            V.Status()==EGeoStatus::NoData ? TEXT("NoData") : TEXT("Outside coverage or no preview"));
    }
    FReply Load()
    {
        auto* Asset=Request.TerrainOutput.LoadSynchronous();
        FString Error;
        if (Asset && !Request.Route.IsNull())
        {
            FRailwayVectorImportRequest Target;
            Target.Route=Request.Route;
            FText Reason;
            const auto* Geo=FGeoVectorImportService::ResolveGeo(Target,Reason);
            if (!Geo || Geo->ComputeOriginGroupHash()!=Asset->OriginGroupHash)
                return Show(TEXT("Manifest origin group does not match route"));
        }
        if (!Asset || !UnpackRaster(*Asset,Preview,Error)) return Show(TEXT("Cannot load manifest. ")+Error);
        return Query();
    }
    FReply Probe(){return Run(false,false);}
    FReply Import(){return Run(true,false);}
    FReply Reimport(){return Run(true,true);}
    FReply Run(bool Save,bool Update)
    {
        auto R=Request;
        auto* Old=Update ? R.Existing.LoadSynchronous() : nullptr;
        FString Report,Error;
        FText Reason;
        const URailwayGeoDefinition* Geo=nullptr;
        if (Update)
        {
            if (!Old || Old->Kind!=ERailwayGeoSourceKind::TerrainRaster || !Old->Settings.GetPtr<FRailwayRasterSettings>())
                return Show(TEXT("Select an existing terrain raster source"));
            R.Settings=Old->Settings.Get<FRailwayRasterSettings>();
            Geo=R.Settings.RouteGeo.LoadSynchronous();
            R.DataRoot=Old->DataRoot;
            R.Provenance=Old->Provenance;
            R.Horizontal=Old->HorizontalCrs;
            R.Vertical=Old->VerticalCrs;
            R.Files.Reset();
            FString Root=URailwayGeoDataSettings::ResolveDataRoot(R.DataRoot);
            if (Root.IsEmpty()) return Show(TEXT("Map the original DataRoot"));
            for (auto& Entry:Old->Files) R.Files.AddDefaulted_GetRef().FilePath=Root / Entry.RelativePath;
        }
        else
        {
            FRailwayVectorImportRequest Target;
            Target.Route=R.Route;
            Geo=FGeoVectorImportService::ResolveGeo(Target,Reason);
            R.Settings.RouteGeo=const_cast<URailwayGeoDefinition*>(Geo);
        }
        if (!Geo || R.Files.IsEmpty()) return Show(TEXT("Select route and source files. ")+Reason.ToString());
        FScopedSlowTask Task(float(R.Files.Num()+1),FText::FromString(TEXT("Importing terrain")));
        Task.MakeDialog(true);
        auto* Candidate=NewObject<FSource>(GetTransientPackage(),NAME_None,RF_Transient);
        Candidate->DefinitionId=Old ? Old->DefinitionId : R.DefinitionId;
        Candidate->DisplayName=Old ? Old->DisplayName : FText::FromName(R.DefinitionId);
        Candidate->DataRoot=R.DataRoot;
        Candidate->Provenance=R.Provenance;
        Candidate->Settings.InitializeAs<FRailwayRasterSettings>(R.Settings);
        Candidate->ImporterVersion=505;
        std::vector<FRasterGrid> Tiles;
        int64 Total=0;
        FString Canonical;
        FRailwayRasterSettings::StaticStruct()->ExportText(Canonical,&R.Settings,nullptr,nullptr,PPF_None,nullptr);
        Canonical+=Geo->ComputeOriginGroupHash();
        if (auto* Line=R.Settings.Corridor.LoadSynchronous())
        {
            Canonical+=Line->SettingsHash+Line->VectorData.OriginGroupHash;
            for (const auto& Entry:Line->Files) Canonical+=Entry.Sha256;
        }
        for (auto& File:R.Files)
        {
            Task.EnterProgressFrame();
            const auto& Path=File.FilePath;
            FString Relative;
            if (!FGeoVectorImportService::MakeRelative(R.DataRoot,Path,Relative,Reason)) return Show(Reason.ToString());
            int64 Size=IFileManager::Get().FileSize(*Path);
            if (Size<=0 || Size>268435456 || Task.ShouldCancel()) return Show(TEXT("Cancelled, missing file or >256 MiB"));
            TArray<uint8> Bytes;
            if (!FFileHelper::LoadFileToArray(Bytes,*Path) || Bytes.Num()!=Size) return Show(TEXT("Read error"));
            auto Hash=Sha256OfBytes(Bytes);
            Candidate->Files.Add({Relative,Hash,Size});
            Canonical+=Hash;
            auto& T=Tiles.emplace_back();
            auto Cancel=[&]{return Task.ShouldCancel();};
            if (Bytes.Num()>=4 && ((Bytes[0]=='I' && Bytes[1]=='I') || (Bytes[0]=='M' && Bytes[1]=='M')))
            {
                if (!ReadGeoTiffBytes(Bytes,T,Error,Cancel)) return Show(Error);
            }
            else
            {
                auto C=R.Settings.XYZColumns;
                FTextGridOptions O{C.X,C.Y,C.Z,16000000,Cancel};
                std::string Why;
                if (!ReadTextGrid({reinterpret_cast<const char*>(Bytes.GetData()),size_t(Size)},
                    FPaths::GetExtension(Path).Equals(TEXT("xyz"),ESearchCase::IgnoreCase),O,T,Why))
                    return Show(UTF8_TO_TCHAR(Why.c_str()));
            }
            Total+=int64(T.Values.size());
            if (Total>32000000) return Show(TEXT("Combined grid exceeds 32M samples"));
            auto Range=T.Range();
            if (!Range) return Show(TEXT("All samples missing"));
            Report+=FString::Printf(TEXT("%s %dx%d step %.9g x %.9g, Z %.4f..%.4f, embedded %s %s\n"),
                *Relative,T.Width,T.Height,T.Column.X,T.Row.Y,Range->first,Range->second,
                UTF8_TO_TCHAR(T.HorizontalCrs.c_str()),UTF8_TO_TCHAR(T.VerticalCrs.c_str()));
            auto Resolve=[](FRailwayCrsReference& Crs,const std::string& Embedded,bool IsHeight)
            {
                FString Id=UTF8_TO_TCHAR(Embedded.c_str());
                if (Crs.Code.IsEmpty() && Id.StartsWith(TEXT("EPSG:")))
                {
                    Crs.Authority=TEXT("EPSG"); Crs.Code=Id.Mid(5);
                    Crs.Resolution=ERailwayCrsResolution::Resolved;
                    if (IsHeight)
                    {
                        Crs.Kind=ERailwayCrsKind::Vertical;
                        if (Crs.Code==TEXT("7837")) Crs.HeightKind=ERailwayHeightKind::Normal;
                    }
                    else
                    {
                        auto Info=ICrsTransformer::Make()->Describe(Crs);
                        if (Info.Status!=EGeoImportStatus::Ok) return false;
                        Crs.Kind=Info.Value.Descriptor.Kind=="Projected" ? ERailwayCrsKind::Projected : ERailwayCrsKind::Geographic2D;
                    }
                }
                return Crs.Authority==TEXT("EPSG") && !Crs.Code.IsEmpty() &&
                    (Id.IsEmpty() || Id==TEXT("EPSG:")+Crs.Code) &&
                    (Crs.Resolution==ERailwayCrsResolution::Resolved || Crs.Resolution==ERailwayCrsResolution::AssignedByUser) &&
                    (!IsHeight || (Crs.Kind==ERailwayCrsKind::Vertical && Crs.HeightKind!=ERailwayHeightKind::None &&
                    (Crs.Code!=TEXT("7837") || Crs.HeightKind==ERailwayHeightKind::Normal)));
            };
            if (!Resolve(R.Horizontal,T.HorizontalCrs,false) || !Resolve(R.Vertical,T.VerticalCrs,true))
                return Show(Report+TEXT("Missing or conflicting CRS. Assign both axes and height datum explicitly."));
            T.HorizontalCrs=TCHAR_TO_UTF8(*(TEXT("EPSG:")+R.Horizontal.Code));
            T.VerticalCrs=TCHAR_TO_UTF8(*(TEXT("EPSG:")+R.Vertical.Code));
            T.HeightKind=static_cast<EHeightKind>(R.Vertical.HeightKind);
            T.Source=TCHAR_TO_UTF8(*Relative); T.Hash=TCHAR_TO_UTF8(*Hash);
            T.Licence=TCHAR_TO_UTF8(*R.Provenance.LicenseId); T.Provenance=TCHAR_TO_UTF8(*R.Provenance.Attribution);
            auto B=T.Bounds();
            Candidate->BoundsInSourceCrs+=FVector2D(B.Min.X,B.Min.Y);
            Candidate->BoundsInSourceCrs+=FVector2D(B.Max.X,B.Max.Y);
        }
        Candidate->HorizontalCrs=R.Horizontal;
        Candidate->VerticalCrs=R.Vertical;
        FRailwayCrsReference::StaticStruct()->ExportText(Canonical,&R.Horizontal,nullptr,nullptr,PPF_None,nullptr);
        FRailwayCrsReference::StaticStruct()->ExportText(Canonical,&R.Vertical,nullptr,nullptr,PPF_None,nullptr);
        Candidate->SettingsHash=Digest(Canonical);
        Report+=FString::Printf(TEXT("EPSG:%s / EPSG:%s, route step %.6g m\n"),*R.Horizontal.Code,*R.Vertical.Code,R.Settings.StepMeters);
        TArray<FText> Errors;
        if (Save && !Candidate->Validate(Errors)) return Show(Report+FText::Join(FText::FromString(TEXT(" ")),Errors).ToString());
        FRasterGrid Result;
        const FRasterMosaic Mosaic(Tiles);
        auto Warn=[&](const FRasterGrid& A,const FRasterGrid& B,double Delta)
        {
            Report+=FString::Printf(TEXT("Warning RAS-OVERLAP: %s before %s, max deviation %.9g m (> 0.01 m). First valid sample wins.\n"),
                UTF8_TO_TCHAR(A.Source.c_str()),UTF8_TO_TCHAR(B.Source.c_str()),Delta);
        };
        auto Checked=Mosaic.CheckOverlaps(Warn,[&]{return Task.ShouldCancel();});
        if (Checked!=EGeoStatus::Ok) return Show(Report+(Checked==EGeoStatus::Cancelled ? TEXT("Cancelled") : TEXT("Invalid mosaic")));
        if (!Resample(R,*Geo,Mosaic,Result,Task,Error)) return Show(Report+Error);
        Preview=std::move(Result);
        auto Range=Preview.Range();
        Report+=FString::Printf(TEXT("Route Z %.3f..%.3f m, %d of %d valid\n"),Range->first,Range->second,
            int(std::count(Preview.Valid.begin(),Preview.Valid.end(),1)),int(Preview.Valid.size()));
        for (int Y=15; Y>=0; --Y)
        {
            for (int X=0; X<48; ++X)
            {
                auto K=(Y*(Preview.Height-1)/15)*Preview.Width+X*(Preview.Width-1)/47;
                double V=(Preview.Values[K]-Range->first)/FMath::Max(1.e-10,Range->second-Range->first);
                Report.AppendChar(Preview.Valid[K] ? TEXT(".:-=+*#%@")[FMath::Clamp(int(V*8),0,8)] : TCHAR(' '));
            }
            Report+=TEXT("\n");
        }
        if (!Save) return Show(Report);
        auto* Manifest=R.TerrainOutput.LoadSynchronous();
        if (!Manifest && !R.TerrainOutput.IsNull()) return Show(TEXT("Cannot load selected terrain output"));
        auto* Packed=NewObject<URailwayTerrainDataAsset>();
        if (Manifest && !Manifest->Records.IsEmpty() && Manifest->OriginGroupHash!=Geo->ComputeOriginGroupHash())
            return Show(TEXT("Choose a blank terrain asset or one with the same route origin"));
        if (Manifest && !PackRaster(Preview,*Packed,Error)) return Show(Error);
        if (Task.ShouldCancel()) return Show(TEXT("Cancelled"));
        if (!Old)
        {
            auto* Created=IGeoAssetWriter::Get().CreateGeoSource(R.Folder,*Candidate,Reason);
            if (!Created) return Show(Reason.ToString());
            Request.Existing=Created;
        }
        FScopedTransaction Transaction(FText::FromString(TEXT("Update Railway terrain")));
        if (Old)
        {
            Old->SetFlags(RF_Transactional);
            Old->Modify();
            Old->Files=Candidate->Files;
            Old->BoundsInSourceCrs=Candidate->BoundsInSourceCrs;
            Old->SettingsHash=Candidate->SettingsHash;
            Old->ImporterVersion=Candidate->ImporterVersion;
            Old->MarkPackageDirty();
        }
        if (Manifest)
        {
            Manifest->SetFlags(RF_Transactional);
            Manifest->Modify();
            Manifest->GeneratorVersion=Packed->GeneratorVersion;
            Manifest->TileOriginRouteMeters=Packed->TileOriginRouteMeters;
            Manifest->Records=MoveTemp(Packed->Records);
            Manifest->Levels=MoveTemp(Packed->Levels);
            Manifest->TileData=MoveTemp(Packed->TileData);
            Manifest->VerticalCrs=Geo->VerticalCrs;
            Manifest->OriginGroupHash=Geo->ComputeOriginGroupHash();
            Manifest->SourceSettingsHashes={Candidate->SettingsHash};
            Manifest->MarkPackageDirty();
        }
        return Show(Report+TEXT("Source imported. Save modified packages with Save All."));
    }
};
}
static TSharedRef<SWindow> ShowRasterWindow(TSharedRef<RailwayRaster::FRasterWindow> State)
{
	State->Scope = MakeShared<FStructOnScope>(FRailwayRasterRequest::StaticStruct(), reinterpret_cast<uint8*>(&State->Request));
	FDetailsViewArgs Args;
	Args.bAllowSearch = true;
	Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	FStructureDetailsViewArgs StructArgs;
	FPropertyEditorModule& Editor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	State->Details = Editor.CreateStructureDetailView(Args, StructArgs, State->Scope);
	const TWeakPtr<RailwayRaster::FRasterWindow> Weak = State;
	auto Button = [Weak](const TCHAR* Label, FReply (RailwayRaster::FRasterWindow::*Action)())
	{
		auto Widget = SNew(SButton).Text(FText::FromString(Label)).OnClicked_Lambda([Weak, Action]
		{
			const TSharedPtr<RailwayRaster::FRasterWindow> Pinned = Weak.Pin();
			return Pinned ? ((*Pinned).*Action)() : FReply::Handled();
		});
		if (Action == &RailwayRaster::FRasterWindow::Probe) Weak.Pin()->ProbeButton = Widget;
		return Widget;
	};
	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(NSLOCTEXT("RailwayGeo", "RasterImportTitle", "Railway Geo Raster Import"))
		.ClientSize(FVector2D(760, 900))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.f)[State->Details->GetWidget().ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().Padding(4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Probe"), &RailwayRaster::FRasterWindow::Probe)]

				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Import"), &RailwayRaster::FRasterWindow::Import)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Reimport Existing"), &RailwayRaster::FRasterWindow::Reimport)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Query Z"), &RailwayRaster::FRasterWindow::Query)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Load terrain"), &RailwayRaster::FRasterWindow::Load)]
			]
			+ SVerticalBox::Slot().FillHeight(0.6f).Padding(4)
			[
				SAssignNew(State->Output, SMultiLineEditableTextBox).IsReadOnly(true).AutoWrapText(true)
			]
		];
	// Open windows keep their state alive; closing releases it (no widget/state cycle).
	static TArray<TSharedPtr<RailwayRaster::FRasterWindow>> OpenWindows;
	OpenWindows.Add(State);
	Window->SetOnWindowClosed(FOnWindowClosed::CreateLambda([Weak](const TSharedRef<SWindow>&)
	{
		OpenWindows.RemoveAll([&Weak](const TSharedPtr<RailwayRaster::FRasterWindow>& S) { return S == Weak.Pin(); });
	}));
	FSlateApplication::Get().AddWindow(Window);
	return Window;
}

void OpenRailwayRasterWindow()
{
	if (FSlateApplication::IsInitialized()) ShowRasterWindow(MakeShared<RailwayRaster::FRasterWindow>());
}


#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRasterRouteImportTest,"Railway.Geo.Raster.RouteImport",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRasterRouteImportTest::RunTest(const FString&)
{
    using namespace Railway::Geo;
    FString Path;
    if (!FParse::Value(FCommandLine::Get(),TEXT("GernrodeTest="),Path))
    {
        AddInfo(TEXT("Skipped external route fixture"));
        return true;
    }
    auto Epsg=[](const TCHAR* Code, ERailwayCrsKind Kind)
    {
        FRailwayCrsReference R;
        R.Authority=TEXT("EPSG"); R.Code=Code; R.Kind=Kind;
        R.Resolution=ERailwayCrsResolution::AssignedByUser;
        return R;
    };
    auto* Geo=NewObject<URailwayGeoDefinition>();
    Geo->DefinitionId=TEXT("RasterTest505");
    Geo->DisplayName=FText::FromName(Geo->DefinitionId);
    Geo->bHasGeographicReference=true;
    Geo->GeographicCrs=Epsg(TEXT("4258"),ERailwayCrsKind::Geographic2D);
    Geo->VerticalCrs=Epsg(TEXT("7837"),ERailwayCrsKind::Vertical);
    Geo->VerticalCrs.HeightKind=ERailwayHeightKind::Normal;
    Geo->OriginHeightSource=ERailwayOriginHeightSource::AssignedByUser;
    Geo->RouteProjectionScaleMode=ERailwayRouteProjectionScaleMode::Ellipsoid;
    Geo->RouteProjectionScaleFactor=1;
    auto Registry=ICrsTransformer::Make();
    auto Inverse=Registry->Create(Epsg(TEXT("25832"),ERailwayCrsKind::Projected),Geo->GeographicCrs);
    FGeoVec3 Centre{648432.5,5733197.5,0};
    if (!Inverse.Value || Inverse.Value->TransformInPlace({&Centre,1})!=EGeoImportStatus::Ok) return false;
    Geo->LongitudeDegrees=Centre.X;
    Geo->LatitudeDegrees=Centre.Y;
    Geo->ElevationMeters=200;
    Geo->HeadingRadians=.3;
    FRailwayRasterRequest R;
    R.Horizontal=Epsg(TEXT("25832"),ERailwayCrsKind::Projected);
    R.Vertical=Geo->VerticalCrs;
    R.Settings.MinRouteMeters={-12,-12};
    R.Settings.MaxRouteMeters={12,12};
    FRasterGrid Source,Target;
    FString Error;
    FScopedSlowTask Task(1);
    if (!ReadGeoTiff(Path,Source,Error,[]{return false;}) ||
        !RailwayRaster::Resample(R,*Geo,FRasterMosaic({&Source,1}),Target,Task,Error))
    { AddError(Error); return false; }
    auto* Manifest=NewObject<URailwayTerrainDataAsset>();
    FRasterGrid Reloaded;
    if (!PackRaster(Target,*Manifest,Error) || !UnpackRaster(*Manifest,Reloaded,Error))
    { AddError(Error); return false; }
    FRouteHeightField Field(std::move(Reloaded),1);
    auto V=Field.HeightAt(0,0);
    if (!TestTrue(TEXT("Gernrode centre covered"),V.IsOk())) return false;
    AddInfo(FString::Printf(TEXT("Gernrode route Z %.9f m, origin 200 m NHN"),V.Value().ZM));
    return TestTrue(TEXT("Gernrode centre route height"),FMath::Abs(V.Value().ZM-10.25)<1.e-6);
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"
#include "PackageTools.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRasterAssetRoundTrip,"Railway.Geo.Raster.Persistence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRasterAssetRoundTrip::RunTest(const FString&)
{
    auto& Files=IFileManager::Get();
    const FString Id=FGuid::NewGuid().ToString();
    const FString Dir=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("RasterTest")/Id);
    const FString Folder=TEXT("/Game/Raster505_")+Id;
    const FName Key=*(TEXT("RasterTest")+Id);
    if (!Files.MakeDirectory(*Dir,true)) return false;
    ON_SCOPE_EXIT
    {
        TArray<UPackage*> Loaded;
        ForEachObjectOfClass(UPackage::StaticClass(),[&](UObject* P)
        {
            if (P->GetName().StartsWith(Folder)) Loaded.Add(Cast<UPackage>(P));
        });
        for (auto* P:Loaded) P->SetDirtyFlag(false);
        UPackageTools::UnloadPackages(Loaded);
        Files.DeleteDirectory(*FPackageName::LongPackageNameToFilename(Folder),false,true);
        Files.DeleteDirectory(*Dir,false,true);
        GetMutableDefault<URailwayGeoDataSettings>()->DataRoots.Remove(Key);
    };
    if (!URailwayGeoDataSettings::SetDataRoot(Key,Dir,false)) return false;
    auto* Geo=NewObject<URailwayGeoDefinition>();
    Geo->DefinitionId=TEXT("Geo505");
    Geo->DisplayName=FText::FromName(Geo->DefinitionId);
    Geo->bHasGeographicReference=true;
    Geo->LatitudeDegrees=51.73; Geo->LongitudeDegrees=11.14; Geo->ElevationMeters=200;
    Geo->OriginHeightSource=ERailwayOriginHeightSource::AssignedByUser;
    Geo->GeographicCrs.Authority=TEXT("EPSG");
    Geo->GeographicCrs.Code=TEXT("4258");
    Geo->GeographicCrs.Kind=ERailwayCrsKind::Geographic2D;
    Geo->GeographicCrs.Resolution=ERailwayCrsResolution::AssignedByUser;
    Geo->VerticalCrs=Geo->GeographicCrs;
    Geo->VerticalCrs.Code=TEXT("7837");
    Geo->VerticalCrs.Kind=ERailwayCrsKind::Vertical;
    Geo->VerticalCrs.HeightKind=ERailwayHeightKind::Normal;
    Geo->RouteProjectionScaleMode=ERailwayRouteProjectionScaleMode::Ellipsoid;
    Geo->RouteProjectionScaleFactor=1;
    auto* Terrain=NewObject<URailwayTerrainDefinition>();
    auto* Route=NewObject<URailwayRouteDefinition>();
    Terrain->DefinitionId=TEXT("Terrain505");
    Route->DefinitionId=TEXT("Route505");
    Terrain->DisplayName=Route->DisplayName=Geo->DisplayName;
    FText Reason;
    if (!IGeoAssetWriter::Get().CreateRouteSet(Folder,*Geo,*Terrain,*Route,Reason))
    { AddError(Reason.ToString()); return false; }
    auto State=MakeShared<RailwayRaster::FRasterWindow>();
    auto& Window=State.Get();
    auto& R=Window.Request;
    R.Route=TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(Folder/TEXT("Route505.Route505")));
    R.Folder=Folder; R.DataRoot=Key; R.DefinitionId=TEXT("Source505");
    R.Horizontal=Geo->GeographicCrs; R.Vertical=Geo->VerticalCrs;
    R.Settings.MinRouteMeters={-4,-4}; R.Settings.MaxRouteMeters={4,4};
    auto& P=R.Provenance;
    P.Provider=P.ProductName=P.Attribution=P.LicenseReviewedBy=TEXT("Synthetic RailwaySDK fixture");
    P.LicenseReviewDate=P.AcquisitionDate=P.DownloadDate=TEXT("2026-01-01");
    const FString Path=Dir/TEXT("plane.asc");
    R.Files.AddDefaulted_GetRef().FilePath=Path;
    auto Write=[&](const FString& Body)
    {
        return FFileHelper::SaveStringToFile(TEXT("ncols 2\nnrows 2\nxllcenter 11.13\nyllcenter 51.72\ncellsize 0.02\n")+Body,
            *Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    };
    if (!Write(TEXT("212 212\n212 212"))) return false;
    FString Controls;
    if (FParse::Value(FCommandLine::Get(),TEXT("GeoGcgControls="),Controls))
    {
        const FName GridKey=*(TEXT("Grid")+Id);
        if (!URailwayGeoDataSettings::SetDataRoot(GridKey,Controls,false)) return false;
        ON_SCOPE_EXIT { GetMutableDefault<URailwayGeoDataSettings>()->DataRoots.Remove(GridKey); };
        R.Settings.GeoidGridDataRoot=GridKey;
        R.Settings.GeoidGridRelativePath=TEXT("grid.bin");
        R.Settings.GeoidGridSha256=TEXT("523f861e2d28aae7f4eed832f89e0340117c7bf0b865fc63a515fee560a794b9");
        R.Vertical.Code=TEXT("4937");
        R.Vertical.HeightKind=ERailwayHeightKind::Ellipsoidal;
        Window.Probe();
        auto H=Window.Preview.Sample(0,0);
        if (!H.IsOk()) { AddError(Window.LastMessage); return false; }
        // BKG gintbs control 4 at 51.73 N 11.14 E, same B3 comparison as CrsRegistry.
        AddInfo(FString::Printf(TEXT("GCG2016 raster route Z %.9f m"),H.Value()));
        TestTrue(TEXT("BKG raster comparison"),FMath::Abs(H.Value()-(212.-44.604-200.))<=0.02);
        R.Settings.GeoidGridSha256[0]='0';
        Window.Probe();
        TestTrue(TEXT("Bad grid hash blocked"),Window.LastMessage.Contains(TEXT("Vertical transformation unavailable")));
        R.Vertical=Geo->VerticalCrs;
        R.Settings.GeoidGridDataRoot=NAME_None;
        R.Settings.GeoidGridRelativePath.Reset();
        R.Settings.GeoidGridSha256.Reset();
    }
    const FString Other=Dir/TEXT("other.asc");
    if (Files.Copy(*Other,*Path)!=COPY_OK) return false;
    R.Files.AddDefaulted_GetRef().FilePath=Other;
    const FString OutputName=Folder/TEXT("Output505");
    auto* Package=CreatePackage(*OutputName);
    auto* Output=NewObject<URailwayTerrainDataAsset>(Package,TEXT("Output505"),RF_Public|RF_Standalone);
    R.TerrainOutput=Output;
    if (FParse::Param(FCommandLine::Get(),TEXT("RasterSlateTest")))
    {
        auto Panel=ShowRasterWindow(State);
        ON_SCOPE_EXIT { Panel->RequestDestroyWindow(); };
        auto Probe=Window.ProbeButton.Pin();
        if (!Probe) return false;
        Probe->SimulateClick();
        if (!TestTrue(TEXT("Slate probe produced preview"),Window.Output->GetText().ToString().Contains(TEXT("Route Z"))))
        { AddError(Window.LastMessage); return false; }
        AddInfo(TEXT("Slate raster window opened and Probe button populated the preview"));
    }
    Window.Import();
    TestTrue(TEXT("Missing licence refused"),R.Existing.IsNull());
    P.LicenseId=TEXT("CC0-1.0");
    Window.Import();
    auto* Source=R.Existing.LoadSynchronous();
    if (!Source) { AddError(Window.LastMessage); return false; }
    auto Hash=Source->SettingsHash;
    UPackageTools::UnloadPackages({Source->GetOutermost()});
    Source=R.Existing.LoadSynchronous();
    if (!Source || !TestEqual(TEXT("Reloaded settings"),Source->SettingsHash,Hash)) return false;
    if (!Write(TEXT("invalid"))) return false;
    Window.Reimport();
    TestEqual(TEXT("Rejected input preserves manifest"),Source->SettingsHash,Hash);
    if (!Write(TEXT("215 215\n215 215"))) return false;
    Window.Reimport();
    auto Z=Window.Preview.Sample(0,0);
    if (!Z.IsOk() || Source->SettingsHash==Hash) { AddError(Window.LastMessage); return false; }
    TestEqual(TEXT("Reimport updated route Z"),Z.Value(),15.);
    TestTrue(TEXT("Warning names competing files and maximum deviation"),
        Window.LastMessage.Contains(TEXT("RAS-OVERLAP: plane.asc before other.asc, max deviation 3 m")));
    if (!FGeoVectorImportService::SaveSource(*Source,Reason)) return false;
    FSavePackageArgs Args;
    Args.TopLevelFlags=RF_Public|RF_Standalone;
    const FString Filename=FPackageName::LongPackageNameToFilename(OutputName,FPackageName::GetAssetPackageExtension());
    if (!UPackage::SavePackage(Package,Output,*Filename,Args)) return false;
    if (Output->Records.IsEmpty()) return false;
    const auto TileHash=Output->Records[0].ContentHash;
    UPackageTools::UnloadPackages({Package});
    Window.Preview={};
    Window.Load();
    auto Saved=Window.Preview.Sample(0,0);
    if (!Saved.IsOk()) { AddError(Window.LastMessage); return false; }
    TestEqual(TEXT("Disk terrain Z"),Saved.Value(),15.);
    TestEqual(TEXT("Disk tile hash"),R.TerrainOutput.Get()->Records[0].ContentHash,TileHash);
    // Explicit opt-in for the disposable Shipping probe. Never replace an asset.
    if (FParse::Param(FCommandLine::Get(),TEXT("RasterCookFixture")))
    {
        const FString Name=TEXT("/Game/RasterCook505/Height505");
        if (FPackageName::DoesPackageExist(Name) || FindPackage(nullptr,*Name))
        { AddError(TEXT("Raster cook fixture already exists")); return false; }
        auto* Fixture=CreatePackage(*Name);
        auto* Copy=DuplicateObject<URailwayTerrainDataAsset>(R.TerrainOutput.Get(),Fixture,TEXT("Height505"));
        Copy->SetFlags(RF_Public|RF_Standalone);
        const FString File=FPackageName::LongPackageNameToFilename(Name,FPackageName::GetAssetPackageExtension());
        if (!UPackage::SavePackage(Fixture,Copy,*File,Args)) return false;
    }
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "GeoLandscapeGenerator.h"
#include "GeoLandscapeWriter.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "Landscape.h"
#include "Misc/App.h"
#include "LevelEditorSubsystem.h"
#include "Editor.h"

// Build 005.7 practical test with official DGM1 data (kept outside the repository).
// Opt-in: -GernrodeLandscape=<Gernrode.tif>. Writes four overlapping ASC tiles derived from
// the TIFF next to a disposable output folder, imports them through the 005.5 workflow
// (first valid file wins, RAS-OVERLAP above 1 cm), generates Landscape blocks in a new
// World Partition level /Game/Gernrode507 and keeps it for the GPU editor inspection.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGernrodeLandscapeTest,"Railway.Geo.Landscape.Gernrode",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGernrodeLandscapeTest::RunTest(const FString&)
{
    using namespace Railway::Geo;
    FString Tif;
    if (!FParse::Value(FCommandLine::Get(),TEXT("GernrodeLandscape="),Tif))
    {
        AddInfo(TEXT("Skipped. Pass -GernrodeLandscape=<DGM1 GeoTIFF> in a disposable project copy."));
        return true;
    }
    const FString Folder=TEXT("/Game/Gernrode507");
    if (FPackageName::DoesPackageExist(Folder/TEXT("GernrodeMap")))
    { AddError(TEXT("/Game/Gernrode507 already exists; use a fresh disposable copy")); return false; }
    FRasterGrid Source;
    FString Error;
    if (!ReadGeoTiff(Tif,Source,Error,[]{return false;})) { AddError(Error); return false; }
    const auto Range=Source.Range();
    AddInfo(FString::Printf(TEXT("DGM1 %dx%d, step %.3f m, %.2f..%.2f m NHN"),Source.Width,Source.Height,Source.Column.X,Range->first,Range->second));
    // Four 136 x 136 tiles with a 16-sample overlap; the last one is raised by 2 cm.
    const FString Dir=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Gernrode507Tiles"));
    IFileManager::Get().MakeDirectory(*Dir,true);
    TArray<FString> Tiles;
    for (int32 T=0; T<4; ++T)
    {
        const int32 I0=(T%2)*120, J0=(T/2)*120, N=136;
        const auto LowerLeft=Source.Position(I0,J0+N-1);
        FString Text=FString::Printf(TEXT("ncols %d\nnrows %d\nxllcenter %.17g\nyllcenter %.17g\ncellsize %.17g\nNODATA_value -9999\n"),
            N,N,LowerLeft.X,LowerLeft.Y,Source.Column.X);
        for (int32 J=J0; J<J0+N; ++J)
        {
            for (int32 I=I0; I<I0+N; ++I)
            {
                const size_t K=size_t(J)*Source.Width+I;
                Text+=FString::Printf(TEXT("%s%.17g"),I>I0?TEXT(" "):TEXT(""),Source.Valid[K] ? Source.Values[K]+(T==3 ? 0.02 : 0.) : -9999.);
            }
            Text+=TEXT("\n");
        }
        const FString Path=Dir/FString::Printf(TEXT("dgm1_part%d.asc"),T);
        if (!FFileHelper::SaveStringToFile(Text,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
        Tiles.Add(Path);
    }
    const FName Key=TEXT("Gernrode507");
    if (!URailwayGeoDataSettings::SetDataRoot(Key,Dir,false)) return false;
    auto Epsg=[](const TCHAR* Code, ERailwayCrsKind Kind)
    {
        FRailwayCrsReference R;
        R.Authority=TEXT("EPSG"); R.Code=Code; R.Kind=Kind;
        R.Resolution=ERailwayCrsResolution::AssignedByUser;
        return R;
    };
    auto* Geo=NewObject<URailwayGeoDefinition>();
    auto* Terrain=NewObject<URailwayTerrainDefinition>();
    auto* Route=NewObject<URailwayRouteDefinition>();
    Geo->DefinitionId=TEXT("GernrodeGeo507");
    Terrain->DefinitionId=TEXT("GernrodeTerrain507");
    Route->DefinitionId=TEXT("GernrodeRoute507");
    Geo->DisplayName=Terrain->DisplayName=Route->DisplayName=FText::FromString(TEXT("Gernrode DGM1 test area"));
    Geo->bHasGeographicReference=true;
    Geo->GeographicCrs=Epsg(TEXT("4258"),ERailwayCrsKind::Geographic2D);
    Geo->VerticalCrs=Epsg(TEXT("7837"),ERailwayCrsKind::Vertical);
    Geo->VerticalCrs.HeightKind=ERailwayHeightKind::Normal;
    Geo->OriginHeightSource=ERailwayOriginHeightSource::AssignedByUser;
    Geo->RouteProjectionScaleMode=ERailwayRouteProjectionScaleMode::Ellipsoid;
    Geo->RouteProjectionScaleFactor=1;
    auto Inverse=ICrsTransformer::Make()->Create(Epsg(TEXT("25832"),ERailwayCrsKind::Projected),Geo->GeographicCrs);
    FGeoVec3 Centre{648432.5,5733197.5,0};
    if (!Inverse.Value || Inverse.Value->TransformInPlace({&Centre,1})!=EGeoImportStatus::Ok) return false;
    Geo->LongitudeDegrees=Centre.X;
    Geo->LatitudeDegrees=Centre.Y;
    Geo->ElevationMeters=200;
    Geo->HeadingRadians=.3;
    FText Reason;
    if (!IGeoAssetWriter::Get().CreateRouteSet(Folder,*Geo,*Terrain,*Route,Reason)) { AddError(Reason.ToString()); return false; }
    auto State=MakeShared<RailwayRaster::FRasterWindow>();
    auto& R=State->Request;
    R.Route=TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(Folder/TEXT("GernrodeRoute507.GernrodeRoute507")));
    R.Folder=Folder; R.DataRoot=Key; R.DefinitionId=TEXT("GernrodeDGM1Source507");
    R.Horizontal=Epsg(TEXT("25832"),ERailwayCrsKind::Projected);
    R.Vertical=Epsg(TEXT("7837"),ERailwayCrsKind::Vertical);
    R.Vertical.HeightKind=ERailwayHeightKind::Normal;
    R.Settings.MinRouteMeters={-160,-160}; R.Settings.MaxRouteMeters={160,160};
    auto& P=R.Provenance;
    P.Provider=TEXT("LVermGeo Sachsen-Anhalt"); P.ProductName=TEXT("DGM1 (WCS subset, split into test tiles)");
    P.LicenseId=TEXT("dl-de/by-2-0"); P.Attribution=TEXT("(c) GeoBasis-DE / LVermGeo ST");
    P.LicenseReviewedBy=TEXT("RailwaySDK local test"); P.LicenseReviewDate=P.AcquisitionDate=P.DownloadDate=TEXT("2026-12-22");
    for (const auto& T:Tiles) R.Files.AddDefaulted_GetRef().FilePath=T;
    auto* Package=CreatePackage(*(Folder/TEXT("GernrodeHeight507")));
    auto* Output=NewObject<URailwayTerrainDataAsset>(Package,TEXT("GernrodeHeight507"),RF_Public|RF_Standalone);
    R.TerrainOutput=Output;
    State->Import();
    AddInfo(State->LastMessage);
    if (!TestFalse(TEXT("Import produced a manifest"),Output->Records.IsEmpty())) return false;
    TestTrue(TEXT("RAS-OVERLAP for the raised tile"),State->LastMessage.Contains(TEXT("RAS-OVERLAP"))
        && State->LastMessage.Contains(TEXT("dgm1_part3.asc")));
    FSavePackageArgs Args;
    Args.TopLevelFlags=RF_Public|RF_Standalone;
    if (!UPackage::SavePackage(Package,Output,*FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension()),Args)) return false;
    FRasterGrid Imported;
    if (!UnpackRaster(*Output,Imported,Error)) { AddError(Error); return false; }
    const auto Control=Imported.Sample(0,0);
    if (!TestTrue(TEXT("Control point covered"),Control.IsOk())) return false;
    AddInfo(FString::Printf(TEXT("Imported route Z at control point %.9f m (expected 10.25, first valid tile wins)"),Control.Value()));
    TestTrue(TEXT("Control point 210.25 m NHN -> 10.25 m"),FMath::Abs(Control.Value()-10.25)<1.e-6);

    auto* Levels=GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
    if (!Levels->NewLevel(Folder/TEXT("GernrodeMap"),true)) return false;
    UWorld* World=GEditor->GetEditorWorldContext().World();
    auto* Anchor=World->SpawnActor<ARailwayRouteAnchor>(FVector::ZeroVector,FRotator::ZeroRotator);
    Anchor->Route=R.Route;
    Anchor->SetActorLabel(TEXT("GernrodeRouteAnchor"));
    if (!Anchor->RegisterRoute(Reason)) { AddError(Reason.ToString()); return false; }
    FRailwayLandscapeRequest Q;
    Q.Anchor=Anchor;
    Q.TerrainData=Output;
    Q.Region=ERailwayLandscapeRegion::RouteBounds;
    Q.MinRouteMeters={-150,-150}; Q.MaxRouteMeters={150,150};
    Q.QuadsPerSection=31; Q.ComponentsPerBlock=2; Q.WorldPartitionGridSize=1;
    Q.VerticalHeadroomMeters=50;
    FRailwayLandscapeContext Context;
    FString Report;
    // The rotated 256 m tile does not cover a 310 m route square (-155..155 m on the lattice): refused.
    TestFalse(TEXT("Real data NoData refused"),FRailwayLandscapeGenerator::Analyze(Q,World,Context,Report));
    AddInfo(TEXT("Expected refusal: ")+Report);
    // Owner decision 005.7: the same region can be clipped to complete components, with a warning.
    Q.NoData=ERailwayLandscapeNoData::ClipToValidData;
    if (TestTrue(TEXT("Clip to valid data on real tile"),FRailwayLandscapeGenerator::Analyze(Q,World,Context,Report)))
    {
        AddInfo(TEXT("Clip preview: ")+Report);
        TestTrue(TEXT("Clipped real-data plan has no missing height"),Context.Plan.Missing==0 && Context.Plan.Filled==0);
        TestTrue(TEXT("Clip warning shown"),Context.Plan.ClippedComponents>0 && Report.Contains(TEXT("Warning:")));
    }
    Q.NoData=ERailwayLandscapeNoData::Refuse;
    TestTrue(TEXT("No landscape after refusal"),FRailwayLandscapeGenerator::FindBlocks(World,FName(TEXT("GernrodeRoute507"))).IsEmpty());
    // Component lattice from the route origin (31 m components): -62..93 m, inside the rotated tile.
    Q.MinRouteMeters={-60,-60}; Q.MaxRouteMeters={80,80};
    if (!FRailwayLandscapeGenerator::Analyze(Q,World,Context,Report)) { AddError(Report); return false; }
    AddInfo(Report);
    FRailwayLandscapeResult Result;
    if (!FRailwayLandscapeGenerator::Generate(Q,World,Result,Report)) { AddError(Report); return false; }
    AddInfo(Report);
    // Control point is grid vertex (0,0); read the generated layer of the block containing it.
    double Best=TNumericLimits<double>::Max();
    for (ALandscape* L:FRailwayLandscapeGenerator::FindBlocks(World,Context.RouteId))
    {
        const auto* B=L->FindComponentByClass<URailwayGeoTerrainBlockComponent>();
        const FIntPoint Size=IRailwayLandscapeWriter::Get().Resolution(*L);
        const int32 I=FMath::RoundToInt32(-B->MinRouteMeters.X/B->CellSizeMeters), J=FMath::RoundToInt32(-B->MinRouteMeters.Y/B->CellSizeMeters);
        if (I<0 || J<0 || I>=Size.X || J>=Size.Y) continue;
        TArray<double> H;
        if (!IRailwayLandscapeWriter::Get().Read(*L,FRailwayLandscapeGenerator::GeneratedLayer,H,Error)) { AddError(Error); return false; }
        Best=(H[J*Size.X+I]-Anchor->GetActorLocation().Z)/100.;
        AddInfo(FString::Printf(TEXT("Landscape vertex at control point: route Z %.5f m = %.5f m NHN (Scale.Z %.6g, step %.4f cm) in %s"),
            Best,Best+200.,B->ScaleZ,B->ScaleZ/128,*L->GetActorNameOrLabel()));
        TestTrue(TEXT("Landscape control height within half a quantization step"),FMath::Abs(Best-10.25)<=B->ScaleZ/256/100+1.e-6);
        // Visible surface: the merged edit-layer result (GPU) and the collision surface at the control point.
        TArray<double> Merged;
        if (FApp::CanEverRender() && IRailwayLandscapeWriter::Get().Read(*L,NAME_None,Merged,Error))
        {
            const double Surface=(Merged[J*Size.X+I]-Anchor->GetActorLocation().Z)/100.;
            AddInfo(FString::Printf(TEXT("Merged landscape surface at control point: %.5f m NHN"),Surface+200.));
            TestTrue(TEXT("Merged surface at control point within half a quantization step"),FMath::Abs(Surface-10.25)<=B->ScaleZ/256/100+1.e-6);
        }
        else AddInfo(TEXT("Merged surface check NOT RUN (needs a rendering editor)"));
    }
    // Information only: collision updates asynchronously after the edit-layer merge, so an immediate
    // trace may still see an older surface. Collision accuracy is asserted with latent waits in
    // Railway.Geo.Landscape.Generate and was checked interactively with Query Z.
    {
        FHitResult Hit;
        const FVector Top=Anchor->GetActorLocation()+FVector(0,0,1.e5), Bottom=Anchor->GetActorLocation()-FVector(0,0,1.e5);
        if (World->LineTraceSingleByChannel(Hit,Top,Bottom,ECC_Visibility) && Hit.GetActor() && Hit.GetActor()->IsA<ALandscapeProxy>())
            AddInfo(FString::Printf(TEXT("Immediate collision trace at control point: %.5f m NHN (%s)"),
                (Hit.ImpactPoint.Z-Anchor->GetActorLocation().Z)/100.+200.,*Hit.GetActor()->GetActorNameOrLabel()));
        else AddInfo(TEXT("Immediate collision trace at control point found no landscape"));
    }
    TestTrue(TEXT("Control vertex found"),Best<1.e6);
    if (!Levels->SaveCurrentLevel()) { AddError(TEXT("Save failed")); return false; }
    AddInfo(TEXT("Saved /Game/Gernrode507/GernrodeMap for the GPU editor inspection"));
    return true;
}
#endif
