#include "Handlers/PIE/PIESequenceFormat.h"
#include "Handlers/PIE/PIEUIPointer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

namespace MCPPIE
{
	namespace
	{
		FString WriteJsonToString(const TSharedRef<FJsonObject>& Obj)
		{
			FString Out;
			TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
			FJsonSerializer::Serialize(Obj, Writer);
			return Out;
		}

		// Single-line emitter for the .jsonl path. The default writer is
		// pretty-printed, which breaks the "one object per line" invariant
		// JSONL consumers expect.
		FString WriteJsonToStringCondensed(const TSharedRef<FJsonObject>& Obj)
		{
			FString Out;
			TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
				TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
			FJsonSerializer::Serialize(Obj, Writer);
			return Out;
		}

		bool ReadStringFromFile(const FString& Path, FString& Out, FString& OutError)
		{
			if (!FFileHelper::LoadFileToString(Out, *Path))
			{
				OutError = FString::Printf(TEXT("Failed to read '%s'"), *Path);
				return false;
			}
			return true;
		}

		bool ParseJsonObject(const FString& Json, TSharedPtr<FJsonObject>& Out, FString& OutError)
		{
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
			if (!FJsonSerializer::Deserialize(Reader, Out) || !Out.IsValid())
			{
				OutError = TEXT("JSON parse failed");
				return false;
			}
			return true;
		}

		float QuantizeAxis(float V)
		{
			// 3-decimal rounding, consistent with the recorder's tape values.
			return FMath::RoundToFloat(V * 1000.0f) / 1000.0f;
		}

		FString CSVEscape(const FString& In)
		{
			if (In.Contains(TEXT(",")) || In.Contains(TEXT("\"")) || In.Contains(TEXT("\n")))
			{
				FString S = In.Replace(TEXT("\""), TEXT("\"\""));
				return FString::Printf(TEXT("\"%s\""), *S);
			}
			return In;
		}
	}

	TArray<FString> SplitCSVLine(const FString& Line)
	{
		TArray<FString> Out;
		FString Cur;
		bool bInQuotes = false;
		for (int32 i = 0; i < Line.Len(); ++i)
		{
			const TCHAR C = Line[i];
			if (bInQuotes)
			{
				if (C == TEXT('"'))
				{
					if (i + 1 < Line.Len() && Line[i + 1] == TEXT('"')) { Cur.AppendChar('"'); ++i; }
					else { bInQuotes = false; }
				}
				else { Cur.AppendChar(C); }
			}
			else if (C == TEXT('"')) { bInQuotes = true; }
			else if (C == TEXT(',')) { Out.Add(Cur); Cur.Reset(); }
			else { Cur.AppendChar(C); }
		}
		Out.Add(Cur);
		return Out;
	}

	FString ActionValueTypeToString(EActionValueType Type)
	{
		switch (Type)
		{
		case EActionValueType::Boolean: return TEXT("Boolean");
		case EActionValueType::Axis1D:  return TEXT("Axis1D");
		case EActionValueType::Axis2D:  return TEXT("Axis2D");
		case EActionValueType::Axis3D:  return TEXT("Axis3D");
		}
		return TEXT("Boolean");
	}

	bool ParseActionValueType(const FString& Str, EActionValueType& Out)
	{
		if (Str.Equals(TEXT("Boolean"), ESearchCase::IgnoreCase) || Str.Equals(TEXT("Digital"), ESearchCase::IgnoreCase)) { Out = EActionValueType::Boolean; return true; }
		if (Str.Equals(TEXT("Axis1D"),  ESearchCase::IgnoreCase) || Str.Equals(TEXT("Float"),   ESearchCase::IgnoreCase)) { Out = EActionValueType::Axis1D;  return true; }
		if (Str.Equals(TEXT("Axis2D"),  ESearchCase::IgnoreCase) || Str.Equals(TEXT("Vector2D"),ESearchCase::IgnoreCase)) { Out = EActionValueType::Axis2D;  return true; }
		if (Str.Equals(TEXT("Axis3D"),  ESearchCase::IgnoreCase) || Str.Equals(TEXT("Vector"),  ESearchCase::IgnoreCase)) { Out = EActionValueType::Axis3D;  return true; }
		return false;
	}

	FString StepTypeToString(EStepType Type)
	{
		switch (Type)
		{
		case EStepType::Input:     return TEXT("input");
		case EStepType::Hold:      return TEXT("hold");
		case EStepType::Capture:   return TEXT("capture");
		case EStepType::Console:   return TEXT("console");
		case EStepType::InputTape: return TEXT("input_tape");
		case EStepType::Mark:      return TEXT("mark");
		case EStepType::UIInput:   return TEXT("ui_input");
		}
		return TEXT("input");
	}

	bool ParseStepType(const FString& Str, EStepType& Out)
	{
		if (Str == TEXT("input"))      { Out = EStepType::Input;     return true; }
		if (Str == TEXT("hold"))       { Out = EStepType::Hold;      return true; }
		if (Str == TEXT("capture"))    { Out = EStepType::Capture;   return true; }
		if (Str == TEXT("console"))    { Out = EStepType::Console;   return true; }
		if (Str == TEXT("input_tape")) { Out = EStepType::InputTape; return true; }
		if (Str == TEXT("mark"))       { Out = EStepType::Mark;      return true; }
		if (Str == TEXT("ui_input"))   { Out = EStepType::UIInput;   return true; }
		return false;
	}

	// ── Manifest ─────────────────────────────────────────────────────────

