#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"
#include "Dom/JsonObject.h"

/**
 * Clothing authoring on a skeletal mesh: creating a clothing asset from a
 * render section and removing one (#2173).
 *
 * A separate class rather than another FAssetHandlers partition, so these
 * register themselves without reopening AssetHandlers.cpp. The actions still
 * live under the `asset` category on the wire. Binding stays with
 * bind_cloth_to_section in AssetHandlers_Mesh.cpp; both go through
 * MCPCloth::BindVerified in AssetClothShared.h.
 */
class FAssetClothHandlers
{
public:
	static void RegisterHandlers(class FMCPHandlerRegistry& Registry);

private:
	static TSharedPtr<FJsonValue> CreateClothingFromSection(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveClothingAsset(const TSharedPtr<FJsonObject>& Params);
};
