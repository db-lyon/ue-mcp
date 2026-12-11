// editor(dump_sequence_keys) (#1867): every key of every channel on every
// binding of many Level Sequences, written to one JSON file in one call, for
// offline analysis. get_sequence_info answers one sequence inline and gives key
// times but not values; a few hundred sequences that way is a few hundred round
// trips of half a megabyte each. Registration lives in SequencerHandlers.cpp.

#include "SequencerHandlers.h"
#include "HandlerSequencerTracks.h"
#include "HandlerUtils.h"

#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneTrack.h"
#include "MovieSceneSection.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UEMCP::SequencerDump
{
	using namespace UEMCP::SequencerTracks;

	/** One track's sections and their keyed channels. Counts keys into OutKeys. */
	TSharedPtr<FJsonObject> MCPDumpSeqTrack(UMovieSceneTrack* Track, int64& OutKeys, int32& OutChannels)
	{
		TSharedPtr<FJsonObject> T = MakeShared<FJsonObject>();
		T->SetStringField(TEXT("type"), Track->GetClass()->GetName());
		T->SetStringField(TEXT("name"), TrackDisplayName(Track));
		TArray<TSharedPtr<FJsonValue>> Sections;
		const TArray<UMovieSceneSection*>& All = Track->GetAllSections();
		for (int32 s = 0; s < All.Num(); ++s)
		{
			UMovieSceneSection* Section = All[s];
			if (!Section) continue;
			TSharedPtr<FJsonObject> S = MakeShared<FJsonObject>();
			S->SetNumberField(TEXT("index"), s);
			S->SetStringField(TEXT("class"), Section->GetClass()->GetName());
			S->SetBoolField(TEXT("active"), Section->IsActive());
			TArray<FChannelRef> Channels;
			GatherChannels(Section, Channels);
			TArray<TSharedPtr<FJsonValue>> ChannelRows;
			for (const FChannelRef& Ref : Channels)
			{
				if (Ref.Kind == EChannelKind::Unsupported) continue;
				TArray<FKeyRead> Keys;
				ReadKeys(Ref, Keys);
				TSharedPtr<FJsonObject> C = MakeShared<FJsonObject>();
				C->SetStringField(TEXT("name"), Ref.Name);
				C->SetStringField(TEXT("type"), KindName(Ref.Kind));
				double Default = 0.0;
				if (ReadDefault(Ref, Default)) C->SetNumberField(TEXT("default"), Default);
				// [tick, value] pairs: the compact form keeps a large dump readable by any JSON reader.
				TArray<TSharedPtr<FJsonValue>> Pairs;
				Pairs.Reserve(Keys.Num());
				for (const FKeyRead& Key : Keys)
				{
					Pairs.Add(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{
						MakeShared<FJsonValueNumber>(Key.Time.Value), MakeShared<FJsonValueNumber>(Key.Value) }));
				}
				C->SetArrayField(TEXT("keys"), Pairs);
				OutKeys += Keys.Num();
				++OutChannels;
				ChannelRows.Add(MakeShared<FJsonValueObject>(C));
			}
			S->SetArrayField(TEXT("channels"), ChannelRows);
			Sections.Add(MakeShared<FJsonValueObject>(S));
		}
		T->SetArrayField(TEXT("sections"), Sections);
		return T;
	}
}

