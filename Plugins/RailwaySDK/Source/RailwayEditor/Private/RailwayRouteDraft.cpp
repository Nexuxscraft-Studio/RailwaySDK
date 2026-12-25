#include "RailwayRouteDraft.h"
#include "HAL/FileManager.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

namespace
{
FString DraftFolderOverride;
}

FString RailwayDrafts::Folder() { return DraftFolderOverride.IsEmpty() ? FPaths::ProjectSavedDir() / TEXT("RailwayEditor/Drafts") : DraftFolderOverride; }
void RailwayDrafts::SetFolder(const FString& Folder) { DraftFolderOverride = Folder; }
FString RailwayDrafts::DraftFile(const FGuid& Id) { return Folder() / Id.ToString() + TEXT(".json"); }
FString RailwayDrafts::JournalFile(const FGuid& Id) { return Folder() / Id.ToString() + TEXT(".journal"); }

bool RailwayDrafts::WriteText(const FString& File, const FString& Text)
{
	const FString Temp = File + TEXT(".tmp");
	return FFileHelper::SaveStringToFile(Text, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
		&& IFileManager::Get().Move(*File, *Temp, true, true);
}

void RailwayDrafts::Recover()
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder() / TEXT("*.tmp")), true, false);
	for (const FString& Name : Files)
	{
		const FString Temp = Folder() / Name, File = Temp.LeftChop(4);
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (!IFileManager::Get().FileExists(*File) && FFileHelper::LoadFileToString(Text, *Temp) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json)
			IFileManager::Get().Move(*File, *Temp, false);
	}
}

void RailwayDrafts::DeleteFile(const FString& File)
{
	IFileManager::Get().Delete(*(File + TEXT(".tmp")), false, false, true); // first, or Recover would bring it back
	IFileManager::Get().Delete(*File, false, false, true);
}

bool RailwayDrafts::Save(FRailwayRouteDraft& Draft, FText& Error)
{
	if (!Draft.Id.IsValid()) Draft.Id = FGuid::NewGuid();
	Draft.Saved = int64((FDateTime::UtcNow() - FDateTime(1970, 1, 1)).GetTotalMilliseconds());
	FString Text;
	if (FJsonObjectConverter::UStructToJsonObjectString(Draft, Text) && WriteText(DraftFile(Draft.Id), Text)) return true;
	Error = LOCTEXT("DraftNotSaved", "The draft could not be saved. Check free space and write access of the project's Saved folder.");
	return false;
}

bool RailwayDrafts::Load(const FString& File, FRailwayRouteDraft& Out, FText& Error)
{
	FString Text;
	FRailwayRouteDraft Draft;
	Draft.Format = 0;
	if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonObjectConverter::JsonObjectStringToUStruct(Text, &Draft) || !Draft.Id.IsValid())
	{
		Error = LOCTEXT("DraftUnreadable", "The draft is damaged and cannot be opened.");
		return false;
	}
	if (Draft.Format != FRailwayRouteDraft::CurrentFormat)
	{
		Error = LOCTEXT("DraftVersion", "The draft was saved by another version of the RailwaySDK and cannot be opened.");
		return false;
	}
	Out = MoveTemp(Draft);
	return true;
}

TArray<FRailwayRouteDraft> RailwayDrafts::List(int32* Unreadable)
{
	Recover();
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder() / TEXT("*.json")), true, false);
	TArray<FRailwayRouteDraft> Drafts;
	int32 Damaged = 0;
	for (const FString& File : Files)
	{
		FRailwayRouteDraft Draft;
		FText Ignored;
		if (Load(Folder() / File, Draft, Ignored)) Drafts.Add(MoveTemp(Draft));
		else ++Damaged;
	}
	Drafts.Sort([](const auto& A, const auto& B) { return A.Saved > B.Saved; });
	if (Unreadable) *Unreadable = Damaged;
	return Drafts;
}

void RailwayDrafts::Delete(const FGuid& Id) { DeleteFile(DraftFile(Id)); }

#undef LOCTEXT_NAMESPACE
