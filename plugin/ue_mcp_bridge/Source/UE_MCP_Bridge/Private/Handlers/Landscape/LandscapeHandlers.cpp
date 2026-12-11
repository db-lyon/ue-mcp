#include "LandscapeHandlers.h"
#include "LandscapeHandlers_Splines.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerPagination.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Landscape.h"
#include "LandscapeDataAccess.h"
// #939: FLandscapeEditDataInterface, the same height/weight accessor
// landscape(sculpt) and landscape(paint_layer) write through, so a sample reads
// back exactly what a paint wrote.
#include "LandscapeEdit.h"
#include "LandscapeEditTypes.h"
#include "LandscapeProxy.h"
#include "LandscapeStreamingProxy.h"
#include "LandscapeInfo.h"
#include "LandscapeComponent.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "LandscapeSplineActor.h"
#include "LandscapeSplinesComponent.h"
#include "LandscapeSplineControlPoint.h"
#include "LandscapeSplineSegment.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/SecureHash.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstance.h"
#include "Materials/Material.h"
#include "EditorScriptingUtilities/Public/EditorAssetLibrary.h"
#include "RenderingThread.h"
#include "BridgeRequestContext.h"
#include "Components/PrimitiveComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "LandscapeLayerInfoObject.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"

// Names a freshly created layer info. 5.7 added the setter and deprecated the
// field, and 5.9.0 made the field private, so only older engines write it.
// bInModify stays false: the object is new and has nothing to transact.
static void SetNewLayerInfoName(ULandscapeLayerInfoObject* LayerInfo, const FString& LayerName)
{
#if UE_MCP_HAS_5_7_API
	LayerInfo->SetLayerName(FName(*LayerName), /*bInModify=*/false);
#else
	LayerInfo->LayerName = FName(*LayerName);
#endif
}

