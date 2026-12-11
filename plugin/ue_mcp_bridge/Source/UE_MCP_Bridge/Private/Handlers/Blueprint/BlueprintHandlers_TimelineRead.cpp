// #1919: read_timeline, the read side of add_timeline_track. A Timeline's
// settings live on its UTimelineTemplate (outered to the generated class) and
// its keys on the curves each track references, internal or external.

#include "BlueprintHandlers.h"
#include "BlueprintHandlers_Internal.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "Curves/CurveVector.h"
#include "Curves/RichCurve.h"
#include "Engine/Blueprint.h"
#include "Engine/TimelineTemplate.h"
#include "Components/TimelineComponent.h"
#include "UObject/Package.h"

namespace MCPTimelineRead
{
	const TCHAR* InterpModeName(ERichCurveInterpMode Mode)
	{
		switch (Mode)
		{
		case RCIM_Linear: return TEXT("linear");
		case RCIM_Constant: return TEXT("constant");
		case RCIM_Cubic: return TEXT("cubic");
		default: return TEXT("none");
		}
	}

	const TCHAR* TangentModeName(ERichCurveTangentMode Mode)
	{
		switch (Mode)
		{
		case RCTM_Auto: return TEXT("auto");
		case RCTM_User: return TEXT("user");
		case RCTM_Break: return TEXT("break");
		case RCTM_SmartAuto: return TEXT("smartAuto");
		default: return TEXT("none");
		}
	}

