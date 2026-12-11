// pie_active_sounds (#2273). The au.DumpActiveSounds console command reads
// the editor's audio device, which is not the one a PIE world plays on, so it
// reported nothing during play. This reads the PIE world's own device: its
// playing audio components on the game thread, and the device's active sounds
// (playback time and resolved volume) from the audio thread.

#include "Handlers/PIE/PIEHandlers.h"
#include "HandlerUtils.h"
#include "HandlerWorld.h"

#include "ActiveSound.h"
#include "Async/Async.h"
#include "AudioDevice.h"
#include "AudioThread.h"
#include "Components/AudioComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "Sound/SoundBase.h"
#include "UObject/UObjectIterator.h"

namespace MCPPieAudio
{
	struct FActiveRow
	{
		FString Sound;
		FString Component;
		FString Owner;
		uint64 ComponentId = 0;
		float PlaybackTime = 0.f;
		float Volume = 0.f;
		bool bUISound = false;
	};
}

TSharedPtr<FJsonValue> FPIEHandlers::PieActiveSounds(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("pieInstance"), TEXT("includeDevice") });
	const int32 PieInstance = OptionalInt(Params, TEXT("pieInstance"), INDEX_NONE);
	const bool bDevice = OptionalBool(Params, TEXT("includeDevice"), true);
	UWorld* World = GetPIEWorldByInstance(PieInstance);
	if (!World) return MCPError(TEXT("PIE is not running. Start it with editor(play_in_editor, pieAction='start') first."));

	FAudioDevice* Device = World->GetAudioDeviceRaw();
	TArray<TSharedPtr<FJsonValue>> Components;
	// Components set to play on their own that are not playing: with no audio
	// device (an editor started with -nosound) nothing plays, and this is how
	// the caller still sees what would.
	TArray<TSharedPtr<FJsonValue>> Silent;
	for (TObjectIterator<UAudioComponent> It; It; ++It)
	{
		UAudioComponent* AC = *It;
		if (!AC || AC->GetWorld() != World) continue;
		const bool bPlaying = AC->IsPlaying();
		if (!bPlaying && !(AC->bAutoActivate && AC->Sound)) continue;
		auto Row = MakeShared<FJsonObject>();
		Row->SetBoolField(TEXT("playing"), bPlaying);
		if (!bPlaying) Row->SetStringField(TEXT("reason"), Device ? TEXT("set to auto-activate but not playing (stopped, finished, or culled)") : TEXT("the PIE world has no audio device, so nothing plays"));
		Row->SetStringField(TEXT("sound"), AC->Sound ? AC->Sound->GetPathName() : FString());
		Row->SetStringField(TEXT("component"), AC->GetName());
		AActor* Owner = AC->GetOwner();
		Row->SetStringField(TEXT("owner"), Owner ? Owner->GetActorNameOrLabel() : FString());
		Row->SetStringField(TEXT("ownerClass"), Owner ? Owner->GetClass()->GetName() : FString());
		Row->SetNumberField(TEXT("volumeMultiplier"), AC->VolumeMultiplier);
		Row->SetNumberField(TEXT("pitchMultiplier"), AC->PitchMultiplier);
		Row->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(AC->GetComponentLocation()));
		Row->SetNumberField(TEXT("audioComponentId"), (double)AC->GetAudioComponentID());
		(bPlaying ? Components : Silent).Add(MakeShared<FJsonValueObject>(Row));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("world"), World->GetName());
	Result->SetArrayField(TEXT("playingComponents"), Components);
	Result->SetNumberField(TEXT("playingComponentCount"), Components.Num());
	Result->SetArrayField(TEXT("silentComponents"), Silent);

	auto DeviceObj = MakeShared<FJsonObject>();
	DeviceObj->SetBoolField(TEXT("available"), Device != nullptr);
	if (Device)
	{
		DeviceObj->SetNumberField(TEXT("deviceId"), (double)Device->DeviceID);
	}
	if (Device && bDevice)
	{
		// The active sound list belongs to the audio thread; copy it there and
		// wait a bounded time for the copy.
		TSharedRef<TArray<MCPPieAudio::FActiveRow>, ESPMode::ThreadSafe> Rows = MakeShared<TArray<MCPPieAudio::FActiveRow>, ESPMode::ThreadSafe>();
		TSharedRef<FThreadSafeBool, ESPMode::ThreadSafe> bDone = MakeShared<FThreadSafeBool, ESPMode::ThreadSafe>(false);
		FAudioThread::RunCommandOnAudioThread([Device, Rows, bDone]()
		{
			for (const FActiveSound* Active : Device->GetActiveSounds())
			{
				if (!Active) continue;
				MCPPieAudio::FActiveRow Row;
				Row.Sound = Active->GetSound() ? Active->GetSound()->GetPathName() : FString();
				Row.Component = Active->GetAudioComponentName();
				Row.Owner = Active->GetOwnerName();
				Row.ComponentId = Active->GetAudioComponentID();
				Row.PlaybackTime = Active->PlaybackTime;
				Row.Volume = Active->GetVolume();
				Row.bUISound = Active->bIsUISound;
				Rows->Add(MoveTemp(Row));
			}
			*bDone = true;
		});
		const double Deadline = FPlatformTime::Seconds() + 2.0;
		while (!*bDone && FPlatformTime::Seconds() < Deadline)
		{
			if (!FAudioThread::IsUsingThreadedAudio()) break; // the command ran inline
			FPlatformProcess::SleepNoStats(0.005f);
		}
		if (*bDone)
		{
			TArray<TSharedPtr<FJsonValue>> Active;
			for (const MCPPieAudio::FActiveRow& R : *Rows)
			{
				auto O = MakeShared<FJsonObject>();
				O->SetStringField(TEXT("sound"), R.Sound);
				O->SetStringField(TEXT("component"), R.Component);
				O->SetStringField(TEXT("owner"), R.Owner);
				O->SetNumberField(TEXT("audioComponentId"), (double)R.ComponentId);
				O->SetNumberField(TEXT("playbackTime"), R.PlaybackTime);
				O->SetNumberField(TEXT("volume"), R.Volume);
				O->SetBoolField(TEXT("uiSound"), R.bUISound);
				Active.Add(MakeShared<FJsonValueObject>(O));
			}
			DeviceObj->SetArrayField(TEXT("activeSounds"), Active);
			DeviceObj->SetNumberField(TEXT("activeSoundCount"), Active.Num());
		}
		else
		{
			DeviceObj->SetStringField(TEXT("note"), TEXT("The audio thread did not answer within 2 s; playingComponents is still current."));
		}
	}
	Result->SetObjectField(TEXT("audioDevice"), DeviceObj);
	return MCPResult(Result);
}
