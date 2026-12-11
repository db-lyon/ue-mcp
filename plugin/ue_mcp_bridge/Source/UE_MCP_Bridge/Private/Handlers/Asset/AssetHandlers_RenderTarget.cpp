#include "AssetHandlers.h"

#include "Engine/TextureRenderTarget2D.h"
#include "Factories/TextureRenderTargetFactoryNew.h"
#include "HandlerAssetCreate.h"
#include "HandlerUtils.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "PixelFormat.h"
#include "TextureResource.h"
#include "UObject/Package.h"

namespace
{
	constexpr int32 DefaultRenderTargetSize = 512;
	// UTextureRenderTarget2D::PostEditChangeProperty clamps to 8192, so anything
	// larger would be silently shrunk the first time the asset is edited in the
	// editor. Reject it up front instead.
	constexpr int32 MaxRenderTargetSize = 8192;

	struct FRenderTargetFormatEntry
	{
		const TCHAR* Name;
		ETextureRenderTargetFormat Format;
	};

	// The subset of ETextureRenderTargetFormat the editor exposes on a
	// TextureRenderTarget2D, in enum order. Single source of truth for both
	// parsing the `format` parameter and reporting it back.
	const FRenderTargetFormatEntry RenderTargetFormats[] = {
		{TEXT("R8"), RTF_R8},
		{TEXT("RG8"), RTF_RG8},
		{TEXT("RGBA8"), RTF_RGBA8},
		{TEXT("RGBA8_SRGB"), RTF_RGBA8_SRGB},
		{TEXT("R16F"), RTF_R16f},
		{TEXT("RG16F"), RTF_RG16f},
		{TEXT("RGBA16F"), RTF_RGBA16f},
		{TEXT("R32F"), RTF_R32f},
		{TEXT("RG32F"), RTF_RG32f},
		{TEXT("RGBA32F"), RTF_RGBA32f},
		{TEXT("RGB10A2"), RTF_RGB10A2},
	};

	bool TryParseRenderTargetFormat(const FString& Value, ETextureRenderTargetFormat& OutFormat)
	{
		for (const FRenderTargetFormatEntry& Entry : RenderTargetFormats)
		{
			if (Value.Equals(Entry.Name, ESearchCase::IgnoreCase))
			{
				OutFormat = Entry.Format;
				return true;
			}
		}
		return false;
	}

	FString RenderTargetFormatToString(ETextureRenderTargetFormat Format)
	{
		for (const FRenderTargetFormatEntry& Entry : RenderTargetFormats)
		{
			if (Entry.Format == Format) return Entry.Name;
		}
		return TEXT("UNKNOWN");
	}

	FString RenderTargetFormatList()
	{
		TArray<FString> Names;
		for (const FRenderTargetFormatEntry& Entry : RenderTargetFormats) Names.Add(Entry.Name);
		return FString::Join(Names, TEXT(", "));
	}

	/** Full settings readback so callers never need a second round trip to
	 *  learn what the asset actually ended up with. */
	TSharedPtr<FJsonValue> MakeRenderTargetResult(UTextureRenderTarget2D* RenderTarget, bool bCreated)
	{
		auto Result = MCPSuccess();
		if (bCreated)
		{
			MCPSetCreated(Result);
			MCPSetDeleteAssetRollback(Result, RenderTarget->GetPathName());
		}
		else
		{
			MCPSetExisted(Result);
		}
		Result->SetStringField(TEXT("assetPath"), RenderTarget->GetPathName());
		Result->SetStringField(TEXT("path"), RenderTarget->GetPathName());
		Result->SetStringField(TEXT("name"), RenderTarget->GetName());
		Result->SetStringField(TEXT("packagePath"), FPackageName::GetLongPackagePath(RenderTarget->GetOutermost()->GetName()));
		Result->SetNumberField(TEXT("width"), RenderTarget->SizeX);
		Result->SetNumberField(TEXT("height"), RenderTarget->SizeY);
		Result->SetStringField(TEXT("format"), RenderTargetFormatToString(RenderTarget->RenderTargetFormat));

		TSharedPtr<FJsonObject> ColorObject = MakeShared<FJsonObject>();
		ColorObject->SetNumberField(TEXT("r"), RenderTarget->ClearColor.R);
		ColorObject->SetNumberField(TEXT("g"), RenderTarget->ClearColor.G);
		ColorObject->SetNumberField(TEXT("b"), RenderTarget->ClearColor.B);
		ColorObject->SetNumberField(TEXT("a"), RenderTarget->ClearColor.A);
		Result->SetObjectField(TEXT("clearColor"), ColorObject);

		Result->SetBoolField(TEXT("generateMips"), RenderTarget->bAutoGenerateMips != 0);
		Result->SetNumberField(TEXT("targetGamma"), RenderTarget->TargetGamma);
		return MCPResult(Result);
	}

