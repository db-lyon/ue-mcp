#include "EditorHandlers.h"
#include "HandlerDiscardPackage.h"
#include "HandlerCheckpoint.h"
#include "UE_MCP_BridgeModule.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerFunctionCall.h"
#include "HandlerCommitSave.h"
#include "HandlerPagination.h"
#include "HandlerLevelSwitch.h"
#include "HandlerSkinnedAsset.h"
#include "HandlerGeometryCollectionAsset.h"
#include "HandlerSceneCapture.h"
#include "Handlers/Editor/HandlerWindowPick.h"
#include "Handlers/Editor/HandlerSlateCapture.h"
#include "Handlers/Level/LevelHandlers.h"
#include "Handlers/HandlerEditorState.h"
#include "Misc/PackageName.h"

#include "MessageLogModule.h"
#include "IMessageLogListing.h"
#include "Logging/TokenizedMessage.h"
#include "Editor/EditorPerformanceSettings.h"
#include "Misc/ScopeExit.h"
#include "UObject/GCObjectScopeGuard.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Scalability.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "Editor/EditorEngine.h"
#include "Editor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/GameplayStatics.h"
#if UE_MCP_HAS_STRING_OUTPUT_DEVICE_HEADER
#include "Misc/StringOutputDevice.h"
#endif
// UE 5.4: FStringOutputDevice is declared in Containers/UnrealString.h, which CoreMinimal.h includes.
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EditorScriptingUtilities/Public/EditorAssetLibrary.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "IPythonScriptPlugin.h"
#include "Misc/Base64.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "ISettingsModule.h"
#include "Interfaces/IMainFrameModule.h"
#include "Modules/ModuleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ConfigContext.h"
#include "Misc/Paths.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "LevelEditorViewport.h"
#include "UnrealClient.h"
#include "Engine/GameViewportClient.h"
#include "ContentStreaming.h"
#include "RenderingThread.h"
#include "Misc/AutomationTest.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Slate/SceneViewport.h"
#include "HAL/PlatformMemory.h"
#include "Misc/App.h"
#include "Logging/MessageLog.h"
#include "HighResScreenshot.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/AppStyle.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Misc/OutputDeviceRedirector.h"
#include "FileHelpers.h"
#include "Internationalization/BreakIterator.h"
#include "Engine/Level.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Misc/DateTime.h"
#include "HAL/FileManager.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "EditorValidatorSubsystem.h"
#include "Containers/Ticker.h"
#include "SceneView.h"
#include "Components/PrimitiveComponent.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Materials/MaterialInterface.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
#include "GenericPlatform/GenericPlatformCrashContext.h"
#if PLATFORM_WINDOWS
#include "ILiveCodingModule.h"
#endif
#include "LevelEditorSubsystem.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "DesktopPlatformModule.h"
#include "HAL/PlatformProcess.h"
#include "Misc/MonitoredProcess.h"
#include "HandlerJsonProperty.h"
#include "HandlerPropertyText.h"
#include "JsonSerializer.h"
#include "Engine/Blueprint.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"

namespace
{
	struct FDirtyEditorPackages
	{
		TArray<FString> Content;
		TArray<FString> Maps;
	};

	FDirtyEditorPackages CollectDirtyEditorPackages()
	{
		FDirtyEditorPackages Dirty;
		TArray<UPackage*> DirtyPackages;
		FEditorFileUtils::GetDirtyContentPackages(DirtyPackages);
		FEditorFileUtils::GetDirtyWorldPackages(DirtyPackages);
		for (UPackage* Package : DirtyPackages)
		{
			if (!Package || !Package->IsDirty())
			{
				continue;
			}

			const FString PackageName = Package->GetName();
			if (PackageName.StartsWith(TEXT("/Script/")))
			{
				continue;
			}

			(Package->ContainsMap() ? Dirty.Maps : Dirty.Content).AddUnique(PackageName);
		}

		Dirty.Content.Sort();
		Dirty.Maps.Sort();
		return Dirty;
	}

	bool ResolveEditorObjectFromPath(const FString& ObjectPath, UObject*& OutObject, FString& OutResolvedKind, FString& OutError)
	{
		UObject* Object = LoadObject<UObject>(nullptr, *ObjectPath);
		if (!Object)
		{
			Object = StaticFindObject(UObject::StaticClass(), nullptr, *ObjectPath);
		}
		if (!Object)
		{
			Object = UEditorAssetLibrary::LoadAsset(ObjectPath);
		}
		if (!Object)
		{
			OutError = FString::Printf(TEXT("Object not found: %s"), *ObjectPath);
			return false;
		}

		OutResolvedKind = TEXT("object");
		if (UClass* Cls = Cast<UClass>(Object))
		{
			Object = Cls->GetDefaultObject();
			OutResolvedKind = TEXT("classDefaultObject");
		}
		else if (UBlueprint* BP = Cast<UBlueprint>(Object))
		{
			if (!BP->GeneratedClass)
			{
				OutError = FString::Printf(TEXT("Blueprint has no generated class: %s"), *ObjectPath);
				return false;
			}
			Object = BP->GeneratedClass->GetDefaultObject();
			OutResolvedKind = TEXT("blueprintDefaultObject");
		}

		if (!Object)
		{
			OutError = FString::Printf(TEXT("Resolved object is null: %s"), *ObjectPath);
			return false;
		}

		OutObject = Object;
		return true;
	}

	/** Persist the package editor(set_property) wrote into and record the outcome.
	 *  A native class default has no file, so it is reported unsaved without failing;
	 *  a map package keeps the editor's own save path behind the write guard. */
	void EditorSetPropertyPersist(UObject* Asset, const FString& AssetPath, const FString& PropertyPath, const TSharedPtr<FJsonObject>& Result)
	{
		UPackage* Package = Asset ? Asset->GetOutermost() : nullptr;
		if (Package && Package->HasAnyPackageFlags(PKG_CompiledIn))
		{
			// A settings class keeps its defaults in an ini, not a package (#1566).
			if (FEditorHandlers::PersistConfigProperty(Asset, PropertyPath, Result)) return;
			Result->SetBoolField(TEXT("saved"), false);
			Result->SetStringField(TEXT("saveNote"), TEXT("A native class default has no package file; the change lives in memory for this editor session."));
			return;
		}
		FString SaveError;
		bool bSaved = false;
		// A level's actors and components are not assets: save the map or external actor package itself (#1315).
		if (Package && (Package->ContainsMap() || Asset->GetTypedOuter<ULevel>() != nullptr))
		{
			bSaved = !MCPPackageWriteBlocked(Asset, SaveError) && UEditorLoadingAndSavingUtils::SavePackages({ Package }, /*bOnlyDirty=*/true);
			if (!bSaved && SaveError.IsEmpty())
			{
				SaveError = TEXT("The editor refused to save the level package. The output log carries the reason.");
			}
		}
		else
		{
			bSaved = SaveAssetPackageChecked(Asset, SaveError);
		}
		MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	}

	TSharedPtr<FJsonObject> DescribeProperty(FProperty* Prop, const void* ValuePtr, UObject* Owner, bool bIncludeValue)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		if (!Prop)
		{
			return Obj;
		}

		Obj->SetStringField(TEXT("name"), Prop->GetName());
		Obj->SetStringField(TEXT("type"), Prop->GetCPPType());
		Obj->SetBoolField(TEXT("editable"), Prop->HasAnyPropertyFlags(CPF_Edit));
		Obj->SetBoolField(TEXT("blueprintVisible"), Prop->HasAnyPropertyFlags(CPF_BlueprintVisible));
		Obj->SetBoolField(TEXT("config"), Prop->HasAnyPropertyFlags(CPF_Config));
		Obj->SetBoolField(TEXT("transient"), Prop->HasAnyPropertyFlags(CPF_Transient));

		if (bIncludeValue && ValuePtr)
		{
			Obj->SetField(TEXT("value"), FMCPJsonSerializer::SerializeValue(ValuePtr, Prop));

			FString ValueText;
			Prop->ExportText_Direct(ValueText, ValuePtr, ValuePtr, Owner, PPF_None);
			Obj->SetStringField(TEXT("valueText"), ValueText);

			// #820: say outright whether this text can be copied back into a
			// setter. A TMap with a struct key exports pairs that do not read
			// back, and writing that text used to empty the map. `value` always
			// round-trips; `valueText` does not always.
			if (MCPPropertyText::ContainsMap(Prop))
			{
				Obj->SetBoolField(TEXT("valueTextRoundTrips"),
					MCPPropertyText::ExportedTextRoundTrips(Prop, ValuePtr, Owner));
			}
		}

		return Obj;
	}
}

void FEditorHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	// Reports parameters its handlers never read (#1057).
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("editor"));

	// Install log capture ring buffer (#82)
	FMCPLogCapture::Get().Install();

	// #1057: a handler registered with a spec declares its parameters here and
	// nowhere else. The TS surface for it is generated from a recording of these
	// (npm run specs:record, then npm run specs:generate), and each alias is
	// renamed to its parameter by the registry before the handler runs.
	// A handler that would run a command, a script, a build, PIE, a trace or a
	// save under the contract test's values is ContractExempt, and its source is
	// held to its spec instead. execute_python and request_editor_shutdown have
	// no bridge action of their own, so they carry no spec.
	using EType = EMCPParamType;
	Registry.RegisterHandler(TEXT("get_shader_compile_status"), &GetShaderCompileStatus, {
		MCPParam::Optional(TEXT("waitUntilIdle"), EType::Boolean, TEXT("Poll between game-thread ticks until shaders are idle; timeoutMs is the server routing budget (default 60000)")),
	});
	const TArray<FMCPParamSpec> NoParams;
	auto ChannelListParam = [](const TCHAR* Name, const TCHAR* Description)
	{
		return MCPParam::Optional(Name, EType::Array, Description).Items(EType::String).Or(EType::String);
	};
	auto ObjectPathParam = [](const TCHAR* Description)
	{
		return MCPParam::Required(TEXT("objectPath"), EType::String, Description).Alias(TEXT("path")).Alias(TEXT("assetPath"));
	};
	auto PropertyNameParam = []()
	{
		return MCPParam::Required(TEXT("propertyName"), EType::String, TEXT("Property name; dotted and indexed paths reach component and struct fields"));
	};
	auto ActorLabelParam = []()
	{
		return MCPSharedParam::ActorLabel();
	};
	auto ActorPathParam = []()
	{
		return MCPSharedParam::ActorPath();
	};
	auto WorldParam = []()
	{
		return MCPSharedParam::World();
	};
	auto PieInstanceParam = []()
	{
		return MCPSharedParam::PieInstance().Describe(TEXT("PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances"));
	};
	auto ViewportIndexParam = []()
	{
		return MCPParam::Optional(TEXT("viewportIndex"), EType::Number, TEXT("Level viewport to act on (default the active one)"));
	};
	auto CursorParam = []()
	{
		return MCPParam::Optional(TEXT("cursor"), EType::String, TEXT("Resume a paged read: pass back the nextCursor from the previous page, unmodified"));
	};
	auto LimitParam = [](const TCHAR* Description)
	{
		return MCPParam::Optional(TEXT("limit"), EType::Number, Description);
	};
	auto RuntimeTargetParams = []()
	{
		return TArray<FMCPParamSpec>{
			MCPParam::Optional(TEXT("objectPath"), EType::String, TEXT("Object path of the live instance. Wins over target")),
			MCPParam::Optional(TEXT("target"), EType::String, TEXT("gameinstance | gamemode | gamestate | playercontroller | playerpawn | subsystem")),
			MCPParam::Optional(TEXT("subsystemClass"), EType::String, TEXT("Subsystem class name or /Script path, with target=subsystem: world, game instance, local player (by playerIndex), engine or editor")),
			MCPParam::Optional(TEXT("playerIndex"), EType::Number, TEXT("Player index for target=playercontroller, playerpawn, or a LocalPlayer subsystem (default 0)")),
			MCPParam::Optional(TEXT("propertyPath"), EType::String, TEXT("Dotted chain of object-reference properties followed from objectPath or target to the object actually used, e.g. GameSettings.Game Settings; a segment may index an array (Items[2]) or name a component on an actor")),
		};
	};

	Registry.RegisterHandler(TEXT("execute_command"), &ExecuteCommand, {
		MCPParam::Optional(TEXT("command"), EType::String, TEXT("Console command to run")),
		MCPParam::Optional(TEXT("commands"), EType::Array, TEXT("Several console commands, run in order in the same world; results[] reports each one")).Items(EType::String),
		MCPParam::Optional(TEXT("continueOnError"), EType::Boolean, TEXT("With commands: keep going after a command fails (default false, stop at the first failure)")),
		MCPSharedParam::World().Describe(TEXT("editor (default) | pie | auto: pie runs it as a PIE player, through that player's console, cheat manager and world")),
		MCPSharedParam::PieInstance().Describe(TEXT("PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances")),
		MCPParam::Optional(TEXT("playerIndex"), EType::Number, TEXT("Local player whose console runs a PIE command (default 0)")),
	}, MCPSpec::ExactlyOne({ { TEXT("command") }, { TEXT("commands") } }).ContractExempt(TEXT("runs a console command")));
	Registry.RegisterHandler(TEXT("execute_python"), &ExecutePython);
	// `args` on run_python_file and the invoke_* handlers takes one of four
	// forms. One category key has one type, so all five declare the same forms;
	// MCPReadPythonArgs and MCPReadFunctionArgs accept the ones each handler
	// can use and refuse the rest (#811).
	const TArray<EMCPValueForm> ArgForms = {
		EMCPValueForm::ArgMap, EMCPValueForm::StringList, EMCPValueForm::ArgEntryList, EMCPValueForm::String,
	};
	auto FunctionArgsParam = [&ArgForms]()
	{
		return MCPParam::Optional(TEXT("args"), EType::Any,
			TEXT("Function arguments: an object mapping parameter name to value (a struct value takes a JSON object such as {X,Y,Z} or export text), an entry list [{name, value}], or a JSON string of either")).OneOfForms(ArgForms);
	};
	Registry.RegisterHandler(TEXT("run_python_file"), &RunPythonFile, {
		MCPParam::Required(TEXT("filePath"), EType::String, TEXT("Path to the .py file: absolute, or relative to the project directory, such as Tools/import_assets.py")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("entryPoint"), EType::String, TEXT("Function in the file to call after loading it under runName (default ue_mcp_entry, so its main guard does not fire); its return value comes back as result")),
		MCPParam::Optional(TEXT("runName"), EType::String, TEXT("Module name to run the file under through runpy, with sys.argv set to the file plus args. __main__ makes an if __name__ == '__main__' guard fire")),
		MCPParam::Optional(TEXT("asMain"), EType::Boolean, TEXT("Shorthand for runName __main__ (default false)")),
		MCPParam::Optional(TEXT("args"), EType::Any,
			TEXT("Positional arguments, as sys.argv[1:] or, with entryPoint, the call's arguments: a list of strings, a JSON array string, or one string. A parameter map is refused")).OneOfForms(ArgForms),
		MCPParam::Optional(TEXT("kwargs"), EType::Object, TEXT("Keyword arguments for the entryPoint call")),
		MCPParam::Optional(TEXT("resultVariable"), EType::String, TEXT("Top-level Python variable to return as result, separate from the log (default result with entryPoint)")),
		MCPParam::Optional(TEXT("captureLog"), EType::Boolean, TEXT("false drops everything the script logged except its errors (default true)")),
		MCPParam::Optional(TEXT("maxLogChars"), EType::Number, TEXT("Keep only the last N characters of logged output")),
	}, MCPSpec::ContractExempt(TEXT("runs a Python file")));
	Registry.RegisterHandler(TEXT("set_property"), &SetProperty, {
		ObjectPathParam(TEXT("Object, asset, class or Blueprint path. A class or Blueprint resolves to its default object")),
		PropertyNameParam(),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("New value as structured JSON, the form get_property returns under value")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the package to disk after the write (default true; false leaves it dirty)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("get_property"), &GetProperty, {
		ObjectPathParam(TEXT("Object, asset, class or Blueprint path. A class or Blueprint resolves to its default object")),
		PropertyNameParam(),
	});
	Registry.RegisterHandler(TEXT("describe_object"), &DescribeObject, {
		ObjectPathParam(TEXT("Object, asset, class or Blueprint path. A class or Blueprint resolves to its default object")),
		MCPParam::Optional(TEXT("includeProperties"), EType::Boolean, TEXT("Include reflected property metadata (default true)")),
		MCPParam::Optional(TEXT("includeValues"), EType::Boolean, TEXT("Include current property values (default false)")),
		MCPParam::Optional(TEXT("propertyNames"), EType::Array, TEXT("Dotted or indexed property paths to report instead of every property")).Items(EType::String),
	});
	{
		// Exposed by the project tool, so its spec generates into that module.
		FMCPHandlerRegistry::FCategoryScope ProjectScope(Registry, TEXT("project"));
		Registry.RegisterHandler(TEXT("set_config"), &SetConfig, {
			MCPParam::Optional(TEXT("configName"), EType::String, TEXT("Config to write: Engine, Game, Input... or a file name ending .ini (default DefaultEngine.ini)")).Alias(TEXT("configFile")),
			MCPParam::Required(TEXT("section"), EType::String, TEXT("INI section")),
			MCPParam::Required(TEXT("key"), EType::String, TEXT("INI key")),
			MCPParam::Required(TEXT("value"), EType::String, TEXT("INI value")),
		}, MCPSpec::ContractExempt(TEXT("writes an INI file under the project's Config folder")));
		// #1566: Maps & Modes, typed and validated, with the stored values read back.
		Registry.RegisterHandler(TEXT("get_maps_settings"), &GetMapsSettings, NoParams);
		Registry.RegisterHandler(TEXT("set_maps_settings"), &SetMapsSettings, {
			MCPParam::Optional(TEXT("globalDefaultGameMode"), EType::String, TEXT("Default GameMode: a GameModeBase class as a /Script path, short name or Blueprint asset path; empty clears")),
			MCPParam::Optional(TEXT("globalDefaultServerGameMode"), EType::String, TEXT("Dedicated server GameMode, same forms; empty clears")),
			MCPParam::Optional(TEXT("gameInstanceClass"), EType::String, TEXT("GameInstance class, same forms; empty clears")),
			MCPParam::Optional(TEXT("gameDefaultMap"), EType::String, TEXT("Game default map as a world asset path, /Game/Maps/MyMap; empty clears")),
			MCPParam::Optional(TEXT("serverDefaultMap"), EType::String, TEXT("Dedicated server default map, same form; empty clears")),
			MCPParam::Optional(TEXT("editorStartupMap"), EType::String, TEXT("Map the editor opens at startup, same form; empty clears")),
			MCPParam::Optional(TEXT("transitionMap"), EType::String, TEXT("Seamless travel transition map, same form; empty clears")),
		}, MCPSpec::AtLeastOne({
			{ TEXT("globalDefaultGameMode") }, { TEXT("globalDefaultServerGameMode") }, { TEXT("gameInstanceClass") },
			{ TEXT("gameDefaultMap") }, { TEXT("serverDefaultMap") }, { TEXT("editorStartupMap") }, { TEXT("transitionMap") },
		}).ContractExempt(TEXT("writes DefaultEngine.ini under the project's Config folder")));
	}
	Registry.RegisterHandler(TEXT("get_viewport_info"), &GetViewportInfo, NoParams);
	Registry.RegisterHandler(TEXT("hit_test_viewport_pixel"), &HitTestViewportPixel, {
		MCPParam::Required(TEXT("x"), EType::Number, TEXT("Viewport pixel X")),
		MCPParam::Required(TEXT("y"), EType::Number, TEXT("Viewport pixel Y")),
		MCPParam::Optional(TEXT("width"), EType::Number, TEXT("Viewport width to read x against, when picking from a screenshot of another resolution")),
		MCPParam::Optional(TEXT("height"), EType::Number, TEXT("Viewport height to read y against, when picking from a screenshot of another resolution")),
		MCPParam::Optional(TEXT("maxDistance"), EType::Number, TEXT("Max ray length in cm (default 200000)")),
		MCPParam::Optional(TEXT("ignoreActors"), EType::Array, TEXT("Actor labels to skip")).Items(EType::String),
	});
	Registry.RegisterHandler(TEXT("get_runtime_values"), &GetRuntimeValues, {
		MCPParam::Optional(TEXT("classFilter"), EType::String, TEXT("Actor or component class name substring; omit to match every actor")),
		MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("Root every path at the component with this instance name")),
		MCPParam::Required(TEXT("paths"), EType::Array, TEXT("Dotted property or function paths to evaluate per match. A function segment may carry literal arguments, e.g. GetBalance(gold, 2)")).Items(EType::String),
		WorldParam(),
		PieInstanceParam(),
	});
	Registry.RegisterHandler(TEXT("get_editor_performance_stats"), &GetEditorPerformanceStats, NoParams);
	Registry.RegisterHandler(TEXT("get_output_log"), &GetOutputLog, {
		MCPParam::Optional(TEXT("maxLines"), EType::Integer, TEXT("How far back into the ring buffer to read (default 100, or the whole 4096-line buffer when filter or category is given)")).Alias(TEXT("lastN")),
		MCPParam::Optional(TEXT("filter"), EType::String, TEXT("Case-insensitive substring the message must contain")),
		MCPParam::Optional(TEXT("category"), EType::String, TEXT("Case-insensitive substring the log category must contain")),
		CursorParam(),
		LimitParam(TEXT("Lines on this page (default 200, max 4096)")),
	});
	Registry.RegisterHandler(TEXT("search_log"), &SearchLog, {
		MCPParam::Required(TEXT("query"), EType::String, TEXT("Case-insensitive substring to search the captured log for")),
		MCPParam::Optional(TEXT("maxResults"), EType::Integer, TEXT("Cap on matching lines collected out of the 4096-line ring buffer (default 4096)")),
		CursorParam(),
		LimitParam(TEXT("Matches on this page (default 100, max 4096)")),
	});
	Registry.RegisterHandler(TEXT("get_message_log"), &GetMessageLog, {
		MCPParam::Optional(TEXT("logName"), EType::String, TEXT("Listing to read (MapCheck, AssetCheck, PIE, LoadErrors...); omit to list the registered ones")),
		MCPParam::Optional(TEXT("maxLines"), EType::Integer, TEXT("Messages to return (default 200)")),
		MCPParam::Optional(TEXT("severity"), EType::String, TEXT("Severity-name substring: Error | Warning | PerformanceWarning | Info")),
	});
	// #1828: Map Check runs and UMapCheckSubsystem logging, and Python's additional sys.path entries.
	RegisterMapCheckHandlers(Registry);
	RegisterPythonPathHandlers(Registry);
	Registry.RegisterHandler(TEXT("get_build_status"), &GetBuildStatus, NoParams);
	const FMCPParamSpec WaitForAssetRegistry = MCPParam::Optional(TEXT("waitForAssetRegistry"), EType::Boolean, TEXT("start only: block until the AssetRegistry initial scan completes, since PIE silently no-ops during it on a cold editor (default true)")).Default(true);
	const FMCPParamSpec AssetRegistryTimeout = MCPParam::Optional(TEXT("assetRegistryTimeoutSeconds"), EType::Number, TEXT("start only: how long to wait for that scan (default 180)")).Default(180.0);
	Registry.RegisterHandler(TEXT("pie_control"), &PieControl, {
		MCPParam::Optional(TEXT("pieAction"), EType::String, TEXT("start | stop | status (default status)")),
		WaitForAssetRegistry,
		AssetRegistryTimeout,
	}, MCPSpec::ContractExempt(TEXT("starts and stops Play In Editor")));
	// The Blueprint-error bypass start. The server decides whether the caller
	// may bypass the prompt and names the source; the enum is the list the
	// bridge recognizes, published so the server never keeps its own copy.
	Registry.RegisterHandler(TEXT("pie_start_ignoring_blueprint_errors"), &PieStartIgnoringBlueprintErrors, {
		MCPParam::Required(TEXT("authorizationSource"), EType::String, TEXT("Who authorized the bypass: user_approval (an approval prompt the user accepted) or config (the standing pie.allowIgnoreBlueprintErrors opt-in)"))
			.Enum({ TEXT("user_approval"), TEXT("config") }),
		WaitForAssetRegistry,
		AssetRegistryTimeout,
	}, MCPSpec::ContractExempt(TEXT("starts Play In Editor"))
		.ServerInternal(TEXT("editor(play_in_editor_ignore_blueprint_errors), after the server authorizes the launch")));
	Registry.RegisterHandler(TEXT("capture_screenshot"), &CaptureScreenshot, {
		MCPParam::Required(TEXT("filename"), EType::String, TEXT("Image path to write: absolute, or relative to the project folder (Saved/Renders/shot.png). A bare file name with no folder lands in Saved/Screenshots. .png is appended without an image extension")).Alias(TEXT("outputPath")),
		MCPParam::Optional(TEXT("target"), EType::String, TEXT("auto (default) | pie | editor | window")),
		PieInstanceParam(),
		MCPParam::Optional(TEXT("worldPath"), EType::String, TEXT("Exact PIE UWorld path or name to capture")),
	}, MCPSpec::ContractExempt(TEXT("writes an image file")));
	Registry.RegisterHandler(TEXT("set_viewport_camera"), &SetViewportCamera, {
		MCPParam::Optional(TEXT("location"), EType::Vec3, TEXT("Camera location")),
		MCPParam::Optional(TEXT("rotation"), EType::Rotator, TEXT("Camera rotation")),
		MCPParam::Optional(TEXT("projection"), EType::String, TEXT("perspective | top | bottom | left | right | front | back | orthoFreelook. Switched before the pose is applied")),
		MCPParam::Optional(TEXT("viewportType"), EType::String, TEXT("Perspective | Top | Bottom | Left | Right | Front | Back | OrthoFreelook")),
		MCPParam::Optional(TEXT("orthoZoom"), EType::Number, TEXT("Orthographic zoom, within the engine's own limits")),
		MCPParam::Optional(TEXT("gameView"), EType::Boolean, TEXT("Game view on or off: hides editor-only sprites, icons and selection, as G does")),
		MCPParam::Optional(TEXT("showFlags"), EType::Object, TEXT("Show flag name to true or false, such as {\"Fog\": false, \"Bloom\": false}; names as the ShowFlag.<Name> console variables spell them")),
	});
	// A batch is one undo transaction, so nothing that walks or splits the undo
	// stack can run inside one.
	const TCHAR* const UndoInBatch = TEXT("inside a batch it would undo or redo the batch's own earlier steps; call it after the batch");
	const TCHAR* const TransactionInBatch = TEXT("a batch is already one transaction, and this would split or abort it; leave the batch to record the transaction");
	Registry.RegisterHandler(TEXT("undo"), &Undo, NoParams, MCPSpec::ContractExempt(TEXT("undoes the last editor transaction")).RefusedInBatch(UndoInBatch));
	Registry.RegisterHandler(TEXT("redo"), &Redo, NoParams, MCPSpec::ContractExempt(TEXT("redoes the last undone editor transaction")).RefusedInBatch(UndoInBatch));
	Registry.RegisterHandler(TEXT("get_viewport_state"), &GetViewportState, {
		ViewportIndexParam(),
	});
	Registry.RegisterHandler(TEXT("set_view_mode"), &SetViewMode, {
		MCPParam::Required(TEXT("viewMode"), EType::String, TEXT("Lit | Unlit | Wireframe | LightingOnly | DetailLighting | ShaderComplexity | ... get_viewport_state lists what this build supports")),
		ViewportIndexParam(),
	});
	Registry.RegisterHandler(TEXT("set_buffer_visualization"), &SetBufferVisualization, {
		MCPParam::Required(TEXT("buffer"), EType::String, TEXT("Buffer to show full screen: Velocity, SceneDepth, BaseColor, WorldNormal and the rest this engine defines (an unknown name lists them); Overview for the grid of all buffers; off to leave buffer visualization")),
		MCPParam::Optional(TEXT("target"), EType::String, TEXT("editor (default) for a level viewport, pie for the running game viewport")).Enum({ TEXT("editor"), TEXT("pie") }),
		MCPParam::Optional(TEXT("viewMode"), EType::String, TEXT("With buffer=off, the view mode to return to (default Lit)")),
		ViewportIndexParam(),
		PieInstanceParam(),
	});
	Registry.RegisterHandler(TEXT("set_viewport_exposure"), &SetViewportExposure, {
		MCPParam::Optional(TEXT("ev100"), EType::Number, TEXT("Fixed EV100 to pin the viewport to; implies fixed exposure")),
		MCPParam::Optional(TEXT("fixed"), EType::Boolean, TEXT("Use a fixed exposure rather than eye adaptation")),
		MCPParam::Optional(TEXT("mode"), EType::String, TEXT("fixed | auto")),
		ViewportIndexParam(),
	});
	Registry.RegisterHandler(TEXT("set_viewport_view"), &SetViewportView, {
		MCPParam::Optional(TEXT("fov"), EType::Number, TEXT("Field of view in degrees, greater than 0 and less than 180")),
		MCPParam::Optional(TEXT("nearClip"), EType::Number, TEXT("Near clip plane; negative clears the override")),
		MCPParam::Optional(TEXT("farClip"), EType::Number, TEXT("Far clip plane override")),
		MCPParam::Optional(TEXT("viewportType"), EType::String, TEXT("Perspective | Top | Bottom | Left | Right | Front | Back | OrthoFreelook")),
		MCPParam::Optional(TEXT("cameraSpeed"), EType::Number, TEXT("Viewport camera speed, greater than 0")),
		ViewportIndexParam(),
	});
	Registry.RegisterHandler(TEXT("set_game_view"), &SetGameView, {
		MCPParam::Optional(TEXT("enabled"), EType::Boolean, TEXT("Hide editor-only overlays (default true); false shows them again")),
		ViewportIndexParam(),
	}, MCPSpec::ContractExempt(TEXT("toggles game view on a live level viewport")));
	Registry.RegisterHandler(TEXT("redraw_viewport"), &RedrawViewport, {
		MCPParam::Optional(TEXT("allViewports"), EType::Boolean, TEXT("Redraw every level viewport rather than one (default false)")),
		MCPParam::Optional(TEXT("invalidateHitProxies"), EType::Boolean, TEXT("Also invalidate hit proxies, needed before a hit test (default true)")),
		ViewportIndexParam(),
	});
	Registry.RegisterHandler(TEXT("begin_editor_transaction"), &BeginEditorTransaction, {
		MCPParam::Optional(TEXT("description"), EType::String, TEXT("Undo-stack label for the transaction (default MCP Edit)")).Alias(TEXT("label")),
	}, MCPSpec::ContractExempt(TEXT("opens an undo transaction")).RefusedInBatch(TransactionInBatch));
	Registry.RegisterHandler(TEXT("end_editor_transaction"), &EndEditorTransaction, NoParams,
		MCPSpec::ContractExempt(TEXT("commits the open undo transaction")).RefusedInBatch(TransactionInBatch));
	Registry.RegisterHandler(TEXT("cancel_editor_transaction"), &CancelEditorTransaction, {
		MCPParam::Optional(TEXT("index"), EType::Number, TEXT("Which open transaction to cancel (default 0)")),
	}, MCPSpec::ContractExempt(TEXT("cancels the open undo transaction and restores what it touched")).RefusedInBatch(TransactionInBatch));
	Registry.RegisterHandler(TEXT("get_undo_state"), &GetUndoState, NoParams);
	Registry.RegisterHandler(TEXT("undo_redo_steps"), &UndoRedoSteps, {
		MCPParam::Optional(TEXT("steps"), EType::Integer, TEXT("How many steps to apply (default 1)")),
		MCPParam::Optional(TEXT("direction"), EType::String, TEXT("undo (default) | redo")),
	}, MCPSpec::RefusedInBatch(UndoInBatch));
	Registry.RegisterHandler(TEXT("get_transaction_history"), &GetTransactionHistory, {
		MCPParam::Optional(TEXT("maxEntries"), EType::Number, TEXT("Cap on entries returned (default 50)")),
	});
	// Insights trace control, frame timing and standalone runs, in
	// EditorHandlers_Profiling.cpp.
	Registry.RegisterHandler(TEXT("start_insights_trace"), &StartInsightsTrace, {
		ChannelListParam(TEXT("channels"), TEXT("Trace channels or a preset, as an array or a comma-separated string (default 'default'). list_trace_channels lists what this build registers")),
		MCPParam::Optional(TEXT("traceTarget"), EType::String, TEXT("file (default, writes a .utrace) | network (streams to a trace server) | none (memory only)")),
		MCPParam::Optional(TEXT("file"), EType::String, TEXT(".utrace path to write, absolute or relative (default a timestamped file under <Project>/Saved/Profiling)")),
		MCPParam::Optional(TEXT("host"), EType::String, TEXT("Trace server for traceTarget=network (default 127.0.0.1)")),
		MCPParam::Optional(TEXT("truncate"), EType::Boolean, TEXT("Overwrite the target file if it exists (default true)")),
		MCPParam::Optional(TEXT("excludeTail"), EType::Boolean, TEXT("Drop events buffered before the trace started (default false)")),
	}, MCPSpec::ContractExempt(TEXT("starts an Insights trace")));
	Registry.RegisterHandler(TEXT("stop_insights_trace"), &StopInsightsTrace, NoParams,
		MCPSpec::ContractExempt(TEXT("stops the running Insights trace")));
	Registry.RegisterHandler(TEXT("pause_insights_trace"), &PauseInsightsTrace, {
		MCPParam::Optional(TEXT("paused"), EType::Boolean, TEXT("true pauses the running trace, false resumes it (default true)")),
	}, MCPSpec::ContractExempt(TEXT("pauses or resumes the running Insights trace")));
	Registry.RegisterHandler(TEXT("get_insights_trace_status"), &GetInsightsTraceStatus, NoParams);
	Registry.RegisterHandler(TEXT("list_trace_channels"), &ListTraceChannels, {
		MCPParam::Optional(TEXT("filter"), EType::String, TEXT("Case-insensitive substring over channel name and description")),
		MCPParam::Optional(TEXT("enabledOnly"), EType::Boolean, TEXT("Only channels that are currently on (default false)")),
	});
	Registry.RegisterHandler(TEXT("set_trace_channels"), &SetTraceChannels, {
		ChannelListParam(TEXT("enable"), TEXT("Channels to turn on, as an array or a comma-separated string")),
		ChannelListParam(TEXT("disable"), TEXT("Channels to turn off, as an array or a comma-separated string")),
	}, MCPSpec::ContractExempt(TEXT("switches trace channels on and off")));
	Registry.RegisterHandler(TEXT("begin_profile_region"), &BeginProfileRegion, {
		MCPParam::Required(TEXT("regionName"), EType::String, TEXT("Name the bracket is keyed by; end_profile_region closes it")),
		MCPParam::Optional(TEXT("regionCategory"), EType::String, TEXT("Category shown alongside the region in Unreal Insights")),
	}, MCPSpec::ContractExempt(TEXT("opens a profiling region")));
	Registry.RegisterHandler(TEXT("end_profile_region"), &EndProfileRegion, {
		MCPParam::Required(TEXT("regionName"), EType::String, TEXT("Name the region was opened under")),
	});
	Registry.RegisterHandler(TEXT("add_trace_bookmark"), &AddTraceBookmark, {
		MCPParam::Required(TEXT("bookmarkName"), EType::String, TEXT("Label for the timeline marker")),
	}, MCPSpec::ContractExempt(TEXT("writes a bookmark into the running trace")));
	Registry.RegisterHandler(TEXT("get_frame_timing"), &GetFrameTiming, {
		MCPParam::Optional(TEXT("cpuGpuMarginPercent"), EType::Number, TEXT("How far ahead one side must be before the frame is called bound by it (default 10)")),
	});
	// Waits for the profiled frame behind a deferred answer, up to timeoutSeconds (max 60).
	Registry.RegisterHandlerWithTimeout(TEXT("profile_gpu"), &ProfileGpu, 90.0f, {
		MCPParam::Optional(TEXT("minInclusiveMs"), EType::Number, TEXT("Drop passes, and everything under them, below this many milliseconds; queue roots stay (default 0.05, 0 keeps every pass)")),
		MCPParam::Optional(TEXT("maxDepth"), EType::Integer, TEXT("Deepest level kept, the queue root being 0 (default every level)")),
		MCPParam::Optional(TEXT("topPasses"), EType::Integer, TEXT("Rows in topPasses, the passes with the most exclusive time across every queue (default 20, max 200)")),
		MCPParam::Optional(TEXT("timeoutSeconds"), EType::Number, TEXT("How long to wait for the profiled frame (default 10, 1 to 60)")),
	});
	// trigger_hitch blocks the game thread for up to 5 seconds by design, which
	// is longer than a default handler budget allows for.
	Registry.RegisterHandlerWithTimeout(TEXT("trigger_hitch"), &TriggerHitch, 30.0f, {
		MCPParam::Optional(TEXT("hitchMilliseconds"), EType::Number, TEXT("How long to stall the game thread (default 250, max 5000)")),
		MCPParam::Optional(TEXT("bookmark"), EType::Boolean, TEXT("Also drop a trace bookmark at the stall (default true)")),
	}, MCPSpec::ContractExempt(TEXT("stalls the game thread")));
	Registry.RegisterHandler(TEXT("launch_standalone_game"), &LaunchStandaloneGame, {
		MCPParam::Optional(TEXT("mapName"), EType::String, TEXT("Map to open in the standalone process")),
		ChannelListParam(TEXT("channels"), TEXT("Trace channels or a preset, as an array or a comma-separated string. Passing it (or traceFile) adds -trace and -tracefile")),
		MCPParam::Optional(TEXT("traceFile"), EType::String, TEXT(".utrace path for the standalone process to write")),
		MCPParam::Optional(TEXT("windowed"), EType::Boolean, TEXT("Run windowed rather than fullscreen (default true)")),
		MCPParam::Optional(TEXT("resX"), EType::Number, TEXT("Window width (default 1280)")),
		MCPParam::Optional(TEXT("resY"), EType::Number, TEXT("Window height (default 720)")),
		MCPParam::Optional(TEXT("extraArgs"), EType::String, TEXT("Extra command-line arguments, appended verbatim")),
	}, MCPSpec::ContractExempt(TEXT("launches a game process")));
	Registry.RegisterHandler(TEXT("get_standalone_status"), &GetStandaloneStatus, NoParams);
	Registry.RegisterHandler(TEXT("stop_standalone_game"), &StopStandaloneGame, NoParams,
		MCPSpec::ContractExempt(TEXT("terminates the standalone game process")));
	// Analysis runs on worker threads behind a deferred answer, and a long
	// trace takes minutes, so the wait is far past the default budget.
	// Mirrored in src/bridge/bridge-timeouts.ts.
	Registry.RegisterHandlerWithTimeout(TEXT("analyze_insights_trace"), &AnalyzeInsightsTrace, 600.0f, {
		MCPParam::Optional(TEXT("file"), EType::String, TEXT(".utrace to analyse, absolute or relative to Saved/Profiling (default the newest .utrace there)")),
		MCPParam::Optional(TEXT("startSeconds"), EType::Number, TEXT("Window start, seconds from the start of the trace (default 0)")),
		MCPParam::Optional(TEXT("endSeconds"), EType::Number, TEXT("Window end, seconds from the start of the trace (default the end)")),
		MCPParam::Optional(TEXT("hitchThresholdMs"), EType::Number, TEXT("A frame at or over this many milliseconds is a hitch (default 50)")),
		MCPParam::Optional(TEXT("worstFrames"), EType::Integer, TEXT("Slowest frames to list with their top timers (default 10, max 50)")),
		MCPParam::Optional(TEXT("topTimers"), EType::Integer, TEXT("Timers to list over the window (default 20, max 200)")),
		MCPParam::Optional(TEXT("timersPerFrame"), EType::Integer, TEXT("Timers listed per worst frame, by exclusive time (default 5, max 20)")),
		MCPParam::Optional(TEXT("maxHitches"), EType::Integer, TEXT("Hitch rows returned; count covers them all (default 50, max 500)")),
		MCPParam::Optional(TEXT("maxBookmarks"), EType::Integer, TEXT("Bookmark rows returned; count covers them all (default 100, max 1000)")),
		MCPParam::Optional(TEXT("threads"), EType::String, TEXT("game (default): timers on the game thread only | all: every CPU thread")).Enum({ TEXT("game"), TEXT("all") }),
		MCPParam::Optional(TEXT("timerSort"), EType::String, TEXT("Order of topTimers: inclusive (default) or exclusive time")).Enum({ TEXT("inclusive"), TEXT("exclusive") }),
		MCPParam::Optional(TEXT("frameType"), EType::String, TEXT("Frames to measure: game (default) or rendering")).Enum({ TEXT("game"), TEXT("rendering") }),
		MCPParam::Optional(TEXT("dumpToFile"), EType::Boolean, TEXT("Write the full analysis to a JSON file and return the headline numbers with its path (default false)")),
		MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/TraceAnalysis/<trace>.analysis.json)")),
	});
	// Both wait for a frame boundary the CSV profiler acts on, behind a
	// deferred answer. Mirrored in src/bridge/bridge-timeouts.ts.
	Registry.RegisterHandlerWithTimeout(TEXT("start_csv_profile"), &StartCsvProfile, 30.0f, {
		MCPParam::Optional(TEXT("captureName"), EType::String, TEXT("File name for the capture, without extension (default <Project>_<timestamp>)")),
		MCPParam::Optional(TEXT("maxFrames"), EType::Number, TEXT("End the capture by itself after this many frames (default: run until stop_csv_profile)")),
		MCPParam::Optional(TEXT("folder"), EType::String, TEXT("Output folder (default <Project>/Saved/Profiling/CSV)")),
	}, MCPSpec::ContractExempt(TEXT("starts a CSV profiler capture")));
	Registry.RegisterHandlerWithTimeout(TEXT("stop_csv_profile"), &StopCsvProfile, 90.0f, {},
		MCPSpec::ContractExempt(TEXT("ends the running CSV profiler capture")));
	Registry.RegisterHandler(TEXT("reload_handlers"), &ReloadHandlers, NoParams,
		MCPSpec::ContractExempt(TEXT("reloads the Python bridge handlers from disk")));
	// save_asset is owned by FAssetHandlers (#768: adds force, file size, mtime).
	// Registering it here too meant the winner was decided by registration
	// order in BridgeServer.cpp, which is not a contract.
	Registry.RegisterHandler(TEXT("save_dirty"), &SaveDirty, {
		MCPParam::Optional(TEXT("includeMaps"), EType::Boolean, TEXT("Include map packages (default true)")),
		MCPParam::Optional(TEXT("includeContent"), EType::Boolean, TEXT("Include content packages (default true)")),
		MCPParam::Optional(TEXT("commitDeletes"), EType::Boolean, TEXT("Use the editor's dirty-package save, which deletes the packages of deleted World Partition actors and reports written and deleted files (default false)")),
	}, MCPSpec::ContractExempt(TEXT("saves every dirty package")));
	Registry.RegisterHandler(TEXT("list_dirty_packages"), &ListDirtyPackages, NoParams);
	Registry.RegisterHandler(TEXT("get_world_state"), &GetWorldState, NoParams);
	Registry.RegisterHandler(TEXT("request_editor_shutdown"), &RequestEditorShutdown);
	Registry.RegisterHandler(TEXT("discard_dirty"), &DiscardDirty, {
		MCPParam::Required(TEXT("packages"), EType::Array, TEXT("Long package names to clear, as editor(list_dirty_packages) reports them (e.g. /Engine/Maps/Entry). Only these are touched")).Items(EType::String),
		MCPSharedParam::DryRun().Describe(TEXT("Report what would happen to each package and clear nothing (default false)")),
		MCPParam::Optional(TEXT("allowContent"), EType::Boolean, TEXT("Also clear project and plugin content, including never-saved /Temp maps, whose unsaved edits are then lost when the editor closes (default false)")),
	});
	Registry.RegisterHandler(TEXT("list_pie_instances"), &ListPIEInstances, NoParams);
	{
		TArray<FMCPParamSpec> Spec = {
			MCPParam::Required(TEXT("functionName"), EType::String, TEXT("UFUNCTION to call; an unknown name lists the available ones")),
		};
		Spec.Append(RuntimeTargetParams());
		Spec.Append({
			FunctionArgsParam(),
			MCPParam::Optional(TEXT("modify"), EType::Object, TEXT("Read-modify-write of a struct argument: the zero-argument getter's struct, with patch applied, is passed as that argument")).WithFields({
				MCPParam::RequiredField(TEXT("argument"), EType::String, TEXT("Struct parameter of functionName to fill")),
				MCPParam::RequiredField(TEXT("getter"), EType::String, TEXT("Zero-argument UFUNCTION on the same object that returns that struct")),
				MCPParam::OptionalField(TEXT("patch"), EType::Object, TEXT("Field name or dotted path to structured JSON value, applied to the struct the getter returned")),
			}),
			WorldParam(),
			PieInstanceParam(),
			MCPParam::Optional(TEXT("deferToNextTick"), EType::Boolean, TEXT("Queue the call for the next engine tick, outside the editor script-execution guard, so a replicated UFUNCTION routes normally; return and out values are not reported")),
		});
		Registry.RegisterHandler(TEXT("invoke_object_function"), &InvokeObjectFunction, Spec,
			MCPSpec::ContractExempt(TEXT("calls a UFUNCTION")));
	}
	Registry.RegisterHandlerWithTimeout(TEXT("invoke_object_functions"), &InvokeObjectFunctions, 300.0f, {
		MCPParam::Required(TEXT("calls"), EType::Array, TEXT("1 to 64 calls, run in order in one game-thread dispatch; the first failure stops the sequence")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("functionName"), EType::String, TEXT("UFUNCTION to call")),
			MCPParam::OptionalField(TEXT("objectPath"), EType::String, TEXT("Object path of the live instance. Wins over target")),
			MCPParam::OptionalField(TEXT("target"), EType::String, TEXT("gameinstance | gamemode | gamestate | playercontroller | playerpawn | subsystem")),
			MCPParam::OptionalField(TEXT("subsystemClass"), EType::String, TEXT("Subsystem class name or /Script path, with target=subsystem: world, game instance, local player (by playerIndex), engine or editor")),
			MCPParam::OptionalField(TEXT("playerIndex"), EType::Integer, TEXT("Player index for target=playercontroller, playerpawn, or a LocalPlayer subsystem (default 0)")),
			MCPParam::OptionalField(TEXT("propertyPath"), EType::String, TEXT("Dotted chain of object-reference properties followed from objectPath or target to the object actually used, e.g. GameSettings.Game Settings; a segment may index an array (Items[2]) or name a component on an actor")),
			MCPParam::OptionalField(TEXT("args"), EType::Any, TEXT("This call's arguments, in any form invoke_object_function takes")).OneOfForms(ArgForms),
		}),
		WorldParam(),
		PieInstanceParam(),
	}, MCPSpec::ContractExempt(TEXT("calls UFUNCTIONs")));
	{
		TArray<FMCPParamSpec> Spec = RuntimeTargetParams();
		Spec.Append({
			MCPParam::Optional(TEXT("propertyNames"), EType::Array, TEXT("Only these properties. The Details-panel spelling is accepted, and a dotted or indexed path (StashWorld.KickRadiusCm, CharacterMovement.GroundFriction, Items[0].Count) reads into structs, subobjects and components")).Items(EType::String),
			WorldParam(),
			PieInstanceParam(),
			LimitParam(TEXT("Max properties returned (default 200)")),
			MCPParam::Optional(TEXT("maxValueLength"), EType::Number, TEXT("Truncate each exported value past this many characters (default 2000)")),
		});
		Registry.RegisterHandler(TEXT("get_object_properties"), &GetObjectProperties, Spec);
	}
	Registry.RegisterHandler(TEXT("read_bone_transforms"), &ReadBoneTransforms, {
		ActorLabelParam(),
		ActorPathParam(),
		MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("SkeletalMeshComponent to read; omit for the first one")),
		MCPParam::Optional(TEXT("bones"), EType::Array, TEXT("Bone or socket names; omit for every bone up to limit")).Items(EType::String),
		MCPParam::Optional(TEXT("relativeTo"), EType::String, TEXT("Bone or socket whose live frame every sample is expressed in; supersedes space")),
		MCPParam::Optional(TEXT("space"), EType::String, TEXT("world (default) | component")),
		LimitParam(TEXT("Max bones when bones is omitted (default 200)")),
		WorldParam(),
		PieInstanceParam(),
	});
	Registry.RegisterHandler(TEXT("dump_tool_menus"), &DumpToolMenus, {
		MCPParam::Optional(TEXT("menuPath"), EType::String, TEXT("One menu, with every section and entry (e.g. ContentBrowser.ToolBar, LevelEditor.MainMenu.Window)")),
		MCPParam::Optional(TEXT("namePattern"), EType::String, TEXT("Filter the registered menu names by wildcard or substring")),
		MCPParam::Optional(TEXT("includeEntries"), EType::Boolean, TEXT("Also list sections and entries for every matched menu (default false)")),
		MCPParam::Optional(TEXT("limit"), EType::Number, TEXT("Most menus to return (default 200)")),
	});
	Registry.RegisterHandler(TEXT("remove_menu_entries"), &RemoveMenuEntries, {
		MCPParam::Required(TEXT("menuPath"), EType::String, TEXT("Registered menu name, as dump_tool_menus lists it")),
		MCPParam::Optional(TEXT("entryNames"), EType::Array, TEXT("Entries to remove")).Items(EType::String),
		MCPParam::Optional(TEXT("section"), EType::String, TEXT("Section to remove whole, or the section the entries are in")),
		MCPParam::Optional(TEXT("wholeMenu"), EType::Boolean, TEXT("Remove the whole menu")),
		MCPParam::Optional(TEXT("restore"), EType::Boolean, TEXT("Put back the entries earlier calls removed from this menu in this session (the rollback of an entry removal)")),
	}, MCPSpec::AtLeastOne({ { TEXT("entryNames") }, { TEXT("section") }, { TEXT("wholeMenu") }, { TEXT("restore") } }));
	Registry.RegisterHandler(TEXT("list_content_browser_data_sources"), &ListContentBrowserDataSources, {});
	Registry.RegisterHandler(TEXT("snapshot_actor_hierarchy"), &SnapshotActorHierarchy, {
		ActorLabelParam(),
		ActorPathParam(),
		MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("SkeletalMeshComponent whose bones are read; omit for the first one")),
		MCPParam::Optional(TEXT("bones"), EType::Array, TEXT("Bone or socket names; omit for every bone (up to 300)")).Items(EType::String),
		MCPParam::Optional(TEXT("includeChildActors"), EType::Boolean, TEXT("List each ChildActorComponent with its attach socket, child actor and distance to the socket (default true)")),
		MCPParam::Optional(TEXT("includeCollision"), EType::Boolean, TEXT("Collision of every primitive on the actor and its child actors (default true)")),
		WorldParam(),
		PieInstanceParam(),
	});
	Registry.RegisterHandler(TEXT("teleport_runtime_actor"), &TeleportRuntimeActor, {
		ActorLabelParam(),
		ActorPathParam(),
		MCPParam::Optional(TEXT("location"), EType::Vec3, TEXT("Destination; omit to keep the current location")),
		MCPParam::Optional(TEXT("rotation"), EType::Rotator, TEXT("Destination rotation; omit to keep the current one")),
		MCPParam::Optional(TEXT("stopMovement"), EType::Boolean, TEXT("Stop the movement component so the move is not undone (default true)")),
		MCPParam::Optional(TEXT("sweep"), EType::Boolean, TEXT("Move along the way and stop at the first blocking hit, returned as blocked and hit (default false)")),
		WorldParam(),
		PieInstanceParam(),
	});
	Registry.RegisterHandler(TEXT("set_movement_mode"), &SetMovementMode, {
		ActorLabelParam(),
		ActorPathParam(),
		MCPParam::Optional(TEXT("mode"), EType::String, TEXT("none | walking | navwalking | falling | swimming | flying | custom")),
		MCPParam::Optional(TEXT("customMode"), EType::Integer, TEXT("0-255, only with mode=custom")),
		MCPParam::Optional(TEXT("velocity"), EType::Vec3, TEXT("Velocity written to the CharacterMovementComponent")),
		WorldParam(),
		PieInstanceParam(),
	});
	Registry.RegisterHandler(TEXT("set_runtime_visibility"), &SetRuntimeVisibility, {
		MCPParam::Required(TEXT("hidden"), EType::Boolean, TEXT("true hides the target, false shows it")),
		MCPParam::Optional(TEXT("actorLabels"), EType::Array, TEXT("Explicit actor labels; a label matching several actors is refused")).Items(EType::String),
		MCPParam::Optional(TEXT("actorPaths"), EType::Array, TEXT("Explicit actor object paths, the unambiguous selector")).Items(EType::String),
		MCPParam::Optional(TEXT("actorClass"), EType::String, TEXT("Every actor of this class in the PIE world, bounded by maxTargets")),
		MCPParam::Optional(TEXT("componentNames"), EType::Array, TEXT("Only SceneComponents with these names; implies affectComponents")).Items(EType::String),
		MCPParam::Optional(TEXT("componentClasses"), EType::Array, TEXT("Only SceneComponents of these classes; implies affectComponents")).Items(EType::String),
		MCPParam::Optional(TEXT("affectActor"), EType::Boolean, TEXT("Hide or show the actor itself (default true only without a component filter)")),
		MCPParam::Optional(TEXT("affectComponents"), EType::Boolean, TEXT("Hide or show matched components (default true with a component filter)")),
		MCPParam::Optional(TEXT("propagateToChildren"), EType::Boolean, TEXT("Also take each matched component's descendants (default true)")),
		MCPParam::Optional(TEXT("matchSubclasses"), EType::Boolean, TEXT("Match subclasses of actorClass and componentClasses (default true)")),
		MCPParam::Optional(TEXT("maxTargets"), EType::Integer, TEXT("Upper bound on resolved actor and component targets; a larger set is refused rather than truncated")),
		MCPParam::Optional(TEXT("dryRun"), EType::Boolean, TEXT("Report the targets without touching them (default TRUE; pass false to apply)")),
		WorldParam(),
		PieInstanceParam(),
	}, MCPSpec::ExactlyOne({ { TEXT("actorLabels") }, { TEXT("actorPaths") }, { TEXT("actorClass") } })
		.ContractExempt(TEXT("hides and shows live PIE actors")));
	Registry.RegisterHandler(TEXT("restore_runtime_visibility"), &RestoreRuntimeVisibility, {
		MCPParam::Required(TEXT("rollbackToken"), EType::String, TEXT("Token from a non-dry-run set_runtime_visibility, valid for that PIE session only")),
		WorldParam(),
		PieInstanceParam(),
	});
	// #802: resolve a live instance path, and write to a live instance.
	// objectPath is a lookup and wins; className and nameContains search together.
	Registry.RegisterHandler(TEXT("find_object"), &FindLiveObjects, {
		MCPParam::Optional(TEXT("objectPath"), EType::String, TEXT("Check one path: reports found and isValid rather than failing when it is gone. Wins over the search filters")),
		MCPParam::Optional(TEXT("className"), EType::String, TEXT("Class to search for: a short name, a /Script path, a generated class name (WBP_Hud_C) or a Blueprint asset path")),
		MCPParam::Optional(TEXT("nameContains"), EType::String, TEXT("Case-insensitive substring of the object name")),
		MCPParam::Optional(TEXT("outerPath"), EType::String, TEXT("Only objects somewhere under this outer, such as one level or world")),
		MCPParam::Optional(TEXT("exactClass"), EType::Boolean, TEXT("Match className exactly instead of including subclasses (default false)")),
		MCPParam::Optional(TEXT("includeDefaults"), EType::Boolean, TEXT("Include class default objects and archetypes (default false)")),
		MCPSharedParam::World().Describe(TEXT("World scope: any (default) | editor | pie. A scoped search includes objects outered to that world's GameInstance or LocalPlayers (UMG widgets, LocalPlayer subsystems)")),
		PieInstanceParam(),
		CursorParam(),
		LimitParam(TEXT("Objects on this page (default 50, max 1000)")),
	}, MCPSpec::AtLeastOne({ { TEXT("objectPath") }, { TEXT("className") }, { TEXT("nameContains") } }));
	{
		TArray<FMCPParamSpec> Spec = {
			PropertyNameParam(),
			MCPParam::Required(TEXT("value"), EType::Any, TEXT("New value as structured JSON, the form get_property returns under value")),
		};
		Spec.Append(RuntimeTargetParams());
		Spec.Append({
			MCPParam::Optional(TEXT("postEditChange"), EType::Boolean, TEXT("Fire PostEditChangeProperty after the write (default false)")),
			WorldParam(),
			PieInstanceParam(),
		});
		Registry.RegisterHandler(TEXT("set_object_property"), &SetObjectProperty, Spec);
	}
	// build_lighting and create_new_level are exposed by the level tool, which
	// declares them with this module's specBp under an alias.
	Registry.RegisterHandler(TEXT("build_lighting"), &BuildLighting, {
		MCPParam::Optional(TEXT("quality"), EType::String, TEXT("Preview (default) | Medium | High | Production")),
	}, MCPSpec::ContractExempt(TEXT("builds lighting for the open level")));
	Registry.RegisterHandler(TEXT("build_all"), &BuildAll, NoParams,
		MCPSpec::ContractExempt(TEXT("builds geometry, lighting, paths and HLODs")));
	// Every selector is read before the one-selector check refuses the contract call.
	Registry.RegisterHandler(TEXT("validate_assets"), &ValidateAssets, {
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Package path validated recursively (default /Game/). Not with assetPath or assetPaths")),
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("One exact package or object path to validate")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("Exact package or object paths to validate")).Items(EType::String),
	});
	Registry.RegisterHandler(TEXT("cook_content"), &CookContent, {
		MCPParam::Optional(TEXT("platform"), EType::String, TEXT("Target platform (default Windows)")),
	}, MCPSpec::ContractExempt(TEXT("starts a content cook")));
	Registry.RegisterHandler(TEXT("focus_viewport_on_actor"), &FocusViewportOnActor, {
		ActorLabelParam(),
		ActorPathParam(),
	});
	Registry.RegisterHandler(TEXT("hot_reload"), &HotReload, NoParams,
		MCPSpec::ContractExempt(TEXT("recompiles and reloads C++ modules")));
	Registry.RegisterHandler(TEXT("create_new_level"), &CreateNewLevel, {
		MCPParam::Required(TEXT("levelPath"), EType::String, TEXT("Long package path of the new level, e.g. /Game/Maps/MyLevel. Validated before the engine is asked")),
		MCPParam::Optional(TEXT("templateLevel"), EType::String, TEXT("Level to copy; omit, Empty or None for a blank level")),
		MCPSharedParam::OnConflict().Describe(TEXT("When the level exists: skip (default) returns it untouched, error refuses")),
		MCPParam::Optional(TEXT("worldPartition"), EType::Boolean, TEXT("Create a blank World Partition level with one file per actor (default false); a templateLevel decides this itself")),
		MCPParam::Optional(TEXT("saveFirst"), EType::Boolean, TEXT("Save the open map and its dirty external actor packages before replacing it (default false)")),
		MCPParam::Optional(TEXT("discardUnsaved"), EType::Boolean, TEXT("Replace the open map even though it has unsaved changes, discarding them (default false)")),
		MCPParam::Optional(TEXT("endPIE"), EType::Boolean, TEXT("End a running play session (Play, Simulate, ejected or queued) and create the level; without it the call is refused while one is up (default false)")),
	}, MCPSpec::ContractExempt(TEXT("creates and opens a level")));
	Registry.RegisterHandler(TEXT("open_asset"), &OpenAsset, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset to open in its editor")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("saveFirst"), EType::Boolean, TEXT("For a map: save the open map's unsaved packages before switching (default false)")),
		MCPParam::Optional(TEXT("discardUnsaved"), EType::Boolean, TEXT("For a map: switch even though the open map has unsaved changes, discarding them (default false)")),
		MCPParam::Optional(TEXT("endPIE"), EType::Boolean, TEXT("For a map: end a running play session and switch; without it the switch is refused while one is up (default false)")),
	});
	// #1112: the inverse of open_asset - what is already open, and what has focus.
	Registry.RegisterHandler(TEXT("get_open_asset_editors"), &GetOpenAssetEditors, NoParams);
	Registry.RegisterHandler(TEXT("get_runtime_value"), &PieGetRuntimeValue, {
		ActorLabelParam(),
		ActorPathParam(),
		PropertyNameParam(),
		WorldParam(),
		PieInstanceParam(),
	});
	// New handlers
	Registry.RegisterHandler(TEXT("run_stat_command"), &RunStatCommand, {
		MCPParam::Optional(TEXT("command"), EType::String, TEXT("Full console command; wins over name")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Bare stat name such as unit, fps, game or gpu, prefixed with 'stat ' (default fps)")),
	}, MCPSpec::ContractExempt(TEXT("runs a stat console command")));
	Registry.RegisterHandler(TEXT("set_scalability"), &SetScalability, {
		MCPParam::Optional(TEXT("level"), EType::String, TEXT("Low | Medium | High | Epic | Cinematic (default Epic)")),
	});
	Registry.RegisterHandler(TEXT("set_cvars"), &SetCVars, {
		MCPParam::Required(TEXT("cvars"), EType::Array, TEXT("Console variables to set, as [{name, value}] or a {name: value} object")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("Console variable name")),
			MCPParam::RequiredField(TEXT("value"), EType::Any, TEXT("Value to set; numbers and booleans are written as text")),
		}).Or(EType::Object),
	}, MCPSpec::ContractExempt(TEXT("writes console variables")));
	Registry.RegisterHandler(TEXT("get_cvars"), &GetCVars, {
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Console variable to read")),
		MCPParam::Optional(TEXT("names"), EType::Array, TEXT("Console variables to read")).Items(EType::String),
		MCPParam::Optional(TEXT("pattern"), EType::String, TEXT("Substring matched against every registered console variable. Pass at least one of name, names and pattern")),
		LimitParam(TEXT("Max rows for a pattern search (default 100, max 1000)")),
	});
	Registry.RegisterHandler(TEXT("build_geometry"), &BuildGeometry, NoParams,
		MCPSpec::ContractExempt(TEXT("rebuilds BSP geometry")));
	Registry.RegisterHandler(TEXT("build_hlod"), &BuildHlod, NoParams,
		MCPSpec::ContractExempt(TEXT("builds HLODs")));
	Registry.RegisterHandler(TEXT("list_crashes"), &ListCrashes, {
		CursorParam(),
		LimitParam(TEXT("Crash folders on this page (default 50, max 500)")),
	});
	Registry.RegisterHandler(TEXT("get_crash_info"), &GetCrashInfo, {
		MCPParam::Required(TEXT("crashFolder"), EType::String, TEXT("Crash folder name, as list_crashes reports it")),
	});
	Registry.RegisterHandler(TEXT("check_for_crashes"), &CheckForCrashes, NoParams);
	// #693: headless automation test runner.
	Registry.RegisterHandlerWithTimeout(TEXT("run_automation_tests"), &RunAutomationTests, 300.0f, {
		MCPParam::Optional(TEXT("filter"), EType::String, TEXT("Substring of the test names to run")),
		MCPParam::Optional(TEXT("maxTests"), EType::Number, TEXT("Cap on tests to run (default 50)")),
		MCPParam::Optional(TEXT("latentTimeoutSeconds"), EType::Number, TEXT("How long one test's latent command queue may take before it is reported abandoned (default 5, max 120)")),
	}, MCPSpec::ContractExempt(TEXT("runs automation tests")));
	// #49: Generate project files
	{
		FMCPHandlerRegistry::FCategoryScope ProjectScope(Registry, TEXT("project"));
		Registry.RegisterHandler(TEXT("generate_project_files"), &GenerateProjectFiles, NoParams,
			MCPSpec::ContractExempt(TEXT("runs the project file generator")));
	}
	// #126: fast-forward PIE game time
	Registry.RegisterHandler(TEXT("set_pie_time_scale"), &SetPieTimeScale, {
		MCPParam::Required(TEXT("factor"), EType::Number, TEXT("Time-scale factor, greater than 0 (e.g. 500)")),
	});
	// #1215: pause or resume a running PIE instance.
	Registry.RegisterHandler(TEXT("set_pie_paused"), &SetPiePaused, {
		MCPParam::Required(TEXT("paused"), EType::Boolean, TEXT("true pauses, false resumes")),
		MCPParam::Optional(TEXT("mode"), EType::String, TEXT("game (default): the game's own pause, as SetGamePaused | debug: the editor's Pause/Resume play buttons, for every PIE world")),
		MCPParam::Optional(TEXT("force"), EType::Boolean, TEXT("game mode, resuming only: clear the world's pauser when the game refuses to unpause (default false)")),
		WorldParam(),
		PieInstanceParam(),
	});
	Registry.RegisterHandler(TEXT("capture_scene_png"), &CaptureScenePng, {
		MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("Absolute or project-relative PNG path to write; required when starting a capture")).Alias(TEXT("filename")),
		MCPParam::Optional(TEXT("captureId"), EType::String, TEXT("Query the latest warm capture instead of starting one; outputPath must be omitted")),
		MCPParam::Optional(TEXT("cancel"), EType::Boolean, TEXT("With captureId, cancel an active warm capture and release its transient resources (default false)")),
		MCPParam::Optional(TEXT("warmupFrames"), EType::Number, TEXT("0 (default) keeps synchronous capture; 1-240 starts a tick-driven normal-streaming capture and returns captureId")),
		MCPParam::Optional(TEXT("warmupTimeoutSeconds"), EType::Number, TEXT("Warm capture deadline checked between frames and before export, 1-120 seconds (default 60)")),
		MCPParam::Optional(TEXT("location"), EType::Vec3, TEXT("Camera location")),
		MCPParam::Optional(TEXT("rotation"), EType::Rotator, TEXT("Camera rotation")),
		MCPParam::Optional(TEXT("captureTransform"), EType::Object, TEXT("Camera pose as one object, the shape epic_capture_viewport takes. Each field conflicts with the matching top-level location or rotation")).WithFields({
			MCPParam::OptionalField(TEXT("location"), EType::Vec3, TEXT("Camera location")),
			MCPParam::OptionalField(TEXT("rotation"), EType::Rotator, TEXT("Camera rotation")),
			MCPParam::OptionalField(TEXT("scale"), EType::Vec3, TEXT("Accepted for shape compatibility; a camera has no scale, so it is not applied")),
		}),
		MCPParam::Optional(TEXT("bakeSkyLight"), EType::Boolean, TEXT("Bake Real Time Capture sky lights statically for this capture and restore them after. Default: only when no editor window is drawing (minimized), since only a main view refreshes them")),
		MCPParam::Optional(TEXT("focusActorLabel"), EType::String, TEXT("Frame the camera on this actor's bounds")),
		MCPParam::Optional(TEXT("focusActorPath"), EType::String, TEXT("Full object path of the actor to frame. Wins over focusActorLabel")),
		MCPParam::Optional(TEXT("focusDirection"), EType::Vec3, TEXT("Framing direction from the focus actor (default front and above)")),
		MCPParam::Optional(TEXT("focusMargin"), EType::Number, TEXT("Positive bounds fill margin; higher pulls back (default 1.5)")),
		MCPSharedParam::World().Describe(TEXT("World scope: editor | pie (default pie while PIE runs, else editor)")),
		PieInstanceParam(),
		MCPParam::Optional(TEXT("width"), EType::Number, TEXT("Capture width in pixels (default 1280)")),
		MCPParam::Optional(TEXT("height"), EType::Number, TEXT("Capture height in pixels (default 720)")),
		MCPParam::Optional(TEXT("fov"), EType::Number, TEXT("Capture FOV in degrees, greater than 0 and less than 180 (default 90)")),
		MCPParam::Optional(TEXT("fullyLoadTextures"), EType::Boolean, TEXT("Stream textures in and flush the render thread before the capture (default true)")),
	}, MCPSpec::ContractExempt(TEXT("spawns a capture actor and writes an image file")));
	Registry.RegisterHandlerWithTimeout(TEXT("render_mesh_studio"), &RenderMeshStudio, 600.0f, {
		MCPParam::Required(TEXT("captures"), EType::Array, TEXT("1-128 mesh captures, with unique filename-safe ids and exactly one of meshPath or parts")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("id"), EType::String, TEXT("Unique filename stem: letters, digits, underscore or hyphen")),
			MCPParam::OptionalField(TEXT("meshPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")),
			MCPParam::OptionalField(TEXT("parts"), EType::Array, TEXT("1-64 meshes forming one assembly")).Items(EType::Object).WithFields({
				MCPParam::RequiredField(TEXT("meshPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")),
				MCPParam::OptionalField(TEXT("relativeTransform"), EType::Object, TEXT("Transform relative to the assembly origin")).WithFields({
					MCPParam::OptionalField(TEXT("location"), EType::Vec3, TEXT("Translation in centimetres, default zero")),
					MCPParam::OptionalField(TEXT("rotation"), EType::Rotator, TEXT("Pitch, yaw and roll in degrees, default zero")),
					MCPParam::OptionalField(TEXT("scale"), EType::Vec3, TEXT("Scale, default one")),
				}),
			}),
			MCPParam::OptionalField(TEXT("aspect"), EType::Object, TEXT("Inventory aspect ratio; the longer output edge equals resolution")).WithFields({
				MCPParam::RequiredField(TEXT("width"), EType::Number, TEXT("Positive relative width")).Range(0.01, 100),
				MCPParam::RequiredField(TEXT("height"), EType::Number, TEXT("Positive relative height")).Range(0.01, 100),
			}),
		}),
		MCPParam::Required(TEXT("outputDir"), EType::String, TEXT("Absolute or project-relative directory for <id>.png and a job-specific JSON manifest")),
		MCPParam::Optional(TEXT("resolution"), EType::Integer, TEXT("Longest image edge in pixels (default 512); shorter edge at least 32")).Range(64, 4096),
		MCPParam::Optional(TEXT("viewDirection"), EType::Vec3, TEXT("Direction from subject toward camera (default 1,-1.35,0.9), finite and nonzero")),
		MCPParam::Optional(TEXT("lightingPreset"), EType::String, TEXT("Studio lighting preset (default studio)")).Enum({TEXT("studio")}),
		MCPParam::Optional(TEXT("cubemapPath"), EType::String, TEXT("Skylight TextureCube (default /Engine/MapTemplates/Sky/DaylightAmbientCubemap.DaylightAmbientCubemap)")),
		MCPParam::Optional(TEXT("captureMode"), EType::String, TEXT("beauty: opaque colour; matte: opaque coverage grayscale; both: colour with coverage alpha (default both)")).Enum({TEXT("beauty"), TEXT("matte"), TEXT("both")}),
		MCPParam::Optional(TEXT("fullyLoadTextures"), EType::Boolean, TEXT("Wait across real editor frames for requested texture mips (default true); a 60s item timeout reports blocked")),
	}, MCPSpec::ContractExempt(TEXT("starts a latent preview-world render job and writes PNGs and a manifest")));
	Registry.RegisterHandler(TEXT("get_mesh_studio_render"), &GetMeshStudioRender, {
		MCPParam::Required(TEXT("jobId"), EType::String, TEXT("Job id returned by render_mesh_studio")),
	});
	Registry.RegisterHandler(TEXT("cancel_mesh_studio_render"), &CancelMeshStudioRender, {
		MCPParam::Required(TEXT("jobId"), EType::String, TEXT("Job id returned by render_mesh_studio; already-finished jobs are returned unchanged")),
	});
	Registry.RegisterHandler(TEXT("set_realtime"), &SetRealtime, {
		MCPParam::Optional(TEXT("enabled"), EType::Boolean, TEXT("Realtime update on every level viewport (default true)")),
	}, MCPSpec::ContractExempt(TEXT("toggles realtime on every level viewport")));
	Registry.RegisterHandler(TEXT("get_pie_pawn"), &GetPiePawn, {
		MCPParam::Optional(TEXT("playerIndex"), EType::Number, TEXT("0-based player index (default 0)")),
		MCPSharedParam::PieInstance().Describe(TEXT("PIE world to read (default: the primary world, or the first client world when the primary is a dedicated server). See list_pie_instances")),
	});
	Registry.RegisterHandler(TEXT("invoke_function"), &InvokeFunction, {
		MCPParam::Required(TEXT("functionName"), EType::String, TEXT("BlueprintCallable or Exec UFUNCTION on the actor, or on component")),
		ActorLabelParam(),
		ActorPathParam(),
		MCPParam::Optional(TEXT("component"), EType::String, TEXT("Component subobject name to call the function on instead of the actor")),
		FunctionArgsParam(),
		MCPParam::Optional(TEXT("actorArgs"), EType::Object, TEXT("UObject* parameter name -> actor label, resolved against live actors in the selected world")),
		MCPSharedParam::World().Describe(TEXT("editor (default) | pie | auto")),
		PieInstanceParam(),
		MCPParam::Optional(TEXT("deferToNextTick"), EType::Boolean, TEXT("Queue the call for the next engine tick, outside the editor script-execution guard, so a replicated UFUNCTION routes normally; return and out values are not reported")),
	}, MCPSpec::AtLeastOne({ { TEXT("actorLabel") }, { TEXT("actorPath") } }).ContractExempt(TEXT("calls a UFUNCTION")));
	Registry.RegisterHandlerWithTimeout(TEXT("time_function_calls"), &TimeFunctionCalls, 300.0f, {
		MCPParam::Required(TEXT("functionName"), EType::String, TEXT("BlueprintCallable or Exec UFUNCTION to call on each actor (or on component)")),
		MCPParam::Optional(TEXT("actorLabels"), EType::Array, TEXT("Actors to call it on")).Items(EType::String),
		MCPParam::Optional(TEXT("actorClass"), EType::String, TEXT("Every actor of this class instead (up to maxActors)")),
		MCPParam::Optional(TEXT("labelContains"), EType::String, TEXT("Only actors whose label or name contains this")),
		MCPParam::Optional(TEXT("component"), EType::String, TEXT("Component subobject to call the function on instead of the actor")),
		FunctionArgsParam(),
		MCPParam::Optional(TEXT("actorArgs"), EType::Object, TEXT("UObject* parameter name -> actor label")),
		MCPParam::Optional(TEXT("repeat"), EType::Integer, TEXT("Calls per actor (default 1, at most 1000)")).Min(1),
		MCPParam::Optional(TEXT("maxActors"), EType::Integer, TEXT("Most actors matched by actorClass or labelContains (default 100)")).Min(1),
		MCPParam::Optional(TEXT("readProperties"), EType::Array, TEXT("Actor properties to read back after the calls, as export text")).Items(EType::String),
		MCPSharedParam::World().Describe(TEXT("editor (default) | pie | auto")),
		PieInstanceParam(),
	}, MCPSpec::AtLeastOne({ { TEXT("actorLabels") }, { TEXT("actorClass") }, { TEXT("labelContains") } }).ContractExempt(TEXT("calls a UFUNCTION")));
	Registry.RegisterHandler(TEXT("invoke_static_function"), &InvokeStaticFunction, {
		MCPParam::Required(TEXT("className"), EType::String, TEXT("Reflected class declaring the static function, including project component classes: short name or /Script/Module.Class path")),
		MCPParam::Required(TEXT("functionName"), EType::String, TEXT("Static UFUNCTION on the class")),
		FunctionArgsParam(),
		MCPParam::Optional(TEXT("actorArgs"), EType::Object, TEXT("UObject* parameter name -> actor label, resolved against live actors in the selected world")),
		MCPParam::Optional(TEXT("worldContextParam"), EType::String, TEXT("UObject* parameter to fill with the selected world; detected from WorldContext metadata and for WorldContextObject when omitted")),
		MCPSharedParam::World().Describe(TEXT("editor (default) | pie | game | auto")),
		PieInstanceParam(),
	}, MCPSpec::ContractExempt(TEXT("calls a static UFUNCTION")));
	Registry.RegisterHandler(TEXT("configure_pie"), &ConfigurePie, {
		MCPParam::Optional(TEXT("numClients"), EType::Number, TEXT("Number of PIE clients")),
		MCPParam::Optional(TEXT("netMode"), EType::String, TEXT("standalone | listen | client")),
		MCPParam::Optional(TEXT("runUnderOneProcess"), EType::Boolean, TEXT("Run every client in the editor process")),
		MCPParam::Optional(TEXT("launchSeparateServer"), EType::Boolean, TEXT("Launch a separate dedicated server")),
		MCPParam::Optional(TEXT("newWindowWidth"), EType::Number, TEXT("Play-in-New-Window width")),
		MCPParam::Optional(TEXT("newWindowHeight"), EType::Number, TEXT("Play-in-New-Window height")),
		MCPParam::Optional(TEXT("clientWindowWidth"), EType::Number, TEXT("Width of each additional multiplayer client window")),
		MCPParam::Optional(TEXT("clientWindowHeight"), EType::Number, TEXT("Height of each additional multiplayer client window")),
		MCPParam::Optional(TEXT("newWindowPosition"), EType::Object, TEXT("Screen position of a new PIE window; setting it turns centerNewWindow off unless that is also passed")).WithFields({
			MCPParam::RequiredField(TEXT("x"), EType::Number, TEXT("Screen X in pixels")),
			MCPParam::RequiredField(TEXT("y"), EType::Number, TEXT("Screen Y in pixels")),
		}),
		MCPParam::Optional(TEXT("centerNewWindow"), EType::Boolean, TEXT("Center new PIE windows; false places them at newWindowPosition")),
		MCPParam::Optional(TEXT("playMode"), EType::String, TEXT("viewport | new_window | standalone: where the Play button and every bridge PIE launch play. Actions that drive the PIE world play in the viewport when this is standalone")),
	}, MCPSpec::ContractExempt(TEXT("writes the editor's Play settings")));
	Registry.RegisterHandler(TEXT("get_pie_config"), &GetPieConfig, NoParams);
	Registry.RegisterHandler(TEXT("pie_set_player_view"), &PieSetPlayerView, {
		MCPParam::Optional(TEXT("pitch"), EType::Number, TEXT("Control-rotation pitch")),
		MCPParam::Optional(TEXT("yaw"), EType::Number, TEXT("Control-rotation yaw")),
		MCPParam::Optional(TEXT("roll"), EType::Number, TEXT("Control-rotation roll")),
	}, MCPSpec::ContractExempt(TEXT("rotates the running PIE player's view")));
	// #1203: point the PIE player's camera at an actor, such as a spawned CameraActor.
	Registry.RegisterHandler(TEXT("set_pie_view_target"), &SetPieViewTarget, {
		ActorLabelParam(),
		ActorPathParam(),
		MCPParam::Optional(TEXT("playerIndex"), EType::Number, TEXT("Player whose view target is set (default 0)")),
		MCPParam::Optional(TEXT("blendTime"), EType::Number, TEXT("Seconds to blend from the current view (default 0, a cut)")),
		WorldParam(),
		PieInstanceParam(),
	}, MCPSpec::AtLeastOne({ { TEXT("actorLabel") }, { TEXT("actorPath") } }));
	// #1250: eject and aim the PIE debug camera for verification shots.
	Registry.RegisterHandler(TEXT("pose_debug_camera"), &PoseDebugCamera, {
		MCPParam::Optional(TEXT("enabled"), EType::Boolean, TEXT("true (default) ejects the debug camera if needed and poses it; false returns control to the player")),
		MCPParam::Optional(TEXT("location"), EType::Vec3, TEXT("Camera location; omit to keep the current one")),
		MCPParam::Optional(TEXT("rotation"), EType::Rotator, TEXT("Camera rotation; omit to keep the current one")),
		MCPParam::Optional(TEXT("lookAtActorLabel"), EType::String, TEXT("Aim at this PIE actor's bounds center; wins over rotation")),
		MCPParam::Optional(TEXT("lookAtActorPath"), EType::String, TEXT("Full path of the PIE actor to aim at. Wins over lookAtActorLabel")),
		MCPParam::Optional(TEXT("playerIndex"), EType::Number, TEXT("Local player whose debug camera is used (default 0)")),
		WorldParam(),
		PieInstanceParam(),
	});
	Registry.RegisterHandler(TEXT("stage_game_input"), &StageGameInput, {
		MCPParam::Optional(TEXT("inputMode"), EType::String, TEXT("gameOnly (default) | gameAndUI | uiOnly")),
		MCPParam::Optional(TEXT("showMouseCursor"), EType::Boolean, TEXT("Show the mouse cursor (default false for gameOnly, true otherwise)")),
		MCPSharedParam::PieInstance().Describe(TEXT("PIE client whose player controller gets the input mode: its FWorldContext::PIEInstance (see pie(clients)). Omitted: the editor's own player, never the first world context, which is the server on a dedicated session")),
	}, MCPSpec::ContractExempt(TEXT("sets the running PIE player's input mode")));
	// #455: discover UBlueprintFunctionLibrary classes (GeometryScript,
	// Kismet, anything user-defined). Pair with editor.invoke_function to
	// drive GeometryScript ops from MCP without hand-writing each handler.
	Registry.RegisterHandler(TEXT("list_function_libraries"), &ListFunctionLibraries, {
		MCPParam::Optional(TEXT("pattern"), EType::String, TEXT("Case-insensitive substring of the library class name or its Python name")),
		MCPParam::Optional(TEXT("includeFunctions"), EType::Boolean, TEXT("Include each library's static BlueprintCallable functions (default true)")),
	});
	// #718: close the open Level Sequence editor before destructive actor ops.
	Registry.RegisterHandler(TEXT("close_sequence"), &CloseSequence, NoParams,
		MCPSpec::ContractExempt(TEXT("closes the open Sequencer")));
	// #719: purge cached embedded-Python modules by prefix for tool-dev iteration.
	Registry.RegisterHandler(TEXT("purge_python_modules"), &PurgePythonModules, {
		MCPParam::Required(TEXT("prefix"), EType::String, TEXT("Purge sys.modules entries starting with this prefix; must be non-empty")),
	}, MCPSpec::ContractExempt(TEXT("purges loaded Python modules")));
	// #727: open a registered editor tab / Project Settings viewer for visual evidence.
	Registry.RegisterHandler(TEXT("open_tab"), &OpenTab, {
		MCPParam::Required(TEXT("tabId"), EType::String, TEXT("Registered editor tab id, e.g. ProjectSettings, OutputLog or ContentBrowserTab1")),
	}, MCPSpec::ContractExempt(TEXT("opens an editor tab")));
	Registry.RegisterHandler(TEXT("open_settings"), &OpenSettings, {
		MCPParam::Optional(TEXT("container"), EType::String, TEXT("Project (default) | Editor")),
		MCPParam::Optional(TEXT("category"), EType::String, TEXT("Settings category, e.g. Engine")),
		MCPParam::Optional(TEXT("section"), EType::String, TEXT("Settings section, e.g. Physics, or a combined Engine.Physics")),
	}, MCPSpec::ContractExempt(TEXT("opens a settings viewer")));
	Registry.RegisterHandler(TEXT("show_notification"), &ShowNotification, {
		MCPParam::Required(TEXT("text"), EType::String, TEXT("Headline of the toast")),
		MCPParam::Optional(TEXT("subText"), EType::String, TEXT("Second line under the headline")),
		MCPParam::Optional(TEXT("durationS"), EType::Number, TEXT("Seconds before the toast fades (default 8)")).Range(1, 600),
		MCPParam::Optional(TEXT("severity"), EType::String, TEXT("Icon and colour of the toast (default info)")).Enum({ TEXT("info"), TEXT("success"), TEXT("warning"), TEXT("error") }),
		MCPParam::Optional(TEXT("hyperlinkText"), EType::String, TEXT("Link label on the toast. Needs hyperlinkUrl")),
		MCPParam::Optional(TEXT("hyperlinkUrl"), EType::String, TEXT("http or https URL the link opens in the default browser")),
	}, MCPSpec::ContractExempt(TEXT("shows an editor toast")));
}

TSharedPtr<FJsonValue> FEditorHandlers::ExecuteCommand(const TSharedPtr<FJsonObject>& Params)
{
	// #2224: commands runs several console commands in order, each as its own
	// call with the same world, and reports every result in one answer.
	const TArray<TSharedPtr<FJsonValue>>* Batch = nullptr;
	if (TryGetArrayParam(Params, TEXT("commands"), Batch) && Batch)
	{
		const bool bContinue = OptionalBool(Params, TEXT("continueOnError"), false);
		if (Batch->Num() == 0 || Batch->Num() > 200) return MCPError(TEXT("commands holds 1 to 200 console commands"));
		TArray<TSharedPtr<FJsonValue>> Rows;
		int32 Failed = 0;
		for (int32 i = 0; i < Batch->Num(); ++i)
		{
			TSharedPtr<FJsonObject> One = MakeShared<FJsonObject>();
			if (const TSharedPtr<FJsonValue> World = TryGetParam(Params, TEXT("world"))) One->SetField(TEXT("world"), World);
			if (const TSharedPtr<FJsonValue> Pie = TryGetParam(Params, TEXT("pieInstance"))) One->SetField(TEXT("pieInstance"), Pie);
			if (const TSharedPtr<FJsonValue> Player = TryGetParam(Params, TEXT("playerIndex"))) One->SetField(TEXT("playerIndex"), Player);
			One->SetStringField(TEXT("command"), (*Batch)[i]->AsString());
			const TSharedPtr<FJsonValue> Answer = ExecuteCommand(One);
			const TSharedPtr<FJsonObject>* AnswerObj = nullptr;
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("index"), i);
			Row->SetStringField(TEXT("command"), (*Batch)[i]->AsString());
			bool bOk = false;
			if (Answer.IsValid() && Answer->TryGetObject(AnswerObj) && AnswerObj && AnswerObj->IsValid())
			{
				bool bSuccess = false;
				bOk = (*AnswerObj)->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
				FString Text;
				if ((*AnswerObj)->TryGetStringField(TEXT("output"), Text)) Row->SetStringField(TEXT("output"), Text);
				if (!bOk && (*AnswerObj)->TryGetStringField(TEXT("error"), Text)) Row->SetStringField(TEXT("error"), Text);
			}
			Row->SetBoolField(TEXT("success"), bOk);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
			if (!bOk)
			{
				++Failed;
				if (!bContinue) break;
			}
		}
		auto BatchResult = MCPSuccess();
		BatchResult->SetNumberField(TEXT("requested"), Batch->Num());
		BatchResult->SetNumberField(TEXT("ran"), Rows.Num());
		BatchResult->SetNumberField(TEXT("failed"), Failed);
		BatchResult->SetArrayField(TEXT("results"), Rows);
		BatchResult->SetBoolField(TEXT("changed"), Rows.Num() > Failed);
		BatchResult->SetBoolField(TEXT("rollbackPossible"), false);
		if (Failed > 0 && !bContinue) BatchResult->SetStringField(TEXT("stoppedAt"), FString::FromInt(Rows.Num() - 1));
		return MCPResult(BatchResult);
	}

	// Every parameter is read before anything can fail (#1057).
	FString Command;
	TSharedPtr<FJsonValue> CommandErr = RequireString(Params, TEXT("command"), Command);
	const FString Scope = OptionalString(Params, TEXT("world"), TEXT("editor")).ToLower();
	const int32 PlayerIndex = OptionalInt(Params, TEXT("playerIndex"), 0);
	UWorld* Resolved = ResolveWorldFromParams(Params, TEXT("editor"));
	if (CommandErr) return CommandErr;

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("command"), Command);

	// #1250: world=pie runs the command as a PIE player, through its local
	// player's console, so cheat-manager commands such as slomo reach that
	// instance. Calling ExecuteConsoleCommand through invoke_object_function
	// is the crash this route replaces.
	const bool bWantsPlay = Scope == TEXT("pie") || Scope == TEXT("game")
		|| (Scope == TEXT("auto") && Resolved && Resolved->IsPlayInEditor());
	if (bWantsPlay)
	{
		if (!Resolved || !Resolved->IsPlayInEditor())
		{
			return MCPError(TEXT("PIE is not running (or no such pieInstance). See editor(list_pie_instances)."));
		}
		FString Output;
		FString Route;
		{
			FMCPScopedPlayWorldContext PlayContext(Resolved);
			if (APlayerController* PC = UGameplayStatics::GetPlayerController(Resolved, PlayerIndex))
			{
				Output = PC->ConsoleCommand(Command, false);
				Route = TEXT("playerController");
				Result->SetStringField(TEXT("playerController"), PC->GetPathName());
			}
			else if (GEngine)
			{
				// A dedicated server has no player: run it against that world.
				FStringOutputDevice Captured;
				GEngine->Exec(Resolved, *Command, Captured);
				Output = Captured;
				Route = TEXT("engine");
			}
		}
		Result->SetStringField(TEXT("route"), Route);
		Result->SetStringField(TEXT("world"), Resolved->GetPathName());
		Result->SetStringField(TEXT("netMode"), DescribePIENetMode(Resolved));
		if (const FWorldContext* Ctx = GEngine ? GEngine->GetWorldContextFromWorld(Resolved) : nullptr)
		{
			Result->SetNumberField(TEXT("pieInstance"), Ctx->PIEInstance);
		}
		Result->SetStringField(TEXT("output"), Output.Left(20000));
	}
	else
	{
		REQUIRE_EDITOR_WORLD(World);
		// Open is game travel: in the editor world it does nothing yet would report success (#1393).
		if (!World->IsGameWorld() && Command.TrimStart().StartsWith(TEXT("open "), ESearchCase::IgnoreCase))
		{
			return MCPError(TEXT("The Open console command does not switch the editor's map. Use level(load, levelPath), with saveFirst or discardUnsaved when the open map has unsaved changes."));
		}
		// The command's own console output comes back as output (#2224), so reading a cvar
		// ("r.ScreenPercentage" alone) answers its value; it is still written to the log.
		FStringOutputDevice Captured;
		if (GEngine) GEngine->Exec(World, *Command, Captured);
		if (!Captured.IsEmpty())
		{
			GLog->Log(TEXT("Cmd"), ELogVerbosity::Display, Captured);
			Result->SetStringField(TEXT("output"), FString(Captured).Left(20000));
		}
		Result->SetStringField(TEXT("world"), World->GetPathName());
	}

	// The command was dispatched. Whether it changed anything is the command's
	// business: the console reports nothing back that this handler could read.
	Result->SetBoolField(TEXT("changed"), true);
	// No rollback. An arbitrary console command has no captured before-state:
	// the string is opaque here, most commands are not writes to a value that
	// could be read first, and the ones that are (a cvar assignment, a toggle)
	// invert to their previous value rather than to running the same command
	// again. Use editor(set_cvars) when the write is a console variable - it
	// reads the old value first and emits the inverse.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("A console command's effect is opaque to the bridge and nothing was captured before it ran. Re-running the same command is not an inverse. For console variables use editor(set_cvars), which records the previous value and emits a rollback that restores it."));
	return MCPResult(Result);
}

// #995: both Python handlers hand back everything the interpreter logged,
// which is the right default and a poor one for a verification script: a few
// hundred printed lines is 60-80 KB of response for a caller that named a
// resultVariable and wants one value out of it, and the response is then
// rejected for exceeding the token limit. captureLog and maxLogChars are the
// two ways out. They live here because the emission block was copied between
// the two handlers, and a control added to one copy would have been a control
// the other silently lacked.
namespace
{
	/**
	 * Quote an arbitrary string as a Python string literal. Used to carry a
	 * path, a function name and a JSON payload into a generated statement
	 * without any of them being able to end the literal they sit in.
	 */
	static FString PythonStringLiteral(const FString& In)
	{
		FString S = In;
		S.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
		S.ReplaceInline(TEXT("\""), TEXT("\\\""));
		S.ReplaceInline(TEXT("\r"), TEXT("\\r"));
		S.ReplaceInline(TEXT("\n"), TEXT("\\n"));
		S.ReplaceInline(TEXT("\t"), TEXT("\\t"));
		return FString(TEXT("\"")) + S + TEXT("\"");
	}

	/**
	 * The value of a Python variable, as text a caller can use directly.
	 *
	 * UE only evaluates a statement to `repr(value)`, so a str came back
	 * wearing quotes: a script that set `mcp_result = 'done'` produced
	 * `result: "'done'"`, and nothing in the response said whether those
	 * quotes were data or packaging. This evaluates the variable base64 encoded
	 * instead. Base64 is pure ASCII with no escapes, so its own repr is exactly
	 * one quote character on each side and the text inside survives byte for
	 * byte, unicode and embedded quotes included.
	 *
	 * A str yields its own characters; anything else yields its repr, which is
	 * what makes a dict or a list readable. Returns false when the variable
	 * does not exist or the round trip fails, and the caller then falls back to
	 * the plain evaluation so this can only ever add fidelity.
	 */
	static bool EvaluatePythonResultVariable(
		IPythonScriptPlugin* PythonPlugin,
		const FString& VariableName,
		FString& OutText)
	{
		if (!PythonPlugin || VariableName.IsEmpty()) return false;

		FPythonCommandEx EncodeCommand;
		EncodeCommand.Command = FString::Printf(
			TEXT("__import__('base64').b64encode((lambda __mcp_v: __mcp_v if isinstance(__mcp_v, str) else repr(__mcp_v))(%s).encode('utf-8')).decode('ascii')"),
			*VariableName);
		EncodeCommand.ExecutionMode = EPythonCommandExecutionMode::EvaluateStatement;
		EncodeCommand.FileExecutionScope = EPythonFileExecutionScope::Public;
		if (!PythonPlugin->ExecPythonCommandEx(EncodeCommand)) return false;

		FString Encoded = EncodeCommand.CommandResult.TrimStartAndEnd();
		if (Encoded.Len() < 2) return false;
		const TCHAR Quote = Encoded[0];
		if ((Quote != TEXT('\'') && Quote != TEXT('"')) || Encoded[Encoded.Len() - 1] != Quote)
		{
			return false;
		}
		Encoded = Encoded.Mid(1, Encoded.Len() - 2);

		TArray<uint8> Bytes;
		if (!FBase64::Decode(Encoded, Bytes)) return false;
		Bytes.Add(0);
		OutText = FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(Bytes.GetData())));
		return true;
	}

	static void EmitPythonLog(const TSharedPtr<FJsonObject>& Params,
							const FPythonCommandEx& Command,
							const TSharedPtr<FJsonObject>& Result)
	{
		bool bCaptureLog = true;
		TryGetBoolParam(Params, TEXT("captureLog"), bCaptureLog);
		int32 MaxLogChars = 0;  // 0 means no cap
		TryGetNumberParam(Params, TEXT("maxLogChars"), MaxLogChars);
		if (MaxLogChars < 0) MaxLogChars = 0;

		int32 TotalChars = 0;
		int32 ErrorCount = 0;
		for (const FPythonLogOutputEntry& Entry : Command.LogOutput)
		{
			if (Entry.Type == EPythonLogOutputType::Error) ++ErrorCount;
			TotalChars += Entry.Output.Len() + 1;
		}
		Result->SetNumberField(TEXT("logEntryCount"), Command.LogOutput.Num());
		Result->SetNumberField(TEXT("logChars"), TotalChars);
		Result->SetNumberField(TEXT("logErrorCount"), ErrorCount);

		auto EntryJson = [](const FPythonLogOutputEntry& Entry)
		{
			TSharedPtr<FJsonObject> LogEntry = MakeShared<FJsonObject>();
			LogEntry->SetStringField(TEXT("type"), LexToString(Entry.Type));
			LogEntry->SetStringField(TEXT("output"), Entry.Output);
			return MakeShared<FJsonValueObject>(LogEntry);
		};

		if (!bCaptureLog)
		{
			// Errors are not suppressible. A traceback is the one thing a caller
			// cannot reconstruct from a returned value, and dropping it is how a
			// failed run reads as an empty one.
			TArray<TSharedPtr<FJsonValue>> Errors;
			FString ErrorText;
			for (const FPythonLogOutputEntry& Entry : Command.LogOutput)
			{
				if (Entry.Type != EPythonLogOutputType::Error) continue;
				Errors.Add(EntryJson(Entry));
				if (!ErrorText.IsEmpty()) ErrorText += TEXT("\n");
				ErrorText += Entry.Output;
			}
			Result->SetArrayField(TEXT("log_output"), Errors);
			Result->SetStringField(TEXT("output"), ErrorText);
			Result->SetBoolField(TEXT("logSuppressed"), true);
			Result->SetStringField(TEXT("logSuppressedNote"), FString::Printf(
				TEXT("captureLog was false, so the %d characters this script logged were dropped and only its %d error entries kept. Re-run without captureLog to read the rest."),
				TotalChars, Errors.Num()));
			return;
		}

		// Under a cap the tail is what is kept: a script that failed says why at
		// the end. Capping the joined string alone would not have helped, because
		// log_output carries the same text a second time.
		int32 First = 0;
		if (MaxLogChars > 0 && TotalChars > MaxLogChars)
		{
			int32 Budget = MaxLogChars;
			First = Command.LogOutput.Num();
			for (int32 Index = Command.LogOutput.Num() - 1; Index >= 0; --Index)
			{
				const int32 Cost = Command.LogOutput[Index].Output.Len() + 1;
				if (Cost > Budget) break;
				Budget -= Cost;
				First = Index;
			}
		}

		TArray<TSharedPtr<FJsonValue>> LogArray;
		FString CombinedOutput;
		for (int32 Index = First; Index < Command.LogOutput.Num(); ++Index)
		{
			const FPythonLogOutputEntry& Entry = Command.LogOutput[Index];
			LogArray.Add(EntryJson(Entry));
			if (!CombinedOutput.IsEmpty()) CombinedOutput += TEXT("\n");
			CombinedOutput += Entry.Output;
		}
		Result->SetArrayField(TEXT("log_output"), LogArray);
		Result->SetStringField(TEXT("output"), CombinedOutput);
		if (First > 0)
		{
			Result->SetBoolField(TEXT("logTruncated"), true);
			Result->SetStringField(TEXT("logTruncatedNote"), FString::Printf(
				TEXT("maxLogChars was %d and this script logged %d characters, so the first %d of %d entries were dropped and the tail kept."),
				MaxLogChars, TotalChars, First, Command.LogOutput.Num()));
		}
	}
}

TSharedPtr<FJsonValue> FEditorHandlers::ExecutePython(const TSharedPtr<FJsonObject>& Params)
{
	FString Code;
	if (auto Err = RequireString(Params, TEXT("code"), Code)) return Err;

	IPythonScriptPlugin* PythonPlugin = IPythonScriptPlugin::Get();
	if (!PythonPlugin || !PythonPlugin->IsPythonAvailable())
	{
		return MCPError(TEXT("Python scripting is not available: the Python Editor Script Plugin is not running. ") + MCPEnablePluginStep(TEXT("PythonScriptPlugin")));
	}

	// #1913: every script runs in the interpreter's one __main__, so a name it
	// bound outlived the call and kept whatever it held alive: a deleted asset
	// stayed loaded, and one session's names reached another's scripts.
	// isolated (the default) drops the names this script added once its result
	// is read, except the modules, functions and classes it imported or defined,
	// and the names those functions and methods read as globals: a callback the
	// script registered (a slate tick, a delegate) runs later against these same
	// globals, so a `state` dict it reads has to outlive the call too. shared
	// keeps every name for a later call, as before.
	const FString Scope = OptionalString(Params, TEXT("scope"), TEXT("isolated")).TrimStartAndEnd().ToLower();
	if (Scope != TEXT("isolated") && Scope != TEXT("shared"))
	{
		return MCPError(FString::Printf(
			TEXT("scope must be 'isolated' (names the script binds are dropped after the call) or 'shared' (they stay for later calls); got '%s'."), *Scope));
	}
	const bool bIsolated = Scope == TEXT("isolated");
	auto RunInMain = [PythonPlugin](const TCHAR* Source)
	{
		FPythonCommandEx Command;
		Command.Command = Source;
		Command.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
		Command.FileExecutionScope = EPythonFileExecutionScope::Public;
		PythonPlugin->ExecPythonCommandEx(Command);
	};
	if (bIsolated)
	{
		RunInMain(TEXT("__import__('builtins').__uemcp_names_before__ = set(globals())\n"));
	}

	FPythonCommandEx PythonCommand;
	PythonCommand.Command = Code;
	PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	PythonCommand.FileExecutionScope = EPythonFileExecutionScope::Public;

	bool bSuccess = PythonPlugin->ExecPythonCommandEx(PythonCommand);

	// #732: a first-class result channel. In ExecuteFile mode CommandResult is
	// normally empty and a top-level `return` is illegal, so scripts were forced
	// to use print() as transport - mixing application data with diagnostics and
	// duplicating it across log_output/output. When the caller names a
	// resultVariable, evaluate it in the Public (__main__) scope the script just
	// ran in and surface it as `result`, leaving print()/log as diagnostics only.
	FString ResultText = PythonCommand.CommandResult;
	const FString ResultVariable = OptionalString(Params, TEXT("resultVariable"));
	bool bResultVariableResolved = false;
	if (bSuccess && !ResultVariable.IsEmpty())
	{
		FString VariableText;
		if (EvaluatePythonResultVariable(PythonPlugin, ResultVariable, VariableText))
		{
			ResultText = VariableText;
			bResultVariableResolved = true;
		}
		else
		{
			// The encoded round trip is the accurate path; a plain evaluation is
			// kept behind it so a variable it cannot encode still reports
			// something rather than nothing.
			FPythonCommandEx EvalCommand;
			EvalCommand.Command = ResultVariable;
			EvalCommand.ExecutionMode = EPythonCommandExecutionMode::EvaluateStatement;
			EvalCommand.FileExecutionScope = EPythonFileExecutionScope::Public;
			if (PythonPlugin->ExecPythonCommandEx(EvalCommand))
			{
				ResultText = EvalCommand.CommandResult;
				bResultVariableResolved = true;
			}
		}
	}

	// Read before the names go: resultVariable is one of them.
	if (bIsolated)
	{
		RunInMain(TEXT(
			"def __uemcp_drop_names():\n"
			"    import builtins, gc\n"
			"    g = globals()\n"
			"    before = builtins.__uemcp_names_before__\n"
			"    added = [n for n in list(g) if n not in before and not n.startswith('__uemcp_')]\n"
			"    keep_types = (type(builtins), type(lambda: 0), type(len), type)\n"
			"    read = set()\n"
			"    def refs(code):\n"
			"        read.update(code.co_names)\n"
			"        for c in code.co_consts:\n"
			"            if hasattr(c, 'co_names'): refs(c)\n"
			"    for n in added:\n"
			"        v = g.get(n)\n"
			"        if isinstance(v, type(lambda: 0)): refs(v.__code__)\n"
			"        elif isinstance(v, type):\n"
			"            for m in vars(v).values():\n"
			"                f = getattr(m, '__func__', m)\n"
			"                if hasattr(f, '__code__'): refs(f.__code__)\n"
			"    for n in added:\n"
			"        if n not in read and not isinstance(g.get(n), keep_types): g.pop(n, None)\n"
			"    del builtins.__uemcp_names_before__\n"
			"__uemcp_drop_names()\n"
			"globals().pop('__uemcp_drop_names', None)\n"
			"__import__('gc').collect()\n"));
	}

	TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), bSuccess);
	Result->SetStringField(TEXT("result"), ResultText);
	Result->SetStringField(TEXT("scope"), Scope);
	if (!ResultVariable.IsEmpty())
	{
		Result->SetBoolField(TEXT("resultVariableResolved"), bResultVariableResolved);
	}

	EmitPythonLog(Params, PythonCommand, Result);

	// The script ran (or failed to). What it wrote is its own business: the
	// interpreter reports no diff this handler could read, and a script that is
	// a pure query is indistinguishable from one that rewrote the project.
	Result->SetBoolField(TEXT("changed"), bSuccess);
	// No rollback. Arbitrary Python can do anything, nothing was captured
	// before it ran, and there is no inverse script to name.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("Arbitrary Python has no inverse and nothing was captured before it ran. Wrap the writes in editor(begin_transaction) and roll back with editor(cancel_transaction) when they are transactional, or write the undo script yourself."));

	return MCPResult(Result);
}

// #142 - Run a Python script file on disk with __file__/__name__ context populated.
// Mirrors the execute_python return shape. Use this instead of execute_python
// when you want to invoke a checked-in .py file without wrapping it in `exec()`.
TSharedPtr<FJsonValue> FEditorHandlers::RunPythonFile(const TSharedPtr<FJsonObject>& Params)
{
	FString FilePath;
	if (auto Err = RequireString(Params, TEXT("filePath"), FilePath)) return Err;

	// Positional args: sys.argv[1:], or with an entryPoint that call's
	// arguments. A list, a JSON array string or one string (#811).
	TArray<FString> ExtraArgs;
	if (auto Err = MCPReadPythonArgs(Params, TEXT("args"), ExtraArgs)) return Err;

	// A relative path names a file in the project, so a flow checked in beside
	// the .uproject can point at its own Tools/ script on any machine (#1658).
	if (FPaths::IsRelative(FilePath))
	{
		FilePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), FilePath);
	}

	// Accept forward-slashes on Windows; FPlatformFileManager normalises them.
	if (!FPaths::FileExists(FilePath))
	{
		return MCPError(FString::Printf(TEXT("Python file not found: %s"), *FilePath));
	}

	IPythonScriptPlugin* PythonPlugin = IPythonScriptPlugin::Get();
	if (!PythonPlugin || !PythonPlugin->IsPythonAvailable())
	{
		return MCPError(TEXT("Python scripting is not available: the Python Editor Script Plugin is not running. ") + MCPEnablePluginStep(TEXT("PythonScriptPlugin")));
	}

	// #995: a project script under Tools/ usually holds several independent
	// stages - preflight(), migrate(), verify() - behind a main() that chains
	// them, and during a session you want one stage, not main(). Running the
	// file top to bottom could not express that, so every such call went
	// through execute_python carrying a hand-written exec-into-a-namespace
	// preamble. entryPoint is that preamble, written once and correctly.
	//
	// runpy.run_path with a run_name other than __main__ is what keeps the main
	// guard from firing, and it hands back the namespace the file defined, so
	// the named function is called from a module that really was loaded rather
	// than from a re-exec of the source.
	const FString EntryPoint = OptionalString(Params, TEXT("entryPoint"));
	// runName runs the file through runpy under that module name; "__main__"
	// (or asMain) makes an `if __name__ == '__main__':` guard fire (#1361).
	FString RunName = OptionalString(Params, TEXT("runName"));
	if (OptionalBool(Params, TEXT("asMain"), false))
	{
		if (!RunName.IsEmpty() && RunName != TEXT("__main__"))
		{
			return MCPError(FString::Printf(TEXT("asMain=true and runName='%s' disagree; pass one"), *RunName));
		}
		RunName = TEXT("__main__");
	}

	FPythonCommandEx PythonCommand;
	PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	PythonCommand.FileExecutionScope = EPythonFileExecutionScope::Public;
	if (EntryPoint.IsEmpty() && RunName.IsEmpty())
	{
		PythonCommand.Command = FilePath;
		for (const FString& A : ExtraArgs)
		{
			PythonCommand.Command += TEXT(" ") + A;
		}
	}
	else if (EntryPoint.IsEmpty())
	{
		// sys.argv is the file plus args for the run, and the module's globals are
		// copied into the console scope afterwards so resultVariable can read them.
		TArray<TSharedPtr<FJsonValue>> ArgValues;
		for (const FString& A : ExtraArgs) ArgValues.Add(MakeShared<FJsonValueString>(A));
		FString ArgsJson;
		const TSharedRef<TJsonWriter<>> ArgsWriter = TJsonWriterFactory<>::Create(&ArgsJson);
		FJsonSerializer::Serialize(ArgValues, ArgsWriter);
		PythonCommand.Command = FString::Printf(
			TEXT("import runpy as _uemcp_runpy, sys as _uemcp_sys, json as _uemcp_json\n")
			TEXT("_uemcp_path = %s\n")
			TEXT("_uemcp_saved_argv = _uemcp_sys.argv\n")
			TEXT("_uemcp_sys.argv = [_uemcp_path] + _uemcp_json.loads(%s)\n")
			TEXT("try:\n")
			TEXT("    _uemcp_ns = _uemcp_runpy.run_path(_uemcp_path, run_name=%s)\n")
			TEXT("finally:\n")
			TEXT("    _uemcp_sys.argv = _uemcp_saved_argv\n")
			TEXT("globals().update({_k: _v for _k, _v in _uemcp_ns.items() if not (_k.startswith('__') and _k.endswith('__'))})\n"),
			*PythonStringLiteral(FilePath), *PythonStringLiteral(ArgsJson), *PythonStringLiteral(RunName));
	}
	else
	{
		// With an entryPoint the args are the call arguments rather than
		// sys.argv, which is what a caller asking for one stage means by them.
		// They go over as JSON and are decoded on the other side, so a value
		// carrying quotes or newlines cannot break the statement around it.
		TArray<TSharedPtr<FJsonValue>> ArgValues;
		for (const FString& A : ExtraArgs) ArgValues.Add(MakeShared<FJsonValueString>(A));
		FString ArgsJson;
		const TSharedRef<TJsonWriter<>> ArgsWriter = TJsonWriterFactory<>::Create(&ArgsJson);
		FJsonSerializer::Serialize(ArgValues, ArgsWriter);

		FString KwargsJson(TEXT("{}"));
		const TSharedPtr<FJsonObject>* KwargsObj = nullptr;
		if (TryGetObjectParam(Params, TEXT("kwargs"), KwargsObj) && KwargsObj && KwargsObj->IsValid())
		{
			KwargsJson.Reset();
			const TSharedRef<TJsonWriter<>> KwargsWriter = TJsonWriterFactory<>::Create(&KwargsJson);
			FJsonSerializer::Serialize(KwargsObj->ToSharedRef(), KwargsWriter);
		}

		PythonCommand.Command = FString::Printf(
			TEXT("import runpy as _uemcp_runpy, json as _uemcp_json\n")
			TEXT("_uemcp_path = %s\n")
			TEXT("_uemcp_entry = %s\n")
			TEXT("_uemcp_ns = _uemcp_runpy.run_path(_uemcp_path, run_name=%s)\n")
			TEXT("_uemcp_fn = _uemcp_ns.get(_uemcp_entry)\n")
			TEXT("if not callable(_uemcp_fn):\n")
			TEXT("    raise NameError('run_python_file: {!r} is not a callable defined by {}'.format(_uemcp_entry, _uemcp_path))\n")
			TEXT("result = _uemcp_fn(*_uemcp_json.loads(%s), **_uemcp_json.loads(%s))\n"),
			*PythonStringLiteral(FilePath), *PythonStringLiteral(EntryPoint),
			*PythonStringLiteral(RunName.IsEmpty() ? FString(TEXT("ue_mcp_entry")) : RunName),
			*PythonStringLiteral(ArgsJson), *PythonStringLiteral(KwargsJson));
	}

	bool bSuccess = PythonPlugin->ExecPythonCommandEx(PythonCommand);

	// #732: same first-class result channel as execute_python. The file runs in
	// the Public (__main__) scope, so a named resultVariable can be read back.
	FString ResultText = PythonCommand.CommandResult;
	FString ResultVariable = OptionalString(Params, TEXT("resultVariable"));
	// An entryPoint call leaves its return value in `result`, so a caller who
	// asked for one function does not also have to say where to find what it
	// returned. An explicit resultVariable still wins.
	if (ResultVariable.IsEmpty() && !EntryPoint.IsEmpty()) ResultVariable = TEXT("result");
	bool bResultVariableResolved = false;
	if (bSuccess && !ResultVariable.IsEmpty())
	{
		FString VariableText;
		if (EvaluatePythonResultVariable(PythonPlugin, ResultVariable, VariableText))
		{
			ResultText = VariableText;
			bResultVariableResolved = true;
		}
		else
		{
			// The encoded round trip is the accurate path; a plain evaluation is
			// kept behind it so a variable it cannot encode still reports
			// something rather than nothing.
			FPythonCommandEx EvalCommand;
			EvalCommand.Command = ResultVariable;
			EvalCommand.ExecutionMode = EPythonCommandExecutionMode::EvaluateStatement;
			EvalCommand.FileExecutionScope = EPythonFileExecutionScope::Public;
			if (PythonPlugin->ExecPythonCommandEx(EvalCommand))
			{
				ResultText = EvalCommand.CommandResult;
				bResultVariableResolved = true;
			}
		}
	}

	TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), bSuccess);
	Result->SetStringField(TEXT("path"), FilePath);
	if (!EntryPoint.IsEmpty()) Result->SetStringField(TEXT("entryPoint"), EntryPoint);
	if (!RunName.IsEmpty()) Result->SetStringField(TEXT("runName"), RunName);
	Result->SetStringField(TEXT("result"), ResultText);
	if (!ResultVariable.IsEmpty())
	{
		Result->SetBoolField(TEXT("resultVariableResolved"), bResultVariableResolved);
	}

	EmitPythonLog(Params, PythonCommand, Result);

	// The file ran (or failed to). What it wrote is its own business: the
	// interpreter reports no diff this handler could read.
	Result->SetBoolField(TEXT("changed"), bSuccess);
	// No rollback. An arbitrary script file can do anything, nothing was
	// captured before it ran, and there is no inverse script to name.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("An arbitrary script file has no inverse and nothing was captured before it ran. Wrap the writes in editor(begin_transaction) and roll back with editor(cancel_transaction) when they are transactional, or ship an undo script alongside it."));

	return MCPResult(Result);
}

// #719: UE's embedded Python caches imported modules for the whole editor
// session, so after editing a pipeline tool on disk the editor keeps running
// stale code until the modules are purged from sys.modules. sys.modules is
// Python-runtime state with no C++ accessor, so the interpreter (a hard plugin
// dependency) is the correct owner to drive. We emit per-module markers rather
// than rely on eval repr/str ambiguity, then rebuild the list in C++.
TSharedPtr<FJsonValue> FEditorHandlers::PurgePythonModules(const TSharedPtr<FJsonObject>& Params)
{
	FString Prefix;
	if (auto Err = RequireString(Params, TEXT("prefix"), Prefix)) return Err;
	if (Prefix.TrimStartAndEnd().IsEmpty())
	{
		return MCPError(TEXT("'prefix' must be non-empty (an empty prefix would purge every module)"));
	}

	IPythonScriptPlugin* PythonPlugin = IPythonScriptPlugin::Get();
	if (!PythonPlugin || !PythonPlugin->IsPythonAvailable())
	{
		return MCPError(TEXT("Python scripting is not available: the Python Editor Script Plugin is not running. ") + MCPEnablePluginStep(TEXT("PythonScriptPlugin")));
	}

	// Escape the prefix into a Python single-quoted literal.
	FString Escaped = Prefix.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("'"), TEXT("\\'"));

	FString Code;
	Code += TEXT("import sys as __mcp_sys\n");
	Code += FString::Printf(TEXT("__mcp_names = [__m for __m in list(__mcp_sys.modules) if __m.startswith('%s')]\n"), *Escaped);
	Code += TEXT("for __m in __mcp_names:\n");
	Code += TEXT("    del __mcp_sys.modules[__m]\n");
	Code += TEXT("    print('MCP_PURGED_ITEM:' + __m)\n");

	FPythonCommandEx PythonCommand;
	PythonCommand.Command = Code;
	PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	PythonCommand.FileExecutionScope = EPythonFileExecutionScope::Public;
	const bool bSuccess = PythonPlugin->ExecPythonCommandEx(PythonCommand);
	if (!bSuccess)
	{
		return MCPError(TEXT("Failed to purge Python modules (interpreter error)"));
	}

	TArray<TSharedPtr<FJsonValue>> Purged;
	const FString Marker = TEXT("MCP_PURGED_ITEM:");
	for (const FPythonLogOutputEntry& Entry : PythonCommand.LogOutput)
	{
		FString Line = Entry.Output;
		int32 Idx = Line.Find(Marker);
		if (Idx != INDEX_NONE)
		{
			FString Name = Line.RightChop(Idx + Marker.Len()).TrimStartAndEnd();
			if (!Name.IsEmpty())
			{
				Purged.Add(MakeShared<FJsonValueString>(Name));
			}
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("prefix"), Prefix);
	Result->SetArrayField(TEXT("purged"), Purged);
	Result->SetNumberField(TEXT("count"), Purged.Num());
	// A prefix that matched nothing left sys.modules exactly as it was, which
	// is also what a replay of this call finds.
	Result->SetBoolField(TEXT("changed"), Purged.Num() > 0);
	// No rollback. Re-importing is not the inverse of a purge: it reloads the
	// modules from what is on disk NOW, and the module objects the purge
	// dropped (with whatever state they held) are gone. Reloading the current
	// files is also the reason the purge was asked for in the first place.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("The purged module objects and the state they held cannot be put back. Importing the same names again builds new modules from the files on disk, which is a fresh load rather than a restore, and there is no bridge call that does it."));
	return MCPResult(Result);
}

// #718: close the currently open Level Sequence editor. Open sequences
// re-resolve possessables by name during actor destruction, which can mis-bind
// or destabilize the editor, so bulk actor ops want the sequencer closed first.
TSharedPtr<FJsonValue> FEditorHandlers::CloseSequence(const TSharedPtr<FJsonObject>& /*Params*/)
{
	ULevelSequence* Current = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
	const bool bWasOpen = Current != nullptr;
	const FString OpenPath = bWasOpen ? Current->GetPathName() : FString();

	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();

	auto Result = MCPSuccess();
	Result->SetBoolField(TEXT("wasOpen"), bWasOpen);
	Result->SetBoolField(TEXT("changed"), bWasOpen);
	if (bWasOpen)
	{
		Result->SetStringField(TEXT("closedSequence"), OpenPath);
		// The inverse of closing the Sequencer on a sequence is opening that
		// sequence again, which is what open_asset does for a ULevelSequence.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), OpenPath);
		MCPSetRollback(Result, TEXT("open_asset"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("Reopens the same sequence in Sequencer. Only the fact that it is open comes back: the playhead position, the selection, the track expansion and any locked-camera state the closed editor held are not captured and are not restored."));
	}
	else
	{
		// Nothing was open, so nothing was closed and there is nothing to
		// reopen. This is the idempotent replay of a flow that already closed.
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("No sequence was open, so nothing changed and there is nothing to restore."));
	}
	return MCPResult(Result);
}

// #727: open a registered editor tab by ID (e.g. "ProjectSettings", "OutputLog")
// so an agent can screenshot editor UI as evidence.
TSharedPtr<FJsonValue> FEditorHandlers::OpenTab(const TSharedPtr<FJsonObject>& Params)
{
	FString TabId;
	if (auto Err = RequireString(Params, TEXT("tabId"), TabId)) return Err;

	// Asked before invoking: TryInvokeTab draws attention to a tab that is
	// already up and returns it either way, so this is the only point at which
	// "was it already open" is answerable.
	// FindExistingLiveTab misses a nomad tab docked under another tab manager (the
	// Output Log in the level editor), so the open windows are searched for the tab.
	bool bAlreadyOpen = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(*TabId)).IsValid();
	if (!bAlreadyOpen && FSlateApplication::IsInitialized())
	{
		const FName TabType(*TabId);
		TFunction<bool(const TSharedRef<SWidget>&)> HasTab = [&HasTab, TabType](const TSharedRef<SWidget>& Widget) -> bool
		{
			if (Widget->GetType() == FName(TEXT("SDockTab"))
				&& StaticCastSharedRef<SDockTab>(Widget)->GetLayoutIdentifier().TabType == TabType)
			{
				return true;
			}
			FChildren* Children = Widget->GetChildren();
			for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
			{
				if (HasTab(Children->GetChildAt(Index))) return true;
			}
			return false;
		};
		TArray<TSharedRef<SWindow>> Windows;
		FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);
		for (const TSharedRef<SWindow>& Window : Windows)
		{
			if (HasTab(Window)) { bAlreadyOpen = true; break; }
		}
	}
	TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->TryInvokeTab(FTabId(*TabId));

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("tabId"), TabId);
	Result->SetBoolField(TEXT("opened"), Tab.IsValid());
	Result->SetBoolField(TEXT("alreadyOpen"), bAlreadyOpen);
	Result->SetBoolField(TEXT("changed"), Tab.IsValid() && !bAlreadyOpen);
	if (!Tab.IsValid())
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(TEXT("No registered tab with id '%s' (try 'ProjectSettings', 'OutputLog', 'ContentBrowserTab1', ...)"), *TabId));
	}
	// No rollback: nothing in the bridge closes an editor tab. close_sequence
	// is the one exception and it is specific to Sequencer, not a tab id.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("No bridge call closes an editor tab by id, so an opened tab cannot be put away again. Nothing outside the editor's own window layout was written."));
	return MCPResult(Result);
}

// #727: open (and navigate) a settings viewer - Project Settings / Editor
// Preferences. section may be a bare section name (with category) or a dotted
// "Category.Section" pair for convenience.
TSharedPtr<FJsonValue> FEditorHandlers::OpenSettings(const TSharedPtr<FJsonObject>& Params)
{
	FString Container = OptionalString(Params, TEXT("container"), TEXT("Project"));
	FString Category = OptionalString(Params, TEXT("category"));
	FString Section = OptionalString(Params, TEXT("section"));

	// Accept a combined "Category.Section" in `section` when `category` is absent.
	if (Category.IsEmpty() && Section.Contains(TEXT(".")))
	{
		FString Left, Right;
		if (Section.Split(TEXT("."), &Left, &Right))
		{
			Category = Left;
			Section = Right;
		}
	}

	ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings");
	if (!SettingsModule)
	{
		return MCPError(TEXT("Settings module not available"));
	}

	// Make sure the viewer tab exists, then show the requested section.
	const FTabId ViewerTabId(Container == TEXT("Editor") ? TEXT("EditorSettings") : TEXT("ProjectSettings"));
	const bool bAlreadyOpen = FGlobalTabmanager::Get()->FindExistingLiveTab(ViewerTabId).IsValid();
	FGlobalTabmanager::Get()->TryInvokeTab(ViewerTabId);
	if (!Category.IsEmpty())
	{
		SettingsModule->ShowViewer(FName(*Container), FName(*Category), FName(*Section));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("container"), Container);
	Result->SetStringField(TEXT("category"), Category);
	Result->SetStringField(TEXT("section"), Section);
	Result->SetBoolField(TEXT("alreadyOpen"), bAlreadyOpen);
	// Navigating an already-open viewer to a different section is still a
	// change to what it shows, so only a repeat with no section is a true no-op.
	Result->SetBoolField(TEXT("changed"), !bAlreadyOpen || !Category.IsEmpty());
	// No rollback: nothing in the bridge closes a settings viewer or reads back
	// which section it was showing, so neither half can be restored.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("No bridge call closes the settings viewer, and the section it was showing before is not readable, so there is nothing to restore it to. This opens and navigates editor UI; it writes no project setting."));
	return MCPResult(Result);
}

namespace
{
	/** Every STextBlock string under a widget, depth first. */
	void CollectNotificationTexts(const TSharedRef<SWidget>& Widget, TArray<FString>& Out)
	{
		if (Widget->GetType() == FName(TEXT("STextBlock")))
		{
			Out.Add(StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString());
		}
		if (FChildren* Children = Widget->GetChildren())
		{
			for (int32 i = 0; i < Children->Num(); ++i)
			{
				CollectNotificationTexts(Children->GetChildAt(i), Out);
			}
		}
	}
}

// Shows a Slate toast in the editor's notification area. onScreen reads the
// notification windows back, so a caller can tell a toast that is up from one
// Slate accepted but never drew.
TSharedPtr<FJsonValue> FEditorHandlers::ShowNotification(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	FString Text;
	TSharedPtr<FJsonValue> TextErr = RequireString(Params, TEXT("text"), Text);
	const FString SubText = OptionalString(Params, TEXT("subText"));
	const double DurationS = OptionalNumber(Params, TEXT("durationS"), 8.0);
	const FString Severity = OptionalString(Params, TEXT("severity"), TEXT("info")).ToLower();
	const FString HyperlinkText = OptionalString(Params, TEXT("hyperlinkText"));
	const FString HyperlinkUrl = OptionalString(Params, TEXT("hyperlinkUrl"));
	if (TextErr) return TextErr;

	if (Text.TrimStartAndEnd().IsEmpty())
	{
		return MCPError(TEXT("text must not be empty"));
	}
	if (!HyperlinkText.IsEmpty() && HyperlinkUrl.IsEmpty())
	{
		return MCPError(TEXT("hyperlinkText needs hyperlinkUrl, the address the link opens"));
	}
	if (!HyperlinkUrl.IsEmpty() && !HyperlinkUrl.StartsWith(TEXT("http://")) && !HyperlinkUrl.StartsWith(TEXT("https://")))
	{
		return MCPError(FString::Printf(TEXT("hyperlinkUrl must be an http or https URL, got '%s'"), *HyperlinkUrl));
	}
	if (!FSlateApplication::IsInitialized())
	{
		return MCPError(TEXT("Slate is not initialized, so there is no notification area to show a toast in"));
	}

	FNotificationInfo Info(FText::FromString(Text));
	if (!SubText.IsEmpty())
	{
		Info.SubText = FText::FromString(SubText);
	}
	Info.bFireAndForget = true;
	Info.ExpireDuration = static_cast<float>(DurationS);
	Info.bUseSuccessFailIcons = false;
	const TCHAR* Brush = Severity == TEXT("success") ? TEXT("Icons.SuccessWithColor")
		: Severity == TEXT("warning") ? TEXT("Icons.WarningWithColor")
		: Severity == TEXT("error") ? TEXT("Icons.ErrorWithColor")
		: TEXT("Icons.InfoWithColor");
	Info.Image = FAppStyle::GetBrush(Brush);
	if (!HyperlinkUrl.IsEmpty())
	{
		const FString Url = HyperlinkUrl;
		Info.Hyperlink = FSimpleDelegate::CreateLambda([Url]()
		{
			FPlatformProcess::LaunchURL(*Url, nullptr, nullptr);
		});
		Info.HyperlinkText = FText::FromString(HyperlinkText.IsEmpty() ? HyperlinkUrl : HyperlinkText);
	}

	TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
	if (!Item.IsValid())
	{
		return MCPError(TEXT("FSlateNotificationManager refused the notification (notifications may be disabled in this editor session)"));
	}
	if (Severity == TEXT("success")) Item->SetCompletionState(SNotificationItem::CS_Success);
	else if (Severity == TEXT("error")) Item->SetCompletionState(SNotificationItem::CS_Fail);

	TArray<TSharedRef<SWindow>> Windows;
	FSlateNotificationManager::Get().GetWindows(Windows);
	TArray<FString> Texts;
	for (const TSharedRef<SWindow>& Window : Windows)
	{
		CollectNotificationTexts(Window, Texts);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("text"), Text);
	Result->SetStringField(TEXT("subText"), SubText);
	Result->SetStringField(TEXT("severity"), Severity);
	Result->SetNumberField(TEXT("durationS"), DurationS);
	if (!HyperlinkUrl.IsEmpty())
	{
		Result->SetStringField(TEXT("hyperlinkText"), Info.HyperlinkText.Get().ToString());
		Result->SetStringField(TEXT("hyperlinkUrl"), HyperlinkUrl);
	}
	Result->SetBoolField(TEXT("onScreen"), Texts.Contains(Text));
	Result->SetNumberField(TEXT("notificationWindows"), Windows.Num());
	Result->SetBoolField(TEXT("changed"), true);
	MCPSetNoRollback(Result, TEXT("A toast fades by itself after durationS and writes nothing, so there is nothing to restore."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::SetProperty(const TSharedPtr<FJsonObject>& Params)
{
	// #221/#230: `path` and `assetPath` are aliases of `objectPath` in the spec,
	// renamed by the registry before this runs (#1057). Every parameter is read
	// before anything can fail.
	FString AssetPath;
	TSharedPtr<FJsonValue> PathErr = RequireString(Params, TEXT("objectPath"), AssetPath);

	FString PropertyName;
	TSharedPtr<FJsonValue> PropertyErr = RequireString(Params, TEXT("propertyName"), PropertyName);

	TSharedPtr<FJsonValue> ValueJsonRef = TryGetParam(Params, TEXT("value"));
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	if (PathErr) return PathErr;
	if (PropertyErr) return PropertyErr;

	UObject* Asset = nullptr;
	FString ResolvedKind;
	FString ResolveObjectErr;
	if (!ResolveEditorObjectFromPath(AssetPath, Asset, ResolvedKind, ResolveObjectErr))
	{
		return MCPError(ResolveObjectErr);
	}

	if (!ValueJsonRef.IsValid())
	{
		return MCPError(TEXT("Missing 'value' parameter"));
	}

	FProperty* Property = nullptr;
	void* PropertyValue = nullptr;
	UObject* LeafOwner = nullptr;
	FString ResolvePropertyErr;
	MCPJsonProperty::FResolvedPathInfo PathInfo;
	if (!MCPJsonProperty::ResolveDottedPath(Asset, PropertyName, Property, PropertyValue, LeafOwner, ResolvePropertyErr, &PathInfo))
	{
		return MCPError(ResolvePropertyErr);
	}
	// A keyed path is replayed by the index it resolved to: the write may
	// change the key itself, and a flow rolls back in reverse order, so the
	// array is back to the shape it had right after this write when the
	// inverse runs.
	const FString RollbackPropertyName = PathInfo.bUsedKeySelector ? PathInfo.IndexedPath : PropertyName;

	// A skinned mesh's mesh pointer goes through the engine setter (#1099).
	if (MCPSkinnedAsset::IsMeshProperty(Property))
	{
		USkinnedMeshComponent* SkinnedComp = Cast<USkinnedMeshComponent>(LeafOwner);
		if (!SkinnedComp)
		{
			return MCPError(FString::Printf(
				TEXT("'%s' is a skinned mesh component's mesh and can only be set on the component itself. Use level(set_component_skeletal_mesh) for a placed actor."),
				*PropertyName));
		}
		Asset->Modify();
		FString PreviousMesh;
		FString MeshErr;
		if (!MCPSkinnedAsset::AssignFromJson(SkinnedComp, ValueJsonRef, PreviousMesh, MeshErr))
		{
			return MCPError(FString::Printf(TEXT("Failed to set '%s': %s"), *PropertyName, *MeshErr));
		}
		Asset->MarkPackageDirty();
		const bool bSaveMesh = bSave;

		auto MeshResult = MCPSuccess();
		MeshResult->SetStringField(TEXT("path"), AssetPath);
		MeshResult->SetStringField(TEXT("resolvedPath"), Asset->GetPathName());
		MeshResult->SetStringField(TEXT("resolvedKind"), ResolvedKind);
		MeshResult->SetStringField(TEXT("propertyName"), PropertyName);
		if (PathInfo.bUsedKeySelector) MeshResult->SetStringField(TEXT("indexedPath"), PathInfo.IndexedPath);
		MeshResult->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
		MeshResult->SetStringField(TEXT("type"), Property->GetCPPType());
		if (bSaveMesh) EditorSetPropertyPersist(Asset, AssetPath, PathInfo.IndexedPath, MeshResult);
		else MeshResult->SetBoolField(TEXT("saved"), false);
		MCPSkinnedAsset::Report(MeshResult, SkinnedComp, PreviousMesh);
		MeshResult->SetBoolField(TEXT("changeDetected"), true);
		MCPSetUpdated(MeshResult);

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("objectPath"), AssetPath);
		Payload->SetStringField(TEXT("propertyName"), RollbackPropertyName);
		Payload->SetStringField(TEXT("value"), PreviousMesh.IsEmpty() ? FString(TEXT("None")) : PreviousMesh);
		Payload->SetBoolField(TEXT("save"), bSaveMesh);
		MCPSetRollback(MeshResult, TEXT("set_property"), Payload);
		return MCPResult(MeshResult);
	}

	// A Geometry Collection component's RestCollection goes through
	// SetRestCollection; the raw write crashes the renderer (#2234).
	if (MCPGeometryCollectionAsset::IsRestCollectionProperty(Property))
	{
		UObject* CollectionComp = LeafOwner ? LeafOwner : Asset;
		Asset->Modify();
		FString PreviousCollection;
		FString CollectionErr;
		if (!MCPGeometryCollectionAsset::AssignFromJson(CollectionComp, Property, ValueJsonRef, PreviousCollection, CollectionErr))
		{
			return MCPError(FString::Printf(TEXT("Failed to set '%s': %s"), *PropertyName, *CollectionErr));
		}
		Asset->MarkPackageDirty();

		auto CollectionResult = MCPSuccess();
		CollectionResult->SetStringField(TEXT("path"), AssetPath);
		CollectionResult->SetStringField(TEXT("resolvedPath"), Asset->GetPathName());
		CollectionResult->SetStringField(TEXT("resolvedKind"), ResolvedKind);
		CollectionResult->SetStringField(TEXT("propertyName"), PropertyName);
		CollectionResult->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
		CollectionResult->SetStringField(TEXT("type"), Property->GetCPPType());
		if (bSave) EditorSetPropertyPersist(Asset, AssetPath, PathInfo.IndexedPath, CollectionResult);
		else CollectionResult->SetBoolField(TEXT("saved"), false);
		MCPGeometryCollectionAsset::Report(CollectionResult, CollectionComp, Property, PreviousCollection);
		CollectionResult->SetBoolField(TEXT("changeDetected"), true);
		MCPSetUpdated(CollectionResult);

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("objectPath"), AssetPath);
		Payload->SetStringField(TEXT("propertyName"), RollbackPropertyName);
		Payload->SetStringField(TEXT("value"), PreviousCollection.IsEmpty() ? FString(TEXT("None")) : PreviousCollection);
		Payload->SetBoolField(TEXT("save"), bSave);
		MCPSetRollback(CollectionResult, TEXT("set_property"), Payload);
		return MCPResult(CollectionResult);
	}

	// Capture what is about to be overwritten. This is the only value an
	// inverse call could restore, and it is unreadable once the write lands.
	//
	// Structured, not export text. Exported text is refused or misread on
	// replay in three ways: a TMap with a struct key exports pairs that
	// ImportMapText rejects, a gameplay tag exports as TagName="A.B" rather
	// than the plain name its setter looks up, and a null object reference
	// exports as the literal None, which the setter then tries to load.
	// SerializeValue is the read half of the setter's own format.
	//
	// It does NOT make a float exact. MCPJsonProperty::SetJsonOnPropertyImpl
	// has no numeric branch (its only integer write is the enum one), so a
	// JSON number falls through to the export-text fallback, is stringified by
	// FString::SanitizeFloat, and SanitizeFloat is Printf("%f"): six
	// fractional digits with trailing zeros stripped. So 1e-9 still restores
	// as zero and 0.123456789 still restores as 0.123457, and an int64 past
	// 2^53 loses its low bits to the double it travelled in. The truncation
	// moved from the reader to the writer rather than going away. What did
	// change is that the probe below now MEASURES it, so those values are
	// reported rollbackLossy instead of silently restoring wrong. Making them
	// exact needs a numeric branch in the shared setter, which is not this
	// file.
	TSharedPtr<FJsonValue> PreviousStructured =
		FMCPJsonSerializer::SerializeValue(PropertyValue, Property);

	// A raw copy of the same value, which answers two questions no pair of
	// exported strings can: whether the write below actually changed anything,
	// and whether the rollback this call is about to advertise really restores
	// what was here. FText and instanced subobjects are new instances on every
	// import and are never Identical, so they are reported as uncompared
	// rather than as a false mismatch.
	const bool bComparable = MCPJsonProperty::PropertyIsComparableByIdentity(Property);
	FDefaultConstructedPropertyElement PreviousRaw(Property);
	Property->CopySingleValue(PreviousRaw.GetObjAddress(), PropertyValue);

	// Prove the round trip rather than asserting it: apply the exact value the
	// rollback would send to a scratch copy and compare. The two ways this can
	// go wrong are kept apart, because they call for opposite answers. If the
	// setter REFUSES the value the rollback cannot run at all and must not be
	// advertised - an FTransform is the common case, since it serializes as
	// translation/rotation/scale with a Rotator while its reflected fields are
	// Translation, Rotation as an FQuat and Scale3D, so the replay fails on
	// the field names. If the setter accepts it and the result differs, the
	// rollback runs and lands somewhere near, which is lossy but usable.
	// This costs one deserialize on a path that already runs
	// PostEditChangeProperty and, by default, writes the package to disk.
	bool bRollbackApplies = false;
	bool bRollbackRoundTrips = false;
	FString ProbeError;
	if (bComparable)
	{
		FDefaultConstructedPropertyElement Probe(Property);
		bRollbackApplies =
			MCPJsonProperty::SetJsonOnProperty(Property, Probe.GetObjAddress(), PreviousStructured, ProbeError);
		bRollbackRoundTrips = bRollbackApplies
			&& Property->Identical(Probe.GetObjAddress(), PreviousRaw.GetObjAddress(), PPF_None);
	}
	else
	{
		// Not comparable, so the probe would prove nothing either way. The
		// rollback is still offered: it is the same call that wrote the value
		// in the first place.
		bRollbackApplies = true;
	}

	Asset->Modify();
	if (LeafOwner && LeafOwner != Asset)
	{
		LeafOwner->Modify();
	}

	// #210/#221: route through the recursive setter so JSON objects, arrays,
	// asset-path strings (FObjectProperty), and nested structs all apply
	// without callers having to pre-format UE text.
	FString SetErr;
	if (!MCPJsonProperty::SetJsonOnPropertyWithOwner(Property, PropertyValue, ValueJsonRef, LeafOwner ? LeafOwner : Asset, SetErr))
	{
		return MCPError(FString::Printf(TEXT("Failed to set '%s': %s"), *PropertyName, *SetErr));
	}

	FPropertyChangedEvent ChangeEvent(Property);
	(LeafOwner ? LeafOwner : Asset)->PostEditChangeProperty(ChangeEvent);
	Asset->MarkPackageDirty();
	// #674: opt out of the immediate disk save. Default true preserves the
	// prior behavior; pass save=false to leave the package dirty in-memory
	// (batch many writes, then save_dirty / save_asset once).
	auto Result = MCPSuccess();
	if (bSave) EditorSetPropertyPersist(Asset, AssetPath, PathInfo.IndexedPath, Result);
	else Result->SetBoolField(TEXT("saved"), false);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("resolvedPath"), Asset->GetPathName());
	Result->SetStringField(TEXT("resolvedKind"), ResolvedKind);
	Result->SetStringField(TEXT("propertyName"), PropertyName);
	if (PathInfo.bUsedKeySelector) Result->SetStringField(TEXT("indexedPath"), PathInfo.IndexedPath);
	Result->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
	Result->SetStringField(TEXT("type"), Property->GetCPPType());
	// previousValue and value are BOTH structured, and set_object_property
	// reports the same pair in the same form. A caller that reads them off one
	// action must not have to re-parse them off the other.
	Result->SetField(TEXT("previousValue"), PreviousStructured);
	Result->SetField(TEXT("value"), FMCPJsonSerializer::SerializeValue(PropertyValue, Property));
	// The property's own comparison, not a string one. A value not comparable
	// by identity says so instead of claiming a no-op it cannot establish.
	const bool bChanged = !bComparable
		|| !Property->Identical(PropertyValue, PreviousRaw.GetObjAddress(), PPF_None);
	Result->SetBoolField(TEXT("changed"), bChanged);
	// changeDetected has ONE meaning everywhere it appears: true when `changed`
	// came from comparing the value before against the value after, false when
	// it came from anything else.
	Result->SetBoolField(TEXT("changeDetected"), bComparable);
	if (bChanged) MCPSetUpdated(Result);

	if (bRollbackApplies)
	{
		// Self-inverse: the same handler with the value this call replaced, in
		// the structured form the setter takes back. Addressed with the path the
		// caller used (its indexed form when it selected by key), which has just
		// been proved to resolve to this object under these same rules, and with
		// the same save flag so the undo persists exactly as far as the write did.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("objectPath"), AssetPath);
		Payload->SetStringField(TEXT("propertyName"), RollbackPropertyName);
		Payload->SetField(TEXT("value"), PreviousStructured);
		Payload->SetBoolField(TEXT("save"), bSave);
		MCPSetRollback(Result, TEXT("set_property"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), !bRollbackRoundTrips);
		if (bRollbackRoundTrips)
		{
			Result->SetStringField(TEXT("rollbackNote"),
				TEXT("The rollback value was applied to a scratch copy of this property and came back identical, so it restores the property's own value. That is what was measured: PostEditChangeProperty and the save are replayed but not verified, and side effects the first write had on other objects are not covered."));
		}
		else
		{
			Result->SetStringField(TEXT("rollbackNote"), bComparable
				? TEXT("The rollback value applied to a scratch copy but did not come back identical, so the restore is approximate. The usual cause is a number: the shared setter has no numeric branch, so a JSON number is written through FString::SanitizeFloat and keeps six fractional digits. Property kinds the serializer has no structured form for, and a null object reference, land here too.")
				: TEXT("The rollback value could not be verified: FText and instanced subobjects are fresh instances on every import and are never identical to the original, so no comparison can tell a good restore from a bad one here."));
		}
	}
	else
	{
		// The setter refused its own serialization of this value, so replaying
		// it would fail rather than restore. Advertising it would hand the flow
		// engine a rollback that errors.
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("No rollback is offered: the value this call replaced does not survive its own round trip. Applying the serialized form to a scratch copy of the property was refused with: %s"),
			*ProbeError));
	}
	// #820: report what actually landed for containers, so a caller can check
	// the count without a second read.
	if (FMapProperty* MapProp = CastField<FMapProperty>(Property))
	{
		Result->SetNumberField(TEXT("elementCount"), FScriptMapHelper(MapProp, PropertyValue).Num());
	}
	else if (FSetProperty* SetProp = CastField<FSetProperty>(Property))
	{
		Result->SetNumberField(TEXT("elementCount"), FScriptSetHelper(SetProp, PropertyValue).Num());
	}
	else if (FArrayProperty* ArrProp = CastField<FArrayProperty>(Property))
	{
		Result->SetNumberField(TEXT("elementCount"), FScriptArrayHelper(ArrProp, PropertyValue).Num());
	}
	else if (MCPPropertyText::ContainsMap(Property))
	{
		Result->SetNumberField(TEXT("mapPairCount"), MCPPropertyText::CountMapPairs(Property, PropertyValue));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::GetProperty(const TSharedPtr<FJsonObject>& Params)
{
	// `path` and `assetPath` arrive as `objectPath`, renamed by the registry (#1057).
	FString ObjectPath;
	TSharedPtr<FJsonValue> PathErr = RequireString(Params, TEXT("objectPath"), ObjectPath);

	FString PropertyName;
	TSharedPtr<FJsonValue> PropertyErr = RequireString(Params, TEXT("propertyName"), PropertyName);

	if (PathErr) return PathErr;
	if (PropertyErr) return PropertyErr;

	UObject* Object = nullptr;
	FString ResolvedKind;
	FString ResolveObjectErr;
	if (!ResolveEditorObjectFromPath(ObjectPath, Object, ResolvedKind, ResolveObjectErr))
	{
		return MCPError(ResolveObjectErr);
	}

	FProperty* Property = nullptr;
	void* ValuePtr = nullptr;
	UObject* LeafOwner = nullptr;
	FString ResolvePropertyErr;
	MCPJsonProperty::FResolvedPathInfo PathInfo;
	if (!MCPJsonProperty::ResolveDottedPath(Object, PropertyName, Property, ValuePtr, LeafOwner, ResolvePropertyErr, &PathInfo))
	{
		return MCPError(ResolvePropertyErr);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), ObjectPath);
	Result->SetStringField(TEXT("resolvedPath"), Object->GetPathName());
	Result->SetStringField(TEXT("resolvedKind"), ResolvedKind);
	Result->SetStringField(TEXT("className"), Object->GetClass()->GetName());
	Result->SetStringField(TEXT("propertyName"), PropertyName);
	if (PathInfo.bUsedKeySelector) Result->SetStringField(TEXT("indexedPath"), PathInfo.IndexedPath);
	Result->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
	Result->SetStringField(TEXT("leafPropertyName"), Property->GetName());
	Result->SetStringField(TEXT("type"), Property->GetCPPType());
	Result->SetField(TEXT("value"), FMCPJsonSerializer::SerializeValue(ValuePtr, Property));

	FString ValueText;
	Property->ExportText_Direct(ValueText, ValuePtr, ValuePtr, LeafOwner ? LeafOwner : Object, PPF_None);
	Result->SetStringField(TEXT("valueText"), ValueText);

	// #820: `value` is always safe to hand back to set_property. `valueText` is
	// only safe when the flag below says so - a struct-keyed TMap exports pairs
	// that do not read back.
	if (MCPPropertyText::ContainsMap(Property))
	{
		Result->SetBoolField(TEXT("valueTextRoundTrips"),
			MCPPropertyText::ExportedTextRoundTrips(Property, ValuePtr, LeafOwner ? LeafOwner : Object));
		Result->SetNumberField(TEXT("mapPairCount"), MCPPropertyText::CountMapPairs(Property, ValuePtr));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::DescribeObject(const TSharedPtr<FJsonObject>& Params)
{
	// `path` and `assetPath` arrive as `objectPath`, renamed by the registry.
	// Every parameter is read before the object is resolved (#1057).
	FString ObjectPath;
	TSharedPtr<FJsonValue> PathErr = RequireString(Params, TEXT("objectPath"), ObjectPath);
	const bool bIncludeProperties = OptionalBool(Params, TEXT("includeProperties"), true);
	const bool bIncludeValues = OptionalBool(Params, TEXT("includeValues"), false);
	const TArray<TSharedPtr<FJsonValue>>* PropertyNames = nullptr;
	const bool bHasPropertyNames = TryGetArrayParam(Params, TEXT("propertyNames"), PropertyNames) && PropertyNames;

	if (PathErr) return PathErr;

	UObject* Object = nullptr;
	FString ResolvedKind;
	FString ResolveObjectErr;
	if (!ResolveEditorObjectFromPath(ObjectPath, Object, ResolvedKind, ResolveObjectErr))
	{
		return MCPError(ResolveObjectErr);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), ObjectPath);
	Result->SetStringField(TEXT("resolvedPath"), Object->GetPathName());
	Result->SetStringField(TEXT("resolvedKind"), ResolvedKind);
	Result->SetStringField(TEXT("name"), Object->GetName());
	Result->SetStringField(TEXT("className"), Object->GetClass()->GetName());
	Result->SetStringField(TEXT("outerPath"), Object->GetOuter() ? Object->GetOuter()->GetPathName() : FString());

	if (!bIncludeProperties)
	{
		TArray<TSharedPtr<FJsonValue>> EmptyProperties;
		Result->SetNumberField(TEXT("propertyCount"), 0);
		Result->SetArrayField(TEXT("properties"), EmptyProperties);
		return MCPResult(Result);
	}

	TArray<TSharedPtr<FJsonValue>> Properties;
	if (bHasPropertyNames)
	{
		for (const TSharedPtr<FJsonValue>& NameValue : *PropertyNames)
		{
			FString PropertyName;
			if (!NameValue.IsValid() || !NameValue->TryGetString(PropertyName) || PropertyName.IsEmpty())
			{
				continue;
			}

			FProperty* Property = nullptr;
			void* ValuePtr = nullptr;
			UObject* LeafOwner = nullptr;
			FString ResolvePropertyErr;
			if (!MCPJsonProperty::ResolveDottedPath(Object, PropertyName, Property, ValuePtr, LeafOwner, ResolvePropertyErr))
			{
				TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("name"), PropertyName);
				Entry->SetStringField(TEXT("error"), ResolvePropertyErr);
				Properties.Add(MakeShared<FJsonValueObject>(Entry));
				continue;
			}

			TSharedPtr<FJsonObject> Entry = DescribeProperty(Property, ValuePtr, LeafOwner ? LeafOwner : Object, bIncludeValues);
			Entry->SetStringField(TEXT("path"), PropertyName);
			Properties.Add(MakeShared<FJsonValueObject>(Entry));
		}
	}
	else
	{
		for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
		{
			FProperty* Property = *It;
			const void* ValuePtr = bIncludeValues ? Property->ContainerPtrToValuePtr<void>(Object) : nullptr;
			Properties.Add(MakeShared<FJsonValueObject>(DescribeProperty(Property, ValuePtr, Object, bIncludeValues)));
		}
	}

	Result->SetNumberField(TEXT("propertyCount"), Properties.Num());
	Result->SetArrayField(TEXT("properties"), Properties);
	return MCPResult(Result);
}

// set_realtime -- toggle realtime update on the level editor viewports so the
// editor-world simulation (Niagara, animations) ticks. capture_scene_png
// renders without ticking the sim otherwise, producing empty/identical stills.
// (#537) Params: enabled (bool, default true).
TSharedPtr<FJsonValue> FEditorHandlers::SetRealtime(const TSharedPtr<FJsonObject>& Params)
{
	const bool bEnabled = OptionalBool(Params, TEXT("enabled"), true);

	if (!GEditor)
	{
		return MCPError(TEXT("GEditor not available"));
	}

	int32 ViewportsChanged = 0;
	// The realtime flag is per viewport and this call writes one value to all of
	// them, so the state being replaced is only restorable when every viewport
	// already agreed. Counted rather than assumed.
	int32 PreviouslyEnabled = 0;
	int32 PreviouslyDisabled = 0;
	for (FLevelEditorViewportClient* ViewportClient : GEditor->GetLevelViewportClients())
	{
		if (!ViewportClient) continue;
		// The stored setting SetRealtime writes, not IsRealtime, which reports an
		// active override (a background window, a modal) instead of the flag.
		bool bWasRealtime = false;
		ViewportClient->SaveRealtimeStateToConfig(bWasRealtime);
		if (bWasRealtime) ++PreviouslyEnabled; else ++PreviouslyDisabled;
		ViewportClient->SetRealtime(bEnabled);
		ViewportsChanged++;
	}

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetBoolField(TEXT("enabled"), bEnabled);
	Result->SetNumberField(TEXT("viewportsChanged"), ViewportsChanged);
	Result->SetNumberField(TEXT("previouslyEnabled"), PreviouslyEnabled);
	Result->SetNumberField(TEXT("previouslyDisabled"), PreviouslyDisabled);
	const bool bChanged = bEnabled ? PreviouslyDisabled > 0 : PreviouslyEnabled > 0;
	Result->SetBoolField(TEXT("changed"), bChanged);

	// Self-inverse: the same handler with the flag every viewport held before.
	const bool bWasMixed = PreviouslyEnabled > 0 && PreviouslyDisabled > 0;
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("enabled"), PreviouslyEnabled >= PreviouslyDisabled);
	MCPSetRollback(Result, TEXT("set_realtime"), Payload);
	Result->SetBoolField(TEXT("rollbackLossy"), bWasMixed);
	if (bWasMixed)
	{
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The viewports did not agree before this call (%d realtime, %d not) and this handler writes one flag to all of them, so the rollback restores the majority value to every viewport rather than the per-viewport split."),
			PreviouslyEnabled, PreviouslyDisabled));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::SetConfig(const TSharedPtr<FJsonObject>& Params)
{
	// configFile reaches it as configName, renamed by the registry (#1057).
	FString ConfigName;
	TryGetStringParam(Params, TEXT("configName"), ConfigName);
	FString Section;
	if (auto Err = RequireString(Params, TEXT("section"), Section)) return Err;
	FString Key;
	if (auto Err = RequireString(Params, TEXT("key"), Key)) return Err;
	FString Value;
	TryGetStringParam(Params, TEXT("value"), Value);

	if (ConfigName.IsEmpty())
	{
		ConfigName = TEXT("DefaultEngine.ini");
	}
	else if (!ConfigName.EndsWith(TEXT(".ini")))
	{
		ConfigName = FString::Printf(TEXT("Default%s.ini"), *ConfigName);
	}

	// configName names a file in the project's Config folder, never a path out of it.
	if (!FPaths::IsRelative(ConfigName))
	{
		return MCPError(FString::Printf(TEXT("configName must be a file name inside the project's Config folder, not an absolute path: %s"), *ConfigName));
	}
	const FString ConfigDir = FPaths::ProjectConfigDir();
	{
		FString Contained;
		if (auto Err = MCPRequirePathInside(ConfigName, { ConfigDir }, Contained, ConfigDir)) return Err;
	}
	// The config cache keys files by this exact string, so it keeps its usual form.
	FString IniPath = FPaths::Combine(ConfigDir, ConfigName);

	// A file only this call loads is dropped from the config cache again when it
	// returns: a cached file is written back when the editor exits, which
	// recreates an ini deleted after the call and rewrites one edited since.
	const bool bWasCached = GConfig->FindConfigFile(IniPath) != nullptr;
	if (!bWasCached && FPaths::FileExists(IniPath)) GConfig->LoadFile(IniPath);
	ON_SCOPE_EXIT
	{
		if (!bWasCached) GConfig->Flush(true, IniPath);
	};

	// Capture previous value for rollback and idempotency
	FString PrevValue;
	bool bHadPrev = GConfig->GetString(*Section, *Key, PrevValue, IniPath);
	if (bHadPrev && PrevValue == Value)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetStringField(TEXT("configFile"), ConfigName);
		Noop->SetStringField(TEXT("section"), Section);
		Noop->SetStringField(TEXT("key"), Key);
		Noop->SetStringField(TEXT("value"), Value);
		return MCPResult(Noop);
	}

	MCPCheckpointRecordBeforeWrite(IniPath);
	GConfig->SetString(*Section, *Key, *Value, IniPath);
	GConfig->Flush(false, IniPath);

	// #106: GConfig->Flush sometimes does not persist newly-created sections
	// for DeveloperSettings-backed classes. Verify on disk; if the section or
	// key is missing, fall back to direct file write.
	auto VerifyOnDisk = [&]() -> bool
	{
		FString FileContents;
		if (!FFileHelper::LoadFileToString(FileContents, *IniPath))
		{
			return false;
		}
		const FString SectionHeader = FString::Printf(TEXT("[%s]"), *Section);
		int32 SectionIdx = FileContents.Find(SectionHeader);
		if (SectionIdx == INDEX_NONE) return false;
		// Find next section boundary
		int32 NextSection = FileContents.Find(TEXT("\n["), ESearchCase::CaseSensitive, ESearchDir::FromStart, SectionIdx + SectionHeader.Len());
		int32 EndIdx = NextSection == INDEX_NONE ? FileContents.Len() : NextSection;
		FString SectionBody = FileContents.Mid(SectionIdx, EndIdx - SectionIdx);
		return SectionBody.Contains(FString::Printf(TEXT("%s="), *Key));
	};

	bool bPersisted = VerifyOnDisk();
	if (!bPersisted)
	{
		// Direct-write fallback. Load file (create if missing), ensure section exists, upsert key=value.
		FString FileContents;
		if (!FFileHelper::LoadFileToString(FileContents, *IniPath))
		{
			FileContents = TEXT("");
		}

		TArray<FString> Lines;
		FileContents.ParseIntoArrayLines(Lines, /*CullEmpty*/ false);

		const FString SectionHeader = FString::Printf(TEXT("[%s]"), *Section);
		const FString KVLine = FString::Printf(TEXT("%s=%s"), *Key, *Value);

		int32 SectionIdx = INDEX_NONE;
		int32 SectionEnd = Lines.Num();
		for (int32 i = 0; i < Lines.Num(); ++i)
		{
			if (Lines[i].TrimStartAndEnd() == SectionHeader)
			{
				SectionIdx = i;
				SectionEnd = Lines.Num();
				for (int32 j = i + 1; j < Lines.Num(); ++j)
				{
					FString T = Lines[j].TrimStartAndEnd();
					if (T.StartsWith(TEXT("[")) && T.EndsWith(TEXT("]")))
					{
						SectionEnd = j;
						break;
					}
				}
				break;
			}
		}

		if (SectionIdx == INDEX_NONE)
		{
			if (Lines.Num() > 0 && !Lines.Last().TrimStartAndEnd().IsEmpty())
			{
				Lines.Add(TEXT(""));
			}
			Lines.Add(SectionHeader);
			Lines.Add(KVLine);
			Lines.Add(TEXT(""));
		}
		else
		{
			bool bReplaced = false;
			const FString KeyPrefix = FString::Printf(TEXT("%s="), *Key);
			for (int32 i = SectionIdx + 1; i < SectionEnd; ++i)
			{
				if (Lines[i].StartsWith(KeyPrefix))
				{
					Lines[i] = KVLine;
					bReplaced = true;
					break;
				}
			}
			if (!bReplaced)
			{
				int32 Insert = SectionEnd;
				while (Insert > SectionIdx + 1 && Lines[Insert - 1].TrimStartAndEnd().IsEmpty()) Insert--;
				Lines.Insert(KVLine, Insert);
			}
		}

		FString Out = FString::Join(Lines, TEXT("\n"));
		if (!Out.EndsWith(TEXT("\n"))) Out += TEXT("\n");
		FFileHelper::SaveStringToFile(Out, *IniPath);
		GConfig->LoadFile(IniPath);
		bPersisted = true;
	}

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("configFile"), ConfigName);
	Result->SetStringField(TEXT("section"), Section);
	Result->SetStringField(TEXT("key"), Key);
	Result->SetStringField(TEXT("value"), Value);
	Result->SetBoolField(TEXT("persisted"), bPersisted);

	// Rollback: self-inverse with previous value (only if we had a previous value)
	if (bHadPrev)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("configFile"), ConfigName);
		Payload->SetStringField(TEXT("section"), Section);
		Payload->SetStringField(TEXT("key"), Key);
		Payload->SetStringField(TEXT("value"), PrevValue);
		MCPSetRollback(Result, TEXT("set_config"), Payload);
	}

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::GetViewportInfo(const TSharedPtr<FJsonObject>& Params)
{
	if (!GEditor)
	{
		return MCPError(TEXT("Editor not available"));
	}

	FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
	if (!ViewportClient)
	{
		// Try to get from level viewport clients list
		const TArray<FLevelEditorViewportClient*>& ViewportClients = GEditor->GetLevelViewportClients();
		if (ViewportClients.Num() > 0)
		{
			ViewportClient = ViewportClients[0];
		}
	}

	if (!ViewportClient)
	{
		return MCPError(TEXT("No viewport client available"));
	}

	FVector Location = ViewportClient->GetViewLocation();
	FRotator Rotation = ViewportClient->GetViewRotation();
	float FOV = ViewportClient->ViewFOV;

	auto Result = MCPSuccess();

	TSharedPtr<FJsonObject> LocationObj = MakeShared<FJsonObject>();
	LocationObj->SetNumberField(TEXT("x"), Location.X);
	LocationObj->SetNumberField(TEXT("y"), Location.Y);
	LocationObj->SetNumberField(TEXT("z"), Location.Z);
	Result->SetObjectField(TEXT("location"), LocationObj);

	TSharedPtr<FJsonObject> RotationObj = MakeShared<FJsonObject>();
	RotationObj->SetNumberField(TEXT("pitch"), Rotation.Pitch);
	RotationObj->SetNumberField(TEXT("yaw"), Rotation.Yaw);
	RotationObj->SetNumberField(TEXT("roll"), Rotation.Roll);
	Result->SetObjectField(TEXT("rotation"), RotationObj);

	Result->SetNumberField(TEXT("fov"), FOV);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// hit_test_viewport_pixel -- Ray-cast from a screen pixel through the active
// editor viewport and return the first hit (#418). Replaces the bespoke
// Python "build a ray, line trace, hope" workaround.
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FEditorHandlers::HitTestViewportPixel(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	double PixelX = 0, PixelY = 0;
	const bool bHasX = TryGetNumberParam(Params, TEXT("x"), PixelX);
	const bool bHasY = TryGetNumberParam(Params, TEXT("y"), PixelY);
	double RequestedWidth = 0.0, RequestedHeight = 0.0;
	const bool bHasWidth = TryGetNumberParam(Params, TEXT("width"), RequestedWidth);
	const bool bHasHeight = TryGetNumberParam(Params, TEXT("height"), RequestedHeight);
	const double MaxDistance = OptionalNumber(Params, TEXT("maxDistance"), 200000.0);
	const TArray<TSharedPtr<FJsonValue>>* IgnoreArr = nullptr;
	TryGetArrayParam(Params, TEXT("ignoreActors"), IgnoreArr);

	if (!GEditor)
	{
		return MCPError(TEXT("Editor not available"));
	}

	if (!bHasX || !bHasY)
	{
		return MCPError(TEXT("Missing required parameters 'x' and 'y' (viewport pixel coordinates)"));
	}

	FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
	if (!ViewportClient)
	{
		const TArray<FLevelEditorViewportClient*>& ViewportClients = GEditor->GetLevelViewportClients();
		if (ViewportClients.Num() > 0) ViewportClient = ViewportClients[0];
	}
	if (!ViewportClient || !ViewportClient->Viewport)
	{
		return MCPError(TEXT("No active editor viewport"));
	}

	// Viewport dimensions. Caller can override (e.g. when targeting a
	// screenshot pixel coordinate space that differs from the live viewport).
	FViewport* Viewport = ViewportClient->Viewport;
	const FIntPoint ViewportSize = Viewport->GetSizeXY();
	const double Width = bHasWidth ? RequestedWidth : static_cast<double>(ViewportSize.X);
	const double Height = bHasHeight ? RequestedHeight : static_cast<double>(ViewportSize.Y);
	if (Width <= 0 || Height <= 0)
	{
		return MCPError(FString::Printf(TEXT("Viewport size is zero (%dx%d) and no explicit width/height supplied. Focus the viewport, or pass width+height matching the screenshot used to pick the pixel."), ViewportSize.X, ViewportSize.Y));
	}

	// Build a SceneView matching the live viewport so DeprojectFVector2D uses
	// the actual projection matrix instead of guessing FOV/aspect.
	FSceneViewFamilyContext ViewFamily(FSceneViewFamily::ConstructionValues(
		Viewport, ViewportClient->GetScene(), ViewportClient->EngineShowFlags)
		.SetRealtimeUpdate(ViewportClient->IsRealtime()));
	FSceneView* SceneView = ViewportClient->CalcSceneView(&ViewFamily);
	if (!SceneView)
	{
		return MCPError(TEXT("Failed to construct SceneView for viewport"));
	}

	// If caller supplied width/height that differ from the actual viewport,
	// rescale the pixel into the viewport's coordinate space so the ray is
	// correct for the projection we built.
	const double SX = ViewportSize.X / Width;
	const double SY = ViewportSize.Y / Height;
	const FVector2D ScreenPos((float)(PixelX * SX), (float)(PixelY * SY));

	FVector RayOrigin, RayDirection;
	SceneView->DeprojectFVector2D(ScreenPos, RayOrigin, RayDirection);

	const FVector RayEnd = RayOrigin + RayDirection * MaxDistance;

	UWorld* World = ViewportClient->GetWorld();
	if (!World)
	{
		return MCPError(TEXT("No world for active viewport"));
	}

	FCollisionQueryParams Query(SCENE_QUERY_STAT(MCPHitTestViewportPixel), /*bTraceComplex*/ true);
	Query.bReturnPhysicalMaterial = true;
	Query.bReturnFaceIndex = true;

	// Optional ignore list by actor label.
	if (IgnoreArr)
	{
		for (const TSharedPtr<FJsonValue>& V : *IgnoreArr)
		{
			FString Label;
			if (!V->TryGetString(Label)) continue;
			// #983: an ignore list is the plural case, so a label naming
			// several actors ignores all of them.
			TArray<AActor*> Matches;
			MCPCollectActorsByToken(World, Label, EMCPActorMatch::LabelNameOrPath, Matches);
			for (AActor* A : Matches) Query.AddIgnoredActor(A);
		}
	}

	FHitResult Hit;
	const bool bHit = World->LineTraceSingleByChannel(Hit, RayOrigin, RayEnd, ECC_Visibility, Query);

	auto Result = MCPSuccess();
	Result->SetBoolField(TEXT("hit"), bHit);
	// MISCLASSIFIED, and these markers are the interim answer rather than the
	// right one. This is a deprojection and a line trace: it writes nothing, so
	// under the house rule (markers belong on handlers classifyActionClass
	// calls a mutation, and only those) it should carry none. It is classified
	// a mutation today, so it has to satisfy the convention or be exempted, and
	// stating the truth is better than an exemption. The real fix is
	// reclassifying it to a read in src/action-class.ts, after which these
	// three lines should be deleted. Reported as misclassified, not fixed here,
	// because that file is owned centrally.
	Result->SetBoolField(TEXT("changed"), false);
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("A query, not a write: this deprojects a viewport pixel into a world ray and traces it. No actor, asset or viewport state is touched."));
	TSharedPtr<FJsonObject> RayObj = MakeShared<FJsonObject>();
	TSharedPtr<FJsonObject> OriginObj = MakeShared<FJsonObject>();
	OriginObj->SetNumberField(TEXT("x"), RayOrigin.X);
	OriginObj->SetNumberField(TEXT("y"), RayOrigin.Y);
	OriginObj->SetNumberField(TEXT("z"), RayOrigin.Z);
	RayObj->SetObjectField(TEXT("origin"), OriginObj);
	TSharedPtr<FJsonObject> DirObj = MakeShared<FJsonObject>();
	DirObj->SetNumberField(TEXT("x"), RayDirection.X);
	DirObj->SetNumberField(TEXT("y"), RayDirection.Y);
	DirObj->SetNumberField(TEXT("z"), RayDirection.Z);
	RayObj->SetObjectField(TEXT("direction"), DirObj);
	Result->SetObjectField(TEXT("ray"), RayObj);

	if (!bHit) return MCPResult(Result);

	AActor* HitActor = Hit.GetActor();
	UPrimitiveComponent* HitComp = Hit.GetComponent();
	if (HitActor) Result->SetStringField(TEXT("actorLabel"), HitActor->GetActorLabel());
	if (HitActor) Result->SetStringField(TEXT("actorPath"), HitActor->GetPathName());
	if (HitActor) Result->SetStringField(TEXT("actorClass"), HitActor->GetClass()->GetName());
	if (HitComp)
	{
		Result->SetStringField(TEXT("componentName"), HitComp->GetName());
		Result->SetStringField(TEXT("componentClass"), HitComp->GetClass()->GetName());
		const int32 MatIndex = Hit.FaceIndex >= 0 && HitComp->GetNumMaterials() > 0 ? 0 : -1;
		if (UMaterialInterface* Mat = (HitComp->GetNumMaterials() > 0 ? HitComp->GetMaterial(0) : nullptr))
		{
			Result->SetStringField(TEXT("materialPath"), Mat->GetPathName());
		}
	}

	auto WriteVec = [&](const TCHAR* Field, const FVector& V)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("x"), V.X);
		Obj->SetNumberField(TEXT("y"), V.Y);
		Obj->SetNumberField(TEXT("z"), V.Z);
		Result->SetObjectField(Field, Obj);
	};
	WriteVec(TEXT("location"), Hit.Location);
	WriteVec(TEXT("impactPoint"), Hit.ImpactPoint);
	WriteVec(TEXT("normal"), Hit.Normal);
	WriteVec(TEXT("impactNormal"), Hit.ImpactNormal);
	Result->SetNumberField(TEXT("distance"), Hit.Distance);
	Result->SetNumberField(TEXT("faceIndex"), Hit.FaceIndex);
	if (Hit.BoneName != NAME_None) Result->SetStringField(TEXT("boneName"), Hit.BoneName.ToString());
	if (Hit.PhysMaterial.IsValid()) Result->SetStringField(TEXT("physicalMaterial"), Hit.PhysMaterial->GetPathName());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::GetEditorPerformanceStats(const TSharedPtr<FJsonObject>& Params)
{
	// FPS from delta time
	double DeltaTime = FApp::GetDeltaTime();
	double FPS = (DeltaTime > 0.0) ? (1.0 / DeltaTime) : 0.0;

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("fps"), FPS);
	Result->SetNumberField(TEXT("deltaTime"), DeltaTime);

	// Memory stats
	FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();
	TSharedPtr<FJsonObject> MemoryObj = MakeShared<FJsonObject>();
	MemoryObj->SetNumberField(TEXT("usedPhysical"), static_cast<double>(MemStats.UsedPhysical));
	MemoryObj->SetNumberField(TEXT("availablePhysical"), static_cast<double>(MemStats.AvailablePhysical));
	MemoryObj->SetNumberField(TEXT("usedVirtual"), static_cast<double>(MemStats.UsedVirtual));
	MemoryObj->SetNumberField(TEXT("availableVirtual"), static_cast<double>(MemStats.AvailableVirtual));
	Result->SetObjectField(TEXT("memory"), MemoryObj);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::GetOutputLog(const TSharedPtr<FJsonObject>& Params)
{
	FString Filter = OptionalString(Params, TEXT("filter"));
	FString Category = OptionalString(Params, TEXT("category"));
	// A filtered read searches the whole buffer by default; a 100-line window missed older matches (#1315).
	const bool bFiltered = !Filter.IsEmpty() || !Category.IsEmpty();
	int32 MaxLines = OptionalInt(Params, TEXT("maxLines"), bFiltered ? 4096 : 100);

	// T3: paged. `maxLines` still selects the recency WINDOW read out of the
	// ring buffer, so the default call returns what it always did. What it no
	// longer does is stop at that count and say nothing: every matching line in
	// the window is a row, and `limit` pages them.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params,
			FString::Printf(TEXT("get_output_log|maxLines=%d|filter=%s|category=%s"),
				MaxLines, *Filter, *Category),
			/*DefaultLimit*/ 200, /*MaxLimit*/ 4096, Page))
	{
		return Err;
	}

	// Read from ring-buffer log capture (#82)
	// The window is exactly maxLines; a filter narrows it, it does not widen it (#1551).
	TArray<FMCPLogCapture::FMCPLogLine> RecentLines = FMCPLogCapture::Get().GetRecentLines(MaxLines);

	// Chronological, oldest first, exactly as the ring buffer holds them. No
	// sort: the log stream's own order is the contract here, and the sequence
	// number the rows are anchored on is monotonic in it.
	TArray<MCPPagination::FPageRow> Rows;
	for (const FMCPLogCapture::FMCPLogLine& Line : RecentLines)
	{
		if (!Filter.IsEmpty() && !Line.Message.Contains(Filter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (!Category.IsEmpty() && !Line.Category.Contains(Category, ESearchCase::IgnoreCase))
		{
			continue;
		}

		TSharedPtr<FJsonObject> LineObj = MakeShared<FJsonObject>();
		LineObj->SetStringField(TEXT("message"), Line.Message);
		LineObj->SetStringField(TEXT("category"), Line.Category);
		LineObj->SetStringField(TEXT("verbosity"), Line.Verbosity);
		LineObj->SetNumberField(TEXT("sequence"), Line.Sequence);
		Rows.Add({ FString::FromInt(Line.Sequence), MakeShared<FJsonValueObject>(LineObj) });
	}

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("maxLines"), MaxLines);
	MCPPagination::EmitPage(Page, Rows, TEXT("lines"), Result);
	// The old field name for the row count, kept so an existing caller reads
	// the same answer out of the same name.
	Result->SetNumberField(TEXT("lineCount"), Result->GetNumberField(TEXT("count")));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::SearchLog(const TSharedPtr<FJsonObject>& Params)
{
	FString Query;
	if (auto Err = RequireString(Params, TEXT("query"), Query)) return Err;

	// The buffer holds 4096 lines, so this default collects every match in it
	// rather than the first 100. It used to cap the SEARCH at 100 and report
	// nothing about the rest, which read as "that is all there is".
	const int32 MaxResults = FMath::Clamp(OptionalInt(Params, TEXT("maxResults"), 4096), 1, 4096);

	// T3: paged.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params,
			FString::Printf(TEXT("search_log|query=%s|maxResults=%d"), *Query, MaxResults),
			/*DefaultLimit*/ 100, /*MaxLimit*/ 4096, Page))
	{
		return Err;
	}

	// Search ring-buffer log capture (#82)
	TArray<FMCPLogCapture::FMCPLogLine> Matches = FMCPLogCapture::Get().Search(Query, MaxResults);

	// Chronological, as the buffer holds them, anchored on each line's absolute
	// sequence number. No sort: the stream's own order is what a log read means.
	TArray<MCPPagination::FPageRow> Rows;
	Rows.Reserve(Matches.Num());
	for (const FMCPLogCapture::FMCPLogLine& Line : Matches)
	{
		TSharedPtr<FJsonObject> MatchObj = MakeShared<FJsonObject>();
		MatchObj->SetStringField(TEXT("message"), Line.Message);
		MatchObj->SetStringField(TEXT("category"), Line.Category);
		MatchObj->SetStringField(TEXT("verbosity"), Line.Verbosity);
		MatchObj->SetNumberField(TEXT("sequence"), Line.Sequence);
		Rows.Add({ FString::FromInt(Line.Sequence), MakeShared<FJsonValueObject>(MatchObj) });
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("query"), Query);
	// `maxResults` bounds the search itself, so say when it was the thing that
	// ended the collection rather than the buffer running out.
	Result->SetBoolField(TEXT("cappedAtMaxResults"), Rows.Num() >= MaxResults);
	MCPPagination::EmitPage(Page, Rows, TEXT("matches"), Result);
	Result->SetNumberField(TEXT("matchCount"), Result->GetNumberField(TEXT("count")));
	return MCPResult(Result);
}

// Read a Message Log listing (map check, asset check, PIE, load errors...).
//
// This returned an empty array unconditionally and ignored logName, so "no
// messages" was indistinguishable from "not implemented" - callers used it to
// confirm a clean compile and got a clean answer either way.
//
// Blueprint compile results are deliberately NOT the default. They do not go to
// a fixed listing: FCompilerResultsLog names one per Blueprint
// ("<Guid>_<Name>_CompilerResultsLog"), so defaulting to a single name would
// reintroduce the same false-clean answer in a subtler form. With no logName we
// report which listings actually exist instead of guessing.
TSharedPtr<FJsonValue> FEditorHandlers::GetMessageLog(const TSharedPtr<FJsonObject>& Params)
{
	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>(TEXT("MessageLog"));

	// The module exposes no enumeration, so probe the well-known listings.
	static const TCHAR* KnownListings[] = {
		TEXT("MapCheck"), TEXT("AssetCheck"), TEXT("PIE"), TEXT("LoadErrors"),
		TEXT("LightingResults"), TEXT("BlueprintLog"), TEXT("AssetTools"),
		TEXT("EditorErrors"), TEXT("AutomationTestingLog"), TEXT("Blueprint Log"),
		TEXT("PackagingResults"), TEXT("SourceControl"), TEXT("HLODResults"),
		TEXT("AnimBlueprintLog"), TEXT("WorldPartition"), TEXT("BlueprintCompiler"),
	};

	// Every parameter is read before the listing is looked up (#1057).
	const FString LogName = OptionalString(Params, TEXT("logName"));
	const int32 Limit = FMath::Max(1, OptionalInt(Params, TEXT("maxLines"), 200));
	// Named `severity`, not `filter`: the editor tool's `filter` is a substring
	// match on message text, and sharing the key made this look like one while
	// silently matching only severity names.
	const FString SeverityFilter = OptionalString(Params, TEXT("severity")).ToLower();
	if (LogName.IsEmpty())
	{
		TArray<TSharedPtr<FJsonValue>> Available;
		for (const TCHAR* Candidate : KnownListings)
		{
			if (!MessageLogModule.IsRegisteredLogListing(FName(Candidate))) continue;
			TSharedRef<IMessageLogListing> L = MessageLogModule.GetLogListing(FName(Candidate));
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("logName"), Candidate);
			Row->SetNumberField(TEXT("errors"), L->NumMessages(EMessageSeverity::Error));
			Row->SetNumberField(TEXT("warnings"), L->NumMessages(EMessageSeverity::Warning));
			Available.Add(MakeShared<FJsonValueObject>(Row));
		}
		auto Listing = MCPSuccess();
		Listing->SetArrayField(TEXT("listings"), Available);
		Listing->SetStringField(TEXT("note"),
			TEXT("Pass logName to read one of these. Blueprint COMPILE results are not here - the compiler creates a listing per Blueprint; use blueprint(compile) or blueprint(compile_all), which return the compiler log directly."));
		return MCPResult(Listing);
	}

	if (!MessageLogModule.IsRegisteredLogListing(FName(*LogName)))
	{
		// Naming a listing that does not exist would otherwise create an empty
		// one and report a clean log, which is the same false negative.
		return MCPError(FString::Printf(
			TEXT("No message log listing named '%s'. Call with no logName to list the registered ones."),
			*LogName));
	}

	TSharedRef<IMessageLogListing> Listing = MessageLogModule.GetLogListing(FName(*LogName));

	auto SeverityName = [](EMessageSeverity::Type S) -> FString
	{
		switch (S)
		{
			case EMessageSeverity::Error:              return TEXT("Error");
			case EMessageSeverity::PerformanceWarning: return TEXT("PerformanceWarning");
			case EMessageSeverity::Warning:            return TEXT("Warning");
			case EMessageSeverity::Info:               return TEXT("Info");
			default:                                   return TEXT("Unknown");
		}
	};

	// Counts come from NumMessages, which reads the listing itself. The message
	// bodies can only be reached through GetFilteredMessages, which is scoped to
	// the current PAGE and honours the severity checkboxes in the Message Log
	// tab - so the two can legitimately disagree, and that difference is
	// reported rather than left to look like a clean log.
	const int32 TotalErrors   = Listing->NumMessages(EMessageSeverity::Error);
	const int32 TotalWarnings = Listing->NumMessages(EMessageSeverity::Warning);
	const int32 TotalInfo     = Listing->NumMessages(EMessageSeverity::Info);

	TArray<TSharedPtr<FJsonValue>> MessagesArray;
	int32 Visible = 0;
	bool bTruncated = false;
	for (const TSharedRef<FTokenizedMessage>& Message : Listing->GetFilteredMessages())
	{
		++Visible;
		const FString Severity = SeverityName(Message->GetSeverity());
		if (!SeverityFilter.IsEmpty() && !Severity.ToLower().Contains(SeverityFilter)) continue;
		if (MessagesArray.Num() >= Limit) { bTruncated = true; continue; }

		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("severity"), Severity);
		Obj->SetStringField(TEXT("text"), Message->ToText().ToString());
		MessagesArray.Add(MakeShared<FJsonValueObject>(Obj));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("logName"), LogName);
	Result->SetArrayField(TEXT("messages"), MessagesArray);
	Result->SetNumberField(TEXT("errors"), TotalErrors);
	Result->SetNumberField(TEXT("warnings"), TotalWarnings);
	Result->SetNumberField(TEXT("total"), TotalErrors + TotalWarnings + TotalInfo);
	Result->SetBoolField(TEXT("truncated"), bTruncated);
	const int32 Reachable = Visible;
	if (Reachable < TotalErrors + TotalWarnings + TotalInfo)
	{
		Result->SetStringField(TEXT("note"), FString::Printf(
			TEXT("The listing holds %d messages but only %d %s readable: the message bodies come from the current page and honour the Message Log tab's severity checkboxes. The counts above are the real totals."),
			TotalErrors + TotalWarnings + TotalInfo, Reachable,
			Reachable == 1 ? TEXT("is") : TEXT("are")));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::GetBuildStatus(const TSharedPtr<FJsonObject>& Params)
{
	// Basic build status - report as idle since we cannot easily query
	// the live compilation state from within the editor module.
	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("status"), TEXT("idle"));
	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FEditorHandlers::CaptureScreenshot(const TSharedPtr<FJsonObject>& Params)
{
	// #966: both capture actions take both names. outputPath reaches this one
	// as filename, renamed by the registry (#1057).
	FString Filename = OptionalString(Params, TEXT("filename"));
	if (Filename.IsEmpty())
	{
		return MCPError(TEXT("Missing 'filename' (also accepted as 'outputPath'): where to write the image"));
	}

	// Ensure the filename has a proper extension
	if (!Filename.EndsWith(TEXT(".png")) && !Filename.EndsWith(TEXT(".jpg")) && !Filename.EndsWith(TEXT(".bmp")))
	{
		Filename += TEXT(".png");
	}
	// #2192: a relative path with a folder in it resolves against the project
	// folder, as every other output path does; a bare file name lands in
	// Saved/Screenshots. The result is absolute from here on.
	{
		const FString Normalized = Filename.Replace(TEXT("\\"), TEXT("/"));
		const bool bBareName = FPaths::IsRelative(Filename) && !Normalized.Contains(TEXT("/"));
		const FString BaseDir = bBareName
			? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Screenshots"))
			: FPaths::ProjectDir();
		FString Resolved;
		if (auto Err = MCPRequireWritablePath(Filename, Resolved, BaseDir)) return Err;
		Filename = Resolved;
	}

	// #64: Force the active level viewport to render even if the editor window is not focused
	if (!GEditor)
	{
		return MCPError(TEXT("Editor not available"));
	}

	// #226/#724: target=pie (or auto while PIE is running) resolves the
	// actual client game viewport instead of the first PIE world context.
	const FString Target = OptionalString(Params, TEXT("target"), TEXT("auto")).ToLower();

	double RequestedPIEInstanceValue = INDEX_NONE;
	const bool bHasRequestedPIEInstance =
		TryGetNumberParam(Params, TEXT("pieInstance"), RequestedPIEInstanceValue);
	const int32 RequestedPIEInstance = bHasRequestedPIEInstance
		? FMath::RoundToInt(RequestedPIEInstanceValue)
		: INDEX_NONE;
	if (bHasRequestedPIEInstance
		&& !FMath::IsNearlyEqual(RequestedPIEInstanceValue, RequestedPIEInstance))
	{
		return MCPError(TEXT("'pieInstance' must be an integer"));
	}

	FString RequestedWorldPath;
	const bool bHasRequestedWorldPath =
		TryGetStringParam(Params, TEXT("worldPath"), RequestedWorldPath)
		&& !RequestedWorldPath.IsEmpty();

	const FWorldContext* SelectedPIEContext = nullptr;
	const FWorldContext* FirstMatchingPIEContext = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* CandidateWorld = Context.World();
		if (Context.WorldType != EWorldType::PIE || !CandidateWorld)
		{
			continue;
		}
		if (bHasRequestedPIEInstance && Context.PIEInstance != RequestedPIEInstance)
		{
			continue;
		}
		if (bHasRequestedWorldPath
			&& CandidateWorld->GetPathName() != RequestedWorldPath
			&& CandidateWorld->GetName() != RequestedWorldPath)
		{
			continue;
		}

		if (!FirstMatchingPIEContext)
		{
			FirstMatchingPIEContext = &Context;
		}

		UGameViewportClient* CandidateViewport = CandidateWorld->GetGameViewport();
		if (CandidateViewport
			&& CandidateViewport->Viewport
			&& CandidateViewport->GetGameViewportWidget().IsValid())
		{
			SelectedPIEContext = &Context;
			break;
		}
	}
	if (!SelectedPIEContext)
	{
		SelectedPIEContext = FirstMatchingPIEContext;
	}
	if ((bHasRequestedPIEInstance || bHasRequestedWorldPath) && !SelectedPIEContext)
	{
		return MCPError(FString::Printf(
			TEXT("No PIE world matched pieInstance=%s worldPath='%s'"),
			bHasRequestedPIEInstance ? *FString::FromInt(RequestedPIEInstance) : TEXT("<any>"),
			bHasRequestedWorldPath ? *RequestedWorldPath : TEXT("<any>")));
	}

	UWorld* PieWorld = SelectedPIEContext ? SelectedPIEContext->World() : nullptr;
	UGameViewportClient* PieGameViewport = PieWorld ? PieWorld->GetGameViewport() : nullptr;
	const bool bUsePie = (Target == TEXT("pie")) || (Target == TEXT("auto") && PieWorld);

	// ReportContext is the PIE world the capture actually targeted, or null when
	// the capture is of something else (the editor window). Reporting an
	// instance the call did not capture would be worse than reporting none.
	auto CaptureSlateWidget = [&Filename](
		const TSharedRef<SWidget>& CaptureWidget,
		const FString& ResultTarget,
		const FWorldContext* ReportContext,
		const FString& CaptureDescription) -> TSharedPtr<FJsonValue>
	{
		// #1450: a capture of a window Slate does not draw leaves its readback
		// queued, so refuse it up front, and read back into a buffer that
		// outlives the call in case the renderer still skips the draw.
		FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer();
		const TSharedPtr<SWindow> CaptureWindow = FSlateApplication::Get().FindWidgetWindow(CaptureWidget);
		if (!Renderer || !CaptureWindow.IsValid())
		{
			return MCPError(FString::Printf(
				TEXT("The %s viewport is not being drawn: it is not in any Slate window. Use capture_scene_png, which renders without the window."),
				*ResultTarget));
		}
		// -RenderOffScreen draws every window without a presentable viewport, so the viewport
		// lookup says nothing there; the readback check below still catches a window not drawn.
		const bool bOffScreen = FParse::Param(FCommandLine::Get(), TEXT("RenderOffScreen"));
		const FString NotDrawn = MCPWhySlateWindowNotDrawn(
			*CaptureWindow,
			bOffScreen || Renderer->GetViewportResource(*CaptureWindow) != nullptr,
			FVector2f(CaptureWidget->GetTickSpaceGeometry().GetDrawSize()));
		if (!NotDrawn.IsEmpty())
		{
			return MCPError(FString::Printf(
				TEXT("The %s viewport is not being drawn: %s (window '%s'). Show the window, or use capture_scene_png, which renders without it."),
				*ResultTarget, *NotDrawn, *CaptureWindow->GetTitle().ToString()));
		}

		TArray<FColor>& Sink = MCPSlateCaptureSink();
		if (MCPSlateCaptureMayBePending())
		{
			// An earlier failed capture may still have a readback in flight
			// into the sink; let it land before the sink is reused.
			FlushRenderingCommands();
			MCPSlateCaptureMayBePending() = false;
		}
		Sink.Reset();
		FIntVector CaptureSize = FIntVector::ZeroValue;
		const bool bCaptured = FSlateApplication::Get().TakeScreenshot(CaptureWidget, Sink, CaptureSize);
		if (!bCaptured
			|| Sink.Num() == 0
			|| Sink.Num() != CaptureSize.X * CaptureSize.Y)
		{
			// The window was not drawn, so its request is still queued. Shrink
			// it to one pixel, which is inside the back buffer at any size, so
			// the draw that finally consumes it reads back nothing harmful.
			Renderer->PrepareToTakeScreenshot(FIntRect(0, 0, 1, 1), &Sink, CaptureWindow.Get());
			MCPSlateCaptureMayBePending() = true;
			return MCPError(FString::Printf(
				TEXT("The %s viewport is not being drawn: Slate did not draw window '%s' during the capture, so nothing was read back. This happens when the window is off screen or not presented. Bring it on screen, or use capture_scene_png, which renders without it."),
				*ResultTarget, *CaptureWindow->GetTitle().ToString()));
		}
		TArray<FColor> Pixels = MoveTemp(Sink);
		Sink.Reset();
		for (FColor& Pixel : Pixels)
		{
			Pixel.A = 255;
		}

		const FString FullPath = Filename;

		IImageWrapperModule& ImageWrapperModule =
			FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
		TSharedPtr<IImageWrapper> PngWrapper =
			ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
		if (!PngWrapper.IsValid()
			|| !PngWrapper->SetRaw(
				Pixels.GetData(),
				Pixels.Num() * sizeof(FColor),
				CaptureSize.X,
				CaptureSize.Y,
				ERGBFormat::BGRA,
				8))
		{
			return MCPError(TEXT("PNG encode failed"));
		}
		// Asked before the write, because it is the difference between creating
		// a file and destroying whatever was at that path.
		const bool bOverwrote = IFileManager::Get().FileExists(*FullPath);
		const TArray64<uint8> PngData = PngWrapper->GetCompressed(100);
		if (!FFileHelper::SaveArrayToFile(PngData, *FullPath))
		{
			return MCPError(FString::Printf(TEXT("Could not write %s"), *FullPath));
		}

		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("filename"), FullPath);
		Result->SetStringField(TEXT("target"), ResultTarget);
		Result->SetNumberField(TEXT("width"), CaptureSize.X);
		Result->SetNumberField(TEXT("height"), CaptureSize.Y);
		Result->SetStringField(TEXT("note"), CaptureDescription);
		Result->SetBoolField(TEXT("overwrote"), bOverwrote);
		// A capture always writes a fresh frame, so it never finds work already
		// done and skips it.
		Result->SetBoolField(TEXT("changed"), true);
		// No rollback: nothing in the bridge deletes a file from disk, so a
		// capture cannot be taken back, and when it overwrote an existing image
		// that image is gone as well.
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), bOverwrote
			? TEXT("No bridge call deletes a file from disk, and this capture replaced a file that was already at that path. Neither the new file nor the one it overwrote can be restored. Capture to a fresh path when a flow may need to roll back.")
			: TEXT("No bridge call deletes a file from disk, so the captured image cannot be removed again. Nothing else was written."));
		if (ReportContext && ReportContext->World())
		{
			Result->SetNumberField(TEXT("pieInstance"), ReportContext->PIEInstance);
			Result->SetStringField(TEXT("worldPath"), ReportContext->World()->GetPathName());
		}
		return MCPResult(Result);
	};

	// target=window: synchronous FSlateApplication::TakeScreenshot of a whole
	// Slate window, pixel-true for ALL Slate content.
	//
	// Which window is addressed, not guessed: an explicit pieInstance/worldPath
	// asks for that PIE client's window, and everything else keeps the original
	// meaning of "the active window". Preferring the PIE window whenever PIE
	// happened to be running took away the ability to capture editor UI during a
	// PIE session, which is how editor utility widgets get QA'd.
	if (Target == TEXT("window"))
	{
		if (!FSlateApplication::IsInitialized())
		{
			return MCPError(TEXT("Slate is not initialized"));
		}
		const bool bWantsPieWindow = bHasRequestedPIEInstance || bHasRequestedWorldPath;
		TSharedPtr<SWindow> CaptureWindow;
		if (bWantsPieWindow)
		{
			CaptureWindow = PieGameViewport ? PieGameViewport->GetWindow() : nullptr;
			if (!CaptureWindow.IsValid())
			{
				return MCPError(FString::Printf(
					TEXT("PIE world '%s' (instance %d) has no Slate window; omit pieInstance/worldPath to capture the active window"),
					PieWorld ? *PieWorld->GetPathName() : TEXT("<none>"),
					SelectedPIEContext ? SelectedPIEContext->PIEInstance : INDEX_NONE));
			}
		}
		else
		{
			TArray<TSharedRef<SWindow>> VisibleWindows;
			FSlateApplication::Get().GetAllVisibleWindowsOrdered(VisibleWindows);
			CaptureWindow = MCPPickCaptureWindow(
				FSlateApplication::Get().GetActiveTopLevelWindow(),
				VisibleWindows,
				FGlobalTabmanager::Get()->GetRootWindow());
		}
		if (!CaptureWindow.IsValid())
		{
			return MCPError(TEXT("No visible Slate window to capture (is the editor minimized?). editor(capture_scene_png) renders the level or PIE world offscreen with no window, sky light included."));
		}

		TSharedPtr<FJsonValue> CaptureResult = CaptureSlateWidget(
			CaptureWindow.ToSharedRef(),
			TEXT("window"),
			bWantsPieWindow ? SelectedPIEContext : nullptr,
			bWantsPieWindow
				? TEXT("Synchronous PIE client window capture including all UI.")
				: TEXT("Synchronous active window capture including all UI."));
		if (CaptureResult.IsValid() && CaptureResult->Type == EJson::Object)
		{
			CaptureResult->AsObject()->SetStringField(
				TEXT("window"),
				CaptureWindow->GetTitle().ToString());
		}
		return CaptureResult;
	}

	if (Target == TEXT("pie") && !PieWorld)
	{
		return MCPError(TEXT("No PIE world is running. ") + MCPStartPlayInEditorStep());
	}

	if (bUsePie && PieWorld)
	{
		// Resolve the client viewport explicitly in multi-instance PIE. Capturing
		// its SViewport is synchronous and includes the painted UMG/Slate layer.
		if (PieGameViewport && PieGameViewport->GetGameViewportWidget().IsValid())
		{
			TSharedPtr<FJsonValue> CaptureResult = CaptureSlateWidget(
				PieGameViewport->GetGameViewportWidget().ToSharedRef(),
				TEXT("pie"),
				SelectedPIEContext,
				TEXT("Synchronous selected PIE game-viewport capture including UMG/Slate UI."));
			if (CaptureResult.IsValid() && CaptureResult->Type == EJson::Object)
			{
				// The capture is the game viewport's composited output, which is
				// where AddOnScreenDebugMessage draws. That overlay exists only
				// while the engine is drawing on-screen messages at all, so read
				// the flags instead of advertising the canvas unconditionally.
				const bool bDebugCanvas = GEngine->bEnableOnScreenDebugMessages
					&& GEngine->bEnableOnScreenDebugMessagesDisplay;
				CaptureResult->AsObject()->SetBoolField(TEXT("includesDebugCanvas"), bDebugCanvas);
				if (!bDebugCanvas)
				{
					CaptureResult->AsObject()->SetStringField(
						TEXT("debugCanvasNote"),
						TEXT("On-screen debug messages are disabled on GEngine, so AddOnScreenDebugMessage overlays are not drawn into this capture."));
				}
			}
			return CaptureResult;
		}

		return MCPError(FString::Printf(
			TEXT("PIE world '%s' (instance %d) has no capturable game viewport"),
			*PieWorld->GetPathName(),
			SelectedPIEContext ? SelectedPIEContext->PIEInstance : INDEX_NONE));
	}

	FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
	if (!ViewportClient)
	{
		const TArray<FLevelEditorViewportClient*>& ViewportClients = GEditor->GetLevelViewportClients();
		if (ViewportClients.Num() > 0)
		{
			ViewportClient = ViewportClients[0];
		}
	}

	if (!ViewportClient)
	{
		return MCPError(TEXT("No level viewport available for screenshot"));
	}

	// Force a viewport redraw to ensure we capture current state
	ViewportClient->Invalidate();

	// Filename was resolved to an absolute path at the top.
	const FString FullPath = Filename;

	// Asked before the request is queued, because it is the difference between
	// creating a file and destroying whatever was at that path.
	const bool bOverwrote = IFileManager::Get().FileExists(*FullPath);

	// Request the screenshot
	FScreenshotRequest::RequestScreenshot(FullPath, false, false);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("filename"), FullPath);
	Result->SetStringField(TEXT("target"), TEXT("editor"));
	Result->SetStringField(TEXT("note"), TEXT("Screenshot queued. The file will be written asynchronously by the renderer."));
	if (TSharedPtr<FJsonObject> Lock = DescribeViewportCameraLock(ViewportClient))
	{
		Result->SetObjectField(TEXT("cameraLock"), Lock);
		Result->SetStringField(TEXT("warning"), FString::Printf(TEXT("Captured from '%s', not from a pose set_viewport wrote. %s"),
			*Lock->GetStringField(TEXT("actorLabel")), *Lock->GetStringField(TEXT("note"))));
	}
	Result->SetBoolField(TEXT("overwrote"), bOverwrote);
	// The request was queued; a capture never finds work already done and
	// skips it. The write itself happens after this response is sent.
	Result->SetBoolField(TEXT("changed"), true);
	// No rollback: nothing in the bridge deletes a file from disk, and the
	// write is asynchronous, so a rollback could run before the file even
	// exists and would have nothing to act on either way.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"), bOverwrote
		? TEXT("No bridge call deletes a file from disk, and a file was already at that path when the request was queued. Capture to a fresh path when a flow may need to roll back.")
		: TEXT("No bridge call deletes a file from disk, so the captured image cannot be removed again. The renderer also writes it after this response is sent, so there is nothing to act on at rollback time."));
	return MCPResult(Result);
}

TSharedPtr<FJsonObject> FEditorHandlers::DescribeViewportCameraLock(FLevelEditorViewportClient* ViewportClient)
{
	if (!ViewportClient) return nullptr;
	const bool bCinematic = ViewportClient->GetCinematicActorLock().HasValidLockedActor();
	AActor* Locked = ViewportClient->GetActiveActorLock().Get();
	if (!Locked) return nullptr;

	TSharedPtr<FJsonObject> Lock = MakeShared<FJsonObject>();
	Lock->SetStringField(TEXT("kind"), bCinematic ? TEXT("cinematic") : TEXT("pilot"));
	Lock->SetStringField(TEXT("actorLabel"), Locked->GetActorLabel());
	Lock->SetStringField(TEXT("actorPath"), Locked->GetPathName());
	Lock->SetStringField(TEXT("actorClass"), Locked->GetClass()->GetName());
	Lock->SetStringField(TEXT("note"), bCinematic
		? TEXT("The viewport is locked to this actor by Sequencer, so it renders from that camera and a set pose does not hold. Release the cinematic lock (close the sequence or unlock its camera cut) first.")
		: TEXT("The viewport is piloting this actor, so it renders from that actor and a set pose snaps back on the next tick. Eject the pilot (viewport menu: Stop Piloting) first."));
	return Lock;
}

TSharedPtr<FJsonValue> FEditorHandlers::SetViewportCamera(const TSharedPtr<FJsonObject>& Params)
{
	// Which parameters were sent is read before anything can fail (#1057); the
	// values are validated below, before the viewport is touched.
	const bool bHasProjection = HasParam(Params, TEXT("projection"));
	const bool bHasViewportType = HasParam(Params, TEXT("viewportType"));
	const bool bHasOrthoZoom = HasParam(Params, TEXT("orthoZoom"));
	HasParam(Params, TEXT("location"));
	HasParam(Params, TEXT("rotation"));
	HasParam(Params, TEXT("gameView"));
	HasParam(Params, TEXT("showFlags"));

	if (!GEditor)
	{
		return MCPError(TEXT("Editor not available"));
	}

	FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
	if (!ViewportClient)
	{
		const TArray<FLevelEditorViewportClient*>& ViewportClients = GEditor->GetLevelViewportClients();
		if (ViewportClients.Num() > 0)
		{
			ViewportClient = ViewportClients[0];
		}
	}

	if (!ViewportClient)
	{
		return MCPError(TEXT("No viewport client available"));
	}

		// Validate every supplied value before touching the viewport. OptionalVec3
		// intentionally supplies defaults for older callers, but silently turning a
		// malformed new projection/zoom value into a camera write is unsafe.
		auto ValidateFiniteObjectFields = [&](const TCHAR* Key, const TArray<FString>& FieldNames) -> TSharedPtr<FJsonValue>
		{
				if (!HasParam(Params, Key)) return nullptr;
				const TSharedPtr<FJsonObject>* Object = nullptr;
				if (!TryGetObjectParam(Params, Key, Object) || !Object || !Object->IsValid())
				{
						return MCPError(FString::Printf(TEXT("'%s' must be an object"), Key));
				}
				for (const FString& FieldName : FieldNames)
				{
						if (!(*Object)->HasField(FieldName)) continue;
						double Number = 0.0;
						if (!(*Object)->TryGetNumberField(FieldName, Number) || !FMath::IsFinite(Number))
						{
								return MCPError(FString::Printf(TEXT("'%s.%s' must be a finite number"), Key, *FieldName));
						}
				}
				return nullptr;
		};
		auto ViewportTypeName = [](ELevelViewportType Type) -> const TCHAR*
		{
				switch (Type)
				{
						case LVT_Perspective: return TEXT("perspective");
						case LVT_OrthoXY: return TEXT("top");
						case LVT_OrthoNegativeXY: return TEXT("bottom");
						case LVT_OrthoXZ: return TEXT("left");
						case LVT_OrthoNegativeXZ: return TEXT("right");
						case LVT_OrthoNegativeYZ: return TEXT("front");
						case LVT_OrthoYZ: return TEXT("back");
						case LVT_OrthoFreelook: return TEXT("orthoFreelook");
						default: return TEXT("unknown");
				}
		};
		if (TSharedPtr<FJsonValue> Error = ValidateFiniteObjectFields(TEXT("location"), { TEXT("x"), TEXT("y"), TEXT("z") })) return Error;
		if (TSharedPtr<FJsonValue> Error = ValidateFiniteObjectFields(TEXT("rotation"), { TEXT("pitch"), TEXT("yaw"), TEXT("roll") })) return Error;

		FString RequestedProjection;
		FString RequestedViewportType;
		if (bHasProjection && !TryGetStringParam(Params, TEXT("projection"), RequestedProjection))
		{
				return MCPError(TEXT("'projection' must be a string such as 'perspective' or 'top'"));
		}
		if (bHasViewportType && !TryGetStringParam(Params, TEXT("viewportType"), RequestedViewportType))
		{
				return MCPError(TEXT("'viewportType' must be a string such as 'perspective' or 'top'"));
		}
		if (bHasProjection && bHasViewportType && !RequestedProjection.Equals(RequestedViewportType, ESearchCase::IgnoreCase))
		{
				return MCPError(TEXT("'projection' and 'viewportType' disagree; provide only one or use the same value"));
		}

		FString Projection = bHasProjection ? RequestedProjection : RequestedViewportType;
		Projection.TrimStartAndEndInline();
		ELevelViewportType NewViewportType = ViewportClient->GetViewportType();
		if (bHasProjection || bHasViewportType)
		{
				const struct FProjectionName { const TCHAR* Name; ELevelViewportType Type; } Names[] =
				{
						{ TEXT("perspective"), LVT_Perspective },
						{ TEXT("top"), LVT_OrthoXY }, { TEXT("bottom"), LVT_OrthoNegativeXY },
						{ TEXT("left"), LVT_OrthoXZ }, { TEXT("right"), LVT_OrthoNegativeXZ },
						{ TEXT("front"), LVT_OrthoNegativeYZ }, { TEXT("back"), LVT_OrthoYZ },
						{ TEXT("orthofreelook"), LVT_OrthoFreelook }
				};
				bool bFound = false;
				for (const FProjectionName& Name : Names)
				{
						if (Projection.Equals(Name.Name, ESearchCase::IgnoreCase))
						{
								NewViewportType = Name.Type;
								bFound = true;
								break;
						}
				}
				if (!bFound)
				{
						return MCPError(TEXT("Unknown viewport projection/type. Valid values are perspective, top, bottom, left, right, front, back, and orthoFreelook"));
				}
		}

		double RequestedOrthoZoom = 0.0;
		if (bHasOrthoZoom)
		{
				if (!TryGetNumberParam(Params, TEXT("orthoZoom"), RequestedOrthoZoom) || !FMath::IsFinite(RequestedOrthoZoom)
					|| RequestedOrthoZoom < MIN_ORTHOZOOM || RequestedOrthoZoom > MAX_ORTHOZOOM)
				{
						return MCPError(TEXT("'orthoZoom' must be finite and within the engine MIN_ORTHOZOOM/MAX_ORTHOZOOM bounds"));
				}
		}

		// #2224: game view and show flags, validated before anything is written.
		const bool bHasGameView = HasParam(Params, TEXT("gameView"));
		const bool bGameView = OptionalBool(Params, TEXT("gameView"), false);
		TArray<TPair<int32, bool>> FlagWrites;
		TArray<FString> FlagNames;
		if (HasParam(Params, TEXT("showFlags")))
		{
				const TSharedPtr<FJsonObject>* Flags = nullptr;
				if (!TryGetObjectParam(Params, TEXT("showFlags"), Flags) || !Flags || !Flags->IsValid())
				{
						return MCPError(TEXT("'showFlags' is an object of show flag name to true or false, such as {\"Fog\": false, \"PostProcessing\": false}"));
				}
				for (const auto& Pair : (*Flags)->Values)
				{
						const FString FlagKey(Pair.Key);
						const int32 Index = FEngineShowFlags::FindIndexByName(*FlagKey);
						bool bValue = false;
						if (Index == INDEX_NONE)
						{
								return MCPError(FString::Printf(TEXT("'%s' is not a show flag. Use the engine's names, as the ShowFlag.<Name> console variables spell them, such as Fog, Lighting, PostProcessing, Bloom, AntiAliasing"), *FlagKey));
						}
						if (!Pair.Value.IsValid() || !Pair.Value->TryGetBool(bValue))
						{
								return MCPError(FString::Printf(TEXT("showFlags.%s must be true or false"), *FlagKey));
						}
						FlagWrites.Add(TPair<int32, bool>(Index, bValue));
						FlagNames.Add(FlagKey);
				}
		}
		const bool bPreviousGameView = ViewportClient->IsInGameView();
		TSharedPtr<FJsonObject> PreviousFlags = MakeShared<FJsonObject>();
		for (int32 i = 0; i < FlagWrites.Num(); ++i)
		{
				PreviousFlags->SetBoolField(FlagNames[i], ViewportClient->EngineShowFlags.GetSingleFlag(static_cast<uint32>(FlagWrites[i].Key)));
		}

		// Read the camera that is about to be replaced. This is the only state an
	// inverse call could restore, and it is unreadable once the write lands.
		const FVector PreviousLocation = ViewportClient->GetViewLocation();
		const FRotator PreviousRotation = ViewportClient->GetViewRotation();
		const ELevelViewportType PreviousViewportType = ViewportClient->GetViewportType();
		const float PreviousOrthoZoom = ViewportClient->GetOrthoZoom();

	// Viewport type selects a distinct transform cache. Select it before pose writes.
	if (bHasProjection || bHasViewportType)
	{
		ViewportClient->SetViewportType(NewViewportType);
	}
	if (HasParam(Params, TEXT("location")))
	{
		ViewportClient->SetViewLocation(OptionalVec3(Params, TEXT("location")));
	}
		if (HasParam(Params, TEXT("rotation")))
		{
				ViewportClient->SetViewRotation(OptionalRotator(Params, TEXT("rotation")));
		}
		if (bHasOrthoZoom)
		{
				ViewportClient->SetOrthoZoom(static_cast<float>(RequestedOrthoZoom));
		}
		if (bHasGameView && bGameView != bPreviousGameView)
		{
				ViewportClient->SetGameView(bGameView);
		}
		for (const TPair<int32, bool>& Write : FlagWrites)
		{
				ViewportClient->EngineShowFlags.SetSingleFlag(static_cast<uint32>(Write.Key), Write.Value);
		}
		ViewportClient->Invalidate();

	auto Result = MCPSuccess();
	const FVector CurrentLocation = ViewportClient->GetViewLocation();
	const FRotator CurrentRotation = ViewportClient->GetViewRotation();
	TSharedPtr<FJsonObject> PrevLoc = MakeShared<FJsonObject>();
	PrevLoc->SetNumberField(TEXT("x"), PreviousLocation.X);
	PrevLoc->SetNumberField(TEXT("y"), PreviousLocation.Y);
	PrevLoc->SetNumberField(TEXT("z"), PreviousLocation.Z);
	TSharedPtr<FJsonObject> PrevRot = MakeShared<FJsonObject>();
	PrevRot->SetNumberField(TEXT("pitch"), PreviousRotation.Pitch);
	PrevRot->SetNumberField(TEXT("yaw"), PreviousRotation.Yaw);
	PrevRot->SetNumberField(TEXT("roll"), PreviousRotation.Roll);
	Result->SetObjectField(TEXT("previousLocation"), PrevLoc);
	Result->SetObjectField(TEXT("previousRotation"), PrevRot);
		Result->SetBoolField(TEXT("changed"),
				!CurrentLocation.Equals(PreviousLocation) || !CurrentRotation.Equals(PreviousRotation)
				|| ViewportClient->GetViewportType() != PreviousViewportType
				|| !FMath::IsNearlyEqual(ViewportClient->GetOrthoZoom(), PreviousOrthoZoom)
				|| ViewportClient->IsInGameView() != bPreviousGameView || FlagWrites.Num() > 0);
		Result->SetBoolField(TEXT("gameView"), ViewportClient->IsInGameView());
		if (FlagWrites.Num() > 0)
		{
				TSharedPtr<FJsonObject> NowFlags = MakeShared<FJsonObject>();
				for (int32 i = 0; i < FlagWrites.Num(); ++i)
				{
						NowFlags->SetBoolField(FlagNames[i], ViewportClient->EngineShowFlags.GetSingleFlag(static_cast<uint32>(FlagWrites[i].Key)));
				}
				Result->SetObjectField(TEXT("showFlags"), NowFlags);
				Result->SetObjectField(TEXT("previousShowFlags"), PreviousFlags);
		}
		if (TSharedPtr<FJsonObject> Lock = DescribeViewportCameraLock(ViewportClient))
		{
			Result->SetObjectField(TEXT("cameraLock"), Lock);
			Result->SetStringField(TEXT("warning"), Lock->GetStringField(TEXT("note")));
		}
		Result->SetStringField(TEXT("projection"), ViewportTypeName(ViewportClient->GetViewportType()));
		Result->SetStringField(TEXT("viewportType"), ViewportTypeName(ViewportClient->GetViewportType()));
		Result->SetNumberField(TEXT("orthoZoom"), ViewportClient->GetOrthoZoom());
		Result->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(CurrentLocation));
		auto CurrentRot = MakeShared<FJsonObject>();
		CurrentRot->SetNumberField(TEXT("pitch"), CurrentRotation.Pitch);
		CurrentRot->SetNumberField(TEXT("yaw"), CurrentRotation.Yaw);
		CurrentRot->SetNumberField(TEXT("roll"), CurrentRotation.Roll);
		Result->SetObjectField(TEXT("rotation"), CurrentRot);

	// Self-inverse: the same handler with the camera this call replaced. Both
	// halves are sent, so a location-only write still restores the whole pose.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetObjectField(TEXT("location"), PrevLoc);
		Payload->SetObjectField(TEXT("rotation"), PrevRot);
		Payload->SetStringField(TEXT("projection"), ViewportTypeName(PreviousViewportType));
		Payload->SetNumberField(TEXT("orthoZoom"), PreviousOrthoZoom);
		if (bHasGameView) Payload->SetBoolField(TEXT("gameView"), bPreviousGameView);
		if (FlagWrites.Num() > 0) Payload->SetObjectField(TEXT("showFlags"), PreviousFlags);
	MCPSetRollback(Result, TEXT("set_viewport_camera"), Payload);
	Result->SetBoolField(TEXT("rollbackLossy"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("Restores the view location and rotation. It targets the active level viewport the same way this call did, so a different viewport becoming active in between moves that one instead."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::Undo(const TSharedPtr<FJsonObject>& Params)
{
	if (!GEditor)
	{
		return MCPError(TEXT("Editor not available"));
	}

	bool bSuccess = GEditor->UndoTransaction();
	TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), bSuccess);
	// False means the undo buffer had nothing left to reverse, which is a
	// no-op rather than a failure to report a change for.
	Result->SetBoolField(TEXT("changed"), bSuccess);
	if (bSuccess)
	{
		// Undo and redo really are each other's inverse: undoing pushes the
		// step onto the redo stack, and editor(redo) pops exactly that step.
		MCPSetRollback(Result, TEXT("redo"), MakeShared<FJsonObject>());
		Result->SetBoolField(TEXT("rollbackLossy"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("editor(redo) re-applies the step this undid. The redo stack is cleared by any new transaction, so a write made between the undo and the rollback discards the step and the redo then does nothing."));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("Nothing was undone, so there is nothing to redo."));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::Redo(const TSharedPtr<FJsonObject>& Params)
{
	if (!GEditor)
	{
		return MCPError(TEXT("Editor not available"));
	}

	bool bSuccess = GEditor->RedoTransaction();
	TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), bSuccess);
	// False means the redo stack was empty, which is a no-op rather than a
	// failure to report a change for.
	Result->SetBoolField(TEXT("changed"), bSuccess);
	if (bSuccess)
	{
		// Redo and undo really are each other's inverse: redoing pushes the
		// step back onto the undo stack, and editor(undo) reverses exactly it.
		MCPSetRollback(Result, TEXT("undo"), MakeShared<FJsonObject>());
		Result->SetBoolField(TEXT("rollbackLossy"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("editor(undo) reverses the step this re-applied, as long as no later transaction was recorded on top of it. When one was, the undo reverses that newer step instead."));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("Nothing was redone, so there is nothing to undo."));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::ReloadHandlers(const TSharedPtr<FJsonObject>& Params)
{
	// No-op in C++ bridge - this was used in the Python bridge to reload Python handler modules.
	auto Result = MCPSuccess();
	// Nothing to reload: handlers are registered once at module startup, so
	// this writes no state at all and every call is the same no-op.
	Result->SetBoolField(TEXT("changed"), false);
	Result->SetBoolField(TEXT("unchanged"), true);
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("Nothing happened, so there is nothing to undo. Handler registration is fixed for the life of the loaded module; editor(hot_reload) is what replaces the code behind it."));
	return MCPResult(Result);
}

// #378: drive UPackage::SavePackage directly on every dirty content package
// so callers get a per-package result map. set_class_default and friends
// occasionally leave packages dirty without persisting; this is the escape
// hatch that surfaces which packages actually wrote to disk.
TSharedPtr<FJsonValue> FEditorHandlers::SaveDirty(const TSharedPtr<FJsonObject>& Params)
{
	const bool bIncludeMaps = OptionalBool(Params, TEXT("includeMaps"), true);
	const bool bIncludeContent = OptionalBool(Params, TEXT("includeContent"), true);
	if (auto Refused = MCPRefuseSweepWithUnknownParams(Params, { TEXT("includeMaps"), TEXT("includeContent"), TEXT("commitDeletes") }, TEXT("editor(save_dirty)"))) return Refused;

	// #1156: a deleted World Partition actor's package cannot be written, only
	// deleted; the editor's save path does that and reports it.
	if (OptionalBool(Params, TEXT("commitDeletes"), false))
	{
		return MCPResult(MCPSaveDirtyCommittingDeletes(bIncludeMaps, bIncludeContent));
	}

	TArray<UPackage*> Dirty;
	for (TObjectIterator<UPackage> It; It; ++It)
	{
		UPackage* Pkg = *It;
		if (!Pkg || !Pkg->IsDirty()) continue;
		const FString Name = Pkg->GetName();
		const bool bIsMap = Pkg->ContainsMap();
		if (bIsMap && !bIncludeMaps) continue;
		if (!bIsMap && !bIncludeContent) continue;
		// Skip code modules + transient packages - only flush content packages
		// that live in mounted Content directories (have a resolvable .uasset
		// filename). Engine code packages like /Script/Engine should never be
		// touched by a content-save flush.
		if (Name.StartsWith(TEXT("/Script/"))) continue;
		if (Name.StartsWith(TEXT("/Temp/"))) continue;
		if (!FPackageName::IsValidLongPackageName(Name)) continue;
		Dirty.Add(Pkg);
	}

	TArray<TSharedPtr<FJsonValue>> Saved;
	TArray<TSharedPtr<FJsonValue>> Failed;
	TArray<TSharedPtr<FJsonValue>> Deleted;
	const int32 DirtyCount = Dirty.Num();
	MCPCommitEmptyExternalPackages(Dirty, Deleted, Failed);

	for (UPackage* Pkg : Dirty)
	{
		const FString PackageName = Pkg->GetName();
		const FString Extension = Pkg->ContainsMap()
			? FPackageName::GetMapPackageExtension()
			: FPackageName::GetAssetPackageExtension();
		FString FileName;
		if (!FPackageName::TryConvertLongPackageNameToFilename(PackageName, FileName, Extension))
		{
			TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("package"), PackageName);
			Entry->SetStringField(TEXT("error"), TEXT("could not resolve on-disk filename"));
			Failed.Add(MakeShared<FJsonValueObject>(Entry));
			continue;
		}
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GError;
		MCPCheckpointRecordBeforeWrite(FileName);
		const bool bOk = UPackage::SavePackage(Pkg, nullptr, *FileName, SaveArgs);
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("package"), PackageName);
		Entry->SetStringField(TEXT("file"), FileName);
		Entry->SetBoolField(TEXT("isMap"), Pkg->ContainsMap());
		if (bOk)
		{
			Saved.Add(MakeShared<FJsonValueObject>(Entry));
		}
		else
		{
			Entry->SetStringField(TEXT("error"), TEXT("SavePackage returned false"));
			Failed.Add(MakeShared<FJsonValueObject>(Entry));
		}
	}

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("dirtyCount"), DirtyCount);
	Result->SetNumberField(TEXT("savedCount"), Saved.Num());
	Result->SetNumberField(TEXT("deletedCount"), Deleted.Num());
	Result->SetNumberField(TEXT("failedCount"), Failed.Num());
	Result->SetArrayField(TEXT("saved"), Saved);
	if (Deleted.Num() > 0) Result->SetArrayField(TEXT("deleted"), Deleted);
	if (Failed.Num() > 0)
	{
		Result->SetArrayField(TEXT("failed"), Failed);
		Result->SetBoolField(TEXT("success"), false);
	}
	// Nothing dirty means nothing was written, which is what a replay of this
	// call after a successful one finds.
	Result->SetBoolField(TEXT("changed"), Saved.Num() + Deleted.Num() > 0);
	// No rollback: the previous contents of each .uasset were overwritten on
	// disk and are not held anywhere the bridge can reach.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("SavePackage overwrites each package on disk and the bytes it replaced are gone. Nothing un-saves a package, and marking one dirty again would not restore its previous contents. Recover from source control if the write was wrong."));
	return MCPResult(Result);
}

// #340: list every dirty package (content + map) so callers can audit
// before flushing. Mirrors EditorLoadingAndSavingUtils.get_dirty_*_packages
// without the Python escape.
TSharedPtr<FJsonValue> FEditorHandlers::ListDirtyPackages(const TSharedPtr<FJsonObject>& Params)
{
	const FDirtyEditorPackages Dirty = CollectDirtyEditorPackages();
	TArray<TSharedPtr<FJsonValue>> Content;
	TArray<TSharedPtr<FJsonValue>> Maps;
	Content.Reserve(Dirty.Content.Num());
	Maps.Reserve(Dirty.Maps.Num());
	for (const FString& PackageName : Dirty.Content)
	{
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("package"), PackageName);
		Content.Add(MakeShared<FJsonValueObject>(Entry));
	}
	for (const FString& PackageName : Dirty.Maps)
	{
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("package"), PackageName);
		Maps.Add(MakeShared<FJsonValueObject>(Entry));
	}

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("contentCount"), Content.Num());
	Result->SetNumberField(TEXT("mapCount"), Maps.Num());
	Result->SetArrayField(TEXT("content"), Content);
	Result->SetArrayField(TEXT("maps"), Maps);
	return MCPResult(Result);
}

// #920 / #921: one read that answers "which world is open, and what is unsaved"
// together. level(get_current) and list_dirty_packages are two calls, so the
// editor can change between them and neither answer proves which world the
// other described. Both reports were filed independently by the same team,
// which is a fair signal that two calls is genuinely not good enough for a QA
// gate. This runs in one game-thread dispatch, so the pair is consistent.
TSharedPtr<FJsonValue> FEditorHandlers::GetWorldState(const TSharedPtr<FJsonObject>& Params)
{
	if (!GEditor)
	{
		return MCPError(TEXT("Editor not available"));
	}

	UWorld* EditorWorld = GetEditorWorld();
	if (!EditorWorld)
	{
		// Fail closed. An empty answer here would read as "nothing is open and
		// nothing is dirty", which is the reassuring shape of a wrong answer.
		return MCPError(TEXT("No editor world is currently resolvable, so world state cannot be reported"));
	}

	auto Result = MCPSuccess();

	UPackage* WorldPackage = EditorWorld->GetOutermost();
	Result->SetStringField(TEXT("editorWorldName"), EditorWorld->GetName());
	Result->SetStringField(TEXT("editorWorldPackage"), WorldPackage ? WorldPackage->GetName() : FString());
	Result->SetBoolField(TEXT("worldPackageDirty"), WorldPackage != nullptr && WorldPackage->IsDirty());

	if (ULevel* Persistent = EditorWorld->PersistentLevel)
	{
		if (UPackage* LevelPackage = Persistent->GetOutermost())
		{
			Result->SetStringField(TEXT("persistentLevelPackage"), LevelPackage->GetName());
		}
	}

	// PIE and SIE are distinct states and a caller acting on the wrong one gets
	// a confidently wrong result, so report both rather than one "inPIE" flag.
	const bool bSimulating = GEditor->bIsSimulatingInEditor;
	const bool bPlayWorld = GEditor->PlayWorld != nullptr;
	Result->SetBoolField(TEXT("playInEditor"), bPlayWorld && !bSimulating);
	Result->SetBoolField(TEXT("simulateInEditor"), bSimulating);
	Result->SetStringField(TEXT("mode"), bSimulating ? TEXT("simulate") : (bPlayWorld ? TEXT("play") : TEXT("editor")));
	// playInEditor is false for a Play session ejected with F8, which reads as
	// simulating, and for a start queued for the next tick. playSessionActive
	// is the one field that means "a session is up", the test every
	// world-replacing action refuses on without endPIE (#1912).
	Result->SetBoolField(TEXT("playSessionActive"), MCPLevelSwitch::IsPlaySessionActive());
	Result->SetBoolField(TEXT("playSessionQueued"), GEditor->IsPlaySessionRequestQueued());

	const FDirtyEditorPackages Dirty = CollectDirtyEditorPackages();
	TArray<FString> All;
	All.Reserve(Dirty.Content.Num() + Dirty.Maps.Num());
	All.Append(Dirty.Content);
	All.Append(Dirty.Maps);
	All.Sort();

	TArray<TSharedPtr<FJsonValue>> DirtyJson;
	DirtyJson.Reserve(All.Num());
	for (const FString& PackageName : All)
	{
		DirtyJson.Add(MakeShared<FJsonValueString>(PackageName));
	}
	Result->SetArrayField(TEXT("dirtyPackages"), DirtyJson);
	Result->SetNumberField(TEXT("dirtyPackageCount"), All.Num());
	Result->SetNumberField(TEXT("dirtyContentCount"), Dirty.Content.Num());
	Result->SetNumberField(TEXT("dirtyMapCount"), Dirty.Maps.Num());

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::RequestEditorShutdown(const TSharedPtr<FJsonObject>& Params)
{
	if (!GEditor)
	{
		return MCPError(TEXT("Editor not available"));
	}

	const bool bRequireClean = OptionalBool(Params, TEXT("requireClean"), true);
	const bool bEndPIE = OptionalBool(Params, TEXT("endPIE"), true);
	// The caller's answer to the shutdown save prompt, given up front so the
	// prompt is never raised. Under interactive dialog handling the agent may
	// not answer that prompt itself, so a close that raised it hung until a
	// person clicked it in Unreal. refuse is the behaviour before this existed.
	const FString DirtyChoice = OptionalString(Params, TEXT("dirtyPackages"), TEXT("refuse")).ToLower();
	const bool bSaveDirty = DirtyChoice == TEXT("save");
	const bool bDiscardDirty = DirtyChoice == TEXT("discard");
	const bool bAllowContent = OptionalBool(Params, TEXT("allowContent"), false);
	const bool bActOnDirty = bSaveDirty || bDiscardDirty;
	const TArray<TSharedPtr<FJsonValue>>* NamedPackagesJson = nullptr;
	const bool bNamedPackages = TryGetArrayParam(Params, TEXT("packages"), NamedPackagesJson) && NamedPackagesJson;
	const bool bPIEWasActive = GEditor->PlayWorld != nullptr || GEditor->bIsSimulatingInEditor;
	const FDirtyEditorPackages Dirty = CollectDirtyEditorPackages();

	auto Result = MCPSuccess();
	Result->SetBoolField(TEXT("scheduled"), false);
	Result->SetBoolField(TEXT("requireClean"), bRequireClean);
	Result->SetStringField(TEXT("dirtyPackages"), DirtyChoice);
	Result->SetBoolField(TEXT("endPIE"), bEndPIE);
	Result->SetBoolField(TEXT("pieWasActive"), bPIEWasActive);
	Result->SetBoolField(TEXT("pieEndRequested"), false);
	Result->SetNumberField(TEXT("dirtyContentCount"), Dirty.Content.Num());
	Result->SetNumberField(TEXT("dirtyMapCount"), Dirty.Maps.Num());
	Result->SetArrayField(TEXT("dirtyContentPackages"), MCPStringListToJson(Dirty.Content));
	Result->SetArrayField(TEXT("dirtyMapPackages"), MCPStringListToJson(Dirty.Maps));

	if (!bActOnDirty && DirtyChoice != TEXT("refuse"))
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("dirtyPackages must be refuse, save or discard, not '%s'; editor shutdown was not scheduled"), *DirtyChoice));
		return MCPResult(Result);
	}

	if (bNamedPackages && !bActOnDirty)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), TEXT("packages names what dirtyPackages=save or discard acts on, and dirtyPackages is refuse; editor shutdown was not scheduled"));
		return MCPResult(Result);
	}

	if (bPIEWasActive && !bEndPIE)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), TEXT("PIE is active and endPIE is false; editor shutdown was not scheduled"));
		return MCPResult(Result);
	}

	// save/discard act in this call so the result can name each package, which a
	// close deferred until PIE ends cannot do.
	if (bActOnDirty && bPIEWasActive)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), TEXT("PIE is active, and dirtyPackages=save or discard acts on the packages in this call so the result can name each one. Stop play first (editor(play_in_editor, pieAction='stop')), then call again; nothing was saved, discarded or scheduled"));
		return MCPResult(Result);
	}

	if (bRequireClean && !bActOnDirty && (Dirty.Content.Num() > 0 || Dirty.Maps.Num() > 0))
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), TEXT("Editor has dirty content or map packages; save or discard them before requesting shutdown, or pass dirtyPackages=save or discard"));
		return MCPResult(Result);
	}

	if (bActOnDirty)
	{
		TArray<FString> AllDirty = Dirty.Content;
		AllDirty.Append(Dirty.Maps);

		// Act on exactly what this call read. With a named list, a dirty
		// package the caller did not name is one it has not seen, and saving
		// or discarding it on its behalf is the silent loss this refuses.
		TArray<FString> Target;
		if (bNamedPackages)
		{
			TSet<FString> Named;
			for (const TSharedPtr<FJsonValue>& Value : *NamedPackagesJson)
			{
				FString Name;
				if (Value.IsValid() && Value->TryGetString(Name))
				{
					Named.Add(FPackageName::ObjectPathToPackageName(Name.TrimStartAndEnd()));
				}
			}
			TArray<FString> Unexpected;
			for (const FString& Name : AllDirty)
			{
				(Named.Contains(Name) ? Target : Unexpected).Add(Name);
			}
			if (Unexpected.Num() > 0)
			{
				Result->SetBoolField(TEXT("success"), false);
				Result->SetArrayField(TEXT("unexpectedDirtyPackages"), MCPStringListToJson(Unexpected));
				Result->SetStringField(TEXT("error"), FString::Printf(
					TEXT("%d dirty package(s) are not in packages, so dirtyPackages=%s would act on work the caller did not name. Add them to packages or deal with them first; nothing was saved, discarded or scheduled"),
					Unexpected.Num(), *DirtyChoice));
				return MCPResult(Result);
			}
		}
		else
		{
			Target = AllDirty;
		}

		if (bSaveDirty)
		{
			// Every package is checked before any is written, so a refusal
			// here leaves the disk as it was.
			TArray<TSharedPtr<FJsonValue>> Failed;
			auto AddFailure = [&Failed](const FString& Name, const FString& Reason)
			{
				TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("package"), Name);
				Entry->SetStringField(TEXT("error"), Reason);
				Failed.Add(MakeShared<FJsonValueObject>(Entry));
			};
			TArray<UPackage*> ToSave;
			for (const FString& Name : Target)
			{
				UPackage* Package = FindPackage(nullptr, *Name);
				FString Reason;
				if (!Package) AddFailure(Name, TEXT("The package is no longer loaded."));
				else if (MCPPackageWriteBlocked(Package, Reason)) AddFailure(Name, Reason);
				else ToSave.Add(Package);
			}
			if (Failed.Num() > 0)
			{
				Result->SetBoolField(TEXT("success"), false);
				Result->SetArrayField(TEXT("failedPackages"), Failed);
				Result->SetStringField(TEXT("error"), TEXT("Some dirty packages cannot be written, so nothing was saved and editor shutdown was not scheduled. Save a never-saved /Temp world under a content path first; dirtyPackages=discard closes without it"));
				return MCPResult(Result);
			}

			TArray<TSharedPtr<FJsonValue>> Deleted;
			MCPCommitEmptyExternalPackages(ToSave, Deleted, Failed);
			Result->SetArrayField(TEXT("deletedPackages"), Deleted);
			TArray<FString> Saved;
			for (UPackage* Package : ToSave)
			{
				FString Reason;
				if (SaveAssetPackageChecked(Package, Reason)) Saved.Add(Package->GetName());
				else AddFailure(Package->GetName(), Reason);
			}
			Result->SetArrayField(TEXT("savedPackages"), MCPStringListToJson(Saved));
			if (Failed.Num() > 0)
			{
				Result->SetBoolField(TEXT("success"), false);
				Result->SetArrayField(TEXT("failedPackages"), Failed);
				Result->SetStringField(TEXT("error"), FString::Printf(
					TEXT("%d package(s) failed to save; savedPackages were written, deletedPackages were committed, and editor shutdown was not scheduled"), Failed.Num()));
				Result->SetBoolField(TEXT("changed"), Saved.Num() > 0 || Deleted.Num() > 0);
				MCPSetNoRollback(Result, TEXT("Saved packages overwrote disk bytes and committed empty external packages deleted their files. Neither keeps a backup; source control holds the previous revision."));
				return MCPResult(Result);
			}
		}
		else
		{
			// Match editor(discard_dirty): preflight the whole selection before clearing any flag.
			TArray<FString> Refused, Skipped, Discarded;
			TArray<UPackage*> ToDiscard;
			for (const FString& Name : Target)
			{
				UPackage* Package = FindPackage(nullptr, *Name);
				if (!Package || !Package->IsDirty())
				{
					Skipped.Add(Name);
					continue;
				}
				const EMCPDiscardPackageKind Kind = MCPClassifyDiscardPackage(Package);
				if (Kind == EMCPDiscardPackageKind::Code || Kind == EMCPDiscardPackageKind::PlayInEditor
					|| (Kind == EMCPDiscardPackageKind::Content && !bAllowContent))
					Refused.Add(Name);
				else ToDiscard.Add(Package);
			}
			Result->SetArrayField(TEXT("skippedPackages"), MCPStringListToJson(Skipped));
			if (Refused.Num() > 0)
			{
				Result->SetBoolField(TEXT("success"), false);
				Result->SetArrayField(TEXT("refusedPackages"), MCPStringListToJson(Refused));
				Result->SetStringField(TEXT("error"), TEXT("Discard preflight refused packages; nothing was discarded or scheduled. Project or plugin content requires allowContent=true; code and PIE packages cannot be discarded."));
				return MCPResult(Result);
			}
			TArray<FString> StillDirty;
			for (UPackage* Package : ToDiscard)
			{
				Package->SetDirtyFlag(false);
				if (Package->IsDirty()) StillDirty.Add(Package->GetName());
				else Discarded.Add(Package->GetName());
			}
			Result->SetArrayField(TEXT("discardedPackages"), MCPStringListToJson(Discarded));
			if (StillDirty.Num() > 0)
			{
				Result->SetBoolField(TEXT("success"), false);
				Result->SetArrayField(TEXT("stillDirtyPackages"), MCPStringListToJson(StillDirty));
				Result->SetBoolField(TEXT("changed"), Discarded.Num() > 0);
				MCPSetNoRollback(Result, TEXT("Dirty flags already cleared cannot restore unsaved edits after closing; the remaining dirty packages prevented shutdown."));
				Result->SetStringField(TEXT("error"), TEXT("Some packages became dirty immediately after discard; editor shutdown was not scheduled."));
				return MCPResult(Result);
			}
			Result->SetStringField(TEXT("discardNote"),
				TEXT("IRREVERSIBLE: the discarded changes were never written to disk and nothing keeps a copy; they are gone when the editor closes. Their dirty flags are cleared now, so if the close is called off they stay in memory but no save will pick them up."));
		}
	}

	if (bPIEWasActive)
	{
		GEditor->RequestEndPlayMap();
		Result->SetBoolField(TEXT("pieEndRequested"), true);
	}

	// Use a positive delay because a zero-delay ticker added while the core
	// ticker is pumping can execute in the same pass. If PIE/SIE was active,
	// keep polling until the editor has actually finished ending play.
	FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([bActOnDirty](float) -> bool
		{
			if (!GEditor)
			{
				return false;
			}
			if (GEditor->PlayWorld != nullptr || GEditor->bIsSimulatingInEditor)
			{
				return true;
			}
			// The caller answered for the packages that were dirty when it
			// asked. Something dirtied since then is unanswered, and closing
			// now would raise the prompt this mode exists to avoid.
			if (bActOnDirty)
			{
				const FDirtyEditorPackages Late = CollectDirtyEditorPackages();
				if (Late.Content.Num() > 0 || Late.Maps.Num() > 0)
				{
					TArray<FString> LateAll = Late.Content;
					LateAll.Append(Late.Maps);
					UE_LOG(LogMCPBridge, Warning, TEXT("request_editor_shutdown: close called off, %d package(s) became dirty after the request: %s"),
						LateAll.Num(), *FString::Join(LateAll, TEXT(", ")));
					return false;
				}
			}
			IMainFrameModule& MainFrameModule = FModuleManager::LoadModuleChecked<IMainFrameModule>(TEXT("MainFrame"));
			MainFrameModule.RequestCloseEditor();
			return false;
		}),
		1.0f);

	Result->SetBoolField(TEXT("scheduled"), true);
	Result->SetStringField(TEXT("message"), bActOnDirty
		? TEXT("Graceful editor shutdown scheduled with no save prompt. If any package is dirty again when the close runs, the close is called off and the output log names the packages")
		: TEXT("Graceful editor shutdown scheduled; active PIE/SIE will end before close"));
	// The early returns above leave scheduled=false and success=false, so
	// reaching here always armed a shutdown that was not already armed.
	Result->SetBoolField(TEXT("changed"), true);
	// No rollback. The ticker cannot be cancelled from here, and once it fires
	// the editor is closing: a rollback would either arrive too late to matter
	// or arrive after the process that would run it is gone.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"), bActOnDirty
		? TEXT("Saved packages were overwritten on disk and discarded changes were never written; neither can be restored from here. The scheduled close cannot be called off by a caller, and editor(start_editor) launches a NEW editor process rather than restoring this session.")
		: TEXT("The scheduled close cannot be called off, and nothing restarts the editor from inside it. editor(start_editor) launches a NEW editor process rather than restoring this session."));
	return MCPResult(Result);
}

namespace
{
	constexpr int32 MCPDiscardDirtyMaxPackages = 256;
}

// stop_editor has no flag that discards, and must not: the editor's own Save
// Content prompt is the question for the person. But a package nobody can save
// turns that prompt into a dead end. This clears the dirty flag on packages the
// caller names, one by one, and refuses real content unless allowContent says
// otherwise. All or nothing: one refusal clears none, so a repeat without the
// refused names is the whole recovery.
TSharedPtr<FJsonValue> FEditorHandlers::DiscardDirty(const TSharedPtr<FJsonObject>& Params)
{
	const TArray<TSharedPtr<FJsonValue>>* Requested = nullptr;
	const TSharedPtr<FJsonValue> MissingPackages = RequireArray(Params, TEXT("packages"), Requested);
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bAllowContent = OptionalBool(Params, TEXT("allowContent"), false);
	if (MissingPackages) return MissingPackages;
	if (Requested->Num() == 0)
	{
		return MCPError(TEXT("packages is empty. Name every package to clear, as editor(list_dirty_packages) reports it."));
	}
	if (Requested->Num() > MCPDiscardDirtyMaxPackages)
	{
		return MCPError(FString::Printf(TEXT("packages names %d packages; at most %d per call. Split them into several calls of %d or fewer; each call is all or nothing on its own."),
			Requested->Num(), MCPDiscardDirtyMaxPackages, MCPDiscardDirtyMaxPackages));
	}

	struct FDiscardEntry
	{
		FString PackageName;
		UPackage* Package = nullptr;
		EMCPDiscardPackageKind Kind = EMCPDiscardPackageKind::Content;
		FString Status;
		FString Reason;
	};

	// Preflight: resolve and judge every name before anything is cleared.
	TArray<FDiscardEntry> Entries;
	TSet<FString> Seen;
	int32 RefusedCount = 0;
	for (int32 Index = 0; Index < Requested->Num(); ++Index)
	{
		FString Name;
		if (!(*Requested)[Index].IsValid() || !(*Requested)[Index]->TryGetString(Name) || Name.TrimStartAndEnd().IsEmpty())
		{
			return MCPError(FString::Printf(TEXT("packages[%d] is not a package name."), Index));
		}
		const FString PackageName = FPackageName::ObjectPathToPackageName(Name.TrimStartAndEnd());
		if (Seen.Contains(PackageName))
		{
			return MCPError(FString::Printf(TEXT("packages names %s twice."), *PackageName));
		}
		Seen.Add(PackageName);

		FDiscardEntry& Entry = Entries.AddDefaulted_GetRef();
		Entry.PackageName = PackageName;
		Entry.Package = FindPackage(nullptr, *PackageName);
		if (!Entry.Package)
		{
			Entry.Status = TEXT("refused");
			Entry.Reason = TEXT("No package by this name is loaded, so there is nothing in memory to discard.");
			++RefusedCount;
			continue;
		}
		Entry.Kind = MCPClassifyDiscardPackage(Entry.Package);
		if (!Entry.Package->IsDirty())
		{
			Entry.Status = TEXT("notDirty");
			continue;
		}
		switch (Entry.Kind)
		{
		case EMCPDiscardPackageKind::Code:
			Entry.Reason = TEXT("A code package holds compiled classes, not unsaved work, and the editor never asks to save it.");
			break;
		case EMCPDiscardPackageKind::PlayInEditor:
			Entry.Reason = TEXT("A Play In Editor package goes away when the session ends. End PIE instead.");
			break;
		case EMCPDiscardPackageKind::Content:
			if (!bAllowContent)
			{
				Entry.Reason = PackageName.StartsWith(TEXT("/Temp/"))
					? TEXT("A never-saved map exists only in memory, so clearing it loses the whole map when the editor closes. Save it under a content path first, or pass allowContent=true to discard it.")
					: TEXT("Project or plugin content: clearing it loses its unsaved edits when the editor closes. Save it with asset(save) or editor(save_dirty), or pass allowContent=true to discard it.");
			}
			break;
		default:
			break;
		}
		if (!Entry.Reason.IsEmpty())
		{
			Entry.Status = TEXT("refused");
			++RefusedCount;
		}
	}

	const bool bApply = !bDryRun && RefusedCount == 0;
	int32 ClearedCount = 0;
	int32 WouldClearCount = 0;
	int32 NotDirtyCount = 0;
	int32 StillDirtyCount = 0;
	TArray<TSharedPtr<FJsonValue>> PackagesJson;
	for (FDiscardEntry& Entry : Entries)
	{
		if (Entry.Status.IsEmpty())
		{
			if (bApply)
			{
				Entry.Package->SetDirtyFlag(false);
				// Read back rather than trust the call: a package something
				// re-dirties on the spot is not one the close will skip.
				if (Entry.Package->IsDirty())
				{
					Entry.Status = TEXT("stillDirty");
					Entry.Reason = TEXT("The package was dirty again as soon as its flag was cleared.");
					++StillDirtyCount;
				}
				else
				{
					Entry.Status = TEXT("cleared");
					++ClearedCount;
				}
			}
			else
			{
				Entry.Status = TEXT("wouldClear");
				++WouldClearCount;
			}
		}
		else if (Entry.Status == TEXT("notDirty"))
		{
			++NotDirtyCount;
		}

		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("package"), Entry.PackageName);
		Item->SetStringField(TEXT("status"), Entry.Status);
		if (Entry.Package)
		{
			Item->SetStringField(TEXT("kind"), MCPDiscardPackageKindName(Entry.Kind));
		}
		if (!Entry.Reason.IsEmpty())
		{
			Item->SetStringField(TEXT("reason"), Entry.Reason);
		}
		PackagesJson.Add(MakeShared<FJsonValueObject>(Item));
	}

	const FDirtyEditorPackages Remaining = CollectDirtyEditorPackages();
	TArray<FString> RemainingAll = Remaining.Content;
	RemainingAll.Append(Remaining.Maps);
	RemainingAll.Sort();

	auto Result = MCPSuccess();
	Result->SetBoolField(TEXT("dryRun"), bDryRun);
	Result->SetBoolField(TEXT("allowContent"), bAllowContent);
	Result->SetArrayField(TEXT("packages"), PackagesJson);
	Result->SetNumberField(TEXT("clearedCount"), ClearedCount);
	Result->SetNumberField(TEXT("wouldClearCount"), WouldClearCount);
	Result->SetNumberField(TEXT("notDirtyCount"), NotDirtyCount);
	Result->SetNumberField(TEXT("refusedCount"), RefusedCount);
	// What the editor's dirty lists (the ones a close prompts for) still hold.
	Result->SetArrayField(TEXT("remainingDirty"), MCPStringListToJson(RemainingAll));
	Result->SetNumberField(TEXT("remainingDirtyCount"), RemainingAll.Num());
	Result->SetBoolField(TEXT("changed"), ClearedCount > 0);
	if (RefusedCount > 0)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("Refused %d of %d package(s), so nothing was cleared. Each refusal says why; call again without them."),
			RefusedCount, Entries.Num()));
	}
	else if (StillDirtyCount > 0)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("%d package(s) were dirty again straight after being cleared; the close will still ask about them."),
			StillDirtyCount));
	}
	MCPSetNoRollback(Result, ClearedCount > 0
		? TEXT("Only the dirty flag was cleared. The edits are still in memory, but the bridge has no action that marks a package dirty again, so nothing puts them back on the save list; the next edit to the same package does. Once the editor closes they are gone.")
		: TEXT("Nothing was cleared, so there is nothing to undo."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::FocusViewportOnActor(const TSharedPtr<FJsonObject>& Params)
{
	// MCPResolveActor reads actorPath and actorLabel before it looks anything
	// up, and refuses when neither was sent (#1057).
	TSharedPtr<FJsonValue> ActorErr;
	AActor* TargetActor = MCPResolveActor(GetEditorWorld(), Params, ActorErr);
	if (!TargetActor) return ActorErr;
	const FString ActorLabel = TargetActor->GetActorLabel();

	// Get the viewport client
	FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
	if (!ViewportClient)
	{
		const TArray<FLevelEditorViewportClient*>& ViewportClients = GEditor->GetLevelViewportClients();
		if (ViewportClients.Num() > 0)
		{
			ViewportClient = ViewportClients[0];
		}
	}

	if (!ViewportClient)
	{
		return MCPError(TEXT("No viewport client available"));
	}

	// Read the camera that is about to be moved. This is the only state an
	// inverse call could restore, and it is unreadable once the focus lands.
	const FVector PreviousLocation = ViewportClient->GetViewLocation();
	const FRotator PreviousRotation = ViewportClient->GetViewRotation();
	const bool bViewportIsOrtho = ViewportClient->IsOrtho();

	// Focus on the actor's bounding box
	FBox ActorBounds = TargetActor->GetComponentsBoundingBox(true);
	// Instant: the animated transition only advances on viewport ticks, which
	// stop while the editor window is in the background, so the camera could
	// stay where it was. The final pose is what a caller reads back.
	const bool bFocusedOnBounds = ActorBounds.IsValid != 0;
	if (ActorBounds.IsValid)
	{
		ViewportClient->FocusViewportOnBox(ActorBounds, /*bInstant=*/ true);
	}
	else
	{
		// Fallback: just move the camera to the actor's location
		FVector ActorLocation = TargetActor->GetActorLocation();
		FVector CameraOffset(0.0, -500.0, 200.0);
		ViewportClient->SetViewLocation(ActorLocation + CameraOffset);
		FRotator LookAt = (ActorLocation - (ActorLocation + CameraOffset)).Rotation();
		ViewportClient->SetViewRotation(LookAt);
	}

	FVector FinalLocation = ViewportClient->GetViewLocation();
	TSharedPtr<FJsonObject> LocObj = MakeShared<FJsonObject>();
	LocObj->SetNumberField(TEXT("x"), FinalLocation.X);
	LocObj->SetNumberField(TEXT("y"), FinalLocation.Y);
	LocObj->SetNumberField(TEXT("z"), FinalLocation.Z);

	auto Result = MCPSuccess();
	Result->SetObjectField(TEXT("viewLocation"), LocObj);
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), TargetActor->GetPathName());

	TSharedPtr<FJsonObject> PrevLoc = MakeShared<FJsonObject>();
	PrevLoc->SetNumberField(TEXT("x"), PreviousLocation.X);
	PrevLoc->SetNumberField(TEXT("y"), PreviousLocation.Y);
	PrevLoc->SetNumberField(TEXT("z"), PreviousLocation.Z);
	TSharedPtr<FJsonObject> PrevRot = MakeShared<FJsonObject>();
	PrevRot->SetNumberField(TEXT("pitch"), PreviousRotation.Pitch);
	PrevRot->SetNumberField(TEXT("yaw"), PreviousRotation.Yaw);
	PrevRot->SetNumberField(TEXT("roll"), PreviousRotation.Roll);
	Result->SetObjectField(TEXT("previousLocation"), PrevLoc);
	Result->SetObjectField(TEXT("previousRotation"), PrevRot);
	// The bounds branch animates, so a read-back here would compare the camera
	// against itself and report changed=false for a call that visibly moves it.
	// Only the fallback branch writes the transform outright and is comparable.
	Result->SetBoolField(TEXT("changed"), bFocusedOnBounds
		|| !FinalLocation.Equals(PreviousLocation)
		|| !ViewportClient->GetViewRotation().Equals(PreviousRotation));
	Result->SetBoolField(TEXT("changeDetected"), !bFocusedOnBounds);
	if (bFocusedOnBounds)
	{
		Result->SetStringField(TEXT("viewLocationNote"),
			TEXT("The camera moves to the framed position over several ticks, so viewLocation is where it started rather than where it will end up. Read it back with editor(get_viewport_state) after the transition to see the destination."));
	}

	// The inverse of framing an actor is putting the camera back where it was,
	// which is what set_viewport_camera writes. Both halves are sent so the
	// whole pose comes back, and SetViewLocation assigns DesiredLocation as
	// well as ViewLocation, so a rollback that runs mid-transition ends the
	// animation instead of being overwritten by the next tick.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetObjectField(TEXT("location"), PrevLoc);
	Payload->SetObjectField(TEXT("rotation"), PrevRot);
	MCPSetRollback(Result, TEXT("set_viewport_camera"), Payload);
	// Lossy either way when the bounds branch ran: it writes more viewport
	// state than set_viewport_camera can write back.
	Result->SetBoolField(TEXT("rollbackLossy"), bFocusedOnBounds);
	if (bFocusedOnBounds)
	{
		// FocusViewportOnBox calls ToggleOrbitCamera(false) and
		// CameraController->ResetVelocity() before it branches on projection,
		// so both of those apply either way; SetLookAt is the one the
		// perspective branch adds. set_viewport_camera writes none of them.
		Result->SetStringField(TEXT("rollbackNote"), bViewportIsOrtho
			? TEXT("Restores the view location and rotation only. Framing a box in an orthographic viewport also rewrites its ortho zoom, turns orbit mode off and resets the camera controller's velocity, and set_viewport_camera has no parameter for any of those, so they stay as this call left them.")
			: TEXT("Restores the view location and rotation only. Framing a box also moves the orbit look-at point onto the framed actor, turns orbit mode off and resets the camera controller's velocity, and set_viewport_camera writes none of those, so the pivot stays on the actor after the rollback."));
	}
	else
	{
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The actor had no valid bounds, so this wrote the camera transform directly and restoring it is exact. It targets the active level viewport the same way this call did, so a different viewport becoming active in between moves that one instead."));
	}
	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FEditorHandlers::CreateNewLevel(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("onConflict"), TEXT("worldPartition"), TEXT("saveFirst"), TEXT("discardUnsaved"), TEXT("endPIE") });
	FString LevelPath = OptionalString(Params, TEXT("levelPath"));
	FString TemplateLevel = OptionalString(Params, TEXT("templateLevel"));
	const bool bWorldPartition = OptionalBool(Params, TEXT("worldPartition"), false);

	ULevelEditorSubsystem* LevelEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<ULevelEditorSubsystem>() : nullptr;
	if (!LevelEditorSubsystem)
	{
		return MCPError(TEXT("LevelEditorSubsystem not available"));
	}

	// Idempotency: level at LevelPath already exists?
	if (!LevelPath.IsEmpty() && UEditorAssetLibrary::DoesAssetExist(LevelPath))
	{
		const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));
		if (OnConflict == TEXT("error"))
		{
			return MCPError(FString::Printf(TEXT("Level already exists: %s"), *LevelPath));
		}
		auto Existed = MCPSuccess();
		MCPSetExisted(Existed);
		Existed->SetStringField(TEXT("levelPath"), LevelPath);
		return MCPResult(Existed);
	}

	// #833: validate the destination BEFORE handing it to the subsystem.
	// NewLevel("") logs "NewLevel. Failed to create the level." at Error and
	// leaves the editor on an untitled map, so a caller that simply omitted the
	// parameter produced an engine error in the log AND unloaded whatever level
	// was open. Every one of these is knowable up front.
	if (LevelPath.IsEmpty())
	{
		return MCPError(TEXT("levelPath is required (e.g. \"/Game/Maps/MyLevel\"). Nothing was created and the "
			"currently loaded level was left alone."));
	}
	{
		FText PackageNameError;
		if (!FPackageName::IsValidLongPackageName(LevelPath, /*bIncludeReadOnlyRoots*/ false, &PackageNameError))
		{
			return MCPError(FString::Printf(
				TEXT("levelPath '%s' is not a valid long package name: %s. Use a mounted root, e.g. ")
				TEXT("\"/Game/Maps/MyLevel\". Nothing was created."),
				*LevelPath, *PackageNameError.ToString()));
		}
	}

	// #224: treat templateLevel="Empty" / "None" / "" as "no template",
	// since callers reasonably read "Empty" as a sentinel for the empty
	// template. NewLevelFromTemplate("/Game/X", "Empty") otherwise tries to
	// load an asset literally named "Empty" and fails opaquely.
	const bool bHasTemplate = !TemplateLevel.IsEmpty()
		&& !TemplateLevel.Equals(TEXT("Empty"), ESearchCase::IgnoreCase)
		&& !TemplateLevel.Equals(TEXT("None"), ESearchCase::IgnoreCase);

	// #1252: a missing template makes the engine save an untemplated map without opening it, and return true.
	if (bHasTemplate && !FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(TemplateLevel)))
	{
		return MCPError(FString::Printf(TEXT("templateLevel '%s' does not exist. Engine templates live under /Engine/Maps/Templates/ ")
			TEXT("(UE 5.8 ships Template_Default, OpenWorld, TimeOfDay_Default). Nothing was created."), *TemplateLevel));
	}

	// A template carries its own partitioning, so asking for one on top is ambiguous.
	if (bHasTemplate && bWorldPartition)
	{
		return MCPError(TEXT("worldPartition applies to a blank level; a templateLevel decides partitioning itself. Pass one or the other. Nothing was created."));
	}

	// #2043: a map keeps its external actors under __ExternalActors__/<map
	// path>, so a map at <Outer>/<Name> shares that folder with the map at
	// <Outer>. Creating the inner one while the outer exists asserted in
	// WorldPartitionHandle.cpp and took the editor down, and creating the outer
	// one over an inner map cleared the inner map's actors. Both are refused
	// before the level switch, with the path that collides. A blank level
	// without World Partition keeps its actors in the map, so it is left alone.
	if (bWorldPartition || bHasTemplate)
	{
		IAssetRegistry& Registry = FAssetRegistryModule::GetRegistry();
		FString Collision;
		FString Ancestor = FPackageName::GetLongPackagePath(LevelPath);
		while (Collision.IsEmpty() && Ancestor.Len() > 1 && Ancestor.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromEnd) > 0)
		{
			TArray<FAssetData> AtAncestor;
			Registry.GetAssetsByPackageName(FName(*Ancestor), AtAncestor);
			for (const FAssetData& Data : AtAncestor)
			{
				if (Data.AssetClassPath == UWorld::StaticClass()->GetClassPathName()) { Collision = Ancestor; break; }
			}
			Ancestor = FPackageName::GetLongPackagePath(Ancestor);
		}
		if (!Collision.IsEmpty())
		{
			return MCPError(FString::Printf(
				TEXT("'%s' sits inside the map '%s', whose external actor folder it would share; the engine asserts on that layout. ")
				TEXT("Create it beside that map instead, e.g. '%s_%s'. Nothing was created."),
				*LevelPath, *Collision, *Collision, *FPackageName::GetShortName(LevelPath)));
		}
		TArray<FAssetData> Inner;
		FARFilter InnerFilter;
		InnerFilter.PackagePaths.Add(FName(*LevelPath));
		InnerFilter.bRecursivePaths = true;
		InnerFilter.ClassPaths.Add(UWorld::StaticClass()->GetClassPathName());
		Registry.GetAssets(InnerFilter, Inner);
		if (Inner.Num() > 0)
		{
			return MCPError(FString::Printf(
				TEXT("The map '%s' already sits under '%s'. A map at '%s' would share its external actor folder and clear its actors. ")
				TEXT("Pick a path no other map sits under. Nothing was created."),
				*Inner[0].PackageName.ToString(), *LevelPath, *LevelPath));
		}
	}

	// The new level replaces the editor world. NewLevel drops the open map's
	// unsaved changes without asking (it runs as an unattended script) and
	// fails outright during play, so both are answered for here, the same way
	// level(load) answers for them (#1912).
	MCPLevelSwitch::FSwitchPreparation Prepared;
	if (TSharedPtr<FJsonObject> Refusal = MCPLevelSwitch::Prepare(Params, FString::Printf(TEXT("creating '%s'"), *LevelPath), Prepared))
	{
		return MCPResult(Refusal);
	}

	bool bSuccess = false;
	if (!bHasTemplate)
	{
		bSuccess = LevelEditorSubsystem->NewLevel(LevelPath, bWorldPartition);
	}
	else
	{
		bSuccess = LevelEditorSubsystem->NewLevelFromTemplate(LevelPath, TemplateLevel);
	}

	if (!bSuccess)
	{
		// #224: surface concrete reasons instead of a bare "Failed to create".
		// The empty and malformed paths are rejected above, before the engine
		// is asked, so what reaches here is a real refusal.
		FString Reason;
		if (bHasTemplate && !UEditorAssetLibrary::DoesAssetExist(TemplateLevel))
		{
			Reason = FString::Printf(TEXT("templateLevel asset not found: '%s' (omit or pass \"Empty\" for an empty level)"), *TemplateLevel);
		}
		else
		{
			Reason = FString::Printf(TEXT("LevelEditorSubsystem refused to create '%s' (path may be invalid, locked, or already open elsewhere)"), *LevelPath);
		}
		return MCPError(Reason);
	}

	// The engine can report success while a different map stays open (#1252), so the open world is the proof.
	UWorld* World = GetEditorWorld();
	const FString OpenPackage = World ? World->GetOutermost()->GetName() : FString();
	if (OpenPackage != FPackageName::ObjectPathToPackageName(LevelPath))
	{
		return MCPError(FString::Printf(TEXT("The engine reported '%s' created, but the open map is '%s'. Check the output log; ")
			TEXT("a map file may have been saved at levelPath without being opened."), *LevelPath, *OpenPackage));
	}

	// A World Partition copy keeps actor descs pointing at the /Temp world it was built in until it is saved
	// and reopened, and PIE then streams none of those actors (#1284).
	bool bReopened = false;
	if (bHasTemplate && World->IsPartitionedWorld())
	{
		TArray<UPackage*> ToSave;
		ToSave.Add(World->GetOutermost());
		if (World->PersistentLevel)
		{
			for (UPackage* External : World->PersistentLevel->GetLoadedExternalObjectPackages())
			{
				if (External) ToSave.AddUnique(External);
			}
		}
		if (!UEditorLoadingAndSavingUtils::SavePackages(ToSave, /*bOnlyDirty*/ false))
		{
			return MCPError(FString::Printf(TEXT("'%s' was created from the template but could not be saved, so its actor descriptors still point at /Temp. The output log carries the reason."), *LevelPath));
		}
		UEditorLoadingAndSavingUtils::NewBlankMap(/*bSaveExistingMap*/ false);
		FString ReloadError;
		if (!MCPEditorState::LoadLevelViaHandler(&FLevelHandlers::LoadLevel, LevelPath, ReloadError))
		{
			return MCPError(FString::Printf(TEXT("'%s' was created and saved, but reopening it failed: %s"), *LevelPath, *ReloadError));
		}
		World = GetEditorWorld();
		if (!World) return MCPError(TEXT("No editor world after reopening the new level"));
		bReopened = true;
	}

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	MCPLevelSwitch::ReportPreparation(Result, Prepared);
	if (bReopened) Result->SetBoolField(TEXT("savedAndReopened"), true);
	Result->SetStringField(TEXT("worldName"), World->GetName());
	Result->SetStringField(TEXT("worldPath"), World->GetPathName());
	Result->SetBoolField(TEXT("worldPartition"), World->IsPartitionedWorld());
	Result->SetBoolField(TEXT("externalActors"), World->PersistentLevel && World->PersistentLevel->IsUsingExternalActors());
	if (bWorldPartition && !World->IsPartitionedWorld())
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(TEXT("'%s' was created but is not a World Partition level; the engine log carries the reason."), *LevelPath));
	}

	Result->SetStringField(TEXT("levelPath"), LevelPath);
	Result->SetStringField(TEXT("message"), TEXT("New level created"));
	if (!LevelPath.IsEmpty())
	{
		MCPSetDeleteAssetRollback(Result, LevelPath);
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::OpenAsset(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("saveFirst"), TEXT("discardUnsaved"), TEXT("endPIE") });
	// `path` arrives as `assetPath`, renamed by the registry (#1057).
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	// A map opens as the editor world through load_level. Loading it here first would leave its package resident,
	// and the map load then fatals on "Old level package ... not cleaned up by garbage collection" (#1241).
	// Loading a map through the asset editor also destroys the world the handler holds, which read freed memory
	// for the class name and crashed on it (#1422).
	auto OpenMapViaLoadLevel = [&Params, &AssetPath]() -> TSharedPtr<FJsonValue>
	{
		TSharedPtr<FJsonObject> LevelParams = MakeShared<FJsonObject>();
		LevelParams->SetStringField(TEXT("levelPath"), AssetPath);
		LevelParams->SetBoolField(TEXT("saveFirst"), OptionalBool(Params, TEXT("saveFirst"), false));
		LevelParams->SetBoolField(TEXT("discardUnsaved"), OptionalBool(Params, TEXT("discardUnsaved"), false));
		LevelParams->SetBoolField(TEXT("endPIE"), OptionalBool(Params, TEXT("endPIE"), false));
		TSharedPtr<FJsonValue> LevelResult = FLevelHandlers::LoadLevel(LevelParams);
		const TSharedPtr<FJsonObject>* LevelObject = nullptr;
		if (LevelResult.IsValid() && LevelResult->TryGetObject(LevelObject) && LevelObject && LevelObject->IsValid())
		{
			(*LevelObject)->SetStringField(TEXT("assetPath"), AssetPath);
			(*LevelObject)->SetStringField(TEXT("assetClass"), TEXT("World"));
			(*LevelObject)->SetStringField(TEXT("openedVia"), TEXT("load_level"));
			// load_level says alreadyOpen/unchanged; open_asset's contract also carries changed.
			bool bSuccess = false;
			bool bAlreadyOpen = false;
			if ((*LevelObject)->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess)
			{
				(*LevelObject)->TryGetBoolField(TEXT("alreadyOpen"), bAlreadyOpen);
				(*LevelObject)->SetBoolField(TEXT("changed"), !bAlreadyOpen);
			}
		}
		return LevelResult;
	};

	FString PackageFilename;
	if (FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(AssetPath), &PackageFilename)
		&& FPaths::GetExtension(PackageFilename, /*bIncludeDot*/ true) == FPackageName::GetMapPackageExtension())
	{
		return OpenMapViaLoadLevel();
	}

	// The shared resolver checks the path's shape before loading: StaticLoadObject on a malformed
	// path such as "not/a/real//path" is a fatal error in CreatePackage, not a null (#1223).
	TSharedPtr<FJsonValue> LoadError;
	UObject* Asset = MCPRequireAssetObject(AssetPath, LoadError);
	if (!Asset)
	{
		return LoadError;
	}

	if (!GEditor)
	{
		return MCPError(TEXT("GEditor not available"));
	}

	// A World opens by loading it as the editor map, which destroys the map
	// loaded before it. Asked for the map already loaded, that load would
	// destroy the very world the guard below pins, and the editor dies on its
	// world-leak check. The map is already open, so there is nothing to do.
	if (Asset == GetEditorWorld())
	{
		TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetStringField(TEXT("assetPath"), AssetPath);
		Result->SetStringField(TEXT("assetClass"), Asset->GetClass()->GetName());
		Result->SetBoolField(TEXT("success"), true);
		Result->SetBoolField(TEXT("alreadyOpen"), true);
		Result->SetBoolField(TEXT("changed"), false);
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), TEXT("The map was already the loaded editor world, so nothing was opened."));
		return MCPResult(Result);
	}

	// A world the package check above missed, such as one not yet saved to disk, still opens as a map.
	if (Asset->IsA<UWorld>())
	{
		return OpenMapViaLoadLevel();
	}

	// StaticLoadObject returns an unrooted pointer and OpenEditorForAsset can run
	// the GC, so the asset is held for the rest of the call.
	FGCObjectScopeGuard AssetScopeGuard(Asset);

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem)
	{
		return MCPError(TEXT("AssetEditorSubsystem not available"));
	}

	// Asked before opening: OpenEditorForAsset focuses an editor that is already
	// up and returns true either way, so this is the only point at which
	// "was it already open" is answerable.
	const bool bAlreadyOpen = AssetEditorSubsystem->FindEditorForAsset(Asset, /*bFocusIfOpen=*/false) != nullptr;
	// Read before opening: an editor that loads a level can destroy objects on the way.
	const FString AssetClassName = Asset->GetClass()->GetName();
	bool bOpened = AssetEditorSubsystem->OpenEditorForAsset(Asset);

	TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("assetClass"), AssetClassName);
	Result->SetBoolField(TEXT("success"), bOpened);
	Result->SetBoolField(TEXT("alreadyOpen"), bAlreadyOpen);
	Result->SetBoolField(TEXT("changed"), bOpened && !bAlreadyOpen);
	if (!bOpened)
	{
		Result->SetStringField(TEXT("error"), FString::Printf(TEXT("Failed to open editor for '%s' (%s)"), *AssetPath, *AssetClassName));
	}
	// No rollback: nothing in the bridge closes an asset editor. close_sequence
	// is the one exception and it only handles Level Sequences, so naming it
	// here would fail for every other asset class.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("No bridge call closes an asset editor for an arbitrary asset, so an opened editor cannot be put away again. Opening one writes no asset data; editor(close_sequence) is available when the asset is a Level Sequence."));

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::RunStatCommand(const TSharedPtr<FJsonObject>& Params)
{
	// #722: callers naturally pass the stat name (e.g. name="unit"); the old
	// handler only read "command" and silently defaulted to "stat fps" when the
	// stat was passed as "name", so "unit" ran the FPS counter. Accept either:
	// an explicit full "command", or a bare stat "name" that we prefix.
	FString Command = OptionalString(Params, TEXT("command"));
	if (Command.IsEmpty())
	{
		const FString StatName = OptionalString(Params, TEXT("name"));
		if (!StatName.IsEmpty())
		{
			Command = StatName.StartsWith(TEXT("stat "), ESearchCase::IgnoreCase)
				? StatName
				: FString::Printf(TEXT("stat %s"), *StatName);
		}
		else
		{
			Command = TEXT("stat fps");
		}
	}

	REQUIRE_EDITOR_WORLD(World);

	// A stat overlay toggles on the viewport the engine is processing stats for,
	// which is the level viewport here, so its enabled list is read either side.
	FEditorViewportClient* Viewport = GCurrentLevelEditingViewportClient;
	const TArray<FString> StatsBefore = (Viewport && Viewport->GetEnabledStats()) ? *Viewport->GetEnabledStats() : TArray<FString>();
	FCommonViewportClient* PreviousStatViewport = GStatProcessingViewportClient;
	if (Viewport) GStatProcessingViewportClient = Viewport;
	GEditor->Exec(World, *Command);
	GStatProcessingViewportClient = PreviousStatViewport;
	const TArray<FString> StatsAfter = (Viewport && Viewport->GetEnabledStats()) ? *Viewport->GetEnabledStats() : TArray<FString>();

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("command"), Command);
	TArray<TSharedPtr<FJsonValue>> Enabled, TurnedOn, TurnedOff;
	for (const FString& Name : StatsAfter)
	{
		Enabled.Add(MakeShared<FJsonValueString>(Name));
		if (!StatsBefore.Contains(Name)) TurnedOn.Add(MakeShared<FJsonValueString>(Name));
	}
	for (const FString& Name : StatsBefore)
	{
		if (!StatsAfter.Contains(Name)) TurnedOff.Add(MakeShared<FJsonValueString>(Name));
	}
	Result->SetArrayField(TEXT("enabledStats"), Enabled);
	Result->SetArrayField(TEXT("statsTurnedOn"), TurnedOn);
	Result->SetArrayField(TEXT("statsTurnedOff"), TurnedOff);
	// The command was dispatched. Most stat commands toggle rather than set, so
	// the overlay's state after this depends on what it was before, and Exec
	// reports nothing back that this handler could compare.
	Result->SetBoolField(TEXT("changed"), true);
	// No rollback. A stat command toggles, so its inverse is the state the
	// overlay was in beforehand, and that was not captured: nothing here reads
	// which stats were enabled before the Exec. Re-running the same command is
	// an inverse only when it happens to be a plain toggle and the stat was off
	// to begin with, which is a guess rather than a rollback, and "stat none"
	// has no inverse at all.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("Stat commands toggle rather than set, and the overlay state before this call was not captured, so there is no value to restore. Re-running the same command would be a guess, not an inverse, and 'stat none' has no inverse at all."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::SetScalability(const TSharedPtr<FJsonObject>& Params)
{
	FString Level = OptionalString(Params, TEXT("level"), TEXT("Epic"));

	int32 Idx = 3; // Default to Epic
	if (Level == TEXT("Low")) Idx = 0;
	else if (Level == TEXT("Medium")) Idx = 1;
	else if (Level == TEXT("High")) Idx = 2;
	else if (Level == TEXT("Epic")) Idx = 3;
	else if (Level == TEXT("Cinematic")) Idx = 4;
	else return MCPError(FString::Printf(TEXT("Unknown level '%s' (expected Low/Medium/High/Epic/Cinematic)"), *Level));

	// #591: setting the sg.* cvars via Exec does not reliably apply the quality
	// group in-editor. Drive the Scalability system directly so the cached
	// quality levels actually take effect, then persist them.
	Scalability::FQualityLevels QL = Scalability::GetQualityLevels();
	// Read the group level being replaced before writing. GetSingleQualityLevel
	// answers -1 when the groups do not all agree, which is exactly the case
	// this handler cannot write back: it only takes one name for all of them.
	const int32 PreviousSingleLevel = QL.GetSingleQualityLevel();
	QL.SetFromSingleQualityLevel(Idx);
	Scalability::SetQualityLevels(QL, /*bForce=*/true);
	Scalability::SaveState(GGameUserSettingsIni);

	const Scalability::FQualityLevels Applied = Scalability::GetQualityLevels();
	TSharedPtr<FJsonObject> Levels = MakeShared<FJsonObject>();
	Levels->SetNumberField(TEXT("viewDistance"), Applied.ViewDistanceQuality);
	Levels->SetNumberField(TEXT("antiAliasing"), Applied.AntiAliasingQuality);
	Levels->SetNumberField(TEXT("shadow"), Applied.ShadowQuality);
	Levels->SetNumberField(TEXT("globalIllumination"), Applied.GlobalIlluminationQuality);
	Levels->SetNumberField(TEXT("reflection"), Applied.ReflectionQuality);
	Levels->SetNumberField(TEXT("postProcess"), Applied.PostProcessQuality);
	Levels->SetNumberField(TEXT("texture"), Applied.TextureQuality);
	Levels->SetNumberField(TEXT("effects"), Applied.EffectsQuality);
	Levels->SetNumberField(TEXT("foliage"), Applied.FoliageQuality);
	Levels->SetNumberField(TEXT("shading"), Applied.ShadingQuality);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("level"), Level);
	Result->SetNumberField(TEXT("qualityLevel"), Idx);
	Result->SetObjectField(TEXT("appliedLevels"), Levels);
	Result->SetNumberField(TEXT("previousQualityLevel"), PreviousSingleLevel);
	Result->SetBoolField(TEXT("changed"), PreviousSingleLevel != Idx);

	// Self-inverse: the same handler with the group level this call replaced.
	// Only when every group agreed beforehand, because that is the only state
	// a single `level` name can put back.
	static const TCHAR* const LevelNames[] = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic"), TEXT("Cinematic") };
	if (PreviousSingleLevel >= 0 && PreviousSingleLevel < static_cast<int32>(UE_ARRAY_COUNT(LevelNames)))
	{
		Result->SetStringField(TEXT("previousLevel"), LevelNames[PreviousSingleLevel]);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("level"), LevelNames[PreviousSingleLevel]);
		MCPSetRollback(Result, TEXT("set_scalability"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("Every quality group was at the same level before this call, so replaying that level restores all of them, and SaveState persists the restore the same way the write was persisted."));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The quality groups did not all sit at one level before this call (GetSingleQualityLevel reported custom), and this handler takes a single level name that writes every group. There is no value it could be given that restores the mixed state, so no rollback is offered."));
	}
	return MCPResult(Result);
}

// #591 bulk console-variable setter. Accepts a {name: value} object (or array
// of {name, value}) and applies each via the console manager with SetByConsole
// priority. Returns per-cvar old/new values so callers can confirm the write.
// #1006: read console variables. set_cvars could write one and nothing in the
// surface could read it back, so confirming whether r.VolumetricCloud or
// r.Substrate was actually on meant reading DefaultEngine.ini and inferring,
// which says what the config asked for and not what the running editor has.
// execute_command is no help either: typing a cvar name at the console prints
// to the log and returns nothing to the caller.
//
// setBy is reported alongside the value because it is usually the answer to
// the question behind the question. A cvar sitting at its default because a
// scalability group pinned it there and one a device profile drove to the same
// number read identically until you can see which source last wrote it.
namespace
{
	static TSharedPtr<FJsonObject> DescribeCVar(const FString& Name, IConsoleVariable* CVar)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("name"), Name);
		Row->SetStringField(TEXT("value"), CVar->GetString());
		const FString DefaultValue = CVar->GetDefaultValue();
		Row->SetStringField(TEXT("defaultValue"), DefaultValue);
		Row->SetBoolField(TEXT("isDefault"), CVar->GetString() == DefaultValue);
		const EConsoleVariableFlags SetBy =
			static_cast<EConsoleVariableFlags>(CVar->GetFlags() & ECVF_SetByMask);
		Row->SetStringField(TEXT("setBy"), GetConsoleVariableSetByName(SetBy));
		const TCHAR* Type = TEXT("string");
		if (CVar->IsVariableBool()) Type = TEXT("bool");
		else if (CVar->IsVariableInt()) Type = TEXT("int");
		else if (CVar->IsVariableFloat()) Type = TEXT("float");
		Row->SetStringField(TEXT("type"), Type);
		Row->SetBoolField(TEXT("cheat"), CVar->TestFlags(ECVF_Cheat));
		Row->SetBoolField(TEXT("renderThreadSafe"), CVar->TestFlags(ECVF_RenderThreadSafe));
		if (const TCHAR* Help = CVar->GetHelp())
		{
			// Console help runs to paragraphs for some variables and the caller
			// asked for a value, not a manual.
			FString HelpText(Help);
			HelpText.ReplaceInline(TEXT("\n"), TEXT(" "));
			HelpText.TrimStartAndEndInline();
			if (HelpText.Len() > 400) HelpText = HelpText.Left(400) + TEXT("...");
			if (!HelpText.IsEmpty()) Row->SetStringField(TEXT("help"), HelpText);
		}
		return Row;
	}
}

TSharedPtr<FJsonValue> FEditorHandlers::GetCVars(const TSharedPtr<FJsonObject>& Params)
{
	TArray<FString> Names;
	const TArray<TSharedPtr<FJsonValue>>* NameArr = nullptr;
	if (TryGetArrayParam(Params, TEXT("names"), NameArr) && NameArr)
	{
		for (const TSharedPtr<FJsonValue>& Entry : *NameArr)
		{
			FString S;
			if (Entry.IsValid() && Entry->TryGetString(S) && !S.IsEmpty()) Names.Add(S);
		}
	}
	FString Single;
	if (TryGetStringParam(Params, TEXT("name"), Single) && !Single.IsEmpty()) Names.Add(Single);

	FString Pattern;
	TryGetStringParam(Params, TEXT("pattern"), Pattern);
	if (Names.Num() == 0 && Pattern.IsEmpty())
	{
		return MCPError(TEXT("Supply 'name', 'names' (array) or 'pattern' (substring match against every registered console variable)"));
	}

	IConsoleManager& CM = IConsoleManager::Get();
	TArray<TSharedPtr<FJsonValue>> Rows;
	TArray<TSharedPtr<FJsonValue>> NotFound;

	for (const FString& Name : Names)
	{
		IConsoleVariable* const CVar = CM.FindConsoleVariable(*Name);
		if (!CVar)
		{
			NotFound.Add(MakeShared<FJsonValueString>(Name));
			continue;
		}
		Rows.Add(MakeShared<FJsonValueObject>(DescribeCVar(Name, CVar)));
	}

	// A substring over the whole registry can match hundreds, and every row
	// carries help text, so the cap is a real one rather than a formality. It is
	// reported when it bites so a truncated answer never reads as a complete one.
	int32 Limit = 100;
	TryGetNumberParam(Params, TEXT("limit"), Limit);
	Limit = FMath::Clamp(Limit, 1, 1000);
	int32 Matched = 0;
	if (!Pattern.IsEmpty())
	{
		CM.ForEachConsoleObjectThatContains(
			FConsoleObjectVisitor::CreateLambda([&](const TCHAR* Name, IConsoleObject* Object)
			{
				IConsoleVariable* const CVar = Object ? Object->AsVariable() : nullptr;
				if (!CVar) return;
				++Matched;
				if (Rows.Num() >= Limit) return;
				Rows.Add(MakeShared<FJsonValueObject>(DescribeCVar(FString(Name), CVar)));
			}),
			*Pattern);
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("cvars"), Rows);
	Result->SetNumberField(TEXT("count"), Rows.Num());
	if (NotFound.Num() > 0) Result->SetArrayField(TEXT("notFound"), NotFound);
	if (!Pattern.IsEmpty())
	{
		Result->SetNumberField(TEXT("matchedCount"), Matched);
		Result->SetBoolField(TEXT("truncated"), Matched > Rows.Num());
		if (Matched > Rows.Num())
		{
			Result->SetStringField(TEXT("truncationNote"), FString::Printf(
				TEXT("'%s' matches %d console variables and %d are listed. Raise 'limit' or narrow the pattern."),
				*Pattern, Matched, Rows.Num()));
		}
	}
	Result->SetStringField(TEXT("valueSourceNote"),
		TEXT("Values are read from the running editor, so they reflect every write that has landed, not what a config file asked for. 'setBy' names the priority the current value was written at, and a cvar set at a higher priority ignores later writes from lower ones."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::SetCVars(const TSharedPtr<FJsonObject>& Params)
{
	// Collect requested (name, value) pairs from either shape.
	TArray<TPair<FString, FString>> Requests;
	const TSharedPtr<FJsonObject>* CVarObj = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* CVarArr = nullptr;
	if (TryGetObjectParam(Params, TEXT("cvars"), CVarObj) && CVarObj && CVarObj->IsValid())
	{
		for (const auto& Pair : (*CVarObj)->Values)
		{
			const FString CVarName(*Pair.Key);
			FString ValStr;
			if (Pair.Value.IsValid() && Pair.Value->TryGetString(ValStr))
			{
				Requests.Add({ CVarName, ValStr });
			}
			else if (Pair.Value.IsValid())
			{
				// numbers/bools arrive as non-string JSON; stringify them.
				double Num = 0.0; bool bBool = false;
				if (Pair.Value->TryGetNumber(Num)) Requests.Add({ CVarName, FString::SanitizeFloat(Num) });
				else if (Pair.Value->TryGetBool(bBool)) Requests.Add({ CVarName, bBool ? TEXT("1") : TEXT("0") });
			}
		}
	}
	else if (TryGetArrayParam(Params, TEXT("cvars"), CVarArr) && CVarArr)
	{
		for (const TSharedPtr<FJsonValue>& Entry : *CVarArr)
		{
			const TSharedPtr<FJsonObject>* EObj = nullptr;
			if (Entry.IsValid() && Entry->TryGetObject(EObj) && EObj && EObj->IsValid())
			{
				FString Name = (*EObj)->GetStringField(TEXT("name"));
				FString ValStr;
				if (!Name.IsEmpty() && (*EObj)->TryGetStringField(TEXT("value"), ValStr))
				{
					Requests.Add({ Name, ValStr });
				}
			}
		}
	}
	if (Requests.Num() == 0) return MCPError(TEXT("Supply 'cvars' as a {name: value} object or an array of {name, value}"));

	IConsoleManager& CM = IConsoleManager::Get();
	TArray<TSharedPtr<FJsonValue>> Applied;
	TArray<TSharedPtr<FJsonValue>> NotFound;
	// The values being replaced, in the shape this handler takes back: the
	// inverse of a cvar write is its previous value, read before the write.
	TArray<TSharedPtr<FJsonValue>> InversePairs;
	int32 ValuesActuallyChanged = 0;
	for (const TPair<FString, FString>& Req : Requests)
	{
		IConsoleVariable* CVar = CM.FindConsoleVariable(*Req.Key);
		if (!CVar)
		{
			NotFound.Add(MakeShared<FJsonValueString>(Req.Key));
			continue;
		}
		const FString OldValue = CVar->GetString();
		CVar->Set(*Req.Value, ECVF_SetByConsole);
		const FString NewValue = CVar->GetString();
		if (NewValue != OldValue) ++ValuesActuallyChanged;
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("name"), Req.Key);
		Row->SetStringField(TEXT("oldValue"), OldValue);
		Row->SetStringField(TEXT("newValue"), NewValue);
		Applied.Add(MakeShared<FJsonValueObject>(Row));

		TSharedPtr<FJsonObject> Inverse = MakeShared<FJsonObject>();
		Inverse->SetStringField(TEXT("name"), Req.Key);
		Inverse->SetStringField(TEXT("value"), OldValue);
		InversePairs.Add(MakeShared<FJsonValueObject>(Inverse));
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("applied"), Applied);
	Result->SetNumberField(TEXT("appliedCount"), Applied.Num());
	if (NotFound.Num() > 0) Result->SetArrayField(TEXT("notFound"), NotFound);
	// A write of the value a cvar already held is a no-op, and a request that
	// found no cvar wrote nothing at all.
	Result->SetNumberField(TEXT("valuesChanged"), ValuesActuallyChanged);
	Result->SetBoolField(TEXT("changed"), ValuesActuallyChanged > 0);

	if (InversePairs.Num() > 0)
	{
		// Self-inverse: the same handler with each cvar's previous value, in the
		// array form it accepts. Only the cvars that were actually found are
		// listed; the ones in notFound were never written.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("cvars"), InversePairs);
		MCPSetRollback(Result, TEXT("set_cvars"), Payload);
		// The value comes back; the priority it came back at does not. Both the
		// write and the rollback go in at ECVF_SetByConsole, so a cvar that was
		// last set by a lower-priority source (a config file, a scalability
		// group, a device profile) keeps the console priority afterwards and
		// stops accepting writes from that source.
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("Restores each cvar's previous string value, but at SetByConsole priority rather than the priority it originally held. A variable that had been set by a config file, a scalability group or a device profile keeps the console priority afterwards and will ignore later writes from those sources until the editor restarts."));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("No requested console variable exists in this build, so nothing was written and there is nothing to restore."));
	}
	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FEditorHandlers::ListCrashes(const TSharedPtr<FJsonObject>& Params)
{
	FString CrashesDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Crashes"));

	// T3: paged. A project that has been crashing accumulates hundreds of
	// folders, each carrying its own file listing.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params, TEXT("list_crashes"), /*DefaultLimit*/ 50, /*MaxLimit*/ 500, Page))
	{
		return Err;
	}

	TArray<MCPPagination::FPageRow> Rows;
	IFileManager& FileManager = IFileManager::Get();

	TArray<FString> CrashFolders;
	FileManager.FindFiles(CrashFolders, *(CrashesDir / TEXT("*")), false, true);
	// FindFiles returns whatever order the filesystem enumerates in, which is
	// not a contract, so the folders are sorted before paging. Crash folder
	// names carry their timestamp, so this is also chronological.
	CrashFolders.Sort();

	for (const FString& Folder : CrashFolders)
	{
		TSharedPtr<FJsonObject> CrashObj = MakeShared<FJsonObject>();
		FString FullPath = CrashesDir / Folder;
		CrashObj->SetStringField(TEXT("folder"), Folder);
		CrashObj->SetStringField(TEXT("path"), FullPath);

		FFileStatData StatData = FileManager.GetStatData(*FullPath);
		if (StatData.bIsValid)
		{
			CrashObj->SetNumberField(TEXT("modified"), StatData.ModificationTime.ToUnixTimestamp());
		}

		TArray<FString> Files;
		FileManager.FindFiles(Files, *(FullPath / TEXT("*")), true, false);
		TArray<TSharedPtr<FJsonValue>> FileArray;
		for (const FString& File : Files)
		{
			FileArray.Add(MakeShared<FJsonValueString>(File));
		}
		CrashObj->SetArrayField(TEXT("files"), FileArray);
		// The folder name is the page anchor: unique within Saved/Crashes, and
		// unchanged while the folder is on disk.
		Rows.Add({ Folder, MakeShared<FJsonValueObject>(CrashObj) });
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("crashesDir"), CrashesDir);
	MCPPagination::EmitPage(Page, Rows, TEXT("crashes"), Result);
	Result->SetNumberField(TEXT("crashCount"), Result->GetNumberField(TEXT("count")));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::GetCrashInfo(const TSharedPtr<FJsonObject>& Params)
{
	FString CrashFolder;
	if (auto Err = RequireString(Params, TEXT("crashFolder"), CrashFolder)) return Err;

	FString CrashPath = FPaths::ProjectSavedDir() / TEXT("Crashes") / CrashFolder;
	if (!IFileManager::Get().DirectoryExists(*CrashPath))
	{
		auto Result = MCPSuccess();
		Result->SetBoolField(TEXT("available"), false);
		Result->SetStringField(TEXT("note"), FString::Printf(TEXT("Crash folder not found: %s"), *CrashFolder));
		return MCPResult(Result);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("folder"), CrashFolder);
	Result->SetStringField(TEXT("path"), CrashPath);

	TSharedPtr<FJsonObject> FilesObj = MakeShared<FJsonObject>();
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(CrashPath / TEXT("*")), true, false);

	for (const FString& File : Files)
	{
		TSharedPtr<FJsonObject> FileInfo = MakeShared<FJsonObject>();
		FString FilePath = CrashPath / File;
		FFileStatData StatData = IFileManager::Get().GetStatData(*FilePath);
		if (StatData.bIsValid)
		{
			FileInfo->SetNumberField(TEXT("size"), StatData.FileSize);
			FileInfo->SetNumberField(TEXT("modified"), StatData.ModificationTime.ToUnixTimestamp());
		}

		// Read text files
		if (File.EndsWith(TEXT(".log")) || File.EndsWith(TEXT(".txt")) || File.EndsWith(TEXT(".xml")) || File.EndsWith(TEXT(".json")))
		{
			FString Content;
			if (FFileHelper::LoadFileToString(Content, *FilePath))
			{
				// Limit content to 50KB
				if (Content.Len() > 50000)
				{
					Content = Content.Left(50000) + TEXT("\n... [truncated]");
				}
				FileInfo->SetStringField(TEXT("content"), Content);
			}
		}
		FilesObj->SetObjectField(File, FileInfo);
	}

	Result->SetObjectField(TEXT("files"), FilesObj);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::CheckForCrashes(const TSharedPtr<FJsonObject>& Params)
{
	FString CrashesDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Crashes"));

	TArray<TSharedPtr<FJsonValue>> RecentCrashes;
	IFileManager& FileManager = IFileManager::Get();
	FDateTime Now = FDateTime::UtcNow();
	FDateTime Threshold = Now - FTimespan::FromHours(24);

	TArray<FString> CrashFolders;
	FileManager.FindFiles(CrashFolders, *(CrashesDir / TEXT("*")), false, true);

	for (const FString& Folder : CrashFolders)
	{
		FString FullPath = CrashesDir / Folder;
		FFileStatData StatData = FileManager.GetStatData(*FullPath);
		if (StatData.bIsValid && StatData.ModificationTime > Threshold)
		{
			TSharedPtr<FJsonObject> CrashObj = MakeShared<FJsonObject>();
			CrashObj->SetStringField(TEXT("folder"), Folder);
			CrashObj->SetStringField(TEXT("path"), FullPath);
			CrashObj->SetNumberField(TEXT("timestamp"), StatData.ModificationTime.ToUnixTimestamp());
			RecentCrashes.Add(MakeShared<FJsonValueObject>(CrashObj));
		}
	}

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("recentCrashCount"), RecentCrashes.Num());
	Result->SetArrayField(TEXT("recentCrashes"), RecentCrashes);
	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FEditorHandlers::CaptureScenePng(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("bakeSkyLight") });
	const FString CaptureId = OptionalString(Params, TEXT("captureId"));
	const bool bCancel = OptionalBool(Params, TEXT("cancel"), false);
	if (!CaptureId.IsEmpty())
	{
		if (!OptionalString(Params, TEXT("outputPath")).IsEmpty()) return MCPError(TEXT("Use either outputPath to start a capture or captureId to query/cancel one"));
		return UEMCP::SceneCapture::ReadWarmCapture(CaptureId, bCancel);
	}
	if (bCancel) return MCPError(TEXT("cancel requires captureId"));
	const double WarmupFrames = OptionalNumber(Params, TEXT("warmupFrames"), 0);
	const double WarmupTimeout = OptionalNumber(Params, TEXT("warmupTimeoutSeconds"), 60);
	if (!FMath::IsFinite(WarmupFrames) || WarmupFrames < 0 || WarmupFrames > 240 || FMath::FloorToDouble(WarmupFrames) != WarmupFrames)
		return MCPError(TEXT("warmupFrames must be an integer from 0 to 240"));
	if (!FMath::IsFinite(WarmupTimeout) || WarmupTimeout < 1 || WarmupTimeout > 120)
		return MCPError(TEXT("warmupTimeoutSeconds must be finite and between 1 and 120"));
	if (WarmupFrames > 0 && OptionalBool(Params, TEXT("fullyLoadTextures"), false))
		return MCPError(TEXT("Warm captures use normal camera streaming; omit fullyLoadTextures or set it to false"));
	// #599: allow capturing the PIE world (not just the editor world) so a
	// framed shot reflects the running game.
	// #1863: with PIE running, an omitted world captured the editor world and
	// said nothing, so what PIE had spawned was missing from a frame that looked
	// complete. It now defaults to the PIE world, and an explicit editor capture
	// during PIE says what it left out.
	UWorld* const PlayWorld = GEditor ? GEditor->PlayWorld.Get() : nullptr;
	const FString WorldScope = OptionalString(Params, TEXT("world"), PlayWorld ? TEXT("pie") : TEXT("editor"));
	UWorld* World = ResolveWorldFromParams(Params, *WorldScope);
	if (!World) return MCPWorldUnavailableError(WorldScope);
	const FString WorldWarning = (PlayWorld && World != PlayWorld && World->WorldType != EWorldType::PIE)
		? FString::Printf(TEXT("PIE is running (%s) and this captured the editor world, which does not show what the game spawned. Pass world=pie to capture the game."), *PlayWorld->GetName())
		: FString();
	auto AnnotateWorld = [World, &WorldWarning](TSharedPtr<FJsonValue> Response)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (Response.IsValid() && Response->TryGetObject(Obj) && Obj && (*Obj).IsValid() && (*Obj)->HasField(TEXT("success")))
		{
			(*Obj)->SetStringField(TEXT("capturedWorld"), World->WorldType == EWorldType::PIE ? TEXT("pie") : TEXT("editor"));
			(*Obj)->SetStringField(TEXT("worldPath"), World->GetPathName());
			if (!WorldWarning.IsEmpty()) (*Obj)->SetStringField(TEXT("worldWarning"), WorldWarning);
		}
		return Response;
	};

	// #966: both capture actions take both names. filename reaches this one
	// as outputPath, renamed by the registry (#1057).
	FString OutputPath = OptionalString(Params, TEXT("outputPath"));
	if (OutputPath.IsEmpty())
	{
		return MCPError(TEXT("Missing 'outputPath' (also accepted as 'filename'): where to write the PNG"));
	}

	// Resolution
	int32 Width = OptionalInt(Params, TEXT("width"), 1280);
	int32 Height = OptionalInt(Params, TEXT("height"), 720);
	Width = FMath::Clamp(Width, 16, 8192);
	Height = FMath::Clamp(Height, 16, 8192);

	const double Fov = OptionalNumber(Params, TEXT("fov"), 90.0);
	const float CaptureFov = static_cast<float>(Fov);
	if (!FMath::IsFinite(CaptureFov) || CaptureFov <= 0.0f || CaptureFov >= 180.0f)
	{
		return MCPError(TEXT("fov must be finite and between 0 and 180 degrees (exclusive)"));
	}

	FVector Location = OptionalVec3(Params, TEXT("location"));
	FRotator Rotation = OptionalRotator(Params, TEXT("rotation"));
	// #1458: captureTransform carries the same pose as one object. A field given
	// both ways is refused rather than one silently winning.
	const TSharedPtr<FJsonObject>* CaptureTransform = nullptr;
	if (TryGetObjectParam(Params, TEXT("captureTransform"), CaptureTransform) && CaptureTransform && CaptureTransform->IsValid())
	{
		const TSharedPtr<FJsonObject>* Sub = nullptr;
		if ((*CaptureTransform)->TryGetObjectField(TEXT("location"), Sub) && Sub && Sub->IsValid())
		{
			if (HasParam(Params, TEXT("location"))) return MCPError(TEXT("Pass the camera location once: location or captureTransform.location, not both"));
			Location = FVector::ZeroVector;
			ReadVec3Fields(*Sub, Location);
		}
		if ((*CaptureTransform)->TryGetObjectField(TEXT("rotation"), Sub) && Sub && Sub->IsValid())
		{
			if (HasParam(Params, TEXT("rotation"))) return MCPError(TEXT("Pass the camera rotation once: rotation or captureTransform.rotation, not both"));
			Rotation = FRotator::ZeroRotator;
			ReadRotatorFields(*Sub, Rotation);
		}
	}
	const double FocusMargin = OptionalNumber(Params, TEXT("focusMargin"), 1.5);
	if (!FMath::IsFinite(FocusMargin) || FocusMargin <= 0.0)
	{
		return MCPError(TEXT("focusMargin must be finite and greater than zero"));
	}

	// #599: focusActorLabel frames the capture on a specific actor by computing
	// a camera position from the actor's bounds and looking at its center.
	const FString FocusLabel = OptionalString(Params, TEXT("focusActorLabel"));
	const FString FocusPath = OptionalString(Params, TEXT("focusActorPath"));
	TSharedPtr<FJsonObject> FocusMetadata;
	if (!FocusLabel.IsEmpty() || !FocusPath.IsEmpty())
	{
		// #983: framing on the wrong copy of a duplicated label is a capture
		// that quietly shows somewhere else entirely.
		FMCPActorSelector FocusSel;
		FocusSel.LabelKey = TEXT("focusActorLabel");
		FocusSel.PathKey = TEXT("focusActorPath");
		FocusSel.Match = EMCPActorMatch::LabelNameOrPath;
		TSharedPtr<FJsonValue> FocusErr;
		AActor* Focus = MCPResolveActor(World, Params, FocusErr, FocusSel);
		if (!Focus) return FocusErr;
		FVector Origin, Extent;
		Focus->GetActorBounds(false, Origin, Extent);
		const double Radius = FMath::Max(Extent.Size(), 50.0);
		// Distance so the bounds fill the frame at the given FOV, with margin.
		const double Distance = (Radius / FMath::Tan(FMath::DegreesToRadians(Fov * 0.5))) * FocusMargin;
		// Default framing direction (front-ish, slightly above); overridable.
		FVector Dir = OptionalVec3(Params, TEXT("focusDirection"), FVector(-1.0, -1.0, 0.6));
		if (Dir.ContainsNaN() || !FMath::IsFinite(Distance)) return MCPError(TEXT("Focus framing must produce finite coordinates"));
		if (!Dir.Normalize()) Dir = FVector(-1, -1, 0.6).GetSafeNormal();
		Location = Origin + Dir * Distance;
		Rotation = (Origin - Location).Rotation();
		FocusMetadata = MakeShared<FJsonObject>();
		FocusMetadata->SetStringField(TEXT("actorPath"), Focus->GetPathName());
		FocusMetadata->SetStringField(TEXT("actorLabel"), Focus->GetActorLabel());
		FocusMetadata->SetObjectField(TEXT("boundsOrigin"), MCPVec3ToJsonObject(Origin));
		FocusMetadata->SetObjectField(TEXT("boundsExtent"), MCPVec3ToJsonObject(Extent));
		FocusMetadata->SetObjectField(TEXT("directionWorld"), MCPVec3ToJsonObject(Dir));
	}
	if (Location.ContainsNaN() || Rotation.ContainsNaN()) return MCPError(TEXT("Capture camera location and rotation must be finite"));
	if (WarmupFrames > 0)
	{
		return AnnotateWorld(UEMCP::SceneCapture::StartWarmCapture(World, Location, Rotation, Width, Height, CaptureFov,
			static_cast<int32>(WarmupFrames), WarmupTimeout, OutputPath, FocusMetadata));
	}

	// #966: a capture must leave the level exactly as it found it. Sweep any
	// capture actors earlier builds saved into the map, then capture through a
	// transient rig that is destroyed on every exit from here.
	const int32 RemovedStrayCaptures = UEMCP::SceneCapture::RemoveStrayCaptureActors(World);

	// #2276: a Real Time Capture sky light is refreshed only by a main view,
	// so with no editor window drawing the capture would be lit without it.
	bool bBakeSky = false;
	const bool bBakeSkyGiven = TryGetBoolParam(Params, TEXT("bakeSkyLight"), bBakeSky);
	if (!bBakeSkyGiven) bBakeSky = UEMCP::SceneCapture::NoWindowDrawing();
	UEMCP::SceneCapture::FScopedSkyLightBake SkyBake(World, bBakeSky);

	UEMCP::SceneCapture::FTransientCapture Rig;
	FString RigError;
	if (!Rig.Spawn(World, Location, Rotation, Width, Height, CaptureFov, RigError)) return MCPError(RigError);
	USceneCaptureComponent2D* Comp = Rig.GetComponent();
	UTextureRenderTarget2D* RT = Rig.GetTarget();

	// Preserve the legacy streaming drain and double capture. This is not a
	// guarantee that every visible texture has its highest mip resident.
	const bool bFullyLoadTextures = OptionalBool(Params, TEXT("fullyLoadTextures"), true);
	// #1549: settle Lumen and eye adaptation, or an interior renders near black.
	constexpr int32 SettlePasses = 6;
	Rig.CaptureSettled(bFullyLoadTextures, SettlePasses);

	// #1203: components spawned at runtime are flushed to the renderer before
	// the capture. Name the ones it still cannot show: no render state, or
	// bOnlyOwnerSee, which a capture (owned by its own actor) never draws.
	TSharedPtr<FJsonObject> RuntimeComponents;
	if (World->IsGameWorld())
	{
		int32 RuntimeCount = 0;
		int32 WithoutRenderState = 0;
		int32 OnlyOwnerSee = 0;
		TArray<TSharedPtr<FJsonValue>> NotDrawn;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			for (UActorComponent* Component : It->GetComponents())
			{
				UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component);
				if (!Primitive || Primitive->CreationMethod != EComponentCreationMethod::Instance) continue;
				if (!Primitive->IsRegistered() || !Primitive->IsVisible() || Primitive->bHiddenInGame) continue;
				++RuntimeCount;
				const bool bNoRenderState = !Primitive->IsRenderStateCreated();
				const bool bOwnerOnly = Primitive->bOnlyOwnerSee;
				if (bNoRenderState) ++WithoutRenderState;
				if (bOwnerOnly) ++OnlyOwnerSee;
				if ((bNoRenderState || bOwnerOnly) && NotDrawn.Num() < 20)
				{
					NotDrawn.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s.%s (%s)"),
						*It->GetActorLabel(), *Primitive->GetName(), bNoRenderState ? TEXT("no render state") : TEXT("bOnlyOwnerSee"))));
				}
			}
		}
		RuntimeComponents = MakeShared<FJsonObject>();
		RuntimeComponents->SetNumberField(TEXT("visibleRuntimePrimitives"), RuntimeCount);
		RuntimeComponents->SetNumberField(TEXT("withoutRenderState"), WithoutRenderState);
		RuntimeComponents->SetNumberField(TEXT("onlyOwnerSee"), OnlyOwnerSee);
		if (NotDrawn.Num() > 0) RuntimeComponents->SetArrayField(TEXT("notDrawn"), NotDrawn);
	}

	FString AbsPath;
	if (auto Err = MCPRequireWritablePath(OutputPath, AbsPath)) return Err;
	if (!AbsPath.EndsWith(TEXT(".png"))) AbsPath += TEXT(".png");

	// Asked before the export, because it is the difference between creating a
	// file and destroying whatever was at that path.
	const bool bOverwrote = IFileManager::Get().FileExists(*AbsPath);

	int64 Size = -1;
	FString ExportError;
	if (!Rig.ExportPng(AbsPath, Size, ExportError)) return MCPError(ExportError);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AbsPath);
	Result->SetNumberField(TEXT("width"), Width);
	Result->SetNumberField(TEXT("height"), Height);
	Result->SetNumberField(TEXT("sizeBytes"), (double)Size);
	if (SkyBake.Num() > 0)
	{
		Result->SetNumberField(TEXT("skyLightsBaked"), SkyBake.Num());
		Result->SetStringField(TEXT("skyLightNote"), TEXT("Real Time Capture sky lights were baked statically for this capture, because no editor window was drawing a main view to refresh them, and set back to Real Time Capture afterwards."));
	}
	// Pair the image with the camera that rendered it. The editor viewport is
	// a different camera and cannot be used to deproject this image's pixels.
	auto CaptureMetadata = MakeShared<FJsonObject>();
	CaptureMetadata->SetStringField(TEXT("worldPath"), World->GetPathName());
	CaptureMetadata->SetStringField(TEXT("world"), World->IsGameWorld() ? TEXT("pie") : TEXT("editor"));
	if (const FWorldContext* Context = GEngine->GetWorldContextFromWorld(World))
	{
		if (Context->WorldType == EWorldType::PIE)
			CaptureMetadata->SetNumberField(TEXT("pieInstance"), Context->PIEInstance);
	}
	CaptureMetadata->SetStringField(TEXT("projection"), TEXT("perspective"));
	CaptureMetadata->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(Comp->GetComponentLocation()));
	CaptureMetadata->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Comp->GetComponentRotation()));
	CaptureMetadata->SetObjectField(TEXT("forward"), MCPVec3ToJsonObject(Comp->GetForwardVector()));
	CaptureMetadata->SetObjectField(TEXT("right"), MCPVec3ToJsonObject(Comp->GetRightVector()));
	CaptureMetadata->SetObjectField(TEXT("up"), MCPVec3ToJsonObject(Comp->GetUpVector()));
	CaptureMetadata->SetNumberField(TEXT("fovDegrees"), Comp->FOVAngle);
	CaptureMetadata->SetNumberField(TEXT("width"), RT->SizeX);
	CaptureMetadata->SetNumberField(TEXT("height"), RT->SizeY);
	CaptureMetadata->SetNumberField(TEXT("worldTimeSeconds"), World->GetTimeSeconds());
	CaptureMetadata->SetBoolField(TEXT("fullyLoadTextures"), bFullyLoadTextures);
	auto ExposureMetadata = MakeShared<FJsonObject>();
	ExposureMetadata->SetStringField(TEXT("source"), TEXT("captureAutoExposure"));
	ExposureMetadata->SetNumberField(TEXT("settlePasses"), SettlePasses);
	const float LastExposure = Rig.GetLastExposure();
	if (LastExposure > 0.0f) ExposureMetadata->SetNumberField(TEXT("lastEyeAdaptationExposure"), LastExposure);
	CaptureMetadata->SetObjectField(TEXT("exposure"), ExposureMetadata);
	if (FocusMetadata) CaptureMetadata->SetObjectField(TEXT("focus"), FocusMetadata);
	if (RuntimeComponents) CaptureMetadata->SetObjectField(TEXT("runtimeComponents"), RuntimeComponents);
	Result->SetObjectField(TEXT("captureMetadata"), CaptureMetadata);
	// The capture actor is gone by the time this reaches the caller, so say so
	// rather than naming an actor they could go and look for.
	Result->SetBoolField(TEXT("captureActorRemoved"), true);
	if (RemovedStrayCaptures > 0)
	{
		Result->SetNumberField(TEXT("strayCaptureActorsRemoved"), RemovedStrayCaptures);
	}
	Result->SetBoolField(TEXT("overwrote"), bOverwrote);
	// A capture always renders and writes a fresh frame, so it never finds work
	// already done and skips it.
	Result->SetBoolField(TEXT("changed"), true);
	// No rollback: nothing in the bridge deletes a file from disk, so a capture
	// cannot be taken back, and when it overwrote an existing image that image
	// is gone as well. The transient capture actor and render target it used
	// were already torn down, so nothing else is left to undo.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"), bOverwrote
		? TEXT("No bridge call deletes a file from disk, and this capture replaced a file that was already at that path. Neither the new file nor the one it overwrote can be restored. Capture to a fresh path when a flow may need to roll back.")
		: TEXT("No bridge call deletes a file from disk, so the captured image cannot be removed again. The capture actor and render target were transient and are already gone."));
	return AnnotateWorld(MCPResult(Result));
}

// #455: enumerate UBlueprintFunctionLibrary subclasses. Filters by pattern
// (case-insensitive substring) so callers can find UGeometryScriptLibrary_*,
// UKismetMathLibrary, UAnimationLibrary, etc. Each entry includes function
// names so editor.invoke_function can target an op directly. Pair with
// invoke_function to drive GeometryScript / any function library from MCP
// without authoring per-op C++ wrappers.
//
// Params: pattern? (substring filter), includeFunctions? (default true)
namespace FunctionLibraryPythonNames
{
	// First entry of a ScriptName/ScriptMethod list; later entries are deprecated aliases.
	FString FirstMetaName(const UField* Field, const TCHAR* Key)
	{
		FString Value = Field->GetMetaData(Key);
		int32 Semi = INDEX_NONE;
		if (Value.FindChar(TEXT(';'), Semi)) Value.LeftInline(Semi);
		Value.TrimStartAndEndInline();
		return Value;
	}

	// Snake-cases the way the Python plugin's PythonizeName does (camel-case
	// breaks joined by '_', lowered, keyword-suffixed), so names match unreal.*.
	FString Pythonize(const FString& Name)
	{
		static const TSet<FString> Keywords = {
			TEXT("and"), TEXT("as"), TEXT("assert"), TEXT("async"), TEXT("break"), TEXT("class"),
			TEXT("continue"), TEXT("def"), TEXT("del"), TEXT("elif"), TEXT("else"), TEXT("except"),
			TEXT("finally"), TEXT("for"), TEXT("from"), TEXT("global"), TEXT("if"), TEXT("import"),
			TEXT("in"), TEXT("is"), TEXT("lambda"), TEXT("nonlocal"), TEXT("not"), TEXT("or"),
			TEXT("pass"), TEXT("raise"), TEXT("return"), TEXT("try"), TEXT("while"), TEXT("with"),
			TEXT("yield"), TEXT("property"),
		};
		FString Out;
		Out.Reserve(Name.Len() + 10);
		TSharedRef<IBreakIterator> Breaks = FBreakIterator::CreateCamelCaseBreakIterator();
		Breaks->SetStringRef(Name);
		for (int32 Prev = 0, Break = Breaks->MoveToNext(); Break != INDEX_NONE; Break = Breaks->MoveToNext())
		{
			const int32 StartLen = Out.Len();
			if (StartLen > 0 && Out[StartLen - 1] != TEXT('_')) Out += TEXT('_');
			Out.AppendChars(&Name[Prev], Break - Prev);
			while (Out.Len() > StartLen && Out[Out.Len() - 1] == TEXT('_')) Out.LeftChopInline(1);
			Prev = Break;
		}
		Breaks->ClearString();
		Out.ToLowerInline();
		if (Keywords.Contains(Out)) Out += TEXT('_');
		return Out;
	}

	FString ClassName(const UClass* Class)
	{
		const FString Meta = FirstMetaName(Class, TEXT("ScriptName"));
		return Meta.IsEmpty() ? Class->GetName() : Meta;
	}

	FString FunctionName(const UFunction* Func)
	{
		const FString Meta = FirstMetaName(Func, TEXT("ScriptName"));
		return Pythonize(Meta.IsEmpty() ? Func->GetName() : Meta);
	}
}

TSharedPtr<FJsonValue> FEditorHandlers::ListFunctionLibraries(const TSharedPtr<FJsonObject>& Params)
{
	const FString Pattern = OptionalString(Params, TEXT("pattern"), TEXT("")).ToLower();
	const bool bIncludeFunctions = OptionalBool(Params, TEXT("includeFunctions"), true);

	TArray<TSharedPtr<FJsonValue>> Libraries;
	for (TObjectIterator<UClass> It; It; ++It)
	{
		UClass* C = *It;
		if (!C || !C->IsChildOf(UBlueprintFunctionLibrary::StaticClass())) continue;
		if (C == UBlueprintFunctionLibrary::StaticClass()) continue;
		if (C->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)) continue;

		const FString ClassName = C->GetName();
		// #1453: the Python name (ScriptName) often differs from the class name,
		// e.g. GeometryScriptLibrary_ListUtilityFunctions is unreal.GeometryScript_List.
		const FString PythonName = FString::Printf(TEXT("unreal.%s"), *FunctionLibraryPythonNames::ClassName(C));
		if (!Pattern.IsEmpty() && !ClassName.ToLower().Contains(Pattern) && !PythonName.ToLower().Contains(Pattern)) continue;

		TSharedPtr<FJsonObject> LibObj = MakeShared<FJsonObject>();
		LibObj->SetStringField(TEXT("name"), ClassName);
		LibObj->SetStringField(TEXT("pythonName"), PythonName);
		LibObj->SetStringField(TEXT("path"), C->GetPathName());
		if (UPackage* Pkg = C->GetOuterUPackage())
		{
			LibObj->SetStringField(TEXT("module"), Pkg->GetName());
		}

		if (bIncludeFunctions)
		{
			TArray<TSharedPtr<FJsonValue>> Funcs;
			for (TFieldIterator<UFunction> FIt(C, EFieldIteratorFlags::ExcludeSuper); FIt; ++FIt)
			{
				UFunction* Func = *FIt;
				if (!Func) continue;
				if (!Func->HasAllFunctionFlags(FUNC_Static | FUNC_BlueprintCallable)) continue;
				TSharedPtr<FJsonObject> FObj = MakeShared<FJsonObject>();
				FObj->SetStringField(TEXT("name"), Func->GetName());
				FObj->SetStringField(TEXT("pythonName"), FunctionLibraryPythonNames::FunctionName(Func));
				if (Func->HasMetaData(TEXT("ScriptMethod")))
				{
					// Also callable as a method on its first parameter's type; an empty value reuses the function name.
					const FString ScriptMethod = FunctionLibraryPythonNames::FirstMetaName(Func, TEXT("ScriptMethod"));
					FObj->SetStringField(TEXT("pythonMethod"), ScriptMethod.IsEmpty()
						? FunctionLibraryPythonNames::FunctionName(Func)
						: FunctionLibraryPythonNames::Pythonize(ScriptMethod));
				}
				const FString Tooltip = Func->GetToolTipText().ToString();
				if (!Tooltip.IsEmpty()) FObj->SetStringField(TEXT("tooltip"), Tooltip.Left(240));
				Funcs.Add(MakeShared<FJsonValueObject>(FObj));
			}
			LibObj->SetArrayField(TEXT("functions"), Funcs);
			LibObj->SetNumberField(TEXT("functionCount"), Funcs.Num());
		}

		Libraries.Add(MakeShared<FJsonValueObject>(LibObj));
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("libraries"), Libraries);
	Result->SetNumberField(TEXT("count"), Libraries.Num());
	if (!Pattern.IsEmpty()) Result->SetStringField(TEXT("pattern"), Pattern);
	return MCPResult(Result);
}

// ─── #693 run_automation_tests ──────────────────────────────────────
// Headlessly run registered Automation tests whose name matches a filter and
// report pass/fail + errors. Uses FAutomationTestFramework's synchronous
// StartTestByName/StopTest, which fully runs non-latent tests. Latent tests
// (that enqueue cross-frame commands) get a bounded drain, and one that has not
// finished when the budget runs out is abandoned and reported, never stopped
// mid-queue.
//
// #993: StopTest asserts on LatentCommands.IsEmpty() inside InternalStopTest,
// and this handler used to call it unconditionally after a drain loop that gave
// up after a fixed iteration count. A CQTest test that starts multi-client PIE
// still had commands queued at that point, so the assert fired and took the
// editor down: the caller saw a WebSocket close 1006, not a test result. A
// handler must never take the editor down.
TSharedPtr<FJsonValue> FEditorHandlers::RunAutomationTests(const TSharedPtr<FJsonObject>& Params)
{
	const FString NameFilter = OptionalString(Params, TEXT("filter"));
	const int32 MaxTests = OptionalInt(Params, TEXT("maxTests"), 50);
	// How long one test's latent queue may take. The handler occupies the game
	// thread for its whole run, so this is deliberately small by default: a
	// latent command that needs real frames (PIE, anything waiting on a world
	// tick) cannot make progress from in here however long it is given, and
	// waiting longer only holds the editor still for longer.
	const double LatentBudgetSeconds = FMath::Clamp(
		OptionalNumber(Params, TEXT("latentTimeoutSeconds"), 5.0), 0.0, 120.0);

	// #765: this handler runs tests SYNCHRONOUSLY via StartTestByName inside a
	// single tick, so it never depended on the interactive-frame-rate gate that
	// blocks the console "Automation RunTests" queue - that is the actual fix
	// for the reported hang. The throttle is still suspended here because the
	// latent-command flush below can span frames if the editor does tick, and
	// an agent-driven editor is unfocused by definition. It is a belt-and-braces
	// measure, not the mechanism.
	UEditorPerformanceSettings* PerfSettings = GetMutableDefault<UEditorPerformanceSettings>();
	const bool bPrevThrottle = PerfSettings && PerfSettings->bThrottleCPUWhenNotForeground;
	if (PerfSettings && bPrevThrottle)
	{
		PerfSettings->bThrottleCPUWhenNotForeground = false;
		PerfSettings->PostEditChange();
	}
	ON_SCOPE_EXIT
	{
		if (PerfSettings && bPrevThrottle)
		{
			PerfSettings->bThrottleCPUWhenNotForeground = true;
			PerfSettings->PostEditChange();
		}
	};

	FAutomationTestFramework& Framework = FAutomationTestFramework::Get();
	Framework.SetRequestedTestFilter(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::SmokeFilter | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::ClientContext);

	TArray<FAutomationTestInfo> AllTests;
	Framework.GetValidTestNames(AllTests);

	// #1488: a test that tears its world down with DestroyWorld alone leaves a
	// dirty /Temp world, which blocks level(load) and prompts on shutdown.
	const TSet<FName> DirtyWorldsBefore = MCPDirtyWorldPackageNames();

	TArray<TSharedPtr<FJsonValue>> Results;
	int32 Ran = 0, Passed = 0, Failed = 0, Abandoned = 0;
	for (const FAutomationTestInfo& Info : AllTests)
	{
		const FString TestName = Info.GetTestName();
		const FString DisplayName = Info.GetDisplayName();
		if (!NameFilter.IsEmpty() &&
			!TestName.Contains(NameFilter) && !DisplayName.Contains(NameFilter))
		{
			continue;
		}
		if (Ran >= MaxTests) break;

		Framework.StartTestByName(TestName, /*RoleIndex*/ 0);

		// Drain the latent queue, bounded by wall clock rather than by a fixed
		// iteration count. The old bound was 1000 iterations of a zero-length
		// sleep, which elapses in no time at all and gave a command that polls
		// for a condition no real chance to reach one. Network commands are
		// pumped alongside, because the framework's own per-frame path does and
		// a latent queue behind an undelivered network command never empties.
		const double DrainStartedAt = FPlatformTime::Seconds();
		while (!Framework.ExecuteLatentCommands()
			&& (FPlatformTime::Seconds() - DrainStartedAt) < LatentBudgetSeconds)
		{
			Framework.ExecuteNetworkCommands();
			FPlatformProcess::Sleep(0.001f);
		}

		// #993: StopTest asserts that the latent queue is empty. Anything still
		// queued here needs frames this handler cannot give it, because the
		// handler owns the game thread for its whole run and the engine loop
		// only advances once it returns. Clear the queue and record the test as
		// abandoned; calling StopTest with commands outstanding is what took
		// the editor down.
		const bool bAbandoned = !Framework.IsLatentCommandQueueEmpty();
		if (bAbandoned)
		{
			Framework.DequeueAllCommands();
		}

		FAutomationTestExecutionInfo ExecInfo;
		const bool bStopReportedPass = Framework.StopTest(ExecInfo);
		const bool bPassed = bStopReportedPass && !bAbandoned;
		++Ran;
		if (bAbandoned) ++Abandoned;
		else if (bPassed) ++Passed;
		else ++Failed;

		// An abandoned test may have left PIE running, and leaving it up would
		// silently change what every later call in this session sees.
		if (bAbandoned && GEditor && (GEditor->PlayWorld != nullptr || GEditor->bIsSimulatingInEditor))
		{
			GEditor->RequestEndPlayMap();
		}

		TSharedPtr<FJsonObject> R = MakeShared<FJsonObject>();
		R->SetStringField(TEXT("test"), DisplayName.IsEmpty() ? TestName : DisplayName);
		R->SetBoolField(TEXT("passed"), bPassed);
		R->SetBoolField(TEXT("abandoned"), bAbandoned);
		if (bAbandoned)
		{
			R->SetStringField(TEXT("abandonedReason"), FString::Printf(
				TEXT("Latent commands were still queued after %.1fs. They need engine frames, which cannot happen while this handler holds the game thread, so the test was abandoned rather than stopped mid-queue (stopping mid-queue asserts and terminates the editor). Run this one from the editor's Automation window, or with -ExecCmds=\"Automation RunTests %s\" at launch."),
				LatentBudgetSeconds, *TestName));
		}
		R->SetNumberField(TEXT("errors"), ExecInfo.GetErrorTotal());
		R->SetNumberField(TEXT("warnings"), ExecInfo.GetWarningTotal());
		if (ExecInfo.GetErrorTotal() > 0)
		{
			TArray<TSharedPtr<FJsonValue>> ErrMsgs;
			for (const FAutomationExecutionEntry& Entry : ExecInfo.GetEntries())
			{
				if (Entry.Event.Type == EAutomationEventType::Error)
				{
					ErrMsgs.Add(MakeShared<FJsonValueString>(Entry.Event.Message));
				}
			}
			R->SetArrayField(TEXT("errorMessages"), ErrMsgs);
		}
		Results.Add(MakeShared<FJsonValueObject>(R));
	}

	const TArray<FString> TempWorldsCleared = MCPSweepAbandonedTempWorlds(DirtyWorldsBefore);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("filter"), NameFilter);
	Result->SetNumberField(TEXT("discovered"), AllTests.Num());
	TArray<TSharedPtr<FJsonValue>> ClearedJson;
	for (const FString& Name : TempWorldsCleared) ClearedJson.Add(MakeShared<FJsonValueString>(Name));
	Result->SetArrayField(TEXT("tempWorldsCleared"), ClearedJson);
	Result->SetNumberField(TEXT("ran"), Ran);
	Result->SetNumberField(TEXT("passed"), Passed);
	Result->SetNumberField(TEXT("failed"), Failed);
	Result->SetNumberField(TEXT("abandoned"), Abandoned);
	Result->SetNumberField(TEXT("latentTimeoutSeconds"), LatentBudgetSeconds);
	if (Abandoned > 0)
	{
		Result->SetStringField(TEXT("warning"), FString::Printf(
			TEXT("%d test(s) were abandoned with latent commands still queued. They need engine frames, and this handler holds the game thread for its whole run, so it cannot supply any. Raising latentTimeoutSeconds helps a test that only polls; a test that starts PIE needs the editor's Automation window or -ExecCmds=\"Automation RunTests <name>\" at launch. Nothing was stopped mid-queue, which is what used to terminate the editor (#993)."),
			Abandoned));
	}
	Result->SetArrayField(TEXT("results"), Results);
	// A filter that matched nothing ran no test code at all. Past that, what a
	// test wrote is the test's business: this handler observes pass/fail, not
	// a diff of the project.
	Result->SetBoolField(TEXT("changed"), Ran > 0);
	// No rollback. A test can spawn actors, write assets, start PIE and leave
	// state behind (an abandoned one demonstrably does), and none of that was
	// captured before the run. Re-running is not an inverse.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("Automation tests run arbitrary engine and project code, nothing was captured before the run, and re-running them is not an inverse. A test that leaves state behind has to clean up after itself; abandoned tests are reported so that case is visible."));
	return MCPResult(Result);
}