	TSharedRef<FJsonObject> ManifestToJson(const FManifest& M)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("version"), M.Version);
		O->SetStringField(TEXT("id"), M.Id);
		O->SetStringField(TEXT("started_at"), M.StartedAt);
		O->SetStringField(TEXT("ended_at"), M.EndedAt);
		O->SetNumberField(TEXT("duration_seconds"), M.DurationSeconds);
		O->SetNumberField(TEXT("total_frames"), M.TotalFrames);
		O->SetNumberField(TEXT("sample_hz"), M.SampleHz);
		O->SetNumberField(TEXT("pin_max_fps"), M.PinMaxFPS);
		O->SetNumberField(TEXT("rng_seed"), static_cast<double>(M.RngSeed));
		O->SetStringField(TEXT("pie_world"), M.PIEWorld);
		O->SetStringField(TEXT("pawn_class"), M.PawnClass);
		O->SetNumberField(TEXT("client_id"), M.ClientId);
		if (M.PIEInstance >= 0)
		{
			O->SetNumberField(TEXT("pie_instance"), M.PIEInstance);
		}
		O->SetNumberField(TEXT("axis_threshold"), M.AxisThreshold);
		if (!M.InputValues.IsEmpty())
		{
			O->SetStringField(TEXT("input_values"), M.InputValues);
		}

		TArray<TSharedPtr<FJsonValue>> ActionsArr;
		for (const FActionSpec& A : M.Actions)
		{
			TSharedRef<FJsonObject> AO = MakeShared<FJsonObject>();
			AO->SetStringField(TEXT("name"), A.Name);
			AO->SetStringField(TEXT("path"), A.Path);
			AO->SetStringField(TEXT("value_type"), ActionValueTypeToString(A.ValueType));
			ActionsArr.Add(MakeShared<FJsonValueObject>(AO));
		}
		O->SetArrayField(TEXT("actions"), ActionsArr);

		TArray<TSharedPtr<FJsonValue>> TrackedArr;
		for (const FTrackedValueSpec& T : M.TrackedValues)
		{
			TSharedRef<FJsonObject> TO = MakeShared<FJsonObject>();
			TO->SetStringField(TEXT("path"), T.Path);
			TO->SetStringField(TEXT("type"), T.Type);
			TrackedArr.Add(MakeShared<FJsonValueObject>(TO));
		}
		O->SetArrayField(TEXT("tracked_values"), TrackedArr);

		if (M.Warnings.Num() > 0)
		{
			TArray<TSharedPtr<FJsonValue>> WarnArr;
			for (const FString& W : M.Warnings) WarnArr.Add(MakeShared<FJsonValueString>(W));
			O->SetArrayField(TEXT("warnings"), WarnArr);
		}

		TArray<TSharedPtr<FJsonValue>> MarkersArr;
		for (const FMarker& Mk : M.Markers)
		{
			TSharedRef<FJsonObject> MO = MakeShared<FJsonObject>();
			MO->SetNumberField(TEXT("frame"), static_cast<double>(Mk.Frame));
			MO->SetNumberField(TEXT("time"), Mk.Time);
			MO->SetStringField(TEXT("label"), Mk.Label);
			if (Mk.Metadata.IsValid())
			{
				MO->SetObjectField(TEXT("metadata"), Mk.Metadata);
			}
			MarkersArr.Add(MakeShared<FJsonValueObject>(MO));
		}
		O->SetArrayField(TEXT("markers"), MarkersArr);

		TSharedRef<FJsonObject> Files = MakeShared<FJsonObject>();
		Files->SetStringField(TEXT("csv"), M.CSVFile);
		Files->SetStringField(TEXT("sequence"), M.SequenceFile);
		if (!M.DriftFile.IsEmpty())
		{
			Files->SetStringField(TEXT("drift"), M.DriftFile);
		}
		if (!M.TrackedActorsFile.IsEmpty())
		{
			Files->SetStringField(TEXT("tracked_actors"), M.TrackedActorsFile);
		}
		O->SetObjectField(TEXT("files"), Files);

		TArray<TSharedPtr<FJsonValue>> ActorIdsArr;
		for (const FString& Id : M.TrackedActorIds)
		{
			ActorIdsArr.Add(MakeShared<FJsonValueString>(Id));
		}
		O->SetArrayField(TEXT("tracked_actors"), ActorIdsArr);

		return O;
	}

	bool ManifestFromJson(const TSharedRef<FJsonObject>& Obj, FManifest& Out, FString& OutError)
	{
		Out = FManifest();
		int32 V = 0;
		if (!Obj->TryGetNumberField(TEXT("version"), V))
		{
			OutError = TEXT("manifest: missing 'version'");
			return false;
		}
		Out.Version = V;
		if (Out.Version > kFormatVersion || Out.Version < 1)
		{
			OutError = FString::Printf(TEXT("manifest: unsupported version %d (expected %d)"), Out.Version, kFormatVersion);
			return false;
		}
		if (!Obj->TryGetStringField(TEXT("id"), Out.Id))
		{
			OutError = TEXT("manifest: missing 'id'");
			return false;
		}
		Obj->TryGetStringField(TEXT("started_at"), Out.StartedAt);
		Obj->TryGetStringField(TEXT("ended_at"), Out.EndedAt);
		Obj->TryGetNumberField(TEXT("duration_seconds"), Out.DurationSeconds);
		int32 TotalFrames = 0;
		Obj->TryGetNumberField(TEXT("total_frames"), TotalFrames);
		Out.TotalFrames = TotalFrames;
		int32 SampleHz = 60;
		Obj->TryGetNumberField(TEXT("sample_hz"), SampleHz);
		Out.SampleHz = SampleHz;
		int32 PinMaxFPS = 60;
		Obj->TryGetNumberField(TEXT("pin_max_fps"), PinMaxFPS);
		Out.PinMaxFPS = PinMaxFPS;
		double Seed = 0.0;
		Obj->TryGetNumberField(TEXT("rng_seed"), Seed);
		Out.RngSeed = static_cast<int64>(Seed);
		Obj->TryGetStringField(TEXT("pie_world"), Out.PIEWorld);
		Obj->TryGetStringField(TEXT("pawn_class"), Out.PawnClass);
		int32 ClientId = 0;
		Obj->TryGetNumberField(TEXT("client_id"), ClientId);
		Out.ClientId = ClientId;
		int32 PIEInstance = INDEX_NONE;
		Obj->TryGetNumberField(TEXT("pie_instance"), PIEInstance);
		Out.PIEInstance = PIEInstance >= 0 ? PIEInstance : INDEX_NONE;
		double Threshold = 0.15;
		Obj->TryGetNumberField(TEXT("axis_threshold"), Threshold);
		Out.AxisThreshold = static_cast<float>(Threshold);
		Obj->TryGetStringField(TEXT("input_values"), Out.InputValues);

		const TArray<TSharedPtr<FJsonValue>>* Actions = nullptr;
		if (Obj->TryGetArrayField(TEXT("actions"), Actions) && Actions)
		{
			for (const TSharedPtr<FJsonValue>& V2 : *Actions)
			{
				const TSharedPtr<FJsonObject>& AO = V2->AsObject();
				if (!AO.IsValid()) continue;
				FActionSpec A;
				AO->TryGetStringField(TEXT("name"), A.Name);
				AO->TryGetStringField(TEXT("path"), A.Path);
				FString VT;
				AO->TryGetStringField(TEXT("value_type"), VT);
				ParseActionValueType(VT, A.ValueType);
				Out.Actions.Add(A);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* Tracked = nullptr;
		if (Obj->TryGetArrayField(TEXT("tracked_values"), Tracked) && Tracked)
		{
			for (const TSharedPtr<FJsonValue>& V2 : *Tracked)
			{
				const TSharedPtr<FJsonObject>& TO = V2->AsObject();
				if (!TO.IsValid()) continue;
				FTrackedValueSpec T;
				TO->TryGetStringField(TEXT("path"), T.Path);
				TO->TryGetStringField(TEXT("type"), T.Type);
				Out.TrackedValues.Add(T);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* WarnArr = nullptr;
		if (Obj->TryGetArrayField(TEXT("warnings"), WarnArr) && WarnArr)
		{
			for (const TSharedPtr<FJsonValue>& WV : *WarnArr)
			{
				FString W;
				if (WV.IsValid() && WV->TryGetString(W)) Out.Warnings.Add(W);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* Markers = nullptr;
		if (Obj->TryGetArrayField(TEXT("markers"), Markers) && Markers)
		{
			for (const TSharedPtr<FJsonValue>& V2 : *Markers)
			{
				const TSharedPtr<FJsonObject>& MO = V2->AsObject();
				if (!MO.IsValid()) continue;
				FMarker Mk;
				double F = 0; MO->TryGetNumberField(TEXT("frame"), F); Mk.Frame = static_cast<uint64>(F);
				MO->TryGetNumberField(TEXT("time"), Mk.Time);
				MO->TryGetStringField(TEXT("label"), Mk.Label);
				const TSharedPtr<FJsonObject>* MetaObj = nullptr;
				if (MO->TryGetObjectField(TEXT("metadata"), MetaObj) && MetaObj)
				{
					Mk.Metadata = *MetaObj;
				}
				Out.Markers.Add(Mk);
			}
		}

		const TSharedPtr<FJsonObject>* Files = nullptr;
		if (Obj->TryGetObjectField(TEXT("files"), Files) && Files)
		{
			(*Files)->TryGetStringField(TEXT("csv"), Out.CSVFile);
			(*Files)->TryGetStringField(TEXT("sequence"), Out.SequenceFile);
			(*Files)->TryGetStringField(TEXT("drift"), Out.DriftFile);
			(*Files)->TryGetStringField(TEXT("tracked_actors"), Out.TrackedActorsFile);
		}

		const TArray<TSharedPtr<FJsonValue>>* ActorIds = nullptr;
		if (Obj->TryGetArrayField(TEXT("tracked_actors"), ActorIds) && ActorIds)
		{
			for (const TSharedPtr<FJsonValue>& V2 : *ActorIds)
			{
				FString S;
				if (V2.IsValid() && V2->TryGetString(S)) Out.TrackedActorIds.Add(S);
			}
		}

		return true;
	}

	// ── Sequence ─────────────────────────────────────────────────────────

	TSharedRef<FJsonObject> SequenceToJson(const FSequence& S)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("version"), S.Version);
		if (!S.SourceRecordingId.IsEmpty())
		{
			O->SetStringField(TEXT("source_recording_id"), S.SourceRecordingId);
		}
		O->SetNumberField(TEXT("settle_ms"), S.SettleMs);
		O->SetNumberField(TEXT("sample_hz"), S.SampleHz);
		O->SetNumberField(TEXT("rng_seed"), static_cast<double>(S.RngSeed));

		TArray<TSharedPtr<FJsonValue>> StepsArr;
		for (const FStep& Step : S.Steps)
		{
			TSharedRef<FJsonObject> SO = MakeShared<FJsonObject>();
			SO->SetStringField(TEXT("type"), StepTypeToString(Step.Type));
			SO->SetNumberField(TEXT("delay_ms"), Step.DelayMs);
			switch (Step.Type)
			{
			case EStepType::Input:
				SO->SetStringField(TEXT("action"), Step.Action);
				SO->SetNumberField(TEXT("value_x"), Step.ValueX);
				SO->SetNumberField(TEXT("value_y"), Step.ValueY);
				SO->SetNumberField(TEXT("value_z"), Step.ValueZ);
				break;
			case EStepType::Hold:
				SO->SetStringField(TEXT("action"), Step.Action);
				SO->SetNumberField(TEXT("value_x"), Step.ValueX);
				SO->SetNumberField(TEXT("value_y"), Step.ValueY);
				SO->SetNumberField(TEXT("value_z"), Step.ValueZ);
				SO->SetNumberField(TEXT("duration_ms"), Step.DurationMs);
				break;
			case EStepType::Capture:
				SO->SetStringField(TEXT("name"), Step.CaptureName);
				if (Step.bCaptureIncludeUI) SO->SetBoolField(TEXT("include_ui"), true);
				break;
			case EStepType::Console:
				SO->SetStringField(TEXT("command"), Step.Command);
				break;
			case EStepType::Mark:
				SO->SetStringField(TEXT("label"), Step.Label);
				break;
			case EStepType::UIInput:
			{
				SO->SetStringField(TEXT("event"), Step.UIEvent);
				SO->SetNumberField(TEXT("x"), Step.PointerX);
				SO->SetNumberField(TEXT("y"), Step.PointerY);
				if (!Step.UIKey.IsEmpty())
				{
					SO->SetStringField(TEXT("button"), Step.UIKey);
				}
				if (Step.WheelDelta != 0.0)
				{
					SO->SetNumberField(TEXT("wheel_delta"), Step.WheelDelta);
				}
				if (Step.UIModifiers != 0)
				{
					TArray<TSharedPtr<FJsonValue>> Mods;
					for (const FString& M : UIModifiersToStrings(Step.UIModifiers))
					{
						Mods.Add(MakeShared<FJsonValueString>(M));
					}
					SO->SetArrayField(TEXT("modifiers"), Mods);
				}
				break;
			}
			case EStepType::InputTape:
			{
				SO->SetStringField(TEXT("action"), Step.Action);
				TArray<TSharedPtr<FJsonValue>> ValsArr;
				ValsArr.Reserve(Step.TapeValues.Num());
				for (const FVector& V : Step.TapeValues)
				{
					// Determine arity from non-zero components; encoder writes
					// scalar/2-tuple/3-tuple matching the action value type. To
					// keep the schema self-describing we serialize as an array
					// always: 1-element for Axis1D, 2 for Axis2D, 3 for Axis3D.
					// We do not know value type here, so caller is expected to
					// set TapeValues with the canonical arity already encoded;
					// the renderer below emits all 3 components and the parser
					// drops the unused axes by value type. To keep payload
					// small while remaining lossless, emit 2-tuples when Z is
					// exactly zero and Y is non-zero, scalar when only X is
					// non-zero. Otherwise 3-tuple.
					const bool bZIsZero = V.Z == 0.0;
					const bool bYIsZero = V.Y == 0.0;
					if (bZIsZero && bYIsZero)
					{
						ValsArr.Add(MakeShared<FJsonValueNumber>(QuantizeAxis(static_cast<float>(V.X))));
					}
					else if (bZIsZero)
					{
						TArray<TSharedPtr<FJsonValue>> Pair;
						Pair.Add(MakeShared<FJsonValueNumber>(QuantizeAxis(static_cast<float>(V.X))));
						Pair.Add(MakeShared<FJsonValueNumber>(QuantizeAxis(static_cast<float>(V.Y))));
						ValsArr.Add(MakeShared<FJsonValueArray>(Pair));
					}
					else
					{
						TArray<TSharedPtr<FJsonValue>> Trip;
						Trip.Add(MakeShared<FJsonValueNumber>(QuantizeAxis(static_cast<float>(V.X))));
						Trip.Add(MakeShared<FJsonValueNumber>(QuantizeAxis(static_cast<float>(V.Y))));
						Trip.Add(MakeShared<FJsonValueNumber>(QuantizeAxis(static_cast<float>(V.Z))));
						ValsArr.Add(MakeShared<FJsonValueArray>(Trip));
					}
				}
				SO->SetArrayField(TEXT("values"), ValsArr);
				break;
			}
			}
			StepsArr.Add(MakeShared<FJsonValueObject>(SO));
		}
		O->SetArrayField(TEXT("steps"), StepsArr);
		return O;
	}

	bool SequenceFromJson(const TSharedRef<FJsonObject>& Obj, FSequence& Out, FString& OutError)
	{
		Out = FSequence();
		int32 V = 0;
		if (!Obj->TryGetNumberField(TEXT("version"), V))
		{
			OutError = TEXT("sequence: missing 'version'");
			return false;
		}
		Out.Version = V;
		if (Out.Version > kFormatVersion || Out.Version < 1)
		{
			OutError = FString::Printf(TEXT("sequence: unsupported version %d (expected %d)"), Out.Version, kFormatVersion);
			return false;
		}
		Obj->TryGetStringField(TEXT("source_recording_id"), Out.SourceRecordingId);
		int32 Settle = 500;
		Obj->TryGetNumberField(TEXT("settle_ms"), Settle);
		Out.SettleMs = Settle;
		int32 Hz = 60;
		Obj->TryGetNumberField(TEXT("sample_hz"), Hz);
		Out.SampleHz = Hz;
		double Seed = 0.0;
		Obj->TryGetNumberField(TEXT("rng_seed"), Seed);
		Out.RngSeed = static_cast<int64>(Seed);

		const TArray<TSharedPtr<FJsonValue>>* Steps = nullptr;
		if (!Obj->TryGetArrayField(TEXT("steps"), Steps) || !Steps)
		{
			OutError = TEXT("sequence: missing 'steps'");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& V2 : *Steps)
		{
			const TSharedPtr<FJsonObject>& SO = V2->AsObject();
			if (!SO.IsValid()) continue;
			FString TypeStr;
			if (!SO->TryGetStringField(TEXT("type"), TypeStr)) continue;
			FStep Step;
			if (!ParseStepType(TypeStr, Step.Type)) continue;
			int32 Delay = 0;
			SO->TryGetNumberField(TEXT("delay_ms"), Delay);
			Step.DelayMs = Delay;
			SO->TryGetStringField(TEXT("action"), Step.Action);
			SO->TryGetNumberField(TEXT("value_x"), Step.ValueX);
			SO->TryGetNumberField(TEXT("value_y"), Step.ValueY);
			SO->TryGetNumberField(TEXT("value_z"), Step.ValueZ);
			int32 Dur = 0;
			SO->TryGetNumberField(TEXT("duration_ms"), Dur);
			Step.DurationMs = Dur;
			SO->TryGetStringField(TEXT("name"), Step.CaptureName);
			SO->TryGetBoolField(TEXT("include_ui"), Step.bCaptureIncludeUI);
			SO->TryGetStringField(TEXT("command"), Step.Command);
			SO->TryGetStringField(TEXT("label"), Step.Label);

			if (Step.Type == EStepType::UIInput)
			{
				SO->TryGetStringField(TEXT("event"), Step.UIEvent);
				EUIPointerEvent Parsed;
				if (!ParseUIPointerEvent(Step.UIEvent, Parsed))
				{
					OutError = FString::Printf(TEXT("sequence: ui_input step has unknown event '%s'"), *Step.UIEvent);
					return false;
				}
				SO->TryGetNumberField(TEXT("x"), Step.PointerX);
				SO->TryGetNumberField(TEXT("y"), Step.PointerY);
				SO->TryGetStringField(TEXT("button"), Step.UIKey);
				SO->TryGetNumberField(TEXT("wheel_delta"), Step.WheelDelta);
				const TArray<TSharedPtr<FJsonValue>>* Mods = nullptr;
				if (SO->TryGetArrayField(TEXT("modifiers"), Mods) && Mods)
				{
					TArray<FString> Names;
					for (const TSharedPtr<FJsonValue>& M : *Mods)
					{
						if (M.IsValid()) Names.Add(M->AsString());
					}
					Step.UIModifiers = UIModifiersFromStrings(Names);
				}
				const bool bNeedsButton = Parsed == EUIPointerEvent::Down || Parsed == EUIPointerEvent::Up
					|| Parsed == EUIPointerEvent::DoubleClick;
				if (bNeedsButton && Step.UIKey.IsEmpty())
				{
					OutError = FString::Printf(TEXT("sequence: ui_input %s step needs 'button'"), *Step.UIEvent);
					return false;
				}
			}

			if (Step.Type == EStepType::InputTape)
			{
				const TArray<TSharedPtr<FJsonValue>>* Vals = nullptr;
				if (SO->TryGetArrayField(TEXT("values"), Vals) && Vals)
				{
					for (const TSharedPtr<FJsonValue>& VV : *Vals)
					{
						FVector Vec(0, 0, 0);
						if (VV->Type == EJson::Array)
						{
							const TArray<TSharedPtr<FJsonValue>>& Arr = VV->AsArray();
							if (Arr.Num() >= 1) Vec.X = Arr[0]->AsNumber();
							if (Arr.Num() >= 2) Vec.Y = Arr[1]->AsNumber();
							if (Arr.Num() >= 3) Vec.Z = Arr[2]->AsNumber();
						}
						else
						{
							Vec.X = VV->AsNumber();
						}
						Step.TapeValues.Add(Vec);
					}
				}
			}

			Out.Steps.Add(Step);
		}
		return true;
	}

	// ── Drift report ─────────────────────────────────────────────────────

	TSharedRef<FJsonObject> DriftToJson(const FDriftReport& D)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("version"), D.Version);
		O->SetStringField(TEXT("source_recording_id"), D.SourceRecordingId);
		O->SetStringField(TEXT("replay_started_at"), D.ReplayStartedAt);
		O->SetNumberField(TEXT("frames_compared"), D.FramesCompared);
		O->SetNumberField(TEXT("frames_missing_in_replay"), D.FramesMissingInReplay);
		O->SetNumberField(TEXT("max_position_drift_cm"), D.MaxPositionDriftCm);
		O->SetNumberField(TEXT("max_position_drift_frame"), static_cast<double>(D.MaxPositionDriftFrame));
		O->SetNumberField(TEXT("max_velocity_drift_cms"), D.MaxVelocityDriftCms);
		O->SetNumberField(TEXT("max_rotation_drift_deg"), D.MaxRotationDriftDeg);
		O->SetNumberField(TEXT("montage_section_mismatches"), D.MontageSectionMismatches);

		TSharedRef<FJsonObject> TVD = MakeShared<FJsonObject>();
		for (const TPair<FString, float>& KV : D.TrackedValueMaxDeltas)
		{
			TVD->SetNumberField(KV.Key, KV.Value);
		}
		O->SetObjectField(TEXT("tracked_value_max_deltas"), TVD);

		TSharedRef<FJsonObject> AD = MakeShared<FJsonObject>();
		for (const TPair<FString, FActorDrift>& KV : D.ActorDrift)
		{
			TSharedRef<FJsonObject> A = MakeShared<FJsonObject>();
			A->SetNumberField(TEXT("max_position_cm"), KV.Value.MaxPositionCm);
			A->SetNumberField(TEXT("max_rotation_deg"), KV.Value.MaxRotationDeg);
			A->SetNumberField(TEXT("max_velocity_cms"), KV.Value.MaxVelocityCms);
			A->SetNumberField(TEXT("frames_unresolved_in_source"), KV.Value.FramesUnresolvedInSource);
			A->SetNumberField(TEXT("frames_unresolved_in_replay"), KV.Value.FramesUnresolvedInReplay);
			AD->SetObjectField(KV.Key, A);
		}
		O->SetObjectField(TEXT("actor_drift"), AD);

		TArray<TSharedPtr<FJsonValue>> Frames;
		for (const FDriftFrameEntry& F : D.FramesOverThreshold)
		{
			TSharedRef<FJsonObject> FO = MakeShared<FJsonObject>();
			FO->SetNumberField(TEXT("frame"), static_cast<double>(F.Frame));
			FO->SetNumberField(TEXT("source_frame"), static_cast<double>(F.SourceFrame));
			FO->SetNumberField(TEXT("time"), F.Time);
			FO->SetNumberField(TEXT("position_delta_cm"), F.PositionDeltaCm);
			FO->SetNumberField(TEXT("velocity_delta_cms"), F.VelocityDeltaCms);
			FO->SetNumberField(TEXT("rotation_delta_deg"), F.RotationDeltaDeg);
			auto Vec = [](const FVector& V)
			{
				TSharedRef<FJsonObject> VO = MakeShared<FJsonObject>();
				VO->SetNumberField(TEXT("x"), V.X);
				VO->SetNumberField(TEXT("y"), V.Y);
				VO->SetNumberField(TEXT("z"), V.Z);
				return VO;
			};
			FO->SetObjectField(TEXT("position_delta"), Vec(F.PositionDelta));
			FO->SetObjectField(TEXT("velocity_delta"), Vec(F.VelocityDelta));
			Frames.Add(MakeShared<FJsonValueObject>(FO));
		}
		O->SetArrayField(TEXT("frames_over_threshold"), Frames);

		if (!D.Alignment.IsEmpty())
		{
			O->SetStringField(TEXT("alignment"), D.Alignment);
			O->SetNumberField(TEXT("replay_offset_ms"), D.ReplayOffsetMs);
		}
		if (D.bHasInputOnset)
		{
			TSharedRef<FJsonObject> On = MakeShared<FJsonObject>();
			On->SetNumberField(TEXT("source_ms"), D.SourceInputOnsetMs);
			On->SetNumberField(TEXT("replay_ms"), D.ReplayInputOnsetMs);
			On->SetNumberField(TEXT("offset_ms"), D.ReplayInputOnsetMs - D.SourceInputOnsetMs);
			O->SetObjectField(TEXT("input_onset"), On);
		}
		if (!D.ReplayCSVFile.IsEmpty())
		{
			O->SetStringField(TEXT("replay_csv"), D.ReplayCSVFile);
		}
		if (D.bHasStartGate)
		{
			TSharedRef<FJsonObject> G = MakeShared<FJsonObject>();
			G->SetBoolField(TEXT("passed"), D.bStartGatePassed);
			G->SetStringField(TEXT("anchor"), D.StartGateAnchor);
			G->SetNumberField(TEXT("source_ms"), D.StartGateSourceMs);
			G->SetNumberField(TEXT("replay_ms"), D.StartGateReplayMs);
			if (!D.StartGateBlocker.IsEmpty())
			{
				G->SetStringField(TEXT("blocker"), D.StartGateBlocker);
			}
			O->SetObjectField(TEXT("start_gate"), G);
		}

		// Synthesised lead (item 1c): first divergence + ranked channels + errors.
		if (D.Summary.bValid)
		{
			TSharedRef<FJsonObject> S = MakeShared<FJsonObject>();
			const FDriftDivergence& Fd = D.Summary.First;
			if (Fd.bFound)
			{
				TSharedRef<FJsonObject> FD = MakeShared<FJsonObject>();
				FD->SetNumberField(TEXT("frame"), static_cast<double>(Fd.Frame));
				FD->SetNumberField(TEXT("time"), Fd.Time);
				FD->SetStringField(TEXT("channel"), Fd.Channel);
				FD->SetNumberField(TEXT("delta"), Fd.Delta);
				FD->SetNumberField(TEXT("threshold"), Fd.Threshold);
				FD->SetNumberField(TEXT("source_value"), Fd.SourceValue);
				FD->SetNumberField(TEXT("replay_value"), Fd.ReplayValue);
				S->SetObjectField(TEXT("first_divergence"), FD);
			}
			else
			{
				S->SetBoolField(TEXT("diverged"), false);
			}

			TArray<TSharedPtr<FJsonValue>> Top;
			for (const TPair<FString, float>& KV : D.Summary.TopChannels)
			{
				TSharedRef<FJsonObject> T = MakeShared<FJsonObject>();
				T->SetStringField(TEXT("channel"), KV.Key);
				T->SetNumberField(TEXT("max_delta"), KV.Value);
				Top.Add(MakeShared<FJsonValueObject>(T));
			}
			S->SetArrayField(TEXT("top_channels"), Top);

			S->SetNumberField(TEXT("errors_during_run"), D.Summary.ErrorsDuringRun);
			S->SetNumberField(TEXT("warnings_during_run"), D.Summary.WarningsDuringRun);
			if (!D.Summary.TopError.IsEmpty())
			{
				S->SetStringField(TEXT("top_error"), D.Summary.TopError);
				S->SetNumberField(TEXT("top_error_frame"), static_cast<double>(D.Summary.TopErrorFrame));
			}
			if (!D.Summary.SessionDir.IsEmpty())
			{
				S->SetStringField(TEXT("session_dir"), D.Summary.SessionDir);
			}
			O->SetObjectField(TEXT("summary"), S);
		}

		return O;
	}

	bool DriftFromJson(const TSharedRef<FJsonObject>& Obj, FDriftReport& Out, FString& OutError)
	{
		Out = FDriftReport();
		int32 V = 0;
		if (!Obj->TryGetNumberField(TEXT("version"), V))
		{
			OutError = TEXT("drift: missing 'version'");
			return false;
		}
		Out.Version = V;
		Obj->TryGetStringField(TEXT("source_recording_id"), Out.SourceRecordingId);
		Obj->TryGetStringField(TEXT("replay_started_at"), Out.ReplayStartedAt);
		int32 I = 0;
		Obj->TryGetNumberField(TEXT("frames_compared"), I); Out.FramesCompared = I;
		I = 0; Obj->TryGetNumberField(TEXT("frames_missing_in_replay"), I); Out.FramesMissingInReplay = I;
		double F = 0;
		Obj->TryGetNumberField(TEXT("max_position_drift_cm"), F); Out.MaxPositionDriftCm = static_cast<float>(F);
		F = 0; Obj->TryGetNumberField(TEXT("max_position_drift_frame"), F); Out.MaxPositionDriftFrame = static_cast<uint64>(F);
		F = 0; Obj->TryGetNumberField(TEXT("max_velocity_drift_cms"), F); Out.MaxVelocityDriftCms = static_cast<float>(F);
		F = 0; Obj->TryGetNumberField(TEXT("max_rotation_drift_deg"), F); Out.MaxRotationDriftDeg = static_cast<float>(F);
		I = 0; Obj->TryGetNumberField(TEXT("montage_section_mismatches"), I); Out.MontageSectionMismatches = I;

		const TSharedPtr<FJsonObject>* TVD = nullptr;
		if (Obj->TryGetObjectField(TEXT("tracked_value_max_deltas"), TVD) && TVD)
		{
			for (const auto& KV : (*TVD)->Values)
			{
				double D2 = 0;
				if (KV.Value.IsValid() && KV.Value->TryGetNumber(D2))
				{
					Out.TrackedValueMaxDeltas.Add(FString(*KV.Key), static_cast<float>(D2));
				}
			}
		}

		const TSharedPtr<FJsonObject>* AD = nullptr;
		if (Obj->TryGetObjectField(TEXT("actor_drift"), AD) && AD)
		{
			for (const auto& KV : (*AD)->Values)
			{
				const TSharedPtr<FJsonObject>* AO = nullptr;
				if (!KV.Value.IsValid() || !KV.Value->TryGetObject(AO) || !AO) continue;
				FActorDrift AcDr;
				double T = 0;
				(*AO)->TryGetNumberField(TEXT("max_position_cm"), T); AcDr.MaxPositionCm = static_cast<float>(T);
				T = 0; (*AO)->TryGetNumberField(TEXT("max_rotation_deg"), T); AcDr.MaxRotationDeg = static_cast<float>(T);
				T = 0; (*AO)->TryGetNumberField(TEXT("max_velocity_cms"), T); AcDr.MaxVelocityCms = static_cast<float>(T);
				int32 Unresolved = 0;
				(*AO)->TryGetNumberField(TEXT("frames_unresolved_in_source"), Unresolved); AcDr.FramesUnresolvedInSource = Unresolved;
				Unresolved = 0; (*AO)->TryGetNumberField(TEXT("frames_unresolved_in_replay"), Unresolved); AcDr.FramesUnresolvedInReplay = Unresolved;
				Out.ActorDrift.Add(FString(*KV.Key), AcDr);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* Frames = nullptr;
		if (Obj->TryGetArrayField(TEXT("frames_over_threshold"), Frames) && Frames)
		{
			for (const TSharedPtr<FJsonValue>& VV : *Frames)
			{
				const TSharedPtr<FJsonObject>& FO = VV->AsObject();
				if (!FO.IsValid()) continue;
				FDriftFrameEntry E;
				double DD = 0;
				FO->TryGetNumberField(TEXT("frame"), DD); E.Frame = static_cast<uint64>(DD);
				DD = 0; FO->TryGetNumberField(TEXT("position_delta_cm"), DD); E.PositionDeltaCm = static_cast<float>(DD);
				DD = 0; FO->TryGetNumberField(TEXT("velocity_delta_cms"), DD); E.VelocityDeltaCms = static_cast<float>(DD);
				DD = 0; FO->TryGetNumberField(TEXT("rotation_delta_deg"), DD); E.RotationDeltaDeg = static_cast<float>(DD);
				DD = 0; FO->TryGetNumberField(TEXT("source_frame"), DD); E.SourceFrame = static_cast<uint64>(DD);
				FO->TryGetNumberField(TEXT("time"), E.Time);
				auto ReadVec = [&FO](const TCHAR* Key, FVector& OutV)
				{
					const TSharedPtr<FJsonObject>* VO = nullptr;
					if (FO->TryGetObjectField(Key, VO) && VO)
					{
						(*VO)->TryGetNumberField(TEXT("x"), OutV.X);
						(*VO)->TryGetNumberField(TEXT("y"), OutV.Y);
						(*VO)->TryGetNumberField(TEXT("z"), OutV.Z);
					}
				};
				ReadVec(TEXT("position_delta"), E.PositionDelta);
				ReadVec(TEXT("velocity_delta"), E.VelocityDelta);
				Out.FramesOverThreshold.Add(E);
			}
		}

		Obj->TryGetStringField(TEXT("alignment"), Out.Alignment);
		Obj->TryGetNumberField(TEXT("replay_offset_ms"), Out.ReplayOffsetMs);
		const TSharedPtr<FJsonObject>* OnsetObj = nullptr;
		if (Obj->TryGetObjectField(TEXT("input_onset"), OnsetObj) && OnsetObj)
		{
			Out.bHasInputOnset = true;
			(*OnsetObj)->TryGetNumberField(TEXT("source_ms"), Out.SourceInputOnsetMs);
			(*OnsetObj)->TryGetNumberField(TEXT("replay_ms"), Out.ReplayInputOnsetMs);
		}
		Obj->TryGetStringField(TEXT("replay_csv"), Out.ReplayCSVFile);
		const TSharedPtr<FJsonObject>* GateObj = nullptr;
		if (Obj->TryGetObjectField(TEXT("start_gate"), GateObj) && GateObj)
		{
			Out.bHasStartGate = true;
			(*GateObj)->TryGetBoolField(TEXT("passed"), Out.bStartGatePassed);
			(*GateObj)->TryGetStringField(TEXT("anchor"), Out.StartGateAnchor);
			(*GateObj)->TryGetNumberField(TEXT("source_ms"), Out.StartGateSourceMs);
			(*GateObj)->TryGetNumberField(TEXT("replay_ms"), Out.StartGateReplayMs);
			(*GateObj)->TryGetStringField(TEXT("blocker"), Out.StartGateBlocker);
		}

		const TSharedPtr<FJsonObject>* SumObj = nullptr;
		if (Obj->TryGetObjectField(TEXT("summary"), SumObj) && SumObj)
		{
			Out.Summary.bValid = true;
			const TSharedPtr<FJsonObject>* FD = nullptr;
			if ((*SumObj)->TryGetObjectField(TEXT("first_divergence"), FD) && FD)
			{
				FDriftDivergence& Fd = Out.Summary.First;
				Fd.bFound = true;
				double DD = 0;
				(*FD)->TryGetNumberField(TEXT("frame"), DD); Fd.Frame = static_cast<uint64>(DD);
				(*FD)->TryGetNumberField(TEXT("time"), Fd.Time);
				(*FD)->TryGetStringField(TEXT("channel"), Fd.Channel);
				(*FD)->TryGetNumberField(TEXT("delta"), Fd.Delta);
				(*FD)->TryGetNumberField(TEXT("threshold"), Fd.Threshold);
				(*FD)->TryGetNumberField(TEXT("source_value"), Fd.SourceValue);
				(*FD)->TryGetNumberField(TEXT("replay_value"), Fd.ReplayValue);
			}
			const TArray<TSharedPtr<FJsonValue>>* Top = nullptr;
			if ((*SumObj)->TryGetArrayField(TEXT("top_channels"), Top) && Top)
			{
				for (const TSharedPtr<FJsonValue>& VV : *Top)
				{
					const TSharedPtr<FJsonObject>& TO = VV->AsObject();
					if (!TO.IsValid()) continue;
					FString Ch; double MD = 0;
					TO->TryGetStringField(TEXT("channel"), Ch);
					TO->TryGetNumberField(TEXT("max_delta"), MD);
					Out.Summary.TopChannels.Add(TPair<FString, float>(Ch, static_cast<float>(MD)));
				}
			}
			int32 EC = 0; (*SumObj)->TryGetNumberField(TEXT("errors_during_run"), EC); Out.Summary.ErrorsDuringRun = EC;
			int32 WC = 0; (*SumObj)->TryGetNumberField(TEXT("warnings_during_run"), WC); Out.Summary.WarningsDuringRun = WC;
			(*SumObj)->TryGetStringField(TEXT("top_error"), Out.Summary.TopError);
			double TEF = 0; (*SumObj)->TryGetNumberField(TEXT("top_error_frame"), TEF); Out.Summary.TopErrorFrame = static_cast<uint64>(TEF);
			(*SumObj)->TryGetStringField(TEXT("session_dir"), Out.Summary.SessionDir);
		}
		return true;
	}

	// ── File IO ──────────────────────────────────────────────────────────

	bool SaveManifest(const FString& Path, const FManifest& M, FString& OutError)
	{
		const FString S = WriteJsonToString(ManifestToJson(M));
		if (!FFileHelper::SaveStringToFile(S, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("write failed: %s"), *Path);
			return false;
		}
		return true;
	}

	bool LoadManifest(const FString& Path, FManifest& Out, FString& OutError)
	{
		FString Raw;
		if (!ReadStringFromFile(Path, Raw, OutError)) return false;
		TSharedPtr<FJsonObject> Obj;
		if (!ParseJsonObject(Raw, Obj, OutError)) return false;
		return ManifestFromJson(Obj.ToSharedRef(), Out, OutError);
	}

	bool SaveSequence(const FString& Path, const FSequence& S, FString& OutError)
	{
		const FString Json = WriteJsonToString(SequenceToJson(S));
		if (!FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("write failed: %s"), *Path);
			return false;
		}
		return true;
	}

	bool LoadSequence(const FString& Path, FSequence& Out, FString& OutError)
	{
		FString Raw;
		if (!ReadStringFromFile(Path, Raw, OutError)) return false;
		TSharedPtr<FJsonObject> Obj;
		if (!ParseJsonObject(Raw, Obj, OutError)) return false;
		return SequenceFromJson(Obj.ToSharedRef(), Out, OutError);
	}

	bool SaveDrift(const FString& Path, const FDriftReport& D, FString& OutError)
	{
		const FString Json = WriteJsonToString(DriftToJson(D));
		if (!FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("write failed: %s"), *Path);
			return false;
		}
		return true;
	}

	bool LoadDrift(const FString& Path, FDriftReport& Out, FString& OutError)
	{
		FString Raw;
		if (!ReadStringFromFile(Path, Raw, OutError)) return false;
		TSharedPtr<FJsonObject> Obj;
		if (!ParseJsonObject(Raw, Obj, OutError)) return false;
		return DriftFromJson(Obj.ToSharedRef(), Out, OutError);
	}

	// ── CSV ──────────────────────────────────────────────────────────────

	FString BuildCSVHeader(const FCSVHeader& H)
	{
		FString Out;
		Out += FString::Printf(TEXT("# ue-mcp recording v%d | id=%s | sample_hz=%d | seed=%lld\n"),
			kFormatVersion, *H.RecordingId, H.SampleHz, static_cast<long long>(H.RngSeed));
		Out += TEXT("frame,time,dt,pos_x,pos_y,pos_z,rot_yaw,rot_pitch,rot_roll,vel_x,vel_y,vel_z,speed2d,montage");
		for (const FActionSpec& A : H.Actions)
		{
			switch (A.ValueType)
			{
			case EActionValueType::Boolean:
			case EActionValueType::Axis1D:
				Out += FString::Printf(TEXT(",%s"), *A.Name);
				break;
			case EActionValueType::Axis2D:
				Out += FString::Printf(TEXT(",%s_x,%s_y"), *A.Name, *A.Name);
				break;
			case EActionValueType::Axis3D:
				Out += FString::Printf(TEXT(",%s_x,%s_y,%s_z"), *A.Name, *A.Name, *A.Name);
				break;
			}
		}
		for (const FTrackedValueSpec& T : H.TrackedValues)
		{
			Out += FString::Printf(TEXT(",t:%s"), *T.Path);
		}
		// Perf columns (item 4a) sit before the free-form event column so a naive
		// comma split still lands them correctly even if an event field is quoted.
		Out += TEXT(",game_ms,render_ms,gpu_ms,mem_mb");
		Out += TEXT(",event\n");
		return Out;
	}

	void AppendCSVRow(FString& Body, const FCSVRow& Row, const FCSVHeader& H)
	{
		Body += FString::Printf(TEXT("%llu,%.4f,%.4f,%.1f,%.1f,%.1f,%.2f,%.2f,%.2f,%.1f,%.1f,%.1f,%.1f,%s"),
			static_cast<unsigned long long>(Row.Frame),
			Row.Time, Row.Dt,
			Row.PawnLocation.X, Row.PawnLocation.Y, Row.PawnLocation.Z,
			Row.PawnRotation.Yaw, Row.PawnRotation.Pitch, Row.PawnRotation.Roll,
			Row.PawnVelocity.X, Row.PawnVelocity.Y, Row.PawnVelocity.Z,
			Row.Speed2D,
			Row.MontageSection.IsEmpty() ? TEXT("") : *CSVEscape(Row.MontageSection));

		for (const FActionSpec& A : H.Actions)
		{
			const FVector* V = Row.ActionValues.Find(A.Name);
			FVector Val = V ? *V : FVector::ZeroVector;
			switch (A.ValueType)
			{
			case EActionValueType::Boolean:
				Body += FString::Printf(TEXT(",%.0f"), Val.X);
				break;
			case EActionValueType::Axis1D:
				Body += FString::Printf(TEXT(",%.3f"), Val.X);
				break;
			case EActionValueType::Axis2D:
				Body += FString::Printf(TEXT(",%.3f,%.3f"), Val.X, Val.Y);
				break;
			case EActionValueType::Axis3D:
				Body += FString::Printf(TEXT(",%.3f,%.3f,%.3f"), Val.X, Val.Y, Val.Z);
				break;
			}
		}

		for (const FTrackedValueSpec& T : H.TrackedValues)
		{
			const double* DV = Row.TrackedValues.Find(T.Path);
			Body += FString::Printf(TEXT(",%.6f"), DV ? *DV : 0.0);
		}

		Body += FString::Printf(TEXT(",%.3f,%.3f,%.3f,%.1f"),
			Row.GameMs, Row.RenderMs, Row.GpuMs, Row.MemMB);

		FString Events = FString::Join(Row.EdgeEvents, TEXT("|"));
		Body += FString::Printf(TEXT(",%s\n"), *CSVEscape(Events));
	}

	bool SaveCSV(const FString& Path, const FString& HeaderAndBody, FString& OutError)
	{
		if (!FFileHelper::SaveStringToFile(HeaderAndBody, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("CSV write failed: %s"), *Path);
			return false;
		}
		return true;
	}

	// ── tracked.jsonl ────────────────────────────────────────────────────

	bool SaveTrackedActorsJSONL(const FString& Path, const TArray<FTrackedActorRow>& Rows, FString& OutError)
	{
		FString Buf;
		Buf.Reserve(Rows.Num() * 96);
		for (const FTrackedActorRow& Row : Rows)
		{
			TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetNumberField(TEXT("frame"), static_cast<double>(Row.Frame));
			O->SetNumberField(TEXT("time"), Row.Time);
			TSharedRef<FJsonObject> Actors = MakeShared<FJsonObject>();
			for (const TPair<FString, FActorState>& KV : Row.Actors)
			{
				TSharedRef<FJsonObject> A = MakeShared<FJsonObject>();
				A->SetBoolField(TEXT("resolved"), KV.Value.bResolved);
				if (KV.Value.bResolved)
				{
					TArray<TSharedPtr<FJsonValue>> Pos;
					Pos.Add(MakeShared<FJsonValueNumber>(KV.Value.Location.X));
					Pos.Add(MakeShared<FJsonValueNumber>(KV.Value.Location.Y));
					Pos.Add(MakeShared<FJsonValueNumber>(KV.Value.Location.Z));
					A->SetArrayField(TEXT("pos"), Pos);
					TArray<TSharedPtr<FJsonValue>> Rot;
					Rot.Add(MakeShared<FJsonValueNumber>(KV.Value.Rotation.Yaw));
					Rot.Add(MakeShared<FJsonValueNumber>(KV.Value.Rotation.Pitch));
					Rot.Add(MakeShared<FJsonValueNumber>(KV.Value.Rotation.Roll));
					A->SetArrayField(TEXT("rot"), Rot);
					TArray<TSharedPtr<FJsonValue>> Vel;
					Vel.Add(MakeShared<FJsonValueNumber>(KV.Value.Velocity.X));
					Vel.Add(MakeShared<FJsonValueNumber>(KV.Value.Velocity.Y));
					Vel.Add(MakeShared<FJsonValueNumber>(KV.Value.Velocity.Z));
					A->SetArrayField(TEXT("vel"), Vel);
				}
				Actors->SetObjectField(KV.Key, A);
			}
			O->SetObjectField(TEXT("actors"), Actors);
			Buf += WriteJsonToStringCondensed(O);
			Buf += TEXT("\n");
		}
		if (!FFileHelper::SaveStringToFile(Buf, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("write failed: %s"), *Path);
			return false;
		}
		return true;
	}

	bool LoadTrackedActorsJSONL(const FString& Path, TArray<FTrackedActorRow>& OutRows, FString& OutError)
	{
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *Path))
		{
			OutError = FString::Printf(TEXT("read failed: %s"), *Path);
			return false;
		}
		TArray<FString> Lines;
		Raw.ParseIntoArrayLines(Lines, false);
		for (const FString& L : Lines)
		{
			if (L.IsEmpty()) continue;
			TSharedPtr<FJsonObject> Obj;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(L);
			if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid()) continue;
			FTrackedActorRow Row;
			double F = 0; Obj->TryGetNumberField(TEXT("frame"), F); Row.Frame = static_cast<uint64>(F);
			Obj->TryGetNumberField(TEXT("time"), Row.Time);
			const TSharedPtr<FJsonObject>* Actors = nullptr;
			if (Obj->TryGetObjectField(TEXT("actors"), Actors) && Actors)
			{
				for (const auto& KV : (*Actors)->Values)
				{
					const TSharedPtr<FJsonObject>* AO = nullptr;
					if (!KV.Value.IsValid() || !KV.Value->TryGetObject(AO) || !AO) continue;
					FActorState S;
					(*AO)->TryGetBoolField(TEXT("resolved"), S.bResolved);
					if (S.bResolved)
					{
						const TArray<TSharedPtr<FJsonValue>>* Pos = nullptr;
						if ((*AO)->TryGetArrayField(TEXT("pos"), Pos) && Pos && Pos->Num() >= 3)
						{
							S.Location = FVector((*Pos)[0]->AsNumber(), (*Pos)[1]->AsNumber(), (*Pos)[2]->AsNumber());
						}
						const TArray<TSharedPtr<FJsonValue>>* Rot = nullptr;
						if ((*AO)->TryGetArrayField(TEXT("rot"), Rot) && Rot && Rot->Num() >= 3)
						{
							S.Rotation = FRotator((*Rot)[1]->AsNumber(), (*Rot)[0]->AsNumber(), (*Rot)[2]->AsNumber());
						}
						const TArray<TSharedPtr<FJsonValue>>* Vel = nullptr;
						if ((*AO)->TryGetArrayField(TEXT("vel"), Vel) && Vel && Vel->Num() >= 3)
						{
							S.Velocity = FVector((*Vel)[0]->AsNumber(), (*Vel)[1]->AsNumber(), (*Vel)[2]->AsNumber());
						}
					}
					Row.Actors.Add(FString(*KV.Key), S);
				}
			}
			OutRows.Add(Row);
		}
		return true;
	}

	// ── Recording-directory helpers ──────────────────────────────────────

	FString DefaultRecordingsRoot()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()) / TEXT("MCPRecordings");
	}

	FString MakeRecordingId(const FString& Override)
	{
		if (!Override.IsEmpty()) return Override;
		const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"));
		const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(4).ToLower();
		return FString::Printf(TEXT("recording-%s-%s"), *Stamp, *Suffix);
	}

	FString MakeRecordingDir(const FString& Root, const FString& Id)
	{
		const FString Base = Root.IsEmpty() ? DefaultRecordingsRoot() : Root;
		return Base / Id;
	}

	AActor* FindActorById(UWorld* World, const FString& Id)
	{
		if (!World || Id.IsEmpty()) return nullptr;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* A = *It;
			if (!A) continue;
			if (A->GetName() == Id) return A;
			if (A->GetActorLabel() == Id) return A;
			const UClass* C = A->GetClass();
			if (C && (C->GetName() == Id || C->GetPathName() == Id)) return A;
			if (A->GetPathName().EndsWith(Id)) return A;
		}
		return nullptr;
	}
}