	TSharedPtr<FJsonObject> KeyJson(const FRichCurveKey& Key)
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("time"), Key.Time);
		O->SetNumberField(TEXT("value"), Key.Value);
		O->SetStringField(TEXT("interpMode"), InterpModeName(Key.InterpMode));
		O->SetStringField(TEXT("tangentMode"), TangentModeName(Key.TangentMode));
		O->SetNumberField(TEXT("arriveTangent"), Key.ArriveTangent);
		O->SetNumberField(TEXT("leaveTangent"), Key.LeaveTangent);
		return O;
	}

	TArray<TSharedPtr<FJsonValue>> CurveKeys(const FRichCurve& Curve)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FRichCurveKey& Key : Curve.GetConstRefOfKeys()) Out.Add(MakeShared<FJsonValueObject>(KeyJson(Key)));
		return Out;
	}

	/** One track: name, type, the curve it uses and, for an internal curve or
	 *  when asked, its keys. Channels holds one key list per component. */
	TSharedPtr<FJsonObject> TrackJson(const FName Name, const TCHAR* Type, bool bExternal, UCurveBase* Curve,
		const TArray<TPair<FString, const FRichCurve*>>& Channels, bool bIncludeKeys)
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("name"), Name.ToString());
		O->SetStringField(TEXT("type"), Type);
		O->SetBoolField(TEXT("external"), bExternal);
		if (Curve)
		{
			O->SetStringField(TEXT("curve"), Curve->GetPathName());
			float MinTime = 0.f, MaxTime = 0.f;
			Curve->GetTimeRange(MinTime, MaxTime);
			O->SetNumberField(TEXT("minTime"), MinTime);
			O->SetNumberField(TEXT("maxTime"), MaxTime);
		}
		else
		{
			O->SetField(TEXT("curve"), MakeShared<FJsonValueNull>());
		}
		if (Channels.Num() == 1)
		{
			O->SetNumberField(TEXT("keyCount"), Channels[0].Value ? Channels[0].Value->GetNumKeys() : 0);
			if (bIncludeKeys && Channels[0].Value) O->SetArrayField(TEXT("keys"), CurveKeys(*Channels[0].Value));
		}
		else
		{
			TSharedPtr<FJsonObject> ChannelObj = MakeShared<FJsonObject>();
			TSharedPtr<FJsonObject> CountObj = MakeShared<FJsonObject>();
			for (const TPair<FString, const FRichCurve*>& Channel : Channels)
			{
				CountObj->SetNumberField(Channel.Key, Channel.Value ? Channel.Value->GetNumKeys() : 0);
				if (bIncludeKeys && Channel.Value) ChannelObj->SetArrayField(Channel.Key, CurveKeys(*Channel.Value));
			}
			O->SetObjectField(TEXT("keyCount"), CountObj);
			if (bIncludeKeys) O->SetObjectField(TEXT("channels"), ChannelObj);
		}
		return O;
	}

	TSharedPtr<FJsonObject> TimelineJson(UTimelineTemplate* T, bool bIncludeKeys)
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("name"), T->GetVariableName().ToString());
		O->SetStringField(TEXT("templatePath"), T->GetPathName());
		O->SetStringField(TEXT("guid"), T->TimelineGuid.ToString());
		O->SetNumberField(TEXT("length"), T->TimelineLength);
		O->SetStringField(TEXT("lengthMode"), T->LengthMode == TL_LastKeyFrame ? TEXT("lastKeyFrame") : TEXT("timelineLength"));
		O->SetBoolField(TEXT("autoPlay"), T->bAutoPlay != 0);
		O->SetBoolField(TEXT("loop"), T->bLoop != 0);
		O->SetBoolField(TEXT("replicated"), T->bReplicated != 0);
		O->SetBoolField(TEXT("ignoreTimeDilation"), T->bIgnoreTimeDilation != 0);
		const UEnum* TickGroupEnum = StaticEnum<ETickingGroup>();
		O->SetStringField(TEXT("tickGroup"), TickGroupEnum
			? TickGroupEnum->GetNameStringByValue((int64)T->TimelineTickGroup.GetValue())
			: FString::FromInt((int32)T->TimelineTickGroup.GetValue()));

		TArray<TSharedPtr<FJsonValue>> Tracks;
		for (const FTTFloatTrack& Track : T->FloatTracks)
		{
			const FRichCurve* Curve = Track.CurveFloat ? &Track.CurveFloat->FloatCurve : nullptr;
			Tracks.Add(MakeShared<FJsonValueObject>(TrackJson(Track.GetTrackName(), TEXT("float"), Track.bIsExternalCurve, Track.CurveFloat,
				{ TPair<FString, const FRichCurve*>(TEXT("value"), Curve) }, bIncludeKeys)));
		}
		for (const FTTVectorTrack& Track : T->VectorTracks)
		{
			UCurveVector* C = Track.CurveVector;
			Tracks.Add(MakeShared<FJsonValueObject>(TrackJson(Track.GetTrackName(), TEXT("vector"), Track.bIsExternalCurve, C, {
				TPair<FString, const FRichCurve*>(TEXT("x"), C ? &C->FloatCurves[0] : nullptr),
				TPair<FString, const FRichCurve*>(TEXT("y"), C ? &C->FloatCurves[1] : nullptr),
				TPair<FString, const FRichCurve*>(TEXT("z"), C ? &C->FloatCurves[2] : nullptr),
			}, bIncludeKeys)));
		}
		for (const FTTLinearColorTrack& Track : T->LinearColorTracks)
		{
			UCurveLinearColor* C = Track.CurveLinearColor;
			Tracks.Add(MakeShared<FJsonValueObject>(TrackJson(Track.GetTrackName(), TEXT("color"), Track.bIsExternalCurve, C, {
				TPair<FString, const FRichCurve*>(TEXT("r"), C ? &C->FloatCurves[0] : nullptr),
				TPair<FString, const FRichCurve*>(TEXT("g"), C ? &C->FloatCurves[1] : nullptr),
				TPair<FString, const FRichCurve*>(TEXT("b"), C ? &C->FloatCurves[2] : nullptr),
				TPair<FString, const FRichCurve*>(TEXT("a"), C ? &C->FloatCurves[3] : nullptr),
			}, bIncludeKeys)));
		}
		for (const FTTEventTrack& Track : T->EventTracks)
		{
			const FRichCurve* Curve = Track.CurveKeys ? &Track.CurveKeys->FloatCurve : nullptr;
			TSharedPtr<FJsonObject> Row = TrackJson(Track.GetTrackName(), TEXT("event"), Track.bIsExternalCurve, Track.CurveKeys,
				{ TPair<FString, const FRichCurve*>(TEXT("value"), Curve) }, bIncludeKeys);
			Row->SetStringField(TEXT("functionName"), Track.GetFunctionName().ToString());
			Tracks.Add(MakeShared<FJsonValueObject>(Row));
		}
		O->SetNumberField(TEXT("trackCount"), Tracks.Num());
		O->SetArrayField(TEXT("tracks"), Tracks);
		return O;
	}
}

TSharedPtr<FJsonValue> FBlueprintHandlers::ReadTimeline(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const FString TimelineName = OptionalString(Params, TEXT("timelineName"));
	const bool bIncludeKeys = OptionalBool(Params, TEXT("includeKeys"), true);

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint) return BlueprintNotFoundError(AssetPath);

	TArray<FString> Names;
	TArray<TSharedPtr<FJsonValue>> Timelines;
	for (UTimelineTemplate* T : Blueprint->Timelines)
	{
		if (!T) continue;
		const FString Name = T->GetVariableName().ToString();
		Names.Add(Name);
		if (!TimelineName.IsEmpty() && !Name.Equals(TimelineName, ESearchCase::IgnoreCase)) continue;
		Timelines.Add(MakeShared<FJsonValueObject>(MCPTimelineRead::TimelineJson(T, bIncludeKeys)));
	}
	if (!TimelineName.IsEmpty() && Timelines.Num() == 0)
	{
		return MCPError(FString::Printf(TEXT("'%s' has no timeline named '%s'. Timelines: [%s]."),
			*AssetPath, *TimelineName, *FString::Join(Names, TEXT(", "))));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetNumberField(TEXT("count"), Timelines.Num());
	Result->SetArrayField(TEXT("timelines"), Timelines);
	return MCPResult(Result);
}
