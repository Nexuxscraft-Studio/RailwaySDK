#pragma once

#include "Containers/Ticker.h"
#include "GeodataImport.h"

/** Route that the geodata belong to. Geo is null while the origin is not complete. */
struct FRailwayGeodataTarget
{
	TStrongObjectPtr<const URailwayGeoDefinition> Geo;
	FName RouteId;
	TStrongObjectPtr<const URailwayTerrainCorridorAsset> Existing;
};

/**
 * Chosen geodata and their check for one window. Runs the check in small steps between the frames of the editor and starts it again
 * after a change. The route wizard and the later import use the same class; there is no other way to choose geodata.
 */
class FRailwayGeodataSession final : public TSharedFromThis<FRailwayGeodataSession>
{
public:
	/** The inputs must live longer than the session. */
	explicit FRailwayGeodataSession(FRailwayGeodataInputs& InInputs);
	~FRailwayGeodataSession();

	FRailwayGeodataInputs& Inputs;
	FRailwayGeodataTarget Target;
	const TSharedRef<FRailwayGeodataCheck> Check;
	/** Fields the user has touched; missing values of other fields are not shown as mistakes yet. */
	TSet<FName> Edited;
	bool bShowAll = false;

	void SetTarget(FRailwayGeodataTarget NewTarget);
	/** Call after every change of the inputs. The check starts after a short pause if it is needed. */
	void Changed(FName Field = NAME_None);
	void CheckNow();
	void Cancel();
	bool IsBusy() const { return Check->IsRunning() || Due > 0; }
	/** Something is chosen, or the route has geodata whose width and lines can change. */
	bool HasWork() const { return !Inputs.IsEmpty() || Target.Existing.IsValid(); }
	/** The result of the check belongs to the inputs. True without geodata. */
	bool IsCurrent() const;
	/** Everything that is wrong or worth knowing now. */
	TArray<FRailwayGeodataProblem> Problems() const;

	/** Takes over files by their paths. A folder that is not known yet becomes a data root of this user; bSave = false only for this session. */
	bool ChooseReference(const FString& File, FText& Error, bool bSave = true);
	bool AddElevationFiles(const TArray<FString>& Files, FText& Error, bool bSave = true);
	bool AddElevationFolder(const FString& Folder, FText& Error, bool bSave = true);
	void RemoveReference();
	void RemoveElevation(int32 Index);
	/** Takes the statements of the text file beside the data into the inputs. Only after the user asked for it. */
	void UseHint();
	/** EPSG code for the names in such text files, or empty. */
	static FString CodeOf(const FString& Name);
	void UsePreset(bool bReference, int32 Index);
	/** The kind of a typed licence name: known presets and prefixes, otherwise a licence text of the provider. */
	static ERailwayLicenseIdScheme SchemeOf(const FString& LicenseId);

	FSimpleMulticastDelegate OnField; // the user changed a value
	FSimpleMulticastDelegate OnInputs; // the list of files changed
	FSimpleMulticastDelegate OnStep;
	FSimpleMulticastDelegate OnDone; // finished or cancelled

private:
	bool Tick(float);
	bool AddElevation(FRailwayGeodataEntry Entry, FText& Error);
	double Due = 0;
	FTSTicker::FDelegateHandle Ticker;
};