// Records a paint layer on the landscape actor so it survives refreshes and reloads. Returns true when it was missing.
static bool PersistLandscapeTargetLayer(ALandscapeProxy* Proxy, FName LayerName, ULandscapeLayerInfoObject* LayerInfo)
{
	ALandscape* Landscape = Proxy ? Proxy->GetLandscapeActor() : nullptr;
	if (!Landscape || !LayerInfo)
	{
		return false;
	}
#if UE_MCP_HAS_5_5_API
	if (Landscape->HasTargetLayer(LayerInfo))
	{
		return false;
	}
	Landscape->Modify();
	Landscape->AddTargetLayer(LayerName, FLandscapeTargetLayerSettings(LayerInfo));
#else
	if (Landscape->EditorLayerSettings.ContainsByPredicate(
			[LayerInfo](const FLandscapeEditorLayerSettings& Settings) { return Settings.LayerInfoObj == LayerInfo; }))
	{
		return false;
	}
	Landscape->Modify();
	Landscape->EditorLayerSettings.Add(FLandscapeEditorLayerSettings(LayerInfo));
#endif
	Landscape->MarkPackageDirty();
	return true;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#if UE_MCP_HAS_5_8_API

namespace
{
	constexpr float HeightCollisionToleranceCm = 0.25f;

	struct FLandscapeHeightCollisionSignature
	{
		ULandscapeHeightfieldCollisionComponent* Collision = nullptr;
		FString ComponentPath;
		int64 RawElementCount = 0;
		int32 ComplexSampleCount = 0;
		int32 CollisionSizeVerts = 0;
		int32 SimpleSampleCount = 0;
		int32 SimpleCollisionSizeVerts = 0;
		FSHAHash RawHash;
		FSHAHash LiveHash;
		FTransform ComponentTransform;
		float RawMinWorldZ = 0.0f;
		float RawMaxWorldZ = 0.0f;
		float LiveMinWorldZ = 0.0f;
		float LiveMaxWorldZ = 0.0f;
	};

	bool ReadCollisionSampleInfo(
		const ULandscapeHeightfieldCollisionComponent* Collision,
		ULandscapeHeightfieldCollisionComponent::FCollisionSampleInfo& OutInfo,
		FString& OutError)
	{
		// GetCollisionSampleInfo is public but not LANDSCAPE_API, so calling it
		// from an external plugin compiles and then fails to link. Reproduce its
		// four-line calculation from the reflected size properties instead.
		static const FIntProperty* CollisionSizeQuadsProperty =
			FindFProperty<FIntProperty>(
				ULandscapeHeightfieldCollisionComponent::StaticClass(),
				TEXT("CollisionSizeQuads"));
		static const FIntProperty* SimpleCollisionSizeQuadsProperty =
			FindFProperty<FIntProperty>(
				ULandscapeHeightfieldCollisionComponent::StaticClass(),
				TEXT("SimpleCollisionSizeQuads"));
		if (!CollisionSizeQuadsProperty || !SimpleCollisionSizeQuadsProperty)
		{
			OutError = TEXT("Landscape collision size properties are unavailable");
			return false;
		}

		const int32 CollisionSizeQuads =
			CollisionSizeQuadsProperty->GetPropertyValue_InContainer(Collision);
		const int32 SimpleCollisionSizeQuads =
			SimpleCollisionSizeQuadsProperty->GetPropertyValue_InContainer(Collision);
		if (CollisionSizeQuads <= 0 || SimpleCollisionSizeQuads < 0)
		{
			OutError = FString::Printf(
				TEXT("Invalid landscape collision quad dimensions: complex=%d, simple=%d"),
				CollisionSizeQuads, SimpleCollisionSizeQuads);
			return false;
		}

		OutInfo.CollisionSizeVerts = CollisionSizeQuads + 1;
		OutInfo.SimpleCollisionSizeVerts =
			SimpleCollisionSizeQuads > 0 ? SimpleCollisionSizeQuads + 1 : 0;
		OutInfo.NumSamples = FMath::Square(OutInfo.CollisionSizeVerts);
		OutInfo.NumSimpleSamples = FMath::Square(OutInfo.SimpleCollisionSizeVerts);
		return true;
	}

	bool BuildHeightCollisionSignature(
		TConstArrayView<uint16> RawHeights,
		int32 ComplexSampleCount,
		int32 CollisionSizeVerts,
		int32 SimpleSampleCount,
		int32 SimpleCollisionSizeVerts,
		TConstArrayView<float> LiveWorldHeights,
		const FTransform& ComponentTransform,
		FLandscapeHeightCollisionSignature& OutSignature,
		FString& OutError)
	{
		if (ComplexSampleCount <= 0 || CollisionSizeVerts <= 1 ||
			ComplexSampleCount != CollisionSizeVerts * CollisionSizeVerts)
		{
			OutError = TEXT("Invalid landscape collision sample dimensions");
			return false;
		}
		if (SimpleSampleCount < 0 || SimpleCollisionSizeVerts < 0 ||
			(SimpleSampleCount == 0) != (SimpleCollisionSizeVerts == 0) ||
			(SimpleSampleCount > 0 && SimpleSampleCount != SimpleCollisionSizeVerts * SimpleCollisionSizeVerts))
		{
			OutError = TEXT("Invalid simple landscape collision sample dimensions");
			return false;
		}
		const int32 TotalSampleCount = ComplexSampleCount + SimpleSampleCount;
		if (RawHeights.Num() != TotalSampleCount)
		{
			OutError = FString::Printf(
				TEXT("Raw collision height data has %d element(s), expected %d complex + simple samples"),
				RawHeights.Num(), TotalSampleCount);
			return false;
		}
		if (LiveWorldHeights.Num() != TotalSampleCount)
		{
			OutError = FString::Printf(
				TEXT("Live collision heightfields returned %d sample(s), expected %d"),
				LiveWorldHeights.Num(), TotalSampleCount);
			return false;
		}

		OutSignature.RawElementCount = RawHeights.Num();
		OutSignature.ComplexSampleCount = ComplexSampleCount;
		OutSignature.CollisionSizeVerts = CollisionSizeVerts;
		OutSignature.SimpleSampleCount = SimpleSampleCount;
		OutSignature.SimpleCollisionSizeVerts = SimpleCollisionSizeVerts;
		OutSignature.ComponentTransform = ComponentTransform;
		OutSignature.RawHash = FSHA1::HashBuffer(
			RawHeights.GetData(), static_cast<uint64>(RawHeights.Num()) * sizeof(uint16));

		FSHA1 LiveHasher;
		OutSignature.RawMinWorldZ = TNumericLimits<float>::Max();
		OutSignature.RawMaxWorldZ = TNumericLimits<float>::Lowest();
		OutSignature.LiveMinWorldZ = TNumericLimits<float>::Max();
		OutSignature.LiveMaxWorldZ = TNumericLimits<float>::Lowest();
		for (int32 Index = 0; Index < TotalSampleCount; ++Index)
		{
			const float ExpectedWorldZ = static_cast<float>(ComponentTransform.TransformPosition(
				FVector(0.0, 0.0, LandscapeDataAccess::GetLocalHeight(RawHeights[Index]))).Z);
			const float LiveWorldZ = LiveWorldHeights[Index];
			if (!FMath::IsFinite(ExpectedWorldZ) || !FMath::IsFinite(LiveWorldZ) ||
				!FMath::IsNearlyEqual(ExpectedWorldZ, LiveWorldZ, HeightCollisionToleranceCm))
			{
				OutError = FString::Printf(
					TEXT("Raw/live collision height mismatch at sample %d: raw predicts %.3f cm, live heightfield reports %.3f cm"),
					Index, ExpectedWorldZ, LiveWorldZ);
				return false;
			}

			OutSignature.RawMinWorldZ = FMath::Min(OutSignature.RawMinWorldZ, ExpectedWorldZ);
			OutSignature.RawMaxWorldZ = FMath::Max(OutSignature.RawMaxWorldZ, ExpectedWorldZ);
			OutSignature.LiveMinWorldZ = FMath::Min(OutSignature.LiveMinWorldZ, LiveWorldZ);
			OutSignature.LiveMaxWorldZ = FMath::Max(OutSignature.LiveMaxWorldZ, LiveWorldZ);

			// Hash at 0.1 cm precision. A recreated Chaos heightfield can differ by a
			// tiny floating-point amount while still representing the same uint16
			// source height, but a flattened or shifted field must never compare equal.
			const int64 QuantizedHeight = FMath::RoundToInt64(static_cast<double>(LiveWorldZ) * 10.0);
			LiveHasher.Update(QuantizedHeight);
		}
		OutSignature.LiveHash = LiveHasher.Finalize();
		return true;
	}

	bool CaptureHeightCollisionSignature(
		ULandscapeHeightfieldCollisionComponent* Collision,
		FLandscapeHeightCollisionSignature& OutSignature,
		FString& OutError)
	{
		if (!Collision)
		{
			OutError = TEXT("Landscape collision component is null");
			return false;
		}
		const FBodyInstance* BodyInstance = Collision->GetBodyInstance();
		if (!Collision->IsRegistered() || !Collision->IsPhysicsStateCreated() ||
			!BodyInstance || !BodyInstance->IsValidBodyInstance())
		{
			OutError = FString::Printf(
				TEXT("%s does not have a registered, valid physics body"), *Collision->GetPathName());
			return false;
		}

		ULandscapeHeightfieldCollisionComponent::FCollisionSampleInfo SampleInfo;
		if (!ReadCollisionSampleInfo(Collision, SampleInfo, OutError))
		{
			return false;
		}
		const int64 ExpectedRawElements = static_cast<int64>(SampleInfo.NumSamples) + SampleInfo.NumSimpleSamples;
		const int64 RawElementCount = Collision->CollisionHeightData.GetElementCount();
		if (ExpectedRawElements <= 0 || RawElementCount != ExpectedRawElements)
		{
			OutError = FString::Printf(
				TEXT("%s has %lld raw collision height element(s), expected %lld"),
				*Collision->GetPathName(), RawElementCount, ExpectedRawElements);
			return false;
		}

		TArray<float> LiveWorldHeights;
		LiveWorldHeights.SetNumUninitialized(static_cast<int32>(ExpectedRawElements));
		if (!Collision->FillHeightTile(
			MakeArrayView(LiveWorldHeights.GetData(), SampleInfo.NumSamples),
			0,
			SampleInfo.CollisionSizeVerts))
		{
			OutError = FString::Printf(
				TEXT("%s has no readable live complex collision heightfield"), *Collision->GetPathName());
			return false;
		}
		if (SampleInfo.NumSimpleSamples > 0)
		{
			const FTransform& WorldTransform = Collision->GetComponentTransform();
			for (int32 Y = 0; Y < SampleInfo.SimpleCollisionSizeVerts; ++Y)
			{
				for (int32 X = 0; X < SampleInfo.SimpleCollisionSizeVerts; ++X)
				{
					const TOptional<float> SimpleLocalHeight =
						Collision->GetHeight(X, Y, EHeightfieldSource::Simple);
					if (!SimpleLocalHeight.IsSet())
					{
						OutError = FString::Printf(
							TEXT("%s has no readable live simple collision heightfield"),
							*Collision->GetPathName());
						return false;
					}
					const int32 SampleIndex = SampleInfo.NumSamples +
						Y * SampleInfo.SimpleCollisionSizeVerts + X;
					LiveWorldHeights[SampleIndex] = static_cast<float>(
						WorldTransform.TransformPositionNoScale(
							FVector(0.0, 0.0, SimpleLocalHeight.GetValue())).Z);
				}
			}
		}

		const uint16* RawHeightData = static_cast<const uint16*>(Collision->CollisionHeightData.LockReadOnly());
		if (!RawHeightData)
		{
			Collision->CollisionHeightData.Unlock();
			OutError = FString::Printf(
				TEXT("%s raw collision height data could not be locked"), *Collision->GetPathName());
			return false;
		}

		OutSignature.Collision = Collision;
		OutSignature.ComponentPath = Collision->GetPathName();
		const bool bBuilt = BuildHeightCollisionSignature(
			MakeArrayView(RawHeightData, static_cast<int32>(RawElementCount)),
			SampleInfo.NumSamples,
			SampleInfo.CollisionSizeVerts,
			SampleInfo.NumSimpleSamples,
			SampleInfo.SimpleCollisionSizeVerts,
			LiveWorldHeights,
			Collision->GetComponentTransform(),
			OutSignature,
			OutError);
		Collision->CollisionHeightData.Unlock();
		return bBuilt;
	}

	bool MatchesHeightCollisionSignature(
		const FLandscapeHeightCollisionSignature& Baseline,
		const FLandscapeHeightCollisionSignature& Current,
		FString& OutError)
	{
		if (Baseline.RawElementCount != Current.RawElementCount || Baseline.RawHash != Current.RawHash)
		{
			OutError = FString::Printf(
				TEXT("%s raw collision height data changed"), *Baseline.ComponentPath);
			return false;
		}
		if (Baseline.ComplexSampleCount != Current.ComplexSampleCount ||
			Baseline.CollisionSizeVerts != Current.CollisionSizeVerts ||
			Baseline.SimpleSampleCount != Current.SimpleSampleCount ||
			Baseline.SimpleCollisionSizeVerts != Current.SimpleCollisionSizeVerts ||
			!Baseline.ComponentTransform.Equals(Current.ComponentTransform, 1.e-6f))
		{
			OutError = FString::Printf(
				TEXT("%s collision dimensions or transform changed"), *Baseline.ComponentPath);
			return false;
		}
		if (Baseline.LiveHash != Current.LiveHash ||
			!FMath::IsNearlyEqual(Baseline.LiveMinWorldZ, Current.LiveMinWorldZ, HeightCollisionToleranceCm) ||
			!FMath::IsNearlyEqual(Baseline.LiveMaxWorldZ, Current.LiveMaxWorldZ, HeightCollisionToleranceCm))
		{
			OutError = FString::Printf(
				TEXT("%s live collision heightfield changed (baseline %.3f..%.3f cm, current %.3f..%.3f cm)"),
				*Baseline.ComponentPath,
				Baseline.LiveMinWorldZ, Baseline.LiveMaxWorldZ,
				Current.LiveMinWorldZ, Current.LiveMaxWorldZ);
			return false;
		}
		return true;
	}

	bool ValidateLandscapeCollisionPreflight(
		int32 LandscapeComponents,
		int32 CollisionComponents,
		int32 CapturedHeightComponents,
		int32 PendingLayerUpdateComponents,
		bool bLandscapeLayersUpToDate,
		bool bTextureResourcesReady,
		FString& OutError)
	{
		if (CollisionComponents == 0)
		{
			OutError = TEXT("No registered landscape collision components were available to refresh");
			return false;
		}
		if (CollisionComponents != LandscapeComponents ||
			CapturedHeightComponents != CollisionComponents)
		{
			OutError = FString::Printf(
				TEXT("Loaded proxy coverage is incomplete: %d of %d landscape component(s) have registered, captured collision"),
				CapturedHeightComponents, LandscapeComponents);
			return false;
		}
		if (!bLandscapeLayersUpToDate || PendingLayerUpdateComponents > 0)
		{
			OutError = TEXT("The parent landscape has pending edit-layer updates. A later PreSave could replace collision heights; let the landscape finish updating and validate it before retrying.");
			return false;
		}
		if (!bTextureResourcesReady)
		{
			OutError = TEXT("The parent landscape could not make its texture resources resident");
			return false;
		}
		return true;
	}

	class FScopedLandscapePhysicalMaterialRecreateMode
	{
	public:
		FScopedLandscapePhysicalMaterialRecreateMode()
		{
			Variable = IConsoleManager::Get().FindConsoleVariable(
				TEXT("landscape.ApplyPhysicalMaterialChangesImmediately"));
			if (Variable)
			{
				Variable->Set(0, ECVF_SetByTemp, OverrideTag);
				bEffective = Variable->GetInt() == 0;
			}
		}

		~FScopedLandscapePhysicalMaterialRecreateMode()
		{
			if (Variable)
			{
				Variable->Unset(ECVF_SetByTemp, OverrideTag);
			}
		}

		bool IsValid() const { return Variable != nullptr && bEffective; }

	private:
		static inline const FName OverrideTag = TEXT("UE_MCP_LandscapePhysicalMaterialCollision");
		IConsoleVariable* Variable = nullptr;
		bool bEffective = false;
	};
}

#endif // UE_MCP_HAS_5_8_API

void FLandscapeHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	// Reports parameters its handlers never read (#1057).
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("landscape"));

	// #1057: a handler registered with a spec declares its parameters here and
	// nowhere else; the TS surface for it is generated from a recording of these.
	// The shared spellings are declared once and listed per handler.
	using EType = EMCPParamType;
	const FMCPParamSpec SpecActorLabel = MCPSharedParam::ActorLabel().Describe(TEXT("Landscape actor label, when the level has more than one"));
	const FMCPParamSpec SpecActorPath = MCPSharedParam::ActorPath().Describe(TEXT("Landscape actor object path; wins over actorLabel, which is not unique"));
	const FMCPParamSpec SpecRegion = MCPParam::Optional(TEXT("region"), EType::Object, TEXT("Rectangle {minX, minY, maxX, maxY} in landscape vertex indices, or centimetres with space world. Omit it for the whole landscape"));
	const FMCPParamSpec SpecSpace = MCPParam::Optional(TEXT("space"), EType::String, TEXT("Units of region: quad (vertex indices, default) | world (centimetres)"));
	const FMCPParamSpec SpecCenter = MCPParam::Optional(TEXT("center"), EType::Object, TEXT("Brush centre {x, y} in world space"));
	const FMCPParamSpec SpecRadius = MCPParam::Optional(TEXT("radius"), EType::Number, TEXT("Brush radius in world centimetres (default 500)"));
	const FMCPParamSpec SpecMaxVertices = MCPParam::Optional(TEXT("maxVertices"), EType::Integer, TEXT("Refuse an area covering more than this many vertices"));
	const FMCPParamSpec SpecEditLayer = MCPParam::Optional(TEXT("editLayer"), EType::String, TEXT("Edit layer name"));
	const FMCPParamSpec SpecEditLayerIndex = MCPParam::Optional(TEXT("editLayerIndex"), EType::Integer, TEXT("Edit layer index when editLayer is not given (default 0)"));
	const FMCPParamSpec SpecRollbackMaxVertices = MCPParam::Optional(TEXT("rollbackMaxVertices"), EType::Integer, TEXT("Carry the previous data as a rollback record only up to this many vertices (default 262144 for heights, 524288 for weights)"));
	const FMCPParamSpec SpecArrayEncodingLimit = MCPParam::Optional(TEXT("arrayEncodingLimit"), EType::Integer, TEXT("Return the per-vertex array only up to this many values (default 16384)"));
	const FMCPParamSpec SpecEncoding = MCPParam::Optional(TEXT("encoding"), EType::String, TEXT("array | base64 | auto (default, picks by arrayEncodingLimit)"));
	const FMCPParamSpec SpecPoint = MCPParam::Optional(TEXT("point"), EType::Object, TEXT("World position {x, y}"));
	const FMCPParamSpec SpecX = MCPParam::Optional(TEXT("x"), EType::Number, TEXT("World X of the position"));
	const FMCPParamSpec SpecY = MCPParam::Optional(TEXT("y"), EType::Number, TEXT("World Y of the position"));
	const FMCPParamSpec SpecWorldX = MCPParam::Optional(TEXT("worldX"), EType::Number, TEXT("World X of the position"));
	const FMCPParamSpec SpecWorldY = MCPParam::Optional(TEXT("worldY"), EType::Number, TEXT("World Y of the position"));
	const FMCPParamSpec SpecLayerName = MCPParam::Required(TEXT("layerName"), EType::String, TEXT("Paint layer name"));
	const FMCPParamSpec SpecLandscapeName = MCPParam::Optional(TEXT("landscapeName"), EType::String, TEXT("Internal name of the landscape proxy, when the level has more than one"));
	const FMCPParamSpec SpecHeightmapFormat = MCPParam::Optional(TEXT("format"), EType::String, TEXT("png16 | raw16; inferred from the file extension when omitted"));

	Registry.RegisterHandler(TEXT("get_landscape_info"), &GetLandscapeInfo, {});
	Registry.RegisterHandler(TEXT("list_landscape_layers"), &ListLandscapeLayers, {});
	Registry.RegisterHandler(TEXT("sample_landscape"), &SampleLandscape, {
		SpecX, SpecY, SpecPoint, SpecWorldX, SpecWorldY, SpecActorLabel, SpecActorPath,
		MCPParam::Optional(TEXT("layerName"), EType::String, TEXT("Report this paint layer only")),
		MCPParam::Optional(TEXT("includeLayers"), EType::Boolean, TEXT("Include per-paint-layer weights (default true)")),
	});
	Registry.RegisterHandler(TEXT("list_landscape_splines"), &ListLandscapeSplines, {});
	Registry.RegisterHandler(TEXT("get_landscape_component"), &GetLandscapeComponent, {
		MCPParam::Optional(TEXT("componentIndex"), EType::Integer, TEXT("Index across every landscape component in the level (default 0)")),
	});
	Registry.RegisterHandler(TEXT("set_landscape_material"), &SetLandscapeMaterial, {
		MCPParam::Required(TEXT("materialPath"), EType::String, TEXT("Material or material instance asset path")).Alias(TEXT("path")).Alias(TEXT("assetPath")),
		SpecLandscapeName,
	});
	Registry.RegisterHandler(TEXT("add_landscape_layer_info"), &AddLandscapeLayerInfo, {
		SpecLayerName, SpecLandscapeName,
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Content folder for the LayerInfo asset (default /Game/Landscape/LayerInfos)")),
	});
	Registry.RegisterHandler(TEXT("create_landscape"), &CreateLandscape, {
		MCPParam::Optional(TEXT("location"), EType::Vec3, TEXT("Actor location")),
		MCPParam::Optional(TEXT("scale"), EType::Vec3, TEXT("Actor scale (default 100, 100, 100)")),
		MCPParam::Optional(TEXT("componentCountX"), EType::Integer, TEXT("Components along X (default 8)")),
		MCPParam::Optional(TEXT("componentCountY"), EType::Integer, TEXT("Components along Y (default 8)")),
		MCPParam::Optional(TEXT("subsectionSizeQuads"), EType::Integer, TEXT("7 | 15 | 31 | 63 | 127 | 255 (default 63)")),
		MCPParam::Optional(TEXT("numSubsections"), EType::Integer, TEXT("1 | 2 (default 2)")),
		MCPParam::Optional(TEXT("heightOffset"), EType::Integer, TEXT("Flat uint16 height (default 32768, the actor's own Z)")),
		MCPParam::Optional(TEXT("label"), EType::String, TEXT("Actor label; an existing landscape with this label is reported rather than duplicated")),
	});
	Registry.RegisterHandler(TEXT("create_landscape_layer_info"), &CreateLandscapeLayerInfo, {
		SpecLayerName,
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("LayerInfo asset name (default LI_<layerName>)")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Content folder for the LayerInfo asset (default /Game/Landscape/LayerInfos)")),
		MCPSharedParam::OnConflict(),
		MCPParam::Optional(TEXT("physMaterial"), EType::String, TEXT("PhysicalMaterial asset path")),
		MCPParam::Optional(TEXT("hardness"), EType::Number, TEXT("Layer hardness")),
	}, MCPSpec::ContractExempt(TEXT("Contract values reach CreatePackage before anything is loaded")));
	Registry.RegisterHandler(TEXT("get_landscape_material_usage_summary"), &GetMaterialUsageSummary, {});
	// #733: World Partition landscape streaming-proxy enumeration + spatial lookup.
	Registry.RegisterHandler(TEXT("list_landscape_proxies"), &ListLandscapeProxies, {
		MCPParam::Optional(TEXT("cursor"), EType::String, TEXT("Resume a paged read: pass back the nextCursor from the previous page, unmodified")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Rows on this page (default 200, max 2000)")),
	});
	Registry.RegisterHandler(TEXT("find_landscape_proxy_at"), &FindLandscapeProxyAt, {
		MCPParam::Required(TEXT("worldX"), EType::Number, TEXT("World X of the position")),
		MCPParam::Required(TEXT("worldY"), EType::Number, TEXT("World Y of the position")),
	});
	// The contract's maxActors=0 is refused before any proxy is touched. save is
	// read only to refuse it, so false is its one legal value.
	Registry.RegisterHandlerWithTimeout(TEXT("refresh_landscape_physical_material_collision"), &RefreshPhysicalMaterialCollision, 600.0f, {
		MCPParam::Optional(TEXT("actorLabels"), EType::Array, TEXT("Exact editor labels of loaded LandscapeStreamingProxy actors, 1 to 256")).Items(EType::String),
		MCPParam::Optional(TEXT("guids"), EType::Array, TEXT("Actor GUIDs of loaded LandscapeStreamingProxy actors, 1 to 256")).Items(EType::String),
		MCPParam::Optional(TEXT("bounds"), EType::Object, TEXT("World-space box; proxies intersecting it are refreshed")).WithFields({
			MCPParam::RequiredField(TEXT("min"), EType::Vec3, TEXT("Box minimum")),
			MCPParam::RequiredField(TEXT("max"), EType::Vec3, TEXT("Box maximum")),
		}),
		MCPParam::Optional(TEXT("maxActors"), EType::Integer, TEXT("Refuse more matches than this, 1 to 1024 (default 256)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Saving is not supported; the refresh is in memory only. Omit it or pass false")).Literal(false),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("sculpt_landscape"), &Sculpt, 120.0f, {
		MCPParam::Required(TEXT("center"), EType::Object, TEXT("Brush centre {x, y} in world space")),
		SpecRadius,
		MCPParam::Optional(TEXT("mode"), EType::String, TEXT("raise (default) | lower | flatten")),
		MCPParam::Optional(TEXT("amount"), EType::Number, TEXT("World centimetres to move at full brush strength (default 100)")),
		MCPParam::Optional(TEXT("falloff"), EType::Number, TEXT("Soft edge fraction, 0..1 (default 0.5)")),
		SpecActorLabel, SpecActorPath, SpecEditLayer, SpecEditLayerIndex,
		MCPParam::Optional(TEXT("maxVertices"), EType::Integer, TEXT("Refuse a brush covering more than this many vertices (default 4000000)")),
		SpecRollbackMaxVertices,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("paint_landscape_layer"), &PaintLayer, 120.0f, {
		SpecLayerName,
		MCPParam::Required(TEXT("center"), EType::Object, TEXT("Brush centre {x, y} in world space")),
		SpecRadius,
		MCPParam::Optional(TEXT("strength"), EType::Number, TEXT("Target weight at full brush strength, 0..1 (default 1)")),
		MCPParam::Optional(TEXT("falloff"), EType::Number, TEXT("Soft edge fraction, 0..1 (default 0.5)")),
		SpecActorLabel, SpecActorPath, SpecEditLayer, SpecEditLayerIndex,
		MCPParam::Optional(TEXT("maxVertices"), EType::Integer, TEXT("Refuse a brush covering more than this many vertices (default 4000000)")),
		SpecRollbackMaxVertices,
	});

	// V1 region surface. Three of these names are load-bearing beyond dispatch:
	// set_landscape_height_region, set_landscape_layer_weight_region and
	// set_landscape_holes are the inverse methods the rollback records in
	// LandscapeHandlers_Sculpt.cpp emit, so renaming one here breaks every
	// undo those actions hand back without breaking anything that would show
	// up at the call site.
	Registry.RegisterHandlerWithTimeout(TEXT("get_landscape_height_region"), &GetHeightRegion, 120.0f, {
		SpecActorLabel, SpecActorPath, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecMaxVertices, SpecEditLayer, SpecEditLayerIndex,
		MCPParam::Optional(TEXT("includeHeights"), EType::Boolean, TEXT("Include the per-vertex heights (default true)")),
		SpecEncoding, SpecArrayEncodingLimit,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("set_landscape_height_region"), &SetHeightRegion, 300.0f, {
		SpecActorLabel, SpecActorPath, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecMaxVertices,
		MCPParam::Optional(TEXT("heightsBase64"), EType::String, TEXT("Little-endian uint16 blob, row-major, as get_landscape_height_region returns it")),
		MCPParam::Optional(TEXT("heights"), EType::Array, TEXT("One height per vertex, row-major from (minX, minY)")).Items(EType::Number),
		MCPParam::Optional(TEXT("height"), EType::Number, TEXT("One world Z to fill the region with")),
		MCPParam::Optional(TEXT("rawHeight"), EType::Number, TEXT("One raw uint16 height to fill the region with (32768 = the actor's own Z)")),
		MCPParam::Optional(TEXT("heightSpace"), EType::String, TEXT("raw (uint16, default) | world (centimetres)")),
		SpecEditLayer, SpecEditLayerIndex, SpecRollbackMaxVertices,
	});
	Registry.RegisterHandler(TEXT("get_landscape_height_at_point"), &GetHeightAtPoint, {
		SpecX, SpecY, SpecPoint, SpecWorldX, SpecWorldY, SpecActorLabel, SpecActorPath, SpecEditLayer, SpecEditLayerIndex,
	});
	Registry.RegisterHandler(TEXT("get_landscape_normal_at_point"), &GetNormalAtPoint, {
		SpecX, SpecY, SpecPoint, SpecWorldX, SpecWorldY, SpecActorLabel, SpecActorPath,
	});
	Registry.RegisterHandler(TEXT("get_landscape_slope_at_point"), &GetSlopeAtPoint, {
		SpecX, SpecY, SpecPoint, SpecWorldX, SpecWorldY, SpecActorLabel, SpecActorPath,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("get_landscape_slope_map"), &GetSlopeMap, 120.0f, {
		SpecActorLabel, SpecActorPath, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecMaxVertices,
		MCPParam::Optional(TEXT("includeSlopes"), EType::Boolean, TEXT("Include the per-vertex slope array (default true)")),
		SpecArrayEncodingLimit,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("sculpt_landscape_region"), &SculptRegion, 300.0f, {
		MCPParam::Required(TEXT("operator"), EType::String, TEXT("raise | lower | flatten | smooth | mountain | valley | ridge | plateau | crater | terrace")),
		SpecActorLabel, SpecActorPath, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecMaxVertices,
		MCPParam::Optional(TEXT("amount"), EType::Number, TEXT("World centimetres at full strength (default 500)")),
		MCPParam::Optional(TEXT("strength"), EType::Number, TEXT("How hard the operator blends into what is there, 0..1 (default 1)")),
		MCPParam::Optional(TEXT("falloff"), EType::Number, TEXT("Soft edge fraction, 0..1 (default 0.5)")),
		MCPParam::Optional(TEXT("sharpness"), EType::Number, TEXT("How peaked the dome operators are, 0.1..8 (default 1.5)")),
		MCPParam::Optional(TEXT("shape"), EType::String, TEXT("ellipse (radial falloff, default) | rect (falloff toward the region edges)")),
		MCPParam::Optional(TEXT("targetHeight"), EType::Number, TEXT("World Z that flatten and plateau pull toward")),
		MCPParam::Optional(TEXT("flattenTo"), EType::String, TEXT("mean (default) | center | min | max, when flatten has no targetHeight")),
		MCPParam::Optional(TEXT("iterations"), EType::Integer, TEXT("Smooth passes (default 1)")),
		MCPParam::Optional(TEXT("steps"), EType::Integer, TEXT("Terrace steps across the region's height range (default 8)")),
		MCPParam::Optional(TEXT("ridgeAngle"), EType::Number, TEXT("Degrees the ridge crest runs at (default 0)")),
		MCPParam::Optional(TEXT("rimPosition"), EType::Number, TEXT("Crater rim position as a fraction of the radius, 0.1..0.95 (default 0.75)")),
		MCPParam::Optional(TEXT("rimRatio"), EType::Number, TEXT("Crater rim height as a fraction of the bowl depth (default 0.35)")),
		SpecEditLayer, SpecEditLayerIndex, SpecRollbackMaxVertices,
	});
	// Erosion is O(vertices x iterations) on the game thread, and import and
	// export move whole heightmaps through a codec and the filesystem, so these
	// three get the long budgets. A client that gives up at the default while
	// the editor is still writing leaves a half-applied terrain nobody asked
	// about.
	Registry.RegisterHandlerWithTimeout(TEXT("apply_landscape_erosion"), &ApplyErosion, 600.0f, {
		SpecActorLabel, SpecActorPath,
		MCPParam::Optional(TEXT("erosionType"), EType::String, TEXT("hydraulic (default) | thermal")),
		SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecMaxVertices,
		MCPParam::Optional(TEXT("iterations"), EType::Integer, TEXT("Passes to run (default 20)")),
		MCPParam::Optional(TEXT("maxWork"), EType::Integer, TEXT("Refuse more than this many vertex-iterations (default 40000000)")),
		MCPParam::Optional(TEXT("talusAngle"), EType::Number, TEXT("Thermal: slope in degrees material stops slumping at (default 35)")),
		MCPParam::Optional(TEXT("strength"), EType::Number, TEXT("Thermal: how much of the excess slumps per pass, 0..1 (default 0.5)")),
		MCPParam::Optional(TEXT("rainAmount"), EType::Number, TEXT("Hydraulic: water added per vertex per pass, in world centimetres (default 0.5)")),
		MCPParam::Optional(TEXT("evaporation"), EType::Number, TEXT("Hydraulic: fraction of water lost per pass, 0.01..1 (default 0.5)")),
		MCPParam::Optional(TEXT("sedimentCapacity"), EType::Number, TEXT("Hydraulic: sediment a unit of water can hold (default 0.6)")),
		MCPParam::Optional(TEXT("erosionRate"), EType::Number, TEXT("Hydraulic: how fast under-loaded water cuts in, 0..1 (default 0.3)")),
		MCPParam::Optional(TEXT("depositionRate"), EType::Number, TEXT("Hydraulic: how fast over-loaded water drops sediment, 0..1 (default 0.3)")),
		SpecEditLayer, SpecEditLayerIndex, SpecRollbackMaxVertices,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("import_landscape_heightmap"), &ImportHeightmap, 600.0f, {
		MCPParam::Required(TEXT("filePath"), EType::String, TEXT("Heightmap file to read; a relative path resolves under the project Saved directory")).Alias(TEXT("sourcePath")),
		SpecActorLabel, SpecActorPath, SpecHeightmapFormat, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecMaxVertices,
		MCPParam::Optional(TEXT("width"), EType::Integer, TEXT("Source image width in pixels, required for raw16")),
		MCPParam::Optional(TEXT("height"), EType::Number, TEXT("Source image height in pixels, required for raw16")),
		MCPParam::Optional(TEXT("resample"), EType::Boolean, TEXT("Bilinearly fit an image whose size does not match the region (default false)")),
		MCPParam::Optional(TEXT("minHeight"), EType::Number, TEXT("World Z the image value 0 maps to")),
		MCPParam::Optional(TEXT("maxHeight"), EType::Number, TEXT("World Z the image value 65535 maps to")),
		SpecEditLayer, SpecEditLayerIndex, SpecRollbackMaxVertices,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("export_landscape_heightmap"), &ExportHeightmap, 300.0f, {
		MCPParam::Required(TEXT("filePath"), EType::String, TEXT("Where to write the heightmap; a relative path resolves under the project Saved directory")).Alias(TEXT("outputPath")),
		SpecActorLabel, SpecActorPath, SpecHeightmapFormat, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecMaxVertices, SpecEditLayer, SpecEditLayerIndex,
		MCPParam::Optional(TEXT("overwrite"), EType::Boolean, TEXT("Allow replacing an existing file (default true)")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("analyze_landscape_terrain"), &AnalyzeTerrain, 120.0f, {
		SpecActorLabel, SpecActorPath, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecMaxVertices,
		MCPParam::Optional(TEXT("histogramBins"), EType::Integer, TEXT("Bins in the height histogram, 2..256 (default 16)")),
		MCPParam::Optional(TEXT("slopeThresholdDegrees"), EType::Number, TEXT("At or below this slope a vertex counts as flat (default 10)")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("get_landscape_layer_weight_region"), &GetLayerWeightRegion, 120.0f, {
		SpecLayerName, SpecActorLabel, SpecActorPath, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecMaxVertices, SpecEditLayer, SpecEditLayerIndex,
		MCPParam::Optional(TEXT("includeWeights"), EType::Boolean, TEXT("Include the per-vertex weights (default true)")),
		SpecEncoding, SpecArrayEncodingLimit,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("set_landscape_layer_weight_region"), &SetLayerWeightRegion, 300.0f, {
		SpecLayerName, SpecActorLabel, SpecActorPath, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecMaxVertices,
		MCPParam::Optional(TEXT("weightsBase64"), EType::String, TEXT("One uint8 per vertex, base64, as the getter returns it")),
		MCPParam::Optional(TEXT("weights"), EType::Array, TEXT("One 0..255 weight per vertex, row-major from (minX, minY)")).Items(EType::Number),
		MCPParam::Optional(TEXT("weight"), EType::Number, TEXT("One value to fill the region with; 0..1 is a fraction, above that the raw 0..255")),
		MCPParam::Optional(TEXT("strength"), EType::Number, TEXT("Fill fraction 0..1, used when weight is absent")),
		SpecEditLayer, SpecEditLayerIndex, SpecRollbackMaxVertices,
	});
	Registry.RegisterHandler(TEXT("landscape_layer_exists"), &LayerExists, {
		SpecLayerName, SpecActorLabel, SpecActorPath,
	});
	Registry.RegisterHandler(TEXT("remove_landscape_layer"), &RemoveLayer, {
		SpecLayerName, SpecActorLabel, SpecActorPath,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("get_landscape_holes"), &GetHoles, 120.0f, {
		SpecActorLabel, SpecActorPath, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecX, SpecY, SpecPoint, SpecWorldX, SpecWorldY, SpecMaxVertices,
		MCPParam::Optional(TEXT("includeMask"), EType::Boolean, TEXT("Include the per-vertex hole mask (default true)")),
		SpecArrayEncodingLimit,
		SpecEditLayer, SpecEditLayerIndex,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("set_landscape_holes"), &SetHoles, 300.0f, {
		SpecActorLabel, SpecActorPath, SpecRegion, SpecSpace, SpecCenter, SpecRadius, SpecX, SpecY, SpecPoint, SpecWorldX, SpecWorldY, SpecMaxVertices,
		MCPParam::Optional(TEXT("hole"), EType::Boolean, TEXT("Punch (true, default) or fill (false) the whole target")),
		MCPParam::Optional(TEXT("holes"), EType::Array, TEXT("One boolean per vertex, row-major from (minX, minY)")).Items(EType::Boolean),
		MCPParam::Optional(TEXT("weightsBase64"), EType::String, TEXT("Exact previous visibility weights, one uint8 per vertex, as the rollback record carries them")),
		SpecEditLayer, SpecEditLayerIndex, SpecRollbackMaxVertices,
	});

	// V17 core half: plan a landscape from a real-world heightmap, and convert
	// geographic coordinates into that landscape's world space.
	Registry.RegisterHandlerWithTimeout(TEXT("plan_real_world_landscape"), &PlanRealWorldLandscape, 120.0f, {
		MCPParam::Required(TEXT("minElevationMeters"), EType::Number, TEXT("Real-world elevation the heightmap's low value stands for")),
		MCPParam::Required(TEXT("maxElevationMeters"), EType::Number, TEXT("Real-world elevation the heightmap's high value stands for")),
		MCPParam::Optional(TEXT("realWorldSizeMeters"), EType::Object, TEXT("Ground footprint {x, y} in metres")),
		MCPParam::Optional(TEXT("boundsLatLon"), EType::Object, TEXT("Geographic box {minLat, minLon, maxLat, maxLon} in decimal degrees")),
		MCPParam::Optional(TEXT("sourcePath"), EType::String, TEXT("Heightmap file to measure; a relative path resolves under the project Saved directory")).Alias(TEXT("filePath")),
		SpecHeightmapFormat,
		MCPParam::Optional(TEXT("width"), EType::Integer, TEXT("Source image width in pixels")),
		MCPParam::Optional(TEXT("height"), EType::Number, TEXT("Source image height in pixels")),
		MCPParam::Optional(TEXT("metersPerQuad"), EType::Number, TEXT("Ground distance one quad covers; omit for one vertex per image sample")),
		MCPParam::Optional(TEXT("elevationEncoding"), EType::String, TEXT("full (default) | data (needs sourcePath)")),
		MCPParam::Optional(TEXT("verticalExaggeration"), EType::Number, TEXT("Multiply real elevations by this, 0.01..100 (default 1)")),
		MCPParam::Optional(TEXT("maxComponents"), EType::Integer, TEXT("Reject configurations needing more components than this (default 1024)")),
		MCPParam::Optional(TEXT("location"), EType::Vec3, TEXT("Landscape origin; its Z is where elevation zero lands")),
	});
	Registry.RegisterHandler(TEXT("project_geo_coordinates"), &ProjectGeoCoordinates, {
		MCPParam::Required(TEXT("boundsLatLon"), EType::Object, TEXT("The geographic box the landscape was planned for {minLat, minLon, maxLat, maxLon}")),
		MCPParam::Required(TEXT("points"), EType::Array, TEXT("Entries {lat, lon} to place, or {x, y} to convert back; an optional name is echoed")).Items(EType::Object),
		SpecActorLabel, SpecActorPath,
		MCPParam::Optional(TEXT("northAt"), EType::String, TEXT("Which end of the Y axis is north: minY (default) | maxY")),
		MCPParam::Optional(TEXT("sampleHeight"), EType::Boolean, TEXT("Read the surface height at each projected point (default true)")),
	});
	Registry.RegisterHandler(TEXT("list_landscape_edit_layers"), &ListEditLayers, {
		SpecActorLabel, SpecActorPath,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("merge_landscape_edit_layers"), &MergeEditLayers, 300.0f, {
		SpecActorLabel, SpecActorPath,
		MCPParam::Optional(TEXT("updateNow"), EType::Boolean, TEXT("Run the merge now rather than on the next editor tick (default true)")),
	});

	// Spline authoring, in LandscapeHandlers_Splines.cpp.
	FLandscapeSplineHandlers::RegisterHandlers(Registry);
}

TSharedPtr<FJsonValue> FLandscapeHandlers::GetLandscapeInfo(const TSharedPtr<FJsonObject>& Params)
{
	REQUIRE_EDITOR_WORLD(World);

	// Find landscape proxies in the world
	TArray<TSharedPtr<FJsonValue>> LandscapeArray;
	for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
	{
		ALandscapeProxy* Landscape = *It;
		if (!Landscape) continue;

		TSharedPtr<FJsonObject> LandscapeObj = MakeShared<FJsonObject>();
		LandscapeObj->SetStringField(TEXT("name"), Landscape->GetName());
		LandscapeObj->SetStringField(TEXT("class"), Landscape->GetClass()->GetName());

		// Get component count
		TArray<ULandscapeComponent*> LandscapeComponents;
		Landscape->GetComponents<ULandscapeComponent>(LandscapeComponents);
		LandscapeObj->SetNumberField(TEXT("componentCount"), LandscapeComponents.Num());

		// Get bounds
		FBox Bounds = Landscape->GetComponentsBoundingBox();
		if (Bounds.IsValid)
		{
			TSharedPtr<FJsonObject> BoundsObj = MakeShared<FJsonObject>();
			BoundsObj->SetNumberField(TEXT("minX"), Bounds.Min.X);
			BoundsObj->SetNumberField(TEXT("minY"), Bounds.Min.Y);
			BoundsObj->SetNumberField(TEXT("minZ"), Bounds.Min.Z);
			BoundsObj->SetNumberField(TEXT("maxX"), Bounds.Max.X);
			BoundsObj->SetNumberField(TEXT("maxY"), Bounds.Max.Y);
			BoundsObj->SetNumberField(TEXT("maxZ"), Bounds.Max.Z);

			FVector Size = Bounds.GetSize();
			BoundsObj->SetNumberField(TEXT("sizeX"), Size.X);
			BoundsObj->SetNumberField(TEXT("sizeY"), Size.Y);
			BoundsObj->SetNumberField(TEXT("sizeZ"), Size.Z);
			LandscapeObj->SetObjectField(TEXT("bounds"), BoundsObj);
		}

		// Get location
		FVector Location = Landscape->GetActorLocation();
		LandscapeObj->SetNumberField(TEXT("locationX"), Location.X);
		LandscapeObj->SetNumberField(TEXT("locationY"), Location.Y);
		LandscapeObj->SetNumberField(TEXT("locationZ"), Location.Z);

		LandscapeArray.Add(MakeShared<FJsonValueObject>(LandscapeObj));
	}

	auto Result = MCPSuccess();
	if (LandscapeArray.Num() == 0)
	{
		Result->SetStringField(TEXT("landscape"), TEXT("none"));
	}
	else
	{
		Result->SetArrayField(TEXT("landscapes"), LandscapeArray);
	}

	Result->SetNumberField(TEXT("count"), LandscapeArray.Num());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FLandscapeHandlers::ListLandscapeLayers(const TSharedPtr<FJsonObject>& Params)
{
	REQUIRE_EDITOR_WORLD(World);

	TArray<TSharedPtr<FJsonValue>> LayerArray;
	for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
	{
		ALandscapeProxy* Landscape = *It;
		if (!Landscape) continue;

		ULandscapeInfo* LandscapeInfo = Landscape->GetLandscapeInfo();
		if (LandscapeInfo)
		{
			for (const FLandscapeInfoLayerSettings& LayerSettings : LandscapeInfo->Layers)
			{
				if (LayerSettings.LayerInfoObj)
				{
					TSharedPtr<FJsonObject> LayerObj = MakeShared<FJsonObject>();
					LayerObj->SetStringField(TEXT("name"), LayerSettings.GetLayerName().ToString());
					LayerObj->SetStringField(TEXT("landscapeName"), Landscape->GetName());
					LayerArray.Add(MakeShared<FJsonValueObject>(LayerObj));
				}
			}
		}
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("layers"), LayerArray);
	Result->SetNumberField(TEXT("count"), LayerArray.Num());
	return MCPResult(Result);
}

// landscape(sample): height AND paint-layer weights at a world XY (#939).
//
// The action advertised "Params: x, y" and the handler required an object
// called `point`, so BOTH documented call shapes failed with "Missing 'point'
// parameter" and there was no working call at all. It also never returned a
// single layer weight despite advertising "height/layers", which left reading a
// weight to rendering the weightmap into a render target and reading that back.
//
// Both halves are fixed here. The position is accepted in every shape the
// category already uses (x/y, point{x,y}, worldX/worldY, all named in the
// schema), and the weights come from the same FLandscapeEditDataInterface that
// landscape(paint_layer) writes through, so a sample taken after a paint reads
// back the number that was painted. No edit layer is selected, which is what
// makes the read the MERGED result the renderer and the physics use, rather
// than one layer's contribution to it.
TSharedPtr<FJsonValue> FLandscapeHandlers::SampleLandscape(const TSharedPtr<FJsonObject>& Params)
{
	// Position, in every shape the schema names. `point` may carry a z, which is
	// only ever used as the origin of the confirmation trace: the surface height
	// is what this action answers, so it is never an input to itself.
	double WorldX = 0.0;
	double WorldY = 0.0;
	double TraceOriginZ = 0.0;
	bool bHavePosition = false;

	// Every parameter is read before anything can fail (#1057), so each
	// spelling is read whether or not an earlier one already answered.
	const TSharedPtr<FJsonObject>* PointObj = nullptr;
	const bool bHasPoint = TryGetObjectParam(Params, TEXT("point"), PointObj) && PointObj && PointObj->IsValid();
	const bool bHasX = HasParam(Params, TEXT("x"));
	const bool bHasY = HasParam(Params, TEXT("y"));
	const double ParamX = OptionalNumber(Params, TEXT("x"), 0.0);
	const double ParamY = OptionalNumber(Params, TEXT("y"), 0.0);
	const bool bHasWorldX = HasParam(Params, TEXT("worldX"));
	const bool bHasWorldY = HasParam(Params, TEXT("worldY"));
	const double ParamWorldX = OptionalNumber(Params, TEXT("worldX"), 0.0);
	const double ParamWorldY = OptionalNumber(Params, TEXT("worldY"), 0.0);
	const FString ActorLabel = OptionalString(Params, TEXT("actorLabel"));
	const FString ActorPath = OptionalString(Params, TEXT("actorPath"));
	const bool bIncludeLayers = OptionalBool(Params, TEXT("includeLayers"), true);
	const FString LayerFilter = OptionalString(Params, TEXT("layerName"));

	if (bHasPoint)
	{
		(*PointObj)->TryGetNumberField(TEXT("x"), WorldX);
		(*PointObj)->TryGetNumberField(TEXT("y"), WorldY);
		(*PointObj)->TryGetNumberField(TEXT("z"), TraceOriginZ);
		bHavePosition = true;
	}
	else if (bHasX && bHasY)
	{
		WorldX = ParamX;
		WorldY = ParamY;
		bHavePosition = true;
	}
	else if (bHasWorldX && bHasWorldY)
	{
		// The names landscape(find_proxy_at) takes. A caller moving between the
		// two actions should not have to rename the same two numbers.
		WorldX = ParamWorldX;
		WorldY = ParamWorldY;
		bHavePosition = true;
	}
	if (!bHavePosition)
	{
		return MCPError(TEXT("Missing sample position. Pass x and y, or point {x, y}, or worldX and worldY (all world space)."));
	}

	REQUIRE_EDITOR_WORLD(World);

	// Which landscape. A label picks one explicitly; without one, every proxy in
	// the world contributes its ULandscapeInfo and the point decides between
	// them, because a map with two landscapes has no single right default.
	// #983: actorPath narrows to exactly one proxy when several share a label,
	// which is what a World Partition map full of streaming proxies looks like.
	// Normalised the same way MCPFindActorByPath normalises, so the export-text
	// form (Actor'/Game/...') resolves here exactly as it does on every other
	// action rather than silently matching nothing (#983).
	const FString WantedPath = ActorPath.IsEmpty()
		? FString()
		: FPackageName::ExportTextPathToObjectPath(ActorPath).TrimStartAndEnd();
	TArray<ULandscapeInfo*> Candidates;
	for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
	{
		ALandscapeProxy* Proxy = *It;
		if (!Proxy) continue;
		if (!WantedPath.IsEmpty() && !Proxy->GetPathName().Equals(WantedPath, ESearchCase::IgnoreCase)) continue;
		if (!ActorLabel.IsEmpty() && !Proxy->GetActorLabel().Equals(ActorLabel, ESearchCase::IgnoreCase)) continue;
		ULandscapeInfo* ProxyInfo = Proxy->GetLandscapeInfo();
		if (!ProxyInfo) continue;
		if (Candidates.Contains(ProxyInfo)) continue;
		Candidates.Add(ProxyInfo);
	}
	if (Candidates.Num() == 0)
	{
		if (ActorLabel.IsEmpty() && ActorPath.IsEmpty())
		{
			return MCPError(TEXT("No landscape in the current level. Create one with landscape(create)."));
		}
		return MCPError(FString::Printf(
			TEXT("No landscape actor matched '%s' (nothing with a registered LandscapeInfo matched)"),
			ActorPath.IsEmpty() ? *ActorLabel : *ActorPath));
	}

	// Pick the landscape whose quad extent actually covers the point. With one
	// landscape this is the only candidate and the extent test still reports
	// whether the point is on it, which is the difference between "weight is
	// zero here" and "this position is not on the landscape at all".
	ULandscapeInfo* Info = nullptr;
	FTransform LandscapeToWorld;
	FVector LocalPoint = FVector::ZeroVector;
	FIntRect Extent(0, 0, 0, 0);
	for (ULandscapeInfo* Candidate : Candidates)
	{
		ALandscapeProxy* Reference = Candidate->GetLandscapeProxy();
		if (!Reference) continue;
		FIntRect CandidateExtent;
		if (!Candidate->GetLandscapeExtent(CandidateExtent)) continue;

		const FTransform CandidateTransform = Reference->ActorToWorld();
		const FVector CandidateLocal =
			CandidateTransform.InverseTransformPosition(FVector(WorldX, WorldY, 0.0));
		// RoundToInt32, not RoundToInt: the double overload of the latter
		// returns int64 and would narrow on the way into these.
		const int32 QuadX = FMath::RoundToInt32(CandidateLocal.X);
		const int32 QuadY = FMath::RoundToInt32(CandidateLocal.Y);
		const bool bCovers =
			QuadX >= CandidateExtent.Min.X && QuadX <= CandidateExtent.Max.X &&
			QuadY >= CandidateExtent.Min.Y && QuadY <= CandidateExtent.Max.Y;

		// Remember the first candidate either way, so a point off every
		// landscape still reports which one it was measured against.
		if (!Info || bCovers)
		{
			Info = Candidate;
			LandscapeToWorld = CandidateTransform;
			LocalPoint = CandidateLocal;
			Extent = CandidateExtent;
		}
		if (bCovers) break;
	}
	if (!Info)
	{
		return MCPError(TEXT("Landscape found but its LandscapeInfo has no registered extent yet (are its components loaded?)"));
	}

	ALandscapeProxy* ReferenceProxy = Info->GetLandscapeProxy();
	const int32 QuadX = FMath::RoundToInt32(LocalPoint.X);
	const int32 QuadY = FMath::RoundToInt32(LocalPoint.Y);
	const bool bInBounds =
		QuadX >= Extent.Min.X && QuadX <= Extent.Max.X &&
		QuadY >= Extent.Min.Y && QuadY <= Extent.Max.Y;

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("landscape"), ReferenceProxy ? ReferenceProxy->GetActorLabel() : FString());
	TSharedPtr<FJsonObject> QuadObj = MakeShared<FJsonObject>();
	QuadObj->SetNumberField(TEXT("x"), QuadX);
	QuadObj->SetNumberField(TEXT("y"), QuadY);
	Result->SetObjectField(TEXT("quad"), QuadObj);
	Result->SetBoolField(TEXT("inBounds"), bInBounds);
	TSharedPtr<FJsonObject> ExtentObj = MakeShared<FJsonObject>();
	ExtentObj->SetNumberField(TEXT("minX"), Extent.Min.X);
	ExtentObj->SetNumberField(TEXT("minY"), Extent.Min.Y);
	ExtentObj->SetNumberField(TEXT("maxX"), Extent.Max.X);
	ExtentObj->SetNumberField(TEXT("maxY"), Extent.Max.Y);
	Result->SetObjectField(TEXT("quadExtent"), ExtentObj);

	if (!bInBounds)
	{
		Result->SetBoolField(TEXT("hit"), false);
		Result->SetStringField(TEXT("reason"),
			TEXT("The world position is outside this landscape's loaded quad extent, so height and weights would both read as zero rather than as measurements. On a World Partition map check landscape(find_proxy_at) first."));
		return MCPResult(Result);
	}

	// One edit-data interface for the height and every layer, with no edit layer
	// selected so the read is the merged result rather than one layer's own
	// contribution to it.
	FLandscapeEditDataInterface EditData(Info);

	uint16 RawHeight = 0;
	{
		int32 X1 = QuadX, Y1 = QuadY, X2 = QuadX, Y2 = QuadY;
		// GetHeightData rewrites the rect with the range it could actually
		// serve, so an unloaded component comes back as an inverted rect rather
		// than as a zero sample that reads like real data.
		EditData.GetHeightData(X1, Y1, X2, Y2, &RawHeight, 0);
		if (X2 < X1 || Y2 < Y1)
		{
			Result->SetBoolField(TEXT("hit"), false);
			Result->SetStringField(TEXT("reason"),
				TEXT("No landscape height data at this position (the covering component is not loaded). Pin it with level(load_actor_descs) first."));
			return MCPResult(Result);
		}
	}

	const double LocalHeight = LandscapeDataAccess::GetLocalHeight(RawHeight);
	const FVector SurfaceWorld = LandscapeToWorld.TransformPosition(
		FVector(static_cast<double>(QuadX), static_cast<double>(QuadY), static_cast<double>(LocalHeight)));

	Result->SetBoolField(TEXT("hit"), true);
	Result->SetNumberField(TEXT("height"), SurfaceWorld.Z);
	Result->SetNumberField(TEXT("rawHeight"), RawHeight);
	TSharedPtr<FJsonObject> LocationObj = MakeShared<FJsonObject>();
	LocationObj->SetNumberField(TEXT("x"), SurfaceWorld.X);
	LocationObj->SetNumberField(TEXT("y"), SurfaceWorld.Y);
	LocationObj->SetNumberField(TEXT("z"), SurfaceWorld.Z);
	Result->SetObjectField(TEXT("location"), LocationObj);

	// Paint-layer weights, the half that had no read at all. Each layer is
	// reported both as the raw 0..255 weightmap byte and as the 0..1 fraction,
	// because the editor shows one and a material reads the other.
	if (bIncludeLayers)
	{
		TArray<TSharedPtr<FJsonValue>> LayerArray;
		double TotalWeight = 0.0;
		FString DominantLayer;
		double DominantWeight = -1.0;
		TArray<FString> KnownLayers;

		for (const FLandscapeInfoLayerSettings& LayerSettings : Info->Layers)
		{
			ULandscapeLayerInfoObject* LayerInfo = LayerSettings.LayerInfoObj;
			if (!LayerInfo) continue;
			const FString LayerName = LayerSettings.GetLayerName().ToString();
			KnownLayers.Add(LayerName);
			if (!LayerFilter.IsEmpty() && !LayerName.Equals(LayerFilter, ESearchCase::IgnoreCase)) continue;

			uint8 RawWeight = 0;
			int32 X1 = QuadX, Y1 = QuadY, X2 = QuadX, Y2 = QuadY;
			EditData.GetWeightData(LayerInfo, X1, Y1, X2, Y2, &RawWeight, 0);
			if (X2 < X1 || Y2 < Y1) continue;

			const double Weight = static_cast<double>(RawWeight) / 255.0;
			TotalWeight += Weight;
			if (Weight > DominantWeight)
			{
				DominantWeight = Weight;
				DominantLayer = LayerName;
			}

			TSharedPtr<FJsonObject> LayerObj = MakeShared<FJsonObject>();
			LayerObj->SetStringField(TEXT("name"), LayerName);
			LayerObj->SetNumberField(TEXT("weight"), Weight);
			LayerObj->SetNumberField(TEXT("weight255"), RawWeight);
			LayerObj->SetStringField(TEXT("layerInfo"), LayerInfo->GetPathName());
#if UE_MCP_HAS_LANDSCAPE_LAYER_INFO_ACCESSORS
			UPhysicalMaterial* const LayerPhysMaterial = LayerInfo->GetPhysicalMaterial();
#else
			// Before 5.7 the engine keeps PhysMaterial as a public member with no accessor.
			UPhysicalMaterial* const LayerPhysMaterial = LayerInfo->PhysMaterial;
#endif
			if (UPhysicalMaterial* PhysMat = LayerPhysMaterial)
			{
				LayerObj->SetStringField(TEXT("physicalMaterial"), PhysMat->GetPathName());
			}
			LayerArray.Add(MakeShared<FJsonValueObject>(LayerObj));
		}

		Result->SetArrayField(TEXT("layers"), LayerArray);
		Result->SetNumberField(TEXT("layerCount"), LayerArray.Num());
		Result->SetNumberField(TEXT("totalWeight"), TotalWeight);
		if (!DominantLayer.IsEmpty())
		{
			Result->SetStringField(TEXT("dominantLayer"), DominantLayer);
			Result->SetNumberField(TEXT("dominantWeight"), DominantWeight);
		}
		if (!LayerFilter.IsEmpty() && LayerArray.Num() == 0)
		{
			Result->SetStringField(TEXT("layerNote"), FString::Printf(
				TEXT("No layer named '%s' is registered on this landscape. Registered layers: [%s]. Add one with landscape(add_layer_info)."),
				*LayerFilter, *FString::Join(KnownLayers, TEXT(", "))));
		}
	}

	// A confirmation trace against the collision heightfield, kept because it is
	// the only source of a surface normal and because a disagreement between it
	// and the heightmap is itself the answer to "is my collision stale".
	{
		const double TraceZ = FMath::Max(TraceOriginZ, SurfaceWorld.Z);
		const FVector TraceStart(SurfaceWorld.X, SurfaceWorld.Y, TraceZ + 100000.0);
		const FVector TraceEnd(SurfaceWorld.X, SurfaceWorld.Y, TraceZ - 200000.0);
		FHitResult HitResult;
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MCPLandscapeSample), /*bTraceComplex*/ true);
		const bool bTraceHit =
			World->LineTraceSingleByChannel(HitResult, TraceStart, TraceEnd, ECC_WorldStatic, QueryParams) &&
			HitResult.GetActor() != nullptr &&
			HitResult.GetActor()->IsA(ALandscapeProxy::StaticClass());
		Result->SetBoolField(TEXT("traceHit"), bTraceHit);
		if (bTraceHit)
		{
			TSharedPtr<FJsonObject> HitPoint = MakeShared<FJsonObject>();
			HitPoint->SetNumberField(TEXT("x"), HitResult.Location.X);
			HitPoint->SetNumberField(TEXT("y"), HitResult.Location.Y);
			HitPoint->SetNumberField(TEXT("z"), HitResult.Location.Z);
			Result->SetObjectField(TEXT("hitLocation"), HitPoint);
			Result->SetNumberField(TEXT("traceHeight"), HitResult.Location.Z);

			TSharedPtr<FJsonObject> Normal = MakeShared<FJsonObject>();
			Normal->SetNumberField(TEXT("x"), HitResult.ImpactNormal.X);
			Normal->SetNumberField(TEXT("y"), HitResult.ImpactNormal.Y);
			Normal->SetNumberField(TEXT("z"), HitResult.ImpactNormal.Z);
			Result->SetObjectField(TEXT("normal"), Normal);
		}
	}

	Result->SetStringField(TEXT("note"),
		TEXT("height and layer weights come from the landscape's own height and weight data (the merged result of every edit layer), so they are exact and do not depend on collision. traceHeight and normal come from a collision trace and are absent when collision is unbuilt or the proxy is streamed out."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FLandscapeHandlers::ListLandscapeSplines(const TSharedPtr<FJsonObject>& Params)
{
	REQUIRE_EDITOR_WORLD(World);

	// Landscape actors, streaming proxies and World Partition spline actors.
	TArray<TSharedPtr<FJsonValue>> SplineArray;
	TArray<TSharedPtr<FJsonValue>> SegmentArray;
	MCPLandscapeSplines::DescribeAll(World, SplineArray, SegmentArray);

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("controlPoints"), SplineArray);
	Result->SetNumberField(TEXT("count"), SplineArray.Num());
	Result->SetArrayField(TEXT("segments"), SegmentArray);
	Result->SetNumberField(TEXT("segmentCount"), SegmentArray.Num());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FLandscapeHandlers::GetLandscapeComponent(const TSharedPtr<FJsonObject>& Params)
{
	int32 ComponentIndex = 0;
	if (HasParam(Params, TEXT("componentIndex")))
	{
		ComponentIndex = static_cast<int32>(OptionalNumber(Params, TEXT("componentIndex"), 0.0));
	}

	REQUIRE_EDITOR_WORLD(World);

	// Collect all landscape components across all landscape proxies
	TArray<ULandscapeComponent*> AllComponents;
	for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
	{
		ALandscapeProxy* Landscape = *It;
		if (!Landscape) continue;

		TArray<ULandscapeComponent*> LandscapeComponents;
		Landscape->GetComponents<ULandscapeComponent>(LandscapeComponents);
		AllComponents.Append(LandscapeComponents);
	}

	if (ComponentIndex < 0 || ComponentIndex >= AllComponents.Num())
	{
		return MCPError(FString::Printf(TEXT("Component index %d out of range (0-%d)"), ComponentIndex, AllComponents.Num() - 1));
	}

	ULandscapeComponent* Comp = AllComponents[ComponentIndex];
	if (!Comp)
	{
		return MCPError(TEXT("Component is null"));
	}

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("componentIndex"), ComponentIndex);
	Result->SetStringField(TEXT("name"), Comp->GetName());

	FVector CompLocation = Comp->GetComponentLocation();
	Result->SetNumberField(TEXT("locationX"), CompLocation.X);
	Result->SetNumberField(TEXT("locationY"), CompLocation.Y);
	Result->SetNumberField(TEXT("locationZ"), CompLocation.Z);

	Result->SetNumberField(TEXT("sectionBaseX"), Comp->SectionBaseX);
	Result->SetNumberField(TEXT("sectionBaseY"), Comp->SectionBaseY);
	Result->SetNumberField(TEXT("componentSizeQuads"), Comp->ComponentSizeQuads);
	Result->SetNumberField(TEXT("subSections"), Comp->NumSubsections);

	FBox CompBounds = Comp->Bounds.GetBox();
	if (CompBounds.IsValid)
	{
		TSharedPtr<FJsonObject> BoundsObj = MakeShared<FJsonObject>();
		BoundsObj->SetNumberField(TEXT("minX"), CompBounds.Min.X);
		BoundsObj->SetNumberField(TEXT("minY"), CompBounds.Min.Y);
		BoundsObj->SetNumberField(TEXT("minZ"), CompBounds.Min.Z);
		BoundsObj->SetNumberField(TEXT("maxX"), CompBounds.Max.X);
		BoundsObj->SetNumberField(TEXT("maxY"), CompBounds.Max.Y);
		BoundsObj->SetNumberField(TEXT("maxZ"), CompBounds.Max.Z);
		Result->SetObjectField(TEXT("bounds"), BoundsObj);
	}

	return MCPResult(Result);
}

static int32 MCPLandscapeComponentCount(ALandscapeProxy* Proxy)
{
	TArray<ULandscapeComponent*> Components;
	Proxy->GetComponents<ULandscapeComponent>(Components);
	return Components.Num();
}

// Components whose render material instance is built on Material: proof the
// assignment reached the renderer, where GetMaterial(0) only echoes the field.
static int32 MCPLandscapeComponentsRendering(ALandscapeProxy* Proxy, const UMaterialInterface* Material)
{
	TArray<ULandscapeComponent*> Components;
	Proxy->GetComponents<ULandscapeComponent>(Components);
	const UMaterial* WantedBase = Material ? Material->GetMaterial() : nullptr;
	int32 Rendering = 0;
	for (const ULandscapeComponent* Comp : Components)
	{
		const UMaterialInstance* Instance = (Comp && Comp->GetMaterialInstanceCount(/*InDynamic=*/false) > 0)
			? Comp->GetMaterialInstance(0, /*InDynamic=*/false) : nullptr;
		if (Instance && WantedBase && Instance->GetMaterial() == WantedBase) ++Rendering;
	}
	return Rendering;
}

TSharedPtr<FJsonValue> FLandscapeHandlers::SetLandscapeMaterial(const TSharedPtr<FJsonObject>& Params)
{
	// path and assetPath are spec aliases, renamed to materialPath before this runs.
	FString MaterialPath;
	const bool bHasMaterialPath = TryGetStringParam(Params, TEXT("materialPath"), MaterialPath);
	FString LandscapeName = OptionalString(Params, TEXT("landscapeName"));
	if (!bHasMaterialPath)
	{
		return MCPError(TEXT("Missing 'materialPath', 'path', or 'assetPath' parameter"));
	}

	REQUIRE_EDITOR_WORLD(World);

	TSharedPtr<FJsonValue> ResolveError;
	ALandscapeProxy* TargetLandscape = MCPLandscape::ResolveLandscapeProxyByName(World, LandscapeName, ResolveError);
	if (!TargetLandscape) return ResolveError;

	// Load the material
	UMaterialInterface* Material = LoadAssetByPath<UMaterialInterface>(MaterialPath);
	if (!Material) return MCPAssetLoadError(MaterialPath, TEXT("MaterialInterface"));

	// Capture previous material for rollback and idempotency
	UMaterialInterface* PrevMaterial = TargetLandscape->LandscapeMaterial;
	// The same material is a no-op only when the components already render it:
	// an assignment by an earlier build left them on the checkerboard (#2147).
	if (PrevMaterial == Material && MCPLandscapeComponentsRendering(TargetLandscape, Material) == MCPLandscapeComponentCount(TargetLandscape))
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetStringField(TEXT("landscapeName"), TargetLandscape->GetName());
		Noop->SetStringField(TEXT("materialPath"), MaterialPath);
		return MCPResult(Noop);
	}

	// The components render through material instances the proxy builds from
	// LandscapeMaterial, and only the property-change path rebuilds them (and
	// copies the material to streaming proxies). ULandscapeComponent::SetMaterial
	// writes the proxy field and nothing else, which left every component on
	// the checkerboard while the call reported success (#2147).
	TargetLandscape->Modify();
	TargetLandscape->LandscapeMaterial = Material;
	if (FProperty* MaterialProperty = FindFProperty<FProperty>(ALandscapeProxy::StaticClass(), TEXT("LandscapeMaterial")))
	{
		FPropertyChangedEvent Event(MaterialProperty, EPropertyChangeType::ValueSet);
		TargetLandscape->PostEditChangeProperty(Event);
	}
	else
	{
		TargetLandscape->UpdateAllComponentMaterialInstances(/*bInInvalidateCombinationMaterials=*/true);
	}
	TargetLandscape->MarkPackageDirty();

	TArray<ULandscapeComponent*> LandscapeComponents;
	TargetLandscape->GetComponents<ULandscapeComponent>(LandscapeComponents);
	const int32 ComponentsRendering = MCPLandscapeComponentsRendering(TargetLandscape, Material);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("landscapeName"), TargetLandscape->GetName());
	Result->SetStringField(TEXT("materialPath"), MaterialPath);
	Result->SetStringField(TEXT("materialName"), Material->GetName());
	Result->SetNumberField(TEXT("componentsUpdated"), LandscapeComponents.Num());
	Result->SetNumberField(TEXT("componentsRenderingMaterial"), ComponentsRendering);
	if (ComponentsRendering < LandscapeComponents.Num())
	{
		Result->SetStringField(TEXT("warning"), FString::Printf(
			TEXT("%d of %d components do not render a material built on %s yet. Recompile it with material(recompile) and call set_landscape_material again."),
			LandscapeComponents.Num() - ComponentsRendering, LandscapeComponents.Num(), *Material->GetName()));
	}

	// Rollback: restore previous material path if any
	if (PrevMaterial)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("landscapeName"), TargetLandscape->GetName());
		Payload->SetStringField(TEXT("materialPath"), PrevMaterial->GetPathName());
		MCPSetRollback(Result, TEXT("set_landscape_material"), Payload);
	}

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FLandscapeHandlers::AddLandscapeLayerInfo(const TSharedPtr<FJsonObject>& Params)
{
	FString LayerName;
	if (auto Err = RequireString(Params, TEXT("layerName"), LayerName)) return Err;
	// Every parameter is read before anything can fail (#1057).
	FString LandscapeName = OptionalString(Params, TEXT("landscapeName"));
	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Landscape/LayerInfos"));

	REQUIRE_EDITOR_WORLD(World);

	TSharedPtr<FJsonValue> ResolveError;
	ALandscapeProxy* TargetLandscape = MCPLandscape::ResolveLandscapeProxyByName(World, LandscapeName, ResolveError);
	if (!TargetLandscape) return ResolveError;

	ULandscapeInfo* LandscapeInfo = TargetLandscape->GetLandscapeInfo();
	if (!LandscapeInfo)
	{
		return MCPError(TEXT("Failed to get landscape info"));
	}

	// Check if a layer with this name already exists
	for (const FLandscapeInfoLayerSettings& ExistingLayer : LandscapeInfo->Layers)
	{
		if (ExistingLayer.LayerInfoObj && ExistingLayer.GetLayerName().ToString() == LayerName)
		{
			// A layer registered by an earlier build of this handler lives only in LandscapeInfo; persist it now.
			const bool bRepaired = PersistLandscapeTargetLayer(TargetLandscape, FName(*LayerName), ExistingLayer.LayerInfoObj);
			auto Result = MCPSuccess();
			MCPSetExisted(Result);
			Result->SetBoolField(TEXT("persistedOnActor"), bRepaired);
			Result->SetStringField(TEXT("layerName"), LayerName);
			Result->SetStringField(TEXT("path"), ExistingLayer.LayerInfoObj->GetPathName());
			Result->SetStringField(TEXT("note"), TEXT("Layer already exists on this landscape"));
			// Nothing was registered, so nothing has to be un-registered. Saying
			// so keeps a replayed flow step from carrying a record that would
			// delete a layer this call did not create.
			Result->SetBoolField(TEXT("rollbackPossible"), false);
			Result->SetStringField(TEXT("rollbackNote"),
				TEXT("The layer was already registered on this landscape, so nothing changed and there is nothing to "
					 "undo."));
			return MCPResult(Result);
		}
	}

	// Create a new ULandscapeLayerInfoObject asset
	FString AssetName = FString::Printf(TEXT("LI_%s"), *LayerName);
	FString PackageFullPath = PackagePath / AssetName;

	// Check if the asset already exists
	ULandscapeLayerInfoObject* LayerInfoObj = LoadAssetByPath<ULandscapeLayerInfoObject>(PackageFullPath + TEXT(".") + AssetName);
	// Whether the LayerInfo ASSET is created here matters to the rollback: the
	// inverse un-registers the layer but leaves the asset on disk.
	const bool bCreatedLayerInfoAsset = (LayerInfoObj == nullptr);
	bool bSaved = false;
	FString SaveError;
	if (!LayerInfoObj)
	{
		UPackage* Package = CreatePackage(*PackageFullPath);
		if (!Package)
		{
			return MCPError(FString::Printf(TEXT("Failed to create package: %s"), *PackageFullPath));
		}

		LayerInfoObj = NewObject<ULandscapeLayerInfoObject>(Package, *AssetName, RF_Public | RF_Standalone);
		if (!LayerInfoObj)
		{
			return MCPError(TEXT("Failed to create LandscapeLayerInfoObject"));
		}

		SetNewLayerInfoName(LayerInfoObj, LayerName);

		// There is no weight-blend toggle to set here any more: bNoWeightBlend
		// was removed in 5.7 and blending is controlled per-layer through
		// landscape settings. The old 'weightBlended' param read into a unused
		// local and the response hardcoded true, so both are gone rather than
		// left implying a setting that is not being applied.

		FAssetRegistryModule::AssetCreated(LayerInfoObj);
		bSaved = SaveAssetPackageChecked(LayerInfoObj, SaveError);
	}

	// Register the layer on the landscape actor, which is what persists. ULandscapeInfo::Layers alone is rebuilt from
	// the actor on every refresh and on load, so a layer added only there vanished after the next edit (#1239).
	PersistLandscapeTargetLayer(TargetLandscape, FName(*LayerName), LayerInfoObj);
	int32 LayerIndex = LandscapeInfo->Layers.IndexOfByPredicate(
		[LayerInfoObj](const FLandscapeInfoLayerSettings& Settings) { return Settings.LayerInfoObj == LayerInfoObj; });
	if (LayerIndex == INDEX_NONE)
	{
		LayerIndex = LandscapeInfo->Layers.Add(FLandscapeInfoLayerSettings(LayerInfoObj, TargetLandscape));
	}

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("layerName"), LayerName);
	Result->SetStringField(TEXT("path"), LayerInfoObj->GetPathName());
	Result->SetStringField(TEXT("landscapeName"), TargetLandscape->GetName());
	Result->SetNumberField(TEXT("layerIndex"), LayerIndex);
	Result->SetBoolField(TEXT("layerInfoAssetCreated"), bCreatedLayerInfoAsset);

	// The inverse un-registers the layer from the landscape. remove_layer
	// addresses an ALandscape, and the actor scanned above can be a streaming
	// proxy, so the record names the parent landscape actor rather than whatever
	// proxy happened to be found first.
	ALandscape* ParentLandscape = TargetLandscape->GetLandscapeActor();
	if (ParentLandscape)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("actorPath"), ParentLandscape->GetPathName());
		Payload->SetStringField(TEXT("layerName"), LayerName);
		MCPSetRollback(Result, TEXT("remove_landscape_layer"), Payload);
		// Removing the registration is exact for a layer that was just added and
		// has no weights painted yet. What it does not do is delete the
		// ULandscapeLayerInfoObject asset, which this call may have created.
		Result->SetBoolField(TEXT("rollbackLossy"), bCreatedLayerInfoAsset);
		if (bCreatedLayerInfoAsset)
		{
			Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
				TEXT("The layer is un-registered from the landscape, but the '%s' asset this call created stays on "
					 "disk - landscape(remove_layer) deliberately leaves it so the layer can be re-registered. Delete "
					 "it with asset(delete) as well if the rollback has to leave no trace."),
				*LayerInfoObj->GetPathName()));
		}
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("'%s' has no parent ALandscape actor, and landscape(remove_layer) resolves an ALandscape, so no "
				 "inverse can address this registration."),
			*TargetLandscape->GetName()));
	}
	if (bCreatedLayerInfoAsset) MCPNoteSaveOutcome(Result, PackageFullPath, bSaved, SaveError);

	return MCPResult(Result);
}

// ─── #150 get_landscape_material_usage_summary ──────────────────────
// Compact per-proxy dump: class, label, material paths, grass / Nanite /
// landscape component counts. Avoids the big "get all components" blob
// get_actor_details produces when you only need materials + counts.
// #303: spawn an ALandscape with a default flat heightmap at mid-elevation
// (uint16 32768 = no offset). Section/quad defaults match the Editor's
// Landscape Mode "create new" form: 63 quads/subsection, 2 subsections/component
// = 127 quads/component. ComponentCount X/Y default to 8x8 producing a
// 1016x1016 quad landscape (~1 km at default actor scale 100,100,100).
TSharedPtr<FJsonValue> FLandscapeHandlers::CreateLandscape(const TSharedPtr<FJsonObject>& Params)
{
	REQUIRE_EDITOR_WORLD(World);

	const int32 SubsectionSizeQuads = OptionalInt(Params, TEXT("subsectionSizeQuads"), 63);
	const int32 NumSubsections = OptionalInt(Params, TEXT("numSubsections"), 2);
	const int32 ComponentCountX = OptionalInt(Params, TEXT("componentCountX"), 8);
	const int32 ComponentCountY = OptionalInt(Params, TEXT("componentCountY"), 8);
	// Every parameter is read before anything can fail (#1057).
	const int32 HeightOffset = OptionalInt(Params, TEXT("heightOffset"), 32768);
	const FVector Location = OptionalVec3(Params, TEXT("location"));
	const FVector Scale = OptionalVec3(Params, TEXT("scale"), FVector(100.0, 100.0, 100.0));
	const FString Label = OptionalString(Params, TEXT("label"));

	// Bounds checks: SubsectionSizeQuads must be one of the engine's supported
	// values (7, 15, 31, 63, 127, 255), NumSubsections is 1 or 2, and the
	// component grid has to be at least 1x1.
	auto IsPowOf2Minus1 = [](int32 v) {
		const int32 p = v + 1;
		return v >= 7 && v <= 255 && (p & (p - 1)) == 0;
	};
	if (!IsPowOf2Minus1(SubsectionSizeQuads))
	{
		return MCPError(FString::Printf(
			TEXT("subsectionSizeQuads must be one of 7, 15, 31, 63, 127, 255 (got %d)"),
			SubsectionSizeQuads));
	}
	if (NumSubsections != 1 && NumSubsections != 2)
	{
		return MCPError(FString::Printf(TEXT("numSubsections must be 1 or 2 (got %d)"), NumSubsections));
	}
	if (ComponentCountX < 1 || ComponentCountY < 1)
	{
		return MCPError(TEXT("componentCountX and componentCountY must be >= 1"));
	}

	const int32 ComponentSizeQuads = SubsectionSizeQuads * NumSubsections;
	const int32 SizeX = (ComponentCountX * ComponentSizeQuads) + 1;
	const int32 SizeY = (ComponentCountY * ComponentSizeQuads) + 1;

	if (HeightOffset < 0 || HeightOffset > 65535)
	{
		return MCPError(TEXT("heightOffset must be in [0, 65535] (uint16 elevation)"));
	}

	// Idempotency by label.
	if (auto Existing = MCPCheckActorLabelExists(World, Label, TEXT("skip"), TEXT("Landscape")))
	{
		return Existing;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ALandscape* Landscape = World->SpawnActor<ALandscape>(Location, FRotator::ZeroRotator, SpawnParams);
	if (!Landscape)
	{
		return MCPError(TEXT("Failed to spawn ALandscape actor"));
	}
	Landscape->SetActorScale3D(Scale);

	// Allocate a flat heightmap. Layer 0 (FGuid()) is the only edit layer for a
	// non-edit-layer landscape, which is what gets created by the Editor's
	// "create new landscape" defaults.
	TArray<uint16> HeightData;
	HeightData.SetNumUninitialized(SizeX * SizeY);
	for (int32 i = 0; i < HeightData.Num(); ++i)
	{
		HeightData[i] = static_cast<uint16>(HeightOffset);
	}

	TMap<FGuid, TArray<uint16>> ImportHeightData;
	ImportHeightData.Add(FGuid(), MoveTemp(HeightData));

	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> ImportLayerInfo;
	ImportLayerInfo.Add(FGuid(), TArray<FLandscapeImportLayerInfo>());

	TArray<FLandscapeLayer> EmptyLayers;
	Landscape->Import(
		FGuid::NewGuid(),
		0, 0,
		SizeX - 1, SizeY - 1,
		NumSubsections,
		SubsectionSizeQuads,
		ImportHeightData,
		nullptr,
		ImportLayerInfo,
		ELandscapeImportAlphamapType::Additive,
#if UE_MCP_HAS_5_5_API
		MakeArrayView(EmptyLayers)
#else
		// 5.4: last arg is const TArray<FLandscapeLayer>* (TArrayView signature added in 5.5).
		&EmptyLayers
#endif
	);

	if (!Label.IsEmpty())
	{
		Landscape->SetActorLabel(Label);
	}

	// Register so subsequent get_landscape_info / sample_landscape calls find it.
	if (ULandscapeInfo* LI = Landscape->GetLandscapeInfo())
	{
		LI->FixupProxiesTransform();
		LI->RecreateCollisionComponents();
	}

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("actorLabel"), Landscape->GetActorLabel());
	Result->SetStringField(TEXT("actorPath"), Landscape->GetPathName());
	Result->SetNumberField(TEXT("componentCountX"), ComponentCountX);
	Result->SetNumberField(TEXT("componentCountY"), ComponentCountY);
	Result->SetNumberField(TEXT("componentSizeQuads"), ComponentSizeQuads);
	Result->SetNumberField(TEXT("subsectionSizeQuads"), SubsectionSizeQuads);
	Result->SetNumberField(TEXT("numSubsections"), NumSubsections);
	Result->SetNumberField(TEXT("sizeX"), SizeX);
	Result->SetNumberField(TEXT("sizeY"), SizeY);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("actorLabel"), Landscape->GetActorLabel());
	MCPSetRollback(Result, TEXT("delete_actor"), Payload);

	return MCPResult(Result);
}

// #251: standalone LayerInfo asset creation. Unlike add_landscape_layer_info
// (which requires a landscape in the world to register the layer against),
// this creates the ULandscapeLayerInfoObject asset in the content browser
// so paint workflows can pre-author layer assets before the landscape exists.
TSharedPtr<FJsonValue> FLandscapeHandlers::CreateLandscapeLayerInfo(const TSharedPtr<FJsonObject>& Params)
{
	FString LayerName;
	if (auto Err = RequireString(Params, TEXT("layerName"), LayerName)) return Err;

	const FString Name = OptionalString(Params, TEXT("name"), FString::Printf(TEXT("LI_%s"), *LayerName));
	const FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Landscape/LayerInfos"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	TSharedPtr<FJsonValue> Existing = MCPCheckAssetExists(PackagePath, Name, OnConflict, TEXT("LandscapeLayerInfoObject"));
	if (Existing.IsValid()) return Existing;

	const FString PackageFullPath = PackagePath / Name;
	UPackage* Package = CreatePackage(*PackageFullPath);
	if (!Package)
	{
		return MCPError(FString::Printf(TEXT("Failed to create package: %s"), *PackageFullPath));
	}

	ULandscapeLayerInfoObject* LayerInfo = NewObject<ULandscapeLayerInfoObject>(
		Package, *Name, RF_Public | RF_Standalone);
	if (!LayerInfo)
	{
		return MCPError(TEXT("Failed to create LandscapeLayerInfoObject"));
	}

	SetNewLayerInfoName(LayerInfo, LayerName);

	// physMaterial was documented here and never applied - the caller had to
	// discover for themselves that it needed a second call. PhysicsCore is not
	// a hard dependency of this module, so the class is reached by path and the
	// property set through reflection rather than a link-time include.
	const FString PhysMaterialPath = OptionalString(Params, TEXT("physMaterial"));
	if (!PhysMaterialPath.IsEmpty())
	{
		UObject* PhysMat = LoadAssetByPath<UObject>(PhysMaterialPath);
		if (!PhysMat)
		{
			// Both failure paths here run after the package and object exist, so
			// bail out without leaving a half-made asset in memory.
			LayerInfo->MarkAsGarbage();
			return MCPError(FString::Printf(TEXT("physMaterial not found: %s"), *PhysMaterialPath));
		}
		FObjectProperty* Prop = CastField<FObjectProperty>(
			ULandscapeLayerInfoObject::StaticClass()->FindPropertyByName(TEXT("PhysMaterial")));
		if (!Prop || !Prop->PropertyClass || !PhysMat->IsA(Prop->PropertyClass))
		{
			LayerInfo->MarkAsGarbage();
			return MCPError(FString::Printf(
				TEXT("'%s' is a %s, not a PhysicalMaterial."),
				*PhysMaterialPath, *PhysMat->GetClass()->GetName()));
		}
		Prop->SetObjectPropertyValue_InContainer(LayerInfo, PhysMat);
	}

	double Hardness = 0.0;
	if (TryGetNumberParam(Params, TEXT("hardness"), Hardness))
	{
#if UE_MCP_HAS_LANDSCAPE_LAYER_INFO_ACCESSORS
		// Hardness is becoming private; the setter also handles Modify() and the
		// property-change notification the direct write skipped.
		LayerInfo->SetHardness(static_cast<float>(Hardness), /*bInModify=*/true, EPropertyChangeType::ValueSet);
#else
		// No setter before 5.7: Hardness is a public member, so the Modify() and
		// the change notification are done here instead of by the engine.
		LayerInfo->Modify();
		LayerInfo->Hardness = static_cast<float>(Hardness);
		{
			FProperty* HardnessProperty = FindFProperty<FProperty>(
				ULandscapeLayerInfoObject::StaticClass(), TEXT("Hardness"));
			FPropertyChangedEvent ChangeEvent(HardnessProperty, EPropertyChangeType::ValueSet);
			LayerInfo->PostEditChangeProperty(ChangeEvent);
		}
#endif
	}

	FAssetRegistryModule::AssetCreated(LayerInfo);
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(LayerInfo, SaveError);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), LayerInfo->GetPathName());
	Result->SetStringField(TEXT("layerName"), LayerName);
	Result->SetStringField(TEXT("packagePath"), PackagePath);
	if (!PhysMaterialPath.IsEmpty()) Result->SetStringField(TEXT("physMaterial"), PhysMaterialPath);
	MCPSetDeleteAssetRollback(Result, LayerInfo->GetPathName());
	MCPNoteSaveOutcome(Result, LayerInfo->GetPathName(), bSaved, SaveError);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FLandscapeHandlers::GetMaterialUsageSummary(const TSharedPtr<FJsonObject>& Params)
{
	REQUIRE_EDITOR_WORLD(World);

	TArray<TSharedPtr<FJsonValue>> ProxyArray;
	TSet<FString> UniqueMaterials;
	int32 TotalComponents = 0, TotalGrass = 0, TotalNanite = 0;

	for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
	{
		ALandscapeProxy* Proxy = *It;
		if (!Proxy) continue;

		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("label"), Proxy->GetActorLabel());
		Obj->SetStringField(TEXT("name"), Proxy->GetName());
		Obj->SetStringField(TEXT("class"), Proxy->GetClass()->GetName());
		Obj->SetStringField(TEXT("path"), Proxy->GetPathName());

		if (UMaterialInterface* Mat = Proxy->LandscapeMaterial)
		{
			Obj->SetStringField(TEXT("landscapeMaterial"), Mat->GetPathName());
			UniqueMaterials.Add(Mat->GetPathName());
		}
		if (UMaterialInterface* HoleMat = Proxy->LandscapeHoleMaterial)
		{
			Obj->SetStringField(TEXT("landscapeHoleMaterial"), HoleMat->GetPathName());
		}

		// Histogram components by class (grass / Nanite / regular landscape comps)
		int32 LandscapeComps = 0, GrassComps = 0, NaniteComps = 0;
		TArray<UActorComponent*> Comps;
		Proxy->GetComponents(Comps);
		for (UActorComponent* C : Comps)
		{
			if (!C) continue;
			const FString CName = C->GetClass()->GetName();
			if (CName == TEXT("LandscapeComponent")) LandscapeComps++;
			else if (CName == TEXT("GrassInstancedStaticMeshComponent")) GrassComps++;
			else if (CName == TEXT("LandscapeNaniteComponent")) NaniteComps++;
		}
		Obj->SetNumberField(TEXT("landscapeComponentCount"), LandscapeComps);
		Obj->SetNumberField(TEXT("grassComponentCount"), GrassComps);
		Obj->SetNumberField(TEXT("naniteComponentCount"), NaniteComps);
		TotalComponents += LandscapeComps;
		TotalGrass += GrassComps;
		TotalNanite += NaniteComps;

		const FVector Loc = Proxy->GetActorLocation();
		const FVector Scale = Proxy->GetActorScale3D();
		TSharedPtr<FJsonObject> LocObj = MakeShared<FJsonObject>();
		LocObj->SetNumberField(TEXT("x"), Loc.X);
		LocObj->SetNumberField(TEXT("y"), Loc.Y);
		LocObj->SetNumberField(TEXT("z"), Loc.Z);
		Obj->SetObjectField(TEXT("location"), LocObj);
		TSharedPtr<FJsonObject> ScaleObj = MakeShared<FJsonObject>();
		ScaleObj->SetNumberField(TEXT("x"), Scale.X);
		ScaleObj->SetNumberField(TEXT("y"), Scale.Y);
		ScaleObj->SetNumberField(TEXT("z"), Scale.Z);
		Obj->SetObjectField(TEXT("scale"), ScaleObj);

		ProxyArray.Add(MakeShared<FJsonValueObject>(Obj));
	}

	TArray<TSharedPtr<FJsonValue>> UniqueMatsArr;
	for (const FString& M : UniqueMaterials) UniqueMatsArr.Add(MakeShared<FJsonValueString>(M));

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("proxies"), ProxyArray);
	Result->SetNumberField(TEXT("proxyCount"), ProxyArray.Num());
	Result->SetArrayField(TEXT("uniqueLandscapeMaterials"), UniqueMatsArr);
	Result->SetNumberField(TEXT("totalLandscapeComponents"), TotalComponents);
	Result->SetNumberField(TEXT("totalGrassComponents"), TotalGrass);
	Result->SetNumberField(TEXT("totalNaniteComponents"), TotalNanite);
	return MCPResult(Result);
}

// #733: enumerate LandscapeStreamingProxy actors currently loaded in the world,
// with per-proxy world bounds and the parent Landscape count. On a World
// Partition map, an unloaded proxy silently reads layer weights as 0, so a
// measurement is only trustworthy once the covering proxy is confirmed loaded.
// Unloaded proxies are not spawned as actors, so the actor iterator only yields
// loaded ones - hence loaded is always true for enumerated entries; callers use
// the count + bounds to reason about coverage.
TSharedPtr<FJsonValue> FLandscapeHandlers::ListLandscapeProxies(const TSharedPtr<FJsonObject>& Params)
{
	// T3: paged. A World Partition landscape is one proxy per grid cell, so a
	// large map streams in hundreds of them.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params, TEXT("list_landscape_proxies"), /*DefaultLimit*/ 200, /*MaxLimit*/ 2000, Page))
	{
		return Err;
	}

	REQUIRE_EDITOR_WORLD(World);

	int32 ParentLandscapes = 0;
	TArray<MCPPagination::FPageRow> Proxies;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor) continue;
		if (Actor->IsA<ALandscape>())
		{
			ParentLandscapes++;
			continue;
		}
		ALandscapeStreamingProxy* Proxy = Cast<ALandscapeStreamingProxy>(Actor);
		if (!Proxy) continue;

		FVector Origin, Extent;
		Proxy->GetActorBounds(false, Origin, Extent);

		TSharedPtr<FJsonObject> ProxyObj = MakeShared<FJsonObject>();
		ProxyObj->SetStringField(TEXT("label"), Proxy->GetActorLabel());
		// The object path, reported alongside the label because labels are not
		// unique and this is also what the page anchors on.
		ProxyObj->SetStringField(TEXT("objectPath"), Proxy->GetPathName());
		ProxyObj->SetBoolField(TEXT("loaded"), true);

		TSharedPtr<FJsonObject> Bounds = MakeShared<FJsonObject>();
		TSharedPtr<FJsonObject> OriginObj = MakeShared<FJsonObject>();
		OriginObj->SetNumberField(TEXT("x"), Origin.X);
		OriginObj->SetNumberField(TEXT("y"), Origin.Y);
		OriginObj->SetNumberField(TEXT("z"), Origin.Z);
		TSharedPtr<FJsonObject> ExtentObj = MakeShared<FJsonObject>();
		ExtentObj->SetNumberField(TEXT("x"), Extent.X);
		ExtentObj->SetNumberField(TEXT("y"), Extent.Y);
		ExtentObj->SetNumberField(TEXT("z"), Extent.Z);
		Bounds->SetObjectField(TEXT("origin"), OriginObj);
		Bounds->SetObjectField(TEXT("extent"), ExtentObj);
		ProxyObj->SetObjectField(TEXT("worldBounds"), Bounds);

		Proxies.Add({ Proxy->GetPathName(), MakeShared<FJsonValueObject>(ProxyObj) });
	}

	// TActorIterator walks the level's actor array, whose order moves as cells
	// stream in and out, so the rows are sorted by object path before paging.
	Proxies.Sort([](const MCPPagination::FPageRow& A, const MCPPagination::FPageRow& B)
		{ return A.Id < B.Id; });

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("loadedProxies"), Proxies.Num());
	Result->SetNumberField(TEXT("parentLandscapes"), ParentLandscapes);
	MCPPagination::EmitPage(Page, Proxies, TEXT("proxies"), Result);
	Result->SetStringField(TEXT("note"), TEXT("World Partition unloaded proxies are not spawned as actors, so only loaded proxies are listed."));
	return MCPResult(Result);
}