	bool TryReadColor(const TSharedPtr<FJsonObject>& Params, FLinearColor& OutColor, FString& OutError)
	{
		if (!HasParam(Params, TEXT("clearColor")))
		{
			return true;
		}

		const TSharedPtr<FJsonObject>* ColorObject = nullptr;
		if (!TryGetObjectParam(Params, TEXT("clearColor"), ColorObject) || !ColorObject || !ColorObject->IsValid())
		{
			OutError = TEXT("clearColor must be an object with numeric r, g, b, and a channels");
			return false;
		}

		double R = 0.0;
		double G = 0.0;
		double B = 0.0;
		double A = 0.0;
		(*ColorObject)->TryGetNumberField(TEXT("r"), R);
		(*ColorObject)->TryGetNumberField(TEXT("g"), G);
		(*ColorObject)->TryGetNumberField(TEXT("b"), B);
		(*ColorObject)->TryGetNumberField(TEXT("a"), A);
		if (!FMath::IsFinite(R) || !FMath::IsFinite(G) || !FMath::IsFinite(B) || !FMath::IsFinite(A))
		{
			OutError = TEXT("clearColor channels must be finite numbers");
			return false;
		}
		OutColor = FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		return true;
	}
}

TSharedPtr<FJsonValue> FAssetHandlers::CreateRenderTarget2D(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Error = RequireString(Params, TEXT("name"), Name)) return Error;
	// Every parameter is read before anything can fail (#1057).
	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game"));
	const int32 Width = OptionalInt(Params, TEXT("width"), DefaultRenderTargetSize);
	const int32 Height = OptionalInt(Params, TEXT("height"), DefaultRenderTargetSize);
	FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));
	const FString Format = OptionalString(Params, TEXT("format"), TEXT("RGBA8_SRGB"));
	FLinearColor ClearColor = FLinearColor::Transparent;
	FString ColorError;
	const bool bColorOk = TryReadColor(Params, ClearColor, ColorError);
	const bool bGenerateMips = OptionalBool(Params, TEXT("generateMips"), false);
	const double TargetGamma = OptionalNumber(Params, TEXT("targetGamma"), 0.0);

	Name.TrimStartAndEndInline();
	if (Name.IsEmpty() || Name.Contains(TEXT("/")) || Name.Contains(TEXT(".")))
	{
		return MCPError(TEXT("name must be a non-empty Unreal asset name without '/' or '.'"));
	}

	PackagePath.TrimStartAndEndInline();
	while (PackagePath.EndsWith(TEXT("/"))) PackagePath.LeftChopInline(1);
	if (!FPackageName::IsValidLongPackageName(PackagePath, true))
	{
		return MCPError(FString::Printf(TEXT("Invalid packagePath: %s"), *PackagePath));
	}
	const FString LowerPackagePath = PackagePath.ToLower();
	if (LowerPackagePath == TEXT("/engine") || LowerPackagePath.StartsWith(TEXT("/engine/")) ||
		LowerPackagePath == TEXT("/script") || LowerPackagePath.StartsWith(TEXT("/script/")) ||
		LowerPackagePath == TEXT("/memory") || LowerPackagePath.StartsWith(TEXT("/memory/")) ||
		LowerPackagePath == TEXT("/temp") || LowerPackagePath.StartsWith(TEXT("/temp/")))
	{
		return MCPError(FString::Printf(TEXT("Refusing to create an asset in protected mount: %s. This cannot be overridden; create it under /Game or a plugin content folder."), *PackagePath));
	}

	if (Width < 1 || Width > MaxRenderTargetSize || Height < 1 || Height > MaxRenderTargetSize)
	{
		return MCPError(FString::Printf(TEXT("width and height must be between 1 and %d"), MaxRenderTargetSize));
	}

	OnConflict.ToLowerInline();
	if (OnConflict != TEXT("skip") && OnConflict != TEXT("error"))
	{
		return MCPError(TEXT("onConflict must be 'skip' or 'error'"));
	}

	ETextureRenderTargetFormat RenderTargetFormat = RTF_RGBA8_SRGB;
	if (!TryParseRenderTargetFormat(Format, RenderTargetFormat))
	{
		return MCPError(FString::Printf(TEXT("format must be one of %s"), *RenderTargetFormatList()));
	}

	if (!bColorOk) return MCPError(ColorError);
	if (!FMath::IsFinite(TargetGamma) || TargetGamma < 0.0)
	{
		return MCPError(TEXT("targetGamma must be a finite number greater than or equal to 0"));
	}

	const FString PackageName = PackagePath + TEXT("/") + Name;
	if (!FPackageName::IsValidLongPackageName(PackageName, true))
	{
		return MCPError(FString::Printf(TEXT("Invalid render target package name: %s"), *PackageName));
	}

	// Probe first so the idempotent hit can report the settings of the asset
	// that is already on disk instead of the lean "existed" record.
	const FString ObjectPath = PackageName + TEXT(".") + Name;
	if (UObject* ExistingObject = MCPLoadAssetObject(ObjectPath))
	{
		if (OnConflict == TEXT("error"))
		{
			return MCPError(FString::Printf(TEXT("TextureRenderTarget2D '%s' already exists"), *ObjectPath));
		}
		UTextureRenderTarget2D* ExistingRenderTarget = Cast<UTextureRenderTarget2D>(ExistingObject);
		if (!ExistingRenderTarget)
		{
			return MCPError(FString::Printf(TEXT("Asset '%s' exists but is not a TextureRenderTarget2D"), *ObjectPath));
		}
		return MakeRenderTargetResult(ExistingRenderTarget, false);
	}

	// Go through the editor factory rather than a bare NewObject so the asset
	// is registered, dirtied and finalised exactly the way the content browser
	// would do it.
	UTextureRenderTargetFactoryNew* Factory = NewObject<UTextureRenderTargetFactoryNew>();
	Factory->Width = Width;
	Factory->Height = Height;

	auto Created = MCPCreateAssetIdempotent<UTextureRenderTarget2D>(
		Name, PackagePath, OnConflict, TEXT("TextureRenderTarget2D"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;

	UTextureRenderTarget2D* RenderTarget = Created.Asset;
	RenderTarget->RenderTargetFormat = RenderTargetFormat;
	RenderTarget->ClearColor = ClearColor;
	RenderTarget->bAutoGenerateMips = bGenerateMips;
	RenderTarget->TargetGamma = static_cast<float>(TargetGamma);
	// InitAutoFormat derives the pixel format from RenderTargetFormat and
	// recreates the resource, so every setting above has to be in place first.
	RenderTarget->InitAutoFormat(Width, Height);

	FString SaveReason;
	if (!SaveAssetPackageChecked(RenderTarget, SaveReason))
	{
		return MCPError(FString::Printf(TEXT("Created TextureRenderTarget2D '%s' but failed to save its package: %s"), *ObjectPath, *SaveReason));
	}

	return MakeRenderTargetResult(RenderTarget, true);
}

// ─────────────────────────────────────────────────────────────
// read_render_target (#1896): a render target's GPU pixels as signed floats,
// summarised per channel, with exact values at chosen points. Reads the live
// resource, so it sees what a running PIE session last drew into it.
// ─────────────────────────────────────────────────────────────
namespace MCPRenderTargetRead
{
	float Channel(const FLinearColor& C, TCHAR Name)
	{
		switch (Name)
		{
		case TEXT('r'): return C.R;
		case TEXT('g'): return C.G;
		case TEXT('b'): return C.B;
		default: return C.A;
		}
	}
}

TSharedPtr<FJsonValue> FAssetHandlers::ReadRenderTarget(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("rgbaChannels"), TEXT("region"), TEXT("stride"), TEXT("points") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const FString Channels = OptionalString(Params, TEXT("rgbaChannels"), TEXT("rgba")).ToLower();
	const int32 Stride = OptionalInt(Params, TEXT("stride"), 1);
	for (const TCHAR C : Channels)
	{
		if (C != TEXT('r') && C != TEXT('g') && C != TEXT('b') && C != TEXT('a'))
			return MCPError(FString::Printf(TEXT("rgbaChannels must be letters from 'rgba', not '%s'"), *Channels));
	}
	if (Channels.IsEmpty()) return MCPError(TEXT("channels must name at least one of r, g, b, a"));
	if (Stride < 1 || Stride > 1024) return MCPError(TEXT("stride must be from 1 to 1024"));

	UTextureRenderTarget2D* RenderTarget = LoadAssetByPath<UTextureRenderTarget2D>(AssetPath);
	if (!RenderTarget) RenderTarget = FindObject<UTextureRenderTarget2D>(nullptr, *AssetPath);
	if (!RenderTarget) return MCPError(FString::Printf(TEXT("TextureRenderTarget2D not found: %s (an asset path, or the object path of a transient target made at runtime)"), *AssetPath));

	const int32 Width = RenderTarget->SizeX;
	const int32 Height = RenderTarget->SizeY;
	FIntRect Rect(0, 0, Width, Height);
	const TSharedPtr<FJsonObject>* RegionObject = nullptr;
	if (TryGetObjectParam(Params, TEXT("region"), RegionObject) && RegionObject && RegionObject->IsValid())
	{
		double X = 0, Y = 0, W = Width, H = Height;
		(*RegionObject)->TryGetNumberField(TEXT("x"), X);
		(*RegionObject)->TryGetNumberField(TEXT("y"), Y);
		(*RegionObject)->TryGetNumberField(TEXT("width"), W);
		(*RegionObject)->TryGetNumberField(TEXT("height"), H);
		Rect = FIntRect((int32)X, (int32)Y, (int32)(X + W), (int32)(Y + H));
		if (Rect.Min.X < 0 || Rect.Min.Y < 0 || Rect.Max.X > Width || Rect.Max.Y > Height || Rect.Width() <= 0 || Rect.Height() <= 0)
		{
			return MCPError(FString::Printf(TEXT("region {x,y,width,height} must lie inside the %dx%d target"), Width, Height));
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), RenderTarget->GetPathName());
	Result->SetNumberField(TEXT("width"), Width);
	Result->SetNumberField(TEXT("height"), Height);
	Result->SetStringField(TEXT("format"), RenderTargetFormatToString(RenderTarget->RenderTargetFormat));
	Result->SetStringField(TEXT("pixelFormat"), GPixelFormats[RenderTarget->GetFormat()].Name);
	Result->SetNumberField(TEXT("targetGamma"), RenderTarget->TargetGamma);

	FTextureRenderTargetResource* Resource = RenderTarget->GameThread_GetRenderTargetResource();
	if (!Resource || !FApp::CanEverRender())
	{
		Result->SetBoolField(TEXT("pixelsRead"), false);
		Result->SetStringField(TEXT("note"), TEXT("This editor has no GPU resource for the target (it runs without rendering), so only its size and format are reported."));
		return MCPResult(Result);
	}

	TArray<FLinearColor> Pixels;
	FReadSurfaceDataFlags Flags(RCM_MinMax, CubeFace_MAX);
	Flags.SetLinearToGamma(false);
	if (!Resource->ReadLinearColorPixels(Pixels, Flags, Rect) || Pixels.Num() != Rect.Area())
	{
		return MCPError(FString::Printf(TEXT("Failed to read pixels back from '%s'"), *RenderTarget->GetPathName()));
	}

	struct FStats { double Min = TNumericLimits<double>::Max(); double Max = TNumericLimits<double>::Lowest(); double Sum = 0; int32 Negative = 0; int32 NonZero = 0; int32 NonFinite = 0; };
	TArray<FStats> Stats;
	Stats.SetNum(Channels.Len());
	int32 Samples = 0;
	for (int32 Y = 0; Y < Rect.Height(); Y += Stride)
	{
		for (int32 X = 0; X < Rect.Width(); X += Stride)
		{
			const FLinearColor& P = Pixels[Y * Rect.Width() + X];
			++Samples;
			for (int32 I = 0; I < Channels.Len(); ++I)
			{
				const double V = MCPRenderTargetRead::Channel(P, Channels[I]);
				FStats& S = Stats[I];
				if (!FMath::IsFinite(V)) { ++S.NonFinite; continue; }
				S.Min = FMath::Min(S.Min, V);
				S.Max = FMath::Max(S.Max, V);
				S.Sum += V;
				S.Negative += V < 0 ? 1 : 0;
				S.NonZero += V != 0 ? 1 : 0;
			}
		}
	}
	auto ChannelStats = MakeShared<FJsonObject>();
	for (int32 I = 0; I < Channels.Len(); ++I)
	{
		const FStats& S = Stats[I];
		const int32 Finite = Samples - S.NonFinite;
		auto O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("min"), Finite > 0 ? S.Min : 0.0);
		O->SetNumberField(TEXT("max"), Finite > 0 ? S.Max : 0.0);
		O->SetNumberField(TEXT("mean"), Finite > 0 ? S.Sum / Finite : 0.0);
		O->SetNumberField(TEXT("negativeCount"), S.Negative);
		O->SetNumberField(TEXT("nonZeroCount"), S.NonZero);
		O->SetNumberField(TEXT("nonFiniteCount"), S.NonFinite);
		ChannelStats->SetObjectField(FString::Chr(Channels[I]), O);
	}
	auto RegionOut = MakeShared<FJsonObject>();
	RegionOut->SetNumberField(TEXT("x"), Rect.Min.X);
	RegionOut->SetNumberField(TEXT("y"), Rect.Min.Y);
	RegionOut->SetNumberField(TEXT("width"), Rect.Width());
	RegionOut->SetNumberField(TEXT("height"), Rect.Height());
	Result->SetBoolField(TEXT("pixelsRead"), true);
	Result->SetObjectField(TEXT("region"), RegionOut);
	Result->SetNumberField(TEXT("sampleCount"), Samples);
	Result->SetNumberField(TEXT("stride"), Stride);
	Result->SetObjectField(TEXT("channels"), ChannelStats);

	const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
	if (TryGetArrayParam(Params, TEXT("points"), Points) && Points)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const TSharedPtr<FJsonValue>& Point : *Points)
		{
			const TSharedPtr<FJsonObject>* PointObject = nullptr;
			double X = -1, Y = -1;
			if (!Point.IsValid() || !Point->TryGetObject(PointObject) || !(*PointObject)->TryGetNumberField(TEXT("x"), X) || !(*PointObject)->TryGetNumberField(TEXT("y"), Y))
				return MCPError(TEXT("points must be [{x, y}] in target pixels"));
			const int32 LX = (int32)X - Rect.Min.X;
			const int32 LY = (int32)Y - Rect.Min.Y;
			if (LX < 0 || LY < 0 || LX >= Rect.Width() || LY >= Rect.Height())
				return MCPError(FString::Printf(TEXT("point (%d, %d) lies outside the region read"), (int32)X, (int32)Y));
			const FLinearColor& P = Pixels[LY * Rect.Width() + LX];
			auto O = MakeShared<FJsonObject>();
			O->SetNumberField(TEXT("x"), (int32)X);
			O->SetNumberField(TEXT("y"), (int32)Y);
			for (const TCHAR C : Channels) O->SetNumberField(FString::Chr(C), MCPRenderTargetRead::Channel(P, C));
			Values.Add(MakeShared<FJsonValueObject>(O));
		}
		Result->SetArrayField(TEXT("points"), Values);
	}
	return MCPResult(Result);
}
