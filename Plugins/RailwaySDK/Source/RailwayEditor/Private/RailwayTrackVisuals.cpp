#include "RailwayTrackVisuals.h"
#include "RailwayTrackText.h"
#include "RailwayVisualDefinitions.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Edit;
static_assert(K_LookGap == FRailwayStoredTrack::MinVisualDistance);

std::vector<FLook> FRailwayLookTable::Read(const FRailwayStoredTrack& Track)
{
	std::vector<FLook> Looks{{0, Add(Track.Visual), 0}};
	for (const auto& Change : Track.VisualChanges) Looks.push_back({Change.StationMeters, Add(Change.Visual), Change.BlendMeters});
	return Looks;
}

void FRailwayLookTable::Write(const std::vector<FLook>& Looks, FRailwayStoredTrack& Track) const
{
	Track.Visual = Visuals[Looks[0].Look];
	Track.VisualChanges.Reset();
	for (size_t I = 1; I < Looks.size(); ++I) Track.VisualChanges.Add({Looks[I].From, Visuals[Looks[I].Look], Looks[I].Blend});
}

void RailwayTrackVisuals::Carry(std::initializer_list<FRailwayLookSource> Sources, FRailwayStoredTrack& New, double NewLength, TArray<FText>& Notes)
{
	FRailwayLookTable Table;
	std::vector<std::vector<FLook>> Looks;
	std::vector<FLookSource> Given;
	for (const auto& Source : Sources) Looks.push_back(Table.Read(Source.Track));
	for (const auto& Source : Sources) Given.push_back({Looks[Given.size()], Source.Length, Source.Map});
	const auto Result = CarryLooks(Given, NewLength);
	for (const auto& Lost : Result.Lost)
	{
		const FText Text = LostBlend((Sources.begin() + Lost.Source)->Track, Lost.Station);
		// Both parts of a split track name the transition that was cut.
		if (!Notes.ContainsByPredicate([&Text](const FText& Note) { return Note.EqualTo(Text); })) Notes.Add(Text);
	}
	Table.Write(Result.Looks, New);
}

FText RailwayTrackVisuals::LostBlend(const FRailwayStoredTrack& Track, double Station)
{
	return FText::Format(LOCTEXT("BlendLost", "The ballast transition at {0} m of '{1}' was cut or has no room any more. It was removed, and the construction changes in one place."), RailwayTrackText::Number(Station, 2), Track.DisplayName);
}

FText RailwayTrackVisuals::NameOf(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual)
{
	return Visual.IsNull() ? LOCTEXT("SimpleRails", "simple rails") : FText::FromString(Visual.GetAssetName());
}

FText RailwayTrackVisuals::WhyNoBlend(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Before, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Behind)
{
	for (const auto& Visual : {Before, Behind})
	{
		const auto* Definition = Visual.LoadSynchronous();
		const auto* Bed = Definition ? Definition->Trackbed.LoadSynchronous() : nullptr;
		if (!Bed) return FText::Format(LOCTEXT("BlendNoBed", "A ballast transition needs ballast on both sides, but {0} has no trackbed. Use a change in one place."), NameOf(Visual));
		if (Bed->Form != ERailwayTrackbedForm::Ballast)
			return FText::Format(LOCTEXT("BlendForm", "A ballast transition needs a trackbed with the form Ballast on both sides, but the one of {0} has another form. Use a change in one place."), NameOf(Visual));
	}
	return {};
}

#undef LOCTEXT_NAMESPACE