// #733: resolve which loaded LandscapeStreamingProxy's world bounds contain a
// world X/Y. Returns the covering proxy (loaded:true) or loaded:false when no
// loaded proxy covers the position - which usually means the covering proxy is
// streamed out, making any 0-weight readback there ambiguous rather than real.
TSharedPtr<FJsonValue> FLandscapeHandlers::FindLandscapeProxyAt(const TSharedPtr<FJsonObject>& Params)
{
	REQUIRE_EDITOR_WORLD(World);

	if (!HasParam(Params, TEXT("worldX")) || !HasParam(Params, TEXT("worldY")))
	{
		return MCPError(TEXT("Missing 'worldX'/'worldY' world position"));
	}
	const double TargetX = OptionalNumber(Params, TEXT("worldX"), 0.0);
	const double TargetY = OptionalNumber(Params, TEXT("worldY"), 0.0);

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		ALandscapeStreamingProxy* Proxy = Cast<ALandscapeStreamingProxy>(*It);
		if (!Proxy) continue;

		FVector Origin, Extent;
		Proxy->GetActorBounds(false, Origin, Extent);
		if (TargetX >= Origin.X - Extent.X && TargetX <= Origin.X + Extent.X &&
			TargetY >= Origin.Y - Extent.Y && TargetY <= Origin.Y + Extent.Y)
		{
			auto Result = MCPSuccess();
			Result->SetBoolField(TEXT("found"), true);
			Result->SetBoolField(TEXT("loaded"), true);
			Result->SetStringField(TEXT("label"), Proxy->GetActorLabel());
			return MCPResult(Result);
		}
	}

	auto Result = MCPSuccess();
	Result->SetBoolField(TEXT("found"), false);
	Result->SetBoolField(TEXT("loaded"), false);
	Result->SetStringField(TEXT("note"), TEXT("No loaded proxy covers this position; the covering proxy is likely streamed out, so weight/height readbacks here are ambiguous."));
	return MCPResult(Result);
}

