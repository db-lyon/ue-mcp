// Test-project fixture for #1918: a project subclass of UPlayerMappableKeySettings
// with fields of its own, the shape a game's key-rebinding screen adds (a tag
// naming the row, a section, an icon). set_player_mappable_settings takes it
// through settingsClass. It lives in the test project, never in the plugin.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "PlayerMappableKeySettings.h"
#include "MCPKeySettingsFixture.generated.h"

UCLASS(DefaultToInstanced, EditInlineNew)
class UE_MCP_API UMCPKeySettingsFixture : public UPlayerMappableKeySettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "MCP")
	FGameplayTag RowTag;

	UPROPERTY(EditAnywhere, Category = "MCP")
	FName Section;

	UPROPERTY(EditAnywhere, Category = "MCP")
	int32 SortOrder = 0;
};