TSharedPtr<FJsonValue> FSequencerHandlers::DumpSequenceKeys(const TSharedPtr<FJsonObject>& Params)
{
	using namespace UEMCP::SequencerDump;
	MCPReadParamsAhead(Params, { TEXT("paths"), TEXT("outputPath") });
	const TArray<TSharedPtr<FJsonValue>>* PathValues = nullptr;
	if (!TryGetArrayParam(Params, TEXT("paths"), PathValues) || !PathValues || PathValues->Num() == 0)
	{
		return MCPError(TEXT("paths lists the Level Sequences to dump (1 to 2000)"));
	}
	if (PathValues->Num() > 2000) return MCPError(TEXT("paths holds at most 2000 sequences per call"));
	FString OutputPath;
	if (auto Err = RequireString(Params, TEXT("outputPath"), OutputPath)) return Err;
	FString Absolute;
	if (auto Err = MCPRequireWritablePath(OutputPath, Absolute)) return Err;

	TArray<TSharedPtr<FJsonValue>> Sequences;
	TArray<TSharedPtr<FJsonValue>> Failed;
	int64 TotalKeys = 0;
	int32 TotalChannels = 0;
	for (const TSharedPtr<FJsonValue>& V : *PathValues)
	{
		const FString Path = V->AsString();
		TSharedPtr<FJsonValue> LoadErr;
		ULevelSequence* Sequence = LoadSequence(Path, true, LoadErr);
		UMovieScene* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!Scene)
		{
			TSharedPtr<FJsonObject> F = MakeShared<FJsonObject>();
			F->SetStringField(TEXT("path"), Path);
			F->SetStringField(TEXT("error"), TEXT("not a Level Sequence"));
			Failed.Add(MakeShared<FJsonValueObject>(F));
			continue;
		}
		TSharedPtr<FJsonObject> Seq = MakeShared<FJsonObject>();
		Seq->SetStringField(TEXT("path"), Sequence->GetPathName());
		Seq->SetNumberField(TEXT("tickResolution"), Scene->GetTickResolution().AsDecimal());
		Seq->SetNumberField(TEXT("displayRate"), Scene->GetDisplayRate().AsDecimal());
		const TRange<FFrameNumber> Range = Scene->GetPlaybackRange();
		if (Range.HasLowerBound()) Seq->SetNumberField(TEXT("playbackStartTick"), Range.GetLowerBoundValue().Value);
		if (Range.HasUpperBound()) Seq->SetNumberField(TEXT("playbackEndTick"), Range.GetUpperBoundValue().Value);

		TArray<TSharedPtr<FJsonValue>> Bindings;
		for (const FMovieSceneBinding& Binding : Scene->GetBindings())
		{
			TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
			B->SetStringField(TEXT("guid"), Binding.GetObjectGuid().ToString());
			B->SetStringField(TEXT("name"), Binding.GetName());
			TArray<TSharedPtr<FJsonValue>> Tracks;
			for (UMovieSceneTrack* Track : Binding.GetTracks())
			{
				if (Track) Tracks.Add(MakeShared<FJsonValueObject>(MCPDumpSeqTrack(Track, TotalKeys, TotalChannels)));
			}
			B->SetArrayField(TEXT("tracks"), Tracks);
			Bindings.Add(MakeShared<FJsonValueObject>(B));
		}
		Seq->SetArrayField(TEXT("bindings"), Bindings);
		TArray<TSharedPtr<FJsonValue>> Unbound;
		for (UMovieSceneTrack* Track : Scene->GetTracks())
		{
			if (Track) Unbound.Add(MakeShared<FJsonValueObject>(MCPDumpSeqTrack(Track, TotalKeys, TotalChannels)));
		}
		Seq->SetArrayField(TEXT("tracks"), Unbound);
		Sequences.Add(MakeShared<FJsonValueObject>(Seq));
	}

	TSharedPtr<FJsonObject> Doc = MakeShared<FJsonObject>();
	Doc->SetStringField(TEXT("format"), TEXT("ue-mcp.sequence-keys/1"));
	Doc->SetStringField(TEXT("keyLayout"), TEXT("[tick, value]; a tick is in the sequence's tickResolution, frame = tick * displayRate / tickResolution"));
	Doc->SetArrayField(TEXT("sequences"), Sequences);
	FString Text;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(Doc.ToSharedRef(), Writer);
	if (!FFileHelper::SaveStringToFile(Text, *Absolute, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		return MCPError(FString::Printf(TEXT("Failed to write %s"), *Absolute));
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("outputPath"), Absolute);
	Result->SetNumberField(TEXT("sequences"), Sequences.Num());
	Result->SetNumberField(TEXT("channels"), TotalChannels);
	Result->SetNumberField(TEXT("keys"), static_cast<double>(TotalKeys));
	Result->SetNumberField(TEXT("bytes"), static_cast<double>(IFileManager::Get().FileSize(*Absolute)));
	Result->SetArrayField(TEXT("failed"), Failed);
	return MCPResult(Result);
}