// Refresh physical-material collision data after a LayerInfo PhysMaterial edit.
// LayerInfo PostEditChange requests a full edit-layer update as well as an
// immediate collision recreation. This batch path deliberately separates those
// operations: it refuses pending edit-layer work, updates layer/material data,
// waits for the material build, and recreates collision exactly once. Complete
// raw, complex-live, and simple-live heightfield signatures guard the mutation.
// Package saving is deliberately outside this action. Only loaded streaming
// proxies can be acted on; unloaded World Partition actors do not exist here.
TSharedPtr<FJsonValue> FLandscapeHandlers::RefreshPhysicalMaterialCollision(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, {
		TEXT("actorLabels"), TEXT("guids"), TEXT("bounds"), TEXT("maxActors"), TEXT("save"),
	});

#if !UE_MCP_HAS_5_8_API
	return MCPUnsupportedEngineError(TEXT("Landscape physical-material collision refresh"), TEXT("5.8"),
		TEXT("On this engine, Build > Build Landscape Physical Material in the editor rebuilds it"));
#else
	const double StartedAt = FPlatformTime::Seconds();
	if (!GEditor)
	{
		return MCPError(TEXT("Editor not available"));
	}
	if (GEditor->PlayWorld != nullptr || GEditor->bIsSimulatingInEditor)
	{
		return MCPError(TEXT("Stop PIE or SIE before refreshing landscape physical-material collision. ") + MCPStopPlayInEditorStep());
	}

	REQUIRE_EDITOR_WORLD(World);
	if (World->WorldType != EWorldType::Editor)
	{
		return MCPError(TEXT("Physical-material collision refresh requires the current editor world"));
	}
	if (!World->IsPartitionedWorld())
	{
		return MCPError(TEXT("The current editor world is not a World Partition map"));
	}

	const int32 MaxActors = OptionalInt(Params, TEXT("maxActors"), 256);
	if (MaxActors < 1 || MaxActors > 1024)
	{
		return MCPError(TEXT("'maxActors' must be between 1 and 1024. ")
			+ MCPHardCeilingNote(TEXT("maxActors"), 1024, TEXT("Split the work across several calls, each narrowed by actorLabels, guids or bounds.")));
	}
	if (OptionalBool(Params, TEXT("save"), false))
	{
		return MCPError(TEXT("save_not_supported: this action is in-memory only. Unreal Landscape PreSave can mutate pending edit-layer collision data, so persistence requires a separate validated workflow."));
	}

	TSet<FString> WantedLabels;
	const bool bHasLabelFilter = HasParam(Params, TEXT("actorLabels"));
	if (bHasLabelFilter)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!TryGetArrayParam(Params, TEXT("actorLabels"), Values) || !Values || Values->IsEmpty() || Values->Num() > 256)
		{
			return MCPError(TEXT("'actorLabels' must be a non-empty array of at most 256 strings"));
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			FString Label;
			if (!Value.IsValid() || !Value->TryGetString(Label) || Label.IsEmpty())
			{
				return MCPError(TEXT("Every 'actorLabels' entry must be a non-empty string"));
			}
			WantedLabels.Add(Label.ToLower());
		}
	}

	TSet<FGuid> WantedGuids;
	const bool bHasGuidFilter = HasParam(Params, TEXT("guids"));
	if (bHasGuidFilter)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!TryGetArrayParam(Params, TEXT("guids"), Values) || !Values || Values->IsEmpty() || Values->Num() > 256)
		{
			return MCPError(TEXT("'guids' must be a non-empty array of at most 256 GUID strings"));
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			FString GuidText;
			FGuid Guid;
			if (!Value.IsValid() || !Value->TryGetString(GuidText) || !FGuid::Parse(GuidText, Guid))
			{
				return MCPError(FString::Printf(TEXT("Invalid actor GUID: '%s'"), *GuidText));
			}
			WantedGuids.Add(Guid);
		}
	}

	FBox FilterBounds(ForceInit);
	const bool bHasBoundsFilter = HasParam(Params, TEXT("bounds"));
	if (bHasBoundsFilter)
	{
		const TSharedPtr<FJsonObject>* BoundsObject = nullptr;
		const TSharedPtr<FJsonObject>* MinObject = nullptr;
		const TSharedPtr<FJsonObject>* MaxObject = nullptr;
		if (!TryGetObjectParam(Params, TEXT("bounds"), BoundsObject) || !BoundsObject ||
			!(*BoundsObject)->TryGetObjectField(TEXT("min"), MinObject) || !MinObject ||
			!(*BoundsObject)->TryGetObjectField(TEXT("max"), MaxObject) || !MaxObject)
		{
			return MCPError(TEXT("'bounds' must be {min:{x,y,z}, max:{x,y,z}}"));
		}

		// Every axis present and finite; ContainsNaN also rejects infinities.
		FVector Min, Max;
		if (!ReadVec3FieldsStrict(*MinObject, Min) || !ReadVec3FieldsStrict(*MaxObject, Max) ||
			Min.ContainsNaN() || Max.ContainsNaN())
		{
			return MCPError(TEXT("Every bounds min/max coordinate must be a finite number"));
		}
		FilterBounds = FBox(FVector::Min(Min, Max), FVector::Max(Min, Max));
	}

	TArray<ALandscapeStreamingProxy*> LoadedProxies;
	TArray<ALandscapeStreamingProxy*> Matches;
	for (TActorIterator<ALandscapeStreamingProxy> It(World); It; ++It)
	{
		ALandscapeStreamingProxy* Proxy = *It;
		if (!Proxy || Proxy->GetWorld() != World) continue;
		LoadedProxies.Add(Proxy);

		if (bHasLabelFilter && !WantedLabels.Contains(Proxy->GetActorLabel().ToLower())) continue;
		if (bHasGuidFilter && !WantedGuids.Contains(Proxy->GetActorGuid())) continue;
		if (bHasBoundsFilter)
		{
			FVector Origin, Extent;
			Proxy->GetActorBounds(false, Origin, Extent);
			if (!FBox::BuildAABB(Origin, Extent).Intersect(FilterBounds)) continue;
		}
		Matches.Add(Proxy);
	}

	if (Matches.Num() > MaxActors)
	{
		return MCPError(FString::Printf(
			TEXT("%d loaded LandscapeStreamingProxy actors matched, above the maxActors limit of %d. %s"),
			Matches.Num(), MaxActors,
			*MCPRaiseOrSplitNote(TEXT("maxActors"), MaxActors, 1024,
				TEXT("Split the work across several calls, each narrowed by actorLabels, guids or bounds."))));
	}
	for (ALandscapeStreamingProxy* Proxy : Matches)
	{
		if (UPackage* Package = Proxy ? Proxy->GetPackage() : nullptr)
		{
			// A later external save would fully load the package first. Establish the
			// same object residency before any safety baseline or layer-state test.
			Package->FullyLoad();
		}
	}

	struct FRefreshEntry
	{
		TSharedPtr<FJsonObject> Json;
		ALandscapeStreamingProxy* Proxy = nullptr;
		ALandscape* ParentLandscape = nullptr;
		FString PackagePath;
		FString Error;
		TArray<FLandscapeHeightCollisionSignature> HeightSignatures;
		int32 LandscapeComponents = 0;
		int32 CollisionComponents = 0;
		int32 IneligibleCollisionComponents = 0;
		int32 ComponentsWithPendingLayerUpdates = 0;
		int32 OutdatedBefore = 0;
		int32 OutdatedAfter = 0;
		bool bTextureResourcesReady = false;
		bool bLandscapeLayersUpToDate = false;
		bool bHeightCollisionVerified = false;
		bool bRefreshed = false;
	};

	TArray<FRefreshEntry> Entries;
	TArray<FString> PackagePaths;
	TMap<ALandscape*, bool> TextureResourcesReady;
	TMap<ALandscape*, bool> LandscapeLayersUpToDate;
	for (ALandscapeStreamingProxy* Proxy : Matches)
	{
		ALandscape* ParentLandscape = Proxy ? Proxy->GetLandscapeActor() : nullptr;
		if (ParentLandscape && !LandscapeLayersUpToDate.Contains(ParentLandscape))
		{
			// A LayerInfo PostEditChange requests Update_All. PreSave forcibly
			// flushes that work; on a stale edit-layer stack this can replace valid
			// collision heights while the package is already being serialized.
			// Refuse that state instead of discovering it after overwriting the OFPA
			// package.
			LandscapeLayersUpToDate.Add(ParentLandscape, ParentLandscape->IsUpToDate());
		}
		if (ParentLandscape && LandscapeLayersUpToDate.FindRef(ParentLandscape) &&
			!TextureResourcesReady.Contains(ParentLandscape))
		{
			// BuildPhysicalMaterial depends on resident weightmaps. Do this once per
			// parent landscape and wait, instead of letting each proxy make a
			// best-effort non-blocking request in the same frame.
			TextureResourcesReady.Add(ParentLandscape, ParentLandscape->PrepareTextureResources(true));
		}
	}
	for (TPair<ALandscape*, bool>& Pair : LandscapeLayersUpToDate)
	{
		// Texture preparation is allowed to service queued landscape work. Capture
		// the state that actually exists immediately before the height baseline.
		Pair.Value = Pair.Key && Pair.Key->IsUpToDate();
	}

	int32 Refreshed = 0;
	int32 CollisionComponentsRefreshed = 0;
	int32 OutdatedBefore = 0;

	for (ALandscapeStreamingProxy* Proxy : Matches)
	{
		FRefreshEntry& Entry = Entries.AddDefaulted_GetRef();
		Entry.Proxy = Proxy;
		Entry.ParentLandscape = Proxy->GetLandscapeActor();
		Entry.bLandscapeLayersUpToDate = Entry.ParentLandscape && LandscapeLayersUpToDate.FindRef(Entry.ParentLandscape);
		Entry.bTextureResourcesReady = Entry.ParentLandscape && TextureResourcesReady.FindRef(Entry.ParentLandscape);
		Entry.Json = MakeShared<FJsonObject>();
		Entry.Json->SetStringField(TEXT("label"), Proxy->GetActorLabel());
		Entry.Json->SetStringField(TEXT("guid"), Proxy->GetActorGuid().ToString());
		Entry.Json->SetBoolField(TEXT("landscapeLayersUpToDate"), Entry.bLandscapeLayersUpToDate);
		Entry.Json->SetBoolField(TEXT("textureResourcesReady"), Entry.bTextureResourcesReady);

		if (UPackage* Package = Proxy->GetPackage())
		{
			Entry.PackagePath = Package->GetName();
			Entry.Json->SetStringField(TEXT("package"), Entry.PackagePath);
			PackagePaths.AddUnique(Entry.PackagePath);
		}

		TArray<ULandscapeComponent*> Components;
		Proxy->GetComponents<ULandscapeComponent>(Components);
		for (ULandscapeComponent* Component : Components)
		{
			if (!Component) continue;
			++Entry.LandscapeComponents;
			if (Component && Component->GetLayerUpdateFlagPerMode() != 0)
			{
				++Entry.ComponentsWithPendingLayerUpdates;
			}
			if (Component && Component->IsRegistered() && Component->GetCollisionComponent())
			{
				++Entry.CollisionComponents;
				FLandscapeHeightCollisionSignature Signature;
				FString SignatureError;
				if (CaptureHeightCollisionSignature(Component->GetCollisionComponent(), Signature, SignatureError))
				{
					Entry.HeightSignatures.Add(MoveTemp(Signature));
				}
				else if (Entry.Error.IsEmpty())
				{
					Entry.Error = FString::Printf(TEXT("Height collision preflight failed: %s"), *SignatureError);
				}
			}
			else
			{
				++Entry.IneligibleCollisionComponents;
			}
		}
		Entry.Json->SetNumberField(TEXT("landscapeComponents"), Entry.LandscapeComponents);
		Entry.Json->SetNumberField(TEXT("collisionComponents"), Entry.CollisionComponents);
		Entry.Json->SetNumberField(TEXT("ineligibleCollisionComponents"), Entry.IneligibleCollisionComponents);
		Entry.Json->SetNumberField(TEXT("componentsWithPendingLayerUpdates"), Entry.ComponentsWithPendingLayerUpdates);
		Entry.Json->SetNumberField(TEXT("heightCollisionComponentsCaptured"), Entry.HeightSignatures.Num());
		if (Entry.Error.IsEmpty())
		{
			ValidateLandscapeCollisionPreflight(
				Entry.LandscapeComponents,
				Entry.CollisionComponents,
				Entry.HeightSignatures.Num(),
				Entry.ComponentsWithPendingLayerUpdates,
				Entry.bLandscapeLayersUpToDate,
				Entry.bTextureResourcesReady,
				Entry.Error);
		}
		if (!Entry.Error.IsEmpty())
		{
			Entry.Json->SetBoolField(TEXT("refreshed"), false);
			continue;
		}

	}

	const bool bBatchHeightPreflightPassed =
		Entries.Num() == Matches.Num() &&
		!Entries.ContainsByPredicate([](const FRefreshEntry& Entry)
		{
			return !Entry.Error.IsEmpty();
		});
	if (!bBatchHeightPreflightPassed)
	{
		// The selected proxy set is one safety unit. Updating the apparently-good
		// subset would leave the loaded landscape internally inconsistent and can
		// reproduce the stale-cache failure on the next save/reload.
		for (FRefreshEntry& Entry : Entries)
		{
			if (Entry.Error.IsEmpty())
			{
				Entry.Error = TEXT("Another matched proxy failed loaded/registered height-collision preflight; no matched proxy was mutated");
				Entry.Json->SetBoolField(TEXT("refreshed"), false);
			}
		}
	}

	FScopedLandscapePhysicalMaterialRecreateMode RecreateMode;
	if (!RecreateMode.IsValid())
	{
		return MCPError(TEXT("Required console variable landscape.ApplyPhysicalMaterialChangesImmediately was unavailable or could not be forced to zero; a higher-priority override may be active"));
	}

	for (FRefreshEntry& Entry : Entries)
	{
		if (!Entry.Error.IsEmpty()) continue;
		TArray<ULandscapeComponent*> Components;
		Entry.Proxy->GetComponents<ULandscapeComponent>(Components);
		for (ULandscapeComponent* Component : Components)
		{
			if (Component && Component->IsRegistered() && Component->GetCollisionComponent())
			{
				// UpdateCollisionLayerData invalidates the physical-material task but,
				// unlike ChangedPhysMaterial, intentionally does not tear down physics
				// before the asynchronous material output is ready.
				Component->UpdateCollisionLayerData();
			}
		}
		Entry.OutdatedBefore = Entry.Proxy->GetOudatedPhysicalMaterialComponentsCount();
		Entry.Json->SetNumberField(TEXT("outdatedBefore"), Entry.OutdatedBefore);
		// The return type changed between supported UE versions; ignoring it is
		// intentional. The exported outdated count below is the stable readback.
		Entry.Proxy->BuildPhysicalMaterial();
		Entry.bRefreshed = true;
		Entry.Json->SetBoolField(TEXT("refreshed"), true);
		++Refreshed;
		CollisionComponentsRefreshed += Entry.CollisionComponents;
		OutdatedBefore += Entry.OutdatedBefore;
	}

	// BuildPhysicalMaterial advances an asynchronous GPU readback. Re-enter the
	// exported build method after flushing render commands until it finalizes
	// every matched proxy, or until 70% of the request's budget is spent, which
	// leaves time to return a useful failure report before the bridge gives up.
	// Time spent preparing texture resources counts too. 600 s is the declared
	// timeout, for a call made outside a bridge request.
	const double BuildDeadline = StartedAt + MCPRequestContext::BudgetSeconds(600.0) * 0.7;
	bool bBuildTimedOut = false;
	while (Refreshed > 0)
	{
		int32 Remaining = 0;
		for (const FRefreshEntry& Entry : Entries)
		{
			if (Entry.bRefreshed) Remaining += Entry.Proxy->GetOudatedPhysicalMaterialComponentsCount();
		}
		if (Remaining == 0) break;
		if (FPlatformTime::Seconds() >= BuildDeadline)
		{
			bBuildTimedOut = true;
			break;
		}

		FlushRenderingCommands();
		for (FRefreshEntry& Entry : Entries)
		{
			if (Entry.bRefreshed && Entry.Proxy->GetOudatedPhysicalMaterialComponentsCount() > 0)
			{
				Entry.Proxy->BuildPhysicalMaterial();
			}
		}
		FPlatformProcess::Sleep(0.001f);
	}
	if (Refreshed > 0) FlushRenderingCommands();

	int32 CollisionComponentsRecreateRequested = 0;
	int32 CollisionComponentsRecreatedAfterBuild = 0;
	int32 CollisionComponentsUnchangedAfterBuild = 0;
	int32 OutdatedAfterBuild = 0;
	auto VerifyEntryHeightCollision = [](
		FRefreshEntry& Entry,
		const TCHAR* Phase,
		bool bWriteJsonField) -> bool
	{
		for (const FLandscapeHeightCollisionSignature& Baseline : Entry.HeightSignatures)
		{
			if (!IsValid(Baseline.Collision))
			{
				Entry.Error = FString::Printf(
					TEXT("Height collision verification failed %s: %s is no longer valid"),
					Phase, *Baseline.ComponentPath);
				if (bWriteJsonField) Entry.Json->SetBoolField(TEXT("heightCollisionVerified"), false);
				return false;
			}

			FLandscapeHeightCollisionSignature Current;
			FString SignatureError;
			if (!CaptureHeightCollisionSignature(Baseline.Collision, Current, SignatureError) ||
				!MatchesHeightCollisionSignature(Baseline, Current, SignatureError))
			{
				Entry.Error = FString::Printf(
					TEXT("Height collision verification failed %s: %s"), Phase, *SignatureError);
				if (bWriteJsonField) Entry.Json->SetBoolField(TEXT("heightCollisionVerified"), false);
				return false;
			}
		}
		if (bWriteJsonField) Entry.Json->SetBoolField(TEXT("heightCollisionVerified"), true);
		return true;
	};

	for (FRefreshEntry& Entry : Entries)
	{
		if (!Entry.bRefreshed) continue;
		Entry.OutdatedAfter = Entry.Proxy->GetOudatedPhysicalMaterialComponentsCount();
		Entry.Json->SetNumberField(TEXT("outdatedAfterBuild"), Entry.OutdatedAfter);
		Entry.Json->SetBoolField(TEXT("physicalMaterialCurrentAfterBuild"), Entry.OutdatedAfter == 0);
		OutdatedAfterBuild += Entry.OutdatedAfter;
		if (Entry.OutdatedAfter == 0)
		{
			// Prove that the material build did not touch raw or live heights before
			// tearing down the valid heightfield. The scoped CVar above prevents the
			// engine finalizer from recreating it early.
			if (!VerifyEntryHeightCollision(Entry, TEXT("after the physical-material build"), false))
			{
				continue;
			}

			// Recreate exactly once, after both dominant-layer and rendered physical
			// material data are current. RecreateCollision's return value only says
			// whether a request was made; the full live height tile below is proof
			// that a valid, unchanged geometry was produced.
			int32 EntryRecreateRequested = 0;
			int32 EntryRecreated = 0;
			int32 EntryUnchanged = 0;
			for (const FLandscapeHeightCollisionSignature& Baseline : Entry.HeightSignatures)
			{
				if (IsValid(Baseline.Collision) && Baseline.Collision->IsRegistered())
				{
					++EntryRecreateRequested;
					if (Baseline.Collision->RecreateCollision()) ++EntryRecreated;
					else ++EntryUnchanged;
				}
			}
			Entry.Json->SetNumberField(TEXT("collisionRecreateRequestedAfterBuild"), EntryRecreateRequested);
			Entry.Json->SetNumberField(TEXT("collisionRecreatedAfterBuild"), EntryRecreated);
			Entry.Json->SetNumberField(TEXT("collisionUnchangedAfterBuild"), EntryUnchanged);
			CollisionComponentsRecreateRequested += EntryRecreateRequested;
			CollisionComponentsRecreatedAfterBuild += EntryRecreated;
			CollisionComponentsUnchangedAfterBuild += EntryUnchanged;
			Entry.bHeightCollisionVerified =
				EntryRecreateRequested == Entry.HeightSignatures.Num() &&
				EntryRecreated == Entry.HeightSignatures.Num() &&
				VerifyEntryHeightCollision(Entry, TEXT("after the final collision recreation"), true);
			if (!Entry.bHeightCollisionVerified && Entry.Error.IsEmpty())
			{
				Entry.Error = TEXT("Not every captured collision component was explicitly recreated for the new physical-material mapping");
				Entry.Json->SetBoolField(TEXT("heightCollisionVerified"), false);
			}
		}
		else
		{
			Entry.Error = FString::Printf(
				TEXT("Physical-material build did not flush %d outdated component(s)%s"),
				Entry.OutdatedAfter, bBuildTimedOut ? TEXT(" before the timeout") : TEXT(""));
		}
	}

	// Read back after the build/recreation so the response reflects the final
	// in-memory derived state. Persistence is deliberately unsupported here:
	// ALandscapeProxy::PreSave can mutate edit-layer collision data.
	int32 OutdatedAfter = 0;
	int32 PhysicalMaterialsCurrent = 0;
	for (FRefreshEntry& Entry : Entries)
	{
		if (!Entry.bRefreshed) continue;
		Entry.OutdatedAfter = Entry.Proxy->GetOudatedPhysicalMaterialComponentsCount();
		Entry.Json->SetNumberField(TEXT("outdatedAfter"), Entry.OutdatedAfter);
		const bool bPhysicalMaterialCurrent = Entry.OutdatedAfter == 0;
		Entry.Json->SetBoolField(TEXT("physicalMaterialCurrent"), bPhysicalMaterialCurrent);
		OutdatedAfter += Entry.OutdatedAfter;
		if (bPhysicalMaterialCurrent)
		{
			++PhysicalMaterialsCurrent;
		}
		else if (Entry.Error.IsEmpty())
		{
			Entry.Error = FString::Printf(
				TEXT("Physical-material state has %d outdated component(s) after the build"),
				Entry.OutdatedAfter);
		}
	}
	const bool bBatchAccepted = !Matches.IsEmpty() && Entries.Num() == Matches.Num() &&
		!Entries.ContainsByPredicate([](const FRefreshEntry& Entry)
		{
			return !Entry.Error.IsEmpty();
		});
	if (!bBatchAccepted)
	{
		for (FRefreshEntry& Entry : Entries)
		{
			if (Entry.Error.IsEmpty())
			{
				Entry.Error = TEXT("Another matched proxy failed the post-build safety check; the matched batch was not accepted and must not be saved");
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> ActorResults;
	TArray<FString> FailedPackagePaths;
	int32 Failed = 0;
	int32 HeightCollisionComponentsVerified = 0;
	for (FRefreshEntry& Entry : Entries)
	{
		Entry.Json->SetBoolField(TEXT("saved"), false);
		if (Entry.bHeightCollisionVerified)
		{
			HeightCollisionComponentsVerified += Entry.HeightSignatures.Num();
		}
		if (!Entry.Error.IsEmpty())
		{
			++Failed;
			Entry.Json->SetStringField(TEXT("error"), Entry.Error);
			if (!Entry.PackagePath.IsEmpty()) FailedPackagePaths.AddUnique(Entry.PackagePath);
		}
		ActorResults.Add(MakeShared<FJsonValueObject>(Entry.Json));
	}

	auto ToJsonStrings = [](const TArray<FString>& Strings)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Strings.Num());
		for (const FString& String : Strings) Values.Add(MakeShared<FJsonValueString>(String));
		return Values;
	};

	auto Result = MCPSuccess();
	if (Failed > 0 || Matches.IsEmpty()) Result->SetBoolField(TEXT("success"), false);
	if (Refreshed > 0) MCPSetUpdated(Result);
	Result->SetStringField(TEXT("world"), World->GetPathName());
	Result->SetBoolField(TEXT("batchAccepted"), bBatchAccepted);
	Result->SetBoolField(TEXT("saveSupported"), false);
	Result->SetBoolField(TEXT("saveRequested"), false);
	Result->SetNumberField(TEXT("maxActors"), MaxActors);
	Result->SetNumberField(TEXT("loaded"), LoadedProxies.Num());
	Result->SetNumberField(TEXT("matched"), Matches.Num());
	Result->SetNumberField(TEXT("refreshed"), Refreshed);
	Result->SetNumberField(TEXT("collisionComponentsRefreshed"), CollisionComponentsRefreshed);
	Result->SetNumberField(TEXT("collisionComponentsRecreateRequested"), CollisionComponentsRecreateRequested);
	Result->SetNumberField(TEXT("collisionComponentsRecreatedAfterBuild"), CollisionComponentsRecreatedAfterBuild);
	Result->SetNumberField(TEXT("collisionComponentsUnchangedAfterBuild"), CollisionComponentsUnchangedAfterBuild);
	Result->SetNumberField(TEXT("heightCollisionComponentsVerified"), HeightCollisionComponentsVerified);
	Result->SetNumberField(TEXT("physicalMaterialsCurrent"), PhysicalMaterialsCurrent);
	Result->SetNumberField(TEXT("outdatedBefore"), OutdatedBefore);
	Result->SetNumberField(TEXT("outdatedAfterBuild"), OutdatedAfterBuild);
	Result->SetNumberField(TEXT("outdatedAfter"), OutdatedAfter);
	Result->SetBoolField(TEXT("buildTimedOut"), bBuildTimedOut);
	Result->SetNumberField(TEXT("textureResourceParents"), TextureResourcesReady.Num());
	int32 ReadyParents = 0;
	for (const TPair<ALandscape*, bool>& Pair : TextureResourcesReady) ReadyParents += Pair.Value ? 1 : 0;
	Result->SetNumberField(TEXT("textureResourceParentsReady"), ReadyParents);
	int32 UpToDateParents = 0;
	for (const TPair<ALandscape*, bool>& Pair : LandscapeLayersUpToDate) UpToDateParents += Pair.Value ? 1 : 0;
	Result->SetNumberField(TEXT("landscapeLayerParents"), LandscapeLayersUpToDate.Num());
	Result->SetNumberField(TEXT("landscapeLayerParentsUpToDate"), UpToDateParents);
	Result->SetNumberField(TEXT("saved"), 0);
	Result->SetNumberField(TEXT("failed"), Failed);
	Result->SetArrayField(TEXT("packagePaths"), ToJsonStrings(PackagePaths));
	Result->SetArrayField(TEXT("savedPackagePaths"), TArray<TSharedPtr<FJsonValue>>());
	Result->SetArrayField(TEXT("failedPackagePaths"), ToJsonStrings(FailedPackagePaths));
	Result->SetArrayField(TEXT("actors"), ActorResults);
	FString Note;
	if (Matches.IsEmpty())
	{
		Note = TEXT("No loaded LandscapeStreamingProxy actor matched. Unloaded proxies were not changed; pin them first with level(load_actor_descs), then rerun this action.");
	}
	else if (Failed > 0)
	{
		Note = FString::Printf(TEXT("%d of %d matched proxies failed; inspect the per-actor errors. Unloaded proxies were not changed."), Failed, Matches.Num());
	}
	else
	{
		Note = TEXT("Collision and physical-material data were rebuilt in memory and matched packages may now be dirty. No packages were saved. Unloaded proxies were not changed.");
	}
	Result->SetStringField(TEXT("note"), Note);
	// No inverse. Collision and physical-material data are DERIVED from the
	// landscape's weightmaps and heights, which this call does not touch - it
	// recomputes the output of a build step whose input is unchanged, and the
	// data it replaced was the stale result of the same computation. Nothing
	// restores a previous physical-material build, and the height-collision
	// verification above is what proves the terrain itself came through
	// untouched.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("This rebuilds derived collision and physical-material data from weightmaps this call never writes. "
			 "There is no call that restores the previous build, and none is needed: rebuilding again from the same "
			 "landscape produces the same result. No packages were saved."));
	return MCPResult(Result);
#endif // UE_MCP_HAS_5_8_API
}

#if WITH_DEV_AUTOMATION_TESTS && UE_MCP_HAS_5_8_API

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMCPLandscapePhysicalMaterialCollisionHeightSafetyTest,
	"UE.MCP.Landscape.PhysicalMaterialCollision.HeightSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMCPLandscapePhysicalMaterialCollisionHeightSafetyTest::RunTest(const FString& Parameters)
{
	const TArray<uint16> TerrainRaw = {
		32768, 32896, 32640, 33024,
		32768, 32960, 32576, 33152
	};
	const TArray<float> TerrainLive = {
		100.0f, 200.0f, 0.0f, 300.0f,
		100.0f, 250.0f, -50.0f, 400.0f
	};
	const FTransform Transform(FRotator::ZeroRotator, FVector(0.0, 0.0, 100.0), FVector(100.0));

	FLandscapeHeightCollisionSignature Baseline;
	FString Error;
	TestTrue(TEXT("varied raw terrain agrees with its complex and simple live heightfields"),
		BuildHeightCollisionSignature(TerrainRaw, 4, 2, 4, 2, TerrainLive, Transform, Baseline, Error));
	TestTrue(TEXT("baseline reports a non-flat height range"),
		Baseline.LiveMaxWorldZ > Baseline.LiveMinWorldZ);

	const TArray<uint16> FlatRaw = {
		32768, 32768, 32768, 32768,
		32768, 32768, 32768, 32768
	};
	FLandscapeHeightCollisionSignature Invalid;
	Error.Reset();
	TestFalse(TEXT("flat raw data cannot masquerade as the original live terrain"),
		BuildHeightCollisionSignature(FlatRaw, 4, 2, 4, 2, TerrainLive, Transform, Invalid, Error));
	TestTrue(TEXT("raw/live mismatch names the unsafe sample"), Error.Contains(TEXT("mismatch at sample")));

	TArray<float> FlatSimpleLive = TerrainLive;
	for (int32 Index = 4; Index < FlatSimpleLive.Num(); ++Index) FlatSimpleLive[Index] = 100.0f;
	Error.Reset();
	TestFalse(TEXT("flattened simple live collision is rejected"),
		BuildHeightCollisionSignature(TerrainRaw, 4, 2, 4, 2, FlatSimpleLive, Transform, Invalid, Error));

	const TArray<float> FlatLive = {
		100.0f, 100.0f, 100.0f, 100.0f,
		100.0f, 100.0f, 100.0f, 100.0f
	};
	FLandscapeHeightCollisionSignature Flattened;
	Error.Reset();
	TestTrue(TEXT("internally consistent flat collision can be signed"),
		BuildHeightCollisionSignature(FlatRaw, 4, 2, 4, 2, FlatLive, Transform, Flattened, Error));
	TestFalse(TEXT("a flattened raw/live pair cannot match the terrain baseline"),
		MatchesHeightCollisionSignature(Baseline, Flattened, Error));

	FString PreflightError;
	TestFalse(TEXT("pending edit-layer work fails preflight"),
		ValidateLandscapeCollisionPreflight(1, 1, 1, 1, true, true, PreflightError));
	TestTrue(TEXT("pending-work failure explains PreSave risk"),
		PreflightError.Contains(TEXT("pending edit-layer updates")));
	PreflightError.Reset();
	TestTrue(TEXT("complete idle collision coverage passes preflight"),
		ValidateLandscapeCollisionPreflight(1, 1, 1, 0, true, true, PreflightError));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && UE_MCP_HAS_5_8_API
