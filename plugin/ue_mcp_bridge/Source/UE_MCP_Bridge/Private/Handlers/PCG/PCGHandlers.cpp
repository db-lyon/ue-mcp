#include "PCGHandlers.h"
#include "PCGHandlers_Internal.h"
#include "PCGEdgeValidation.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerPagination.h"
#include "HandlerAssetCreate.h"
#include "HandlerJsonProperty.h"
#include "Handlers/VolumeHelpers_Internal.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "EditorScriptingUtilities/Public/EditorAssetLibrary.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/TopLevelAssetPath.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "PCGGraph.h"
// PCGGraphInterface.h may not be directly includable in 5.7
#include "PCGComponent.h"
#include "PCGSubsystem.h"
#include "PCGNode.h"
#include "PCGSettings.h"
#include "PCGPin.h"
#include "PCGEdge.h"
#include "PCGVolume.h"
#include "Elements/PCGStaticMeshSpawner.h"
#include "MeshSelectors/PCGMeshSelectorWeighted.h"
#include "InstanceDataPackers/PCGInstanceDataPackerBase.h"
#include "Metadata/PCGAttributePropertySelector.h"
#include "UObject/UObjectIterator.h"
#include "Engine/StaticMesh.h"
#include "Engine/Brush.h"
#include "Components/BrushComponent.h"
#include "Builders/CubeBuilder.h"
#include "BSPOps.h"
#include "Engine/Polys.h"
#include "Model.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "GameFramework/Actor.h"
#include "EdGraph/EdGraphNode.h"
#include "UObject/UnrealType.h"
#include "UObject/PropertyPortFlags.h"
#include "UObject/SoftObjectPtr.h"
#include "ScopedTransaction.h"
#include "Runtime/Launch/Resources/Version.h"
#include <functional>

namespace
{
	// A PCG node type is a UPCGSettings subclass, named any way MCPResolveClass
	// accepts: short name, U-prefixed name, or /Script path.
	static UClass* FindPCGSettingsClass(const FString& ClassName)
	{
		if (ClassName.IsEmpty()) return nullptr;
		return MCPResolveClassOfType(ClassName, UPCGSettings::StaticClass());
	}

	/** Renames a node about to be removed, so the name it held is free before garbage collection. */
	static void MoveNodeNameAside(UPCGNode* Node)
	{
		const FName Aside = MakeUniqueObjectName(Node->GetOuter(), Node->GetClass(), FName(*(Node->GetName() + TEXT("_Removed"))));
		Node->Rename(*Aside.ToString(), nullptr, REN_DontCreateRedirectors | REN_DoNotDirty);
	}

	/**
	 * Gives Node the name Wanted. A removed node still holding it (awaiting garbage collection) is moved aside
	 * first; false when a live node of the graph, or any other object under it, holds the name.
	 */
	static bool ClaimNodeName(UPCGGraph* Graph, UPCGNode* Node, const FString& Wanted)
	{
		if (Node->GetName() == Wanted) return true;
#if UE_MCP_HAS_STATIC_FIND_OBJECT_FLAGS
		UObject* Holder = StaticFindObject(nullptr, Node->GetOuter(), *Wanted, EFindObjectFlags::ExactClass);
#else
		UObject* Holder = StaticFindObject(nullptr, Node->GetOuter(), *Wanted, true);
#endif
		if (Holder)
		{
			UPCGNode* HolderNode = Cast<UPCGNode>(Holder);
			if (!HolderNode || MCPPCG::FindNode(Graph, Wanted) == HolderNode) return false;
			MoveNodeNameAside(HolderNode);
		}
		return Node->Rename(*Wanted, Node->GetOuter(), REN_DontCreateRedirectors | REN_DoNotDirty);
	}

	static void MCPNotifyPCGSettingsChanged(UPCGSettings* Settings, const TArray<FString>& WrittenKeys)
	{
		MCPPCG::NotifySettingsChanged(Settings, WrittenKeys);
	}

	// An instanced subobject (a spawner's mesh selector) belongs to the settings
	// that hold it, so a path to it cannot be handed to another node. Export
	// leaves such properties out, and a settings write refuses a path for one
	// rather than pointing a node at an object another node owns.
	static bool IsInstancedObjectProp(const FProperty* Prop)
	{
		if (!Prop) return false;
		if (Prop->HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance)) return true;
		if (const FArrayProperty* AP = CastField<FArrayProperty>(Prop)) return IsInstancedObjectProp(AP->Inner);
		if (const FSetProperty* SetP = CastField<FSetProperty>(Prop)) return IsInstancedObjectProp(SetP->ElementProp);
		return false;
	}

	// The dotted path of the first string or object Value hands to an instanced
	// object property, walking arrays and struct objects; empty when there is none.
	// An object value would reach the property through the export-text fallback.
	static FString FindInstancedPathWrite(const FProperty* Prop, const TSharedPtr<FJsonValue>& Value, const FString& Path)
	{
		if (!Prop || !Value.IsValid()) return FString();
		if ((Value->Type == EJson::String || Value->Type == EJson::Object)
			&& Prop->HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance)) return Path;
		if (Value->Type == EJson::Array)
		{
			const FProperty* Inner = nullptr;
			if (const FArrayProperty* AP = CastField<FArrayProperty>(Prop)) Inner = AP->Inner;
			else if (const FSetProperty* SetP = CastField<FSetProperty>(Prop)) Inner = SetP->ElementProp;
			const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
			for (int32 i = 0; Inner && i < Items.Num(); ++i)
			{
				const FString Hit = FindInstancedPathWrite(Inner, Items[i], FString::Printf(TEXT("%s[%d]"), *Path, i));
				if (!Hit.IsEmpty()) return Hit;
			}
		}
		else if (const FStructProperty* StructProp = CastField<FStructProperty>(Prop); StructProp && Value->Type == EJson::Object)
		{
			for (const auto& Pair : Value->AsObject()->Values)
			{
				const FString Key(*Pair.Key);
				const FString Hit = FindInstancedPathWrite(StructProp->Struct->FindPropertyByName(FName(*Key)), Pair.Value, Path + TEXT(".") + Key);
				if (!Hit.IsEmpty()) return Hit;
			}
		}
		return FString();
	}

	/** Whether Value is a field object ({AttributeName: "Mesh"}) for an instanced object property, written into the object it holds. */
	static bool IsInstancedFieldObject(const FProperty* Prop, const TSharedPtr<FJsonValue>& Value)
	{
		return Prop && CastField<FObjectProperty>(Prop) && Prop->HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance)
			&& Value.IsValid() && Value->Type == EJson::Object && !Value->AsObject()->HasField(TEXT("instanceClass"));
	}

	/**
	 * Replaces each {Key: {Field: value}} whose Key is an instanced object property (a spawner's MeshSelectorParameters)
	 * with {Key.Field: value}, so the fields land in the subobject the settings own and each is captured and read back
	 * on its own. Nested field objects for a further instanced property are expanded the same way.
	 */
	static void ExpandInstancedFieldObjects(UObject* Settings, TArray<TPair<FString, TSharedPtr<FJsonValue>>>& Props)
	{
		TArray<TPair<FString, TSharedPtr<FJsonValue>>> Out;
		TArray<TPair<FString, TSharedPtr<FJsonValue>>> Pending = MoveTemp(Props);
		for (int32 i = 0; i < Pending.Num(); ++i)
		{
			FProperty* Leaf = nullptr;
			void* Addr = nullptr;
			UObject* Owner = nullptr;
			FString Err;
			const bool bResolved = MCPJsonProperty::ResolveDottedPath(Settings, Pending[i].Key, Leaf, Addr, Owner, Err);
			if (!bResolved || !IsInstancedFieldObject(Leaf, Pending[i].Value))
			{
				Out.Add(Pending[i]);
				continue;
			}
			const FString Prefix = Pending[i].Key + TEXT(".");
			const TSharedPtr<FJsonObject> Fields = Pending[i].Value->AsObject();
			for (const auto& Field : Fields->Values) Pending.Emplace(Prefix + FString(*Field.Key), Field.Value);
		}
		Props = MoveTemp(Out);
	}

	/**
	 * For a dotted key that did not resolve through an instanced subobject, the subobject's class and the property
	 * that selects it (MeshSelectorParameters follows MeshSelectorType), else empty.
	 */
	static FString InstancedPathHint(UObject* Settings, const FString& Key)
	{
		int32 Dot = INDEX_NONE;
		if (!Key.FindChar(TEXT('.'), Dot)) return FString();
		const FString Head = Key.Left(Dot);
		const FObjectProperty* Prop = CastField<FObjectProperty>(MCPJsonProperty::FindMemberProperty(Settings->GetClass(), Head));
		if (!Prop || !Prop->HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance)) return FString();
		const UObject* Held = Prop->GetObjectPropertyValue_InContainer(Settings);
		FString Hint = FString::Printf(TEXT(" '%s' holds %s."), *Prop->GetName(), Held ? *FString::Printf(TEXT("a %s"), *Held->GetClass()->GetName()) : TEXT("nothing"));
		FString TypeName = Prop->GetName();
		if (TypeName.RemoveFromEnd(TEXT("Parameters")) && Settings->GetClass()->FindPropertyByName(FName(*(TypeName + TEXT("Type")))))
		{
			Hint += FString::Printf(TEXT(" Its class follows %sType: write that in the same call to switch it."), *TypeName);
		}
		return Hint;
	}

	// The refusal for one {Key: Value} setting written to Target, or empty when
	// it hands no path to an instanced object property. Resolves only; writes nothing.
	static FString InstancedPathRefusal(UObject* Target, const FString& NodeName, const FString& Key, const TSharedPtr<FJsonValue>& Value)
	{
		FProperty* LeafProp = nullptr;
		void* LeafAddr = nullptr;
		UObject* LeafOwner = nullptr;
		FString ResolveErr;
		if (!MCPJsonProperty::ResolveDottedPath(Target, Key, LeafProp, LeafAddr, LeafOwner, ResolveErr)) return FString();
		// A field object is written into the subobject the settings own, not handed a path.
		if (IsInstancedFieldObject(LeafProp, Value)) return FString();
		const FString Hit = FindInstancedPathWrite(LeafProp, Value, Key);
		if (Hit.IsEmpty()) return FString();
		return FString::Printf(
			TEXT("node '%s' setting '%s': '%s' is an instanced subobject owned by its settings and cannot be set from a path. Omit it, or write its fields with a dotted key such as '%s.<Field>'."),
			*NodeName, *Key, *Hit, *Hit);
	}

	static TSharedPtr<FJsonValue> InstancedPathRefusalError(const FString& AssetPath, const TArray<TSharedPtr<FJsonValue>>& Refusals)
	{
		TSharedPtr<FJsonObject> Err = MCPErrorObject(FString::Printf(
			TEXT("Refused %d instanced-object path value(s); see warnings. Nothing was changed."), Refusals.Num()));
		Err->SetStringField(TEXT("reason"), TEXT("instanced_reference_path"));
		Err->SetStringField(TEXT("assetPath"), AssetPath);
		Err->SetArrayField(TEXT("warnings"), Refusals);
		return MakeShared<FJsonValueObject>(Err);
	}

	// A Static Mesh Spawner's MeshSelectorParameters and InstanceDataPackerParameters
	// are instanced subobjects that must be of the class their *Type property
	// names and belong to these settings. A plain property write of the type, or
	// a path that pointed them at another node's object, leaves them stale; this
	// recreates them through the engine setters. Adds the name of each one it
	// recreated to OutRecreated. No-op on any other settings class.
	static void RepairSpawnerInstancedParams(UPCGSettings* Settings, TArray<FString>& OutRecreated)
	{
		UPCGStaticMeshSpawnerSettings* S = Cast<UPCGStaticMeshSpawnerSettings>(Settings);
		if (!S) return;
		auto IsStale = [S](const UObject* Obj, const UClass* Type)
		{
			return Type ? (!Obj || Obj->GetClass() != Type || Obj->GetOuter() != S) : Obj != nullptr;
		};

		if (IsStale(S->MeshSelectorParameters.Get(), S->MeshSelectorType.Get()))
		{
			const TSubclassOf<UPCGMeshSelectorBase> Type = S->MeshSelectorType;
			// Never hand another node's selector to the engine to discard.
			if (S->MeshSelectorParameters && S->MeshSelectorParameters->GetOuter() != S) S->MeshSelectorParameters = nullptr;
			if (Type)
			{
				// SetMeshSelectorType returns early when the type is unchanged,
				// which it is after a plain write of MeshSelectorType.
				S->MeshSelectorType = nullptr;
				S->SetMeshSelectorType(Type);
			}
			else
			{
				S->MeshSelectorParameters = nullptr;
			}
			OutRecreated.AddUnique(TEXT("MeshSelectorParameters"));
		}

		if (IsStale(S->InstanceDataPackerParameters.Get(), S->InstanceDataPackerType.Get()))
		{
			const TSubclassOf<UPCGInstanceDataPackerBase> Type = S->InstanceDataPackerType;
			if (S->InstanceDataPackerParameters && S->InstanceDataPackerParameters->GetOuter() != S) S->InstanceDataPackerParameters = nullptr;
			if (Type)
			{
				S->InstanceDataPackerType = nullptr;
				S->SetInstancePackerType(Type);
			}
			else
			{
				S->InstanceDataPackerParameters = nullptr;
			}
			OutRecreated.AddUnique(TEXT("InstanceDataPackerParameters"));
		}
	}

	// FPCGAttributePropertySelector and its Input/Output subclasses, matched by name so no struct export is assumed.
	static bool IsPCGSelectorStruct(const UStruct* Struct)
	{
		for (const UStruct* S = Struct; S; S = S->GetSuperStruct())
		{
			if (S->GetFName() == FName(TEXT("PCGAttributePropertySelector"))) return true;
		}
		return false;
	}

	static const FStructProperty* AsSelectorProp(const FProperty* Prop)
	{
		const FStructProperty* SP = CastField<FStructProperty>(Prop);
		return SP && IsPCGSelectorStruct(SP->Struct) ? SP : nullptr;
	}

	/** The selector at Addr in editor syntax: "$Position.Z", "@Last", "MyAttr". */
	static FString PCGSelectorText(const void* Addr)
	{
		return static_cast<const FPCGAttributePropertySelector*>(Addr)->GetDisplayText().ToString();
	}

	/**
	 * Writes Value over the whole selector at Addr (#1275, #1298). A string in editor syntax goes through the
	 * selector's own parser; an object starts from a default selector, so a field it leaves out (ExtraNames) is
	 * reset rather than kept. Export text ("PCGBegin(...)PCGEnd" or "(...)") imports as any other struct text.
	 */
	static bool SetPCGSelectorFromJson(const FStructProperty* Prop, void* Addr, const TSharedPtr<FJsonValue>& Value, FString& OutError)
	{
		UScriptStruct* Struct = Prop->Struct;
		FString Text;
		const bool bString = Value.IsValid() && Value->TryGetString(Text);
		Text.TrimStartAndEndInline();
		const bool bEditorSyntax = bString && !Text.StartsWith(TEXT("PCGBegin")) && !Text.StartsWith(TEXT("("));
		const bool bObject = Value.IsValid() && Value->Type == EJson::Object;
		if (!bEditorSyntax && !bObject)
		{
			return MCPJsonProperty::SetJsonOnProperty(const_cast<FStructProperty*>(Prop), Addr, Value, OutError);
		}
		TArray<uint8> Scratch;
		Scratch.SetNumZeroed(Struct->GetStructureSize());
		Struct->InitializeStruct(Scratch.GetData());
		bool bOk = true;
		if (bEditorSyntax)
		{
			// Update reports a change, not a parse: the text the struct already defaults to (@Last on an input
			// selector) returns false, so a selector that now reads as written also counts.
			FPCGAttributePropertySelector* Selector = static_cast<FPCGAttributePropertySelector*>(static_cast<void*>(Scratch.GetData()));
			bOk = Selector->Update(Text) || PCGSelectorText(Selector) == Text;
			if (!bOk) OutError = FString::Printf(TEXT("'%s' is not a selector the PCG editor accepts (MyAttr, $Density, @Last, $Position.Z)"), *Text);
		}
		else
		{
			bOk = MCPJsonProperty::SetJsonOnProperty(const_cast<FStructProperty*>(Prop), Scratch.GetData(), Value, OutError);
		}
		if (bOk) Struct->CopyScriptStruct(Addr, Scratch.GetData());
		Struct->DestroyStruct(Scratch.GetData());
		return bOk;
	}

	/** {key: "$Position.Z"} for each written key that lands on a selector, so a merge or reset is visible. */
	static TSharedPtr<FJsonObject> ResolvedSelectors(UObject* Settings, const TArray<FString>& Keys)
	{
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		for (const FString& Key : Keys)
		{
			FProperty* Leaf = nullptr;
			void* Addr = nullptr;
			UObject* Owner = nullptr;
			FString Err;
			if (!MCPJsonProperty::ResolveDottedPath(Settings, Key, Leaf, Addr, Owner, Err) || !Addr) continue;
			if (AsSelectorProp(Leaf))
			{
				Out->SetStringField(Key, PCGSelectorText(Addr));
			}
			else if (const FArrayProperty* AP = CastField<FArrayProperty>(Leaf); AP && AsSelectorProp(AP->Inner))
			{
				TArray<TSharedPtr<FJsonValue>> Items;
				FScriptArrayHelper Helper(AP, Addr);
				for (int32 i = 0; i < Helper.Num(); ++i) Items.Add(MakeShared<FJsonValueString>(PCGSelectorText(Helper.GetRawPtr(i))));
				Out->SetArrayField(Key, Items);
			}
		}
		return Out;
	}

	/** Whether Value writes a selector anywhere under Prop: the selector itself, an array of them, or a struct object holding one. */
	static bool WritesPCGSelector(const FProperty* Prop, const TSharedPtr<FJsonValue>& Value)
	{
		if (!Prop || !Value.IsValid()) return false;
		if (AsSelectorProp(Prop)) return true;
		if (const FArrayProperty* AP = CastField<FArrayProperty>(Prop))
		{
			if (Value->Type != EJson::Array) return false;
			for (const TSharedPtr<FJsonValue>& Item : Value->AsArray())
			{
				if (WritesPCGSelector(AP->Inner, Item)) return true;
			}
			return false;
		}
		const FStructProperty* SP = CastField<FStructProperty>(Prop);
		if (!SP || Value->Type != EJson::Object) return false;
		for (const auto& Pair : Value->AsObject()->Values)
		{
			if (WritesPCGSelector(SP->Struct->FindPropertyByName(FName(*Pair.Key)), Pair.Value)) return true;
		}
		return false;
	}

	/**
	 * The settings write every PCG handler uses: SetDottedPropertyFromJson, except that selectors (alone, in an
	 * array, or inside a struct object) are written whole through SetPCGSelectorFromJson.
	 */
	static bool SetPCGSettingFromJson(UObject* Settings, const FString& Key, const TSharedPtr<FJsonValue>& Value, FString& OutError)
	{
		FProperty* Leaf = nullptr;
		void* LeafAddr = nullptr;
		UObject* LeafOwner = nullptr;
		FString ResolveErr;
		const bool bResolved = MCPJsonProperty::ResolveDottedPath(Settings, Key, Leaf, LeafAddr, LeafOwner, ResolveErr) && Leaf && LeafAddr;
		// A dotted path may write into a subobject these settings own, never into one another object owns.
		if (bResolved && LeafOwner && LeafOwner != Settings && !LeafOwner->IsIn(Settings))
		{
			OutError = FString::Printf(TEXT("'%s' is inside %s, which these settings do not own, so it is not written"), *Key, *LeafOwner->GetPathName());
			return false;
		}
		if (!bResolved || !WritesPCGSelector(Leaf, Value))
		{
			const bool bOk = MCPJsonProperty::SetDottedPropertyFromJson(Settings, Key, Value, OutError);
			if (!bOk) OutError += InstancedPathHint(Settings, Key);
			return bOk;
		}
		if (const FStructProperty* Selector = AsSelectorProp(Leaf)) return SetPCGSelectorFromJson(Selector, LeafAddr, Value, OutError);
		if (const FArrayProperty* AP = CastField<FArrayProperty>(Leaf))
		{
			// The array becomes exactly the items given, each written from a default element.
			const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
			{
				FScriptArrayHelper Helper(AP, LeafAddr);
				Helper.EmptyValues();
				Helper.AddValues(Items.Num());
			}
			for (int32 i = 0; i < Items.Num(); ++i)
			{
				FString ItemErr;
				const bool bItemOk = AsSelectorProp(AP->Inner)
					? SetPCGSelectorFromJson(AsSelectorProp(AP->Inner), FScriptArrayHelper(AP, LeafAddr).GetRawPtr(i), Items[i], ItemErr)
					: SetPCGSettingFromJson(Settings, FString::Printf(TEXT("%s[%d]"), *Key, i), Items[i], ItemErr);
				if (!bItemOk)
				{
					OutError = FString::Printf(TEXT("[%d]: %s"), i, *ItemErr);
					return false;
				}
			}
			return true;
		}
		// A struct object holding a selector: each field is written on its own, the same merge a struct object gets.
		TArray<FString> Problems;
		for (const auto& Pair : Value->AsObject()->Values)
		{
			FString FieldErr;
			if (!SetPCGSettingFromJson(Settings, Key + TEXT(".") + FString(*Pair.Key), Pair.Value, FieldErr)) Problems.Add(FieldErr);
		}
		OutError = FString::Join(Problems, TEXT("; "));
		return Problems.Num() == 0;
	}

	/**
	 * The stored value of Key as export text (#1299). For struct text, also whether the same text imported into a
	 * default value reads differently: struct import keeps fields the text leaves out, so a difference means old values survived.
	 */
	static bool ReadBackSetting(UObject* Settings, const FString& Key, const TSharedPtr<FJsonValue>& Requested, FString& OutStored, bool& bOutMerged)
	{
		bOutMerged = false;
		FProperty* Leaf = nullptr;
		void* Addr = nullptr;
		UObject* Owner = nullptr;
		FString Err;
		if (!MCPJsonProperty::ResolveDottedPath(Settings, Key, Leaf, Addr, Owner, Err) || !Leaf || !Addr) return false;
		Leaf->ExportTextItem_Direct(OutStored, Addr, nullptr, Owner, PPF_None);
		FString Text;
		if (!CastField<FStructProperty>(Leaf) || AsSelectorProp(Leaf) || !Requested.IsValid() || !Requested->TryGetString(Text)) return true;
		void* Scratch = FMemory::Malloc(Leaf->GetSize(), Leaf->GetMinAlignment());
		Leaf->InitializeValue(Scratch);
		if (Leaf->ImportText_Direct(*Text, Scratch, Owner, PPF_None))
		{
			FString Fresh;
			Leaf->ExportTextItem_Direct(Fresh, Scratch, nullptr, Owner, PPF_None);
			bOutMerged = Fresh != OutStored;
		}
		Leaf->DestroyValue(Scratch);
		FMemory::Free(Scratch);
		return true;
	}

	static bool IsSpawnerInstancedTypeKey(const FString& Key)
	{
		const FName Name(*Key);
		return Name == GET_MEMBER_NAME_CHECKED(UPCGStaticMeshSpawnerSettings, MeshSelectorType)
			|| Name == GET_MEMBER_NAME_CHECKED(UPCGStaticMeshSpawnerSettings, InstanceDataPackerType);
	}

	static void FinishPCGSettingWrite(UPCGSettings* Settings, const FString& Key,
		TArray<FString>& Recreated, TArray<FString>& DeferredKeys)
	{
		// Repair ownership before the engine's notification can discard an old instance.
		RepairSpawnerInstancedParams(Settings, Recreated);
		if (Settings->IsA<UPCGStaticMeshSpawnerSettings>() && IsSpawnerInstancedTypeKey(Key))
		{
			// The type event recreates the instance even on a same-type write. Deliver it
			// before dotted fields, and do not deliver it again after those fields land.
			MCPNotifyPCGSettingsChanged(Settings, {Key});
			Recreated.AddUnique(FName(*Key) == GET_MEMBER_NAME_CHECKED(UPCGStaticMeshSpawnerSettings, MeshSelectorType)
				? TEXT("MeshSelectorParameters") : TEXT("InstanceDataPackerParameters"));
		}
		else
		{
			DeferredKeys.Add(Key);
		}
	}

	// Per-component record of the last run execute_pcg_graph or
	// force_regenerate_pcg started, so a caller can poll until its run id
	// finishes. Game thread only: the handlers and PCG's completion delegates
	// both run there.
	struct FPCGRunRecord
	{
		int64 Id = 0;
		FString State;
		FDateTime StartedUtc;
		FDateTime FinishedUtc;
		bool bBound = false;
		// The run settled as not_started, then the component started or finished a generation shortly after:
		// Generate deferred its start, so the run is that generation.
		bool bDeferredStart = false;
		// Every generation that ended once observed, whoever started it (#1365).
		int64 FinishCount = 0;
		FString LastFinishState;
		FDateTime LastFinishUtc;
	};

	static TMap<TWeakObjectPtr<UPCGComponent>, FPCGRunRecord>& PCGRuns()
	{
		static TMap<TWeakObjectPtr<UPCGComponent>, FPCGRunRecord> Runs;
		return Runs;
	}

	struct FPCGLocalComponentCounts
	{
		bool bKnown = false;
		int32 Count = 0;
		int32 Generating = 0;
	};

	static FPCGLocalComponentCounts CountPCGLocalComponents(UPCGComponent* Comp)
	{
		FPCGLocalComponentCounts Out;
#if UE_MCP_HAS_PCG_LOCAL_COMPONENT_QUERY
		UPCGSubsystem* Subsystem = (Comp && Comp->IsPartitioned()) ? UPCGSubsystem::GetInstance(Comp->GetWorld()) : nullptr;
		if (!Subsystem) return Out;
		Out.bKnown = true;
		Subsystem->ForAllRegisteredLocalComponents(Comp, [&Out](auto* Local)
		{
			++Out.Count;
			if (Local && Local->IsGenerating()) ++Out.Generating;
		});
#endif
		return Out;
	}

	static bool PCGComponentBusy(UPCGComponent* Comp)
	{
		return Comp->IsGenerating() || Comp->IsCleaningUp() || CountPCGLocalComponents(Comp).Generating > 0;
	}

	/** How long after settling as not_started a run still claims a generation the component starts or finishes. */
	constexpr double PCGDeferredStartWindowSeconds = 30.0;

	/** Whether Run settled as not_started recently enough that a generation now is the one its Generate deferred. */
	static bool PCGRunAwaitsDeferredStart(const FPCGRunRecord& Run)
	{
		return Run.State == TEXT("not_started")
			&& (FDateTime::UtcNow() - Run.FinishedUtc).GetTotalSeconds() <= PCGDeferredStartWindowSeconds;
	}

	static void StartObservedPCGRun(UPCGComponent* Comp)
	{
		FPCGRunRecord* Run = PCGRuns().Find(TWeakObjectPtr<UPCGComponent>(Comp));
		if (!Comp || !Run || !PCGRunAwaitsDeferredStart(*Run)) return;
		Run->State = TEXT("generating");
		Run->FinishedUtc = FDateTime();
		Run->bDeferredStart = true;
	}

	static void FinishPCGRun(UPCGComponent* Comp, const FString& State)
	{
		FPCGRunRecord* Run = PCGRuns().Find(TWeakObjectPtr<UPCGComponent>(Comp));
		if (!Comp || !Run) return;
		if (!(State == TEXT("cleaned") && Comp->IsGenerating()))
		{
			++Run->FinishCount;
			Run->LastFinishState = State;
			Run->LastFinishUtc = FDateTime::UtcNow();
		}
		// A deferred generation that finished without its start being observed is still this run's.
		if (State != TEXT("cleaned") && PCGRunAwaitsDeferredStart(*Run))
		{
			Run->State = State;
			Run->FinishedUtc = FDateTime::UtcNow();
			Run->bDeferredStart = true;
			return;
		}
		if (Run->State != TEXT("generating")) return;
		// force_regenerate_pcg queues a cleanup ahead of its Generate; that
		// cleanup finishing while the new run is in flight has not ended the run.
		if (State == TEXT("cleaned") && Comp->IsGenerating()) return;
		Run->State = State;
		Run->FinishedUtc = FDateTime::UtcNow();
	}

	/** The component's record, with its completion delegates bound, so generations anything starts are counted. */
	static FPCGRunRecord& ObservePCGComponent(UPCGComponent* Comp)
	{
		for (auto It = PCGRuns().CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
		FPCGRunRecord& Run = PCGRuns().FindOrAdd(TWeakObjectPtr<UPCGComponent>(Comp));
		if (!Run.bBound)
		{
			// Bound once per component, weakly on the component itself.
			// ponytail: never unbound; ends if the bridge module can unload while components live.
			Comp->OnPCGGraphStartGeneratingDelegate.AddWeakLambda(Comp, [](UPCGComponent* C) { StartObservedPCGRun(C); });
			Comp->OnPCGGraphGeneratedDelegate.AddWeakLambda(Comp, [](UPCGComponent* C) { FinishPCGRun(C, TEXT("generated")); });
			Comp->OnPCGGraphCancelledDelegate.AddWeakLambda(Comp, [](UPCGComponent* C) { FinishPCGRun(C, TEXT("cancelled")); });
			Comp->OnPCGGraphCleanedDelegate.AddWeakLambda(Comp, [](UPCGComponent* C) { FinishPCGRun(C, TEXT("cleaned")); });
			Run.bBound = true;
		}
		return Run;
	}

	// Call immediately before Generate(). Returns the new run id.
	static int64 StartPCGRun(UPCGComponent* Comp)
	{
		static int64 LastRunId = 0;
		FPCGRunRecord& Run = ObservePCGComponent(Comp);
		Run.Id = ++LastRunId;
		Run.State = TEXT("generating");
		Run.StartedUtc = FDateTime::UtcNow();
		Run.FinishedUtc = FDateTime();
		Run.bDeferredStart = false;
		return Run.Id;
	}

	// Call immediately after Generate(). A Generate with nothing to do schedules
	// no task, so no delegate would ever end the run: close it as not_started.
	static void SettlePCGRunStart(UPCGComponent* Comp)
	{
		FPCGRunRecord* Run = PCGRuns().Find(TWeakObjectPtr<UPCGComponent>(Comp));
		if (!Run || Run->State != TEXT("generating") || PCGComponentBusy(Comp)) return;
		Run->State = TEXT("not_started");
		Run->FinishedUtc = FDateTime::UtcNow();
	}

	static TSharedPtr<FJsonValue> PCGRunJson(UPCGComponent* Comp)
	{
		const FPCGRunRecord* Run = PCGRuns().Find(TWeakObjectPtr<UPCGComponent>(Comp));
		if (!Run || Run->Id == 0) return MakeShared<FJsonValueNull>();
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("id"), (double)Run->Id);
		Obj->SetStringField(TEXT("state"), Run->State);
		Obj->SetStringField(TEXT("startedUtc"), Run->StartedUtc.ToIso8601());
		if (Run->State == TEXT("generating")) Obj->SetField(TEXT("finishedUtc"), MakeShared<FJsonValueNull>());
		else Obj->SetStringField(TEXT("finishedUtc"), Run->FinishedUtc.ToIso8601());
		if (Run->bDeferredStart) Obj->SetBoolField(TEXT("deferredStart"), true);
		if (Run->State == TEXT("not_started"))
		{
			// Generate had nothing to start; say what the component already holds.
			Obj->SetBoolField(TEXT("componentGenerated"), Comp->bGenerated);
			if (Run->FinishCount > 0)
			{
				Obj->SetStringField(TEXT("lastFinishState"), Run->LastFinishState);
				Obj->SetStringField(TEXT("lastFinishUtc"), Run->LastFinishUtc.ToIso8601());
			}
		}
		return MakeShared<FJsonValueObject>(Obj);
	}

	// Refusal for a run requested while the component is still busy, so two
	// runs never overlap on one component.
	static TSharedPtr<FJsonValue> PCGGenerationInProgressError(UPCGComponent* Comp, const FString& ActorLabel)
	{
		TSharedPtr<FJsonObject> Obj = MCPErrorObject(FString::Printf(
			TEXT("generation_in_progress: the PCG component on '%s' is still generating or cleaning up. Nothing was started; poll get_pcg_component_details until lastRun finishes, then retry."),
			*ActorLabel));
		Obj->SetStringField(TEXT("reason"), TEXT("generation_in_progress"));
		Obj->SetBoolField(TEXT("isGenerating"), Comp->IsGenerating());
		Obj->SetBoolField(TEXT("isCleaningUp"), Comp->IsCleaningUp());
		Obj->SetField(TEXT("lastRun"), PCGRunJson(Comp));
		return MakeShared<FJsonValueObject>(Obj);
	}

	// #213: structured property serializer used by export_pcg_graph. Emits every
	// editable property recursively as JSON so the result round-trips through
	// MCPJsonProperty::SetDottedPropertyFromJson on import. Mirrors the lambda in
	// ReadPCGNodeSettings (#214/#215) but kept as a standalone function so both
	// callers can share it without rebuilding the closure each call.
	static TSharedPtr<FJsonValue> SerializePropForExport(FProperty* Prop, const void* Addr)
	{
		if (!Prop || !Addr) return MakeShared<FJsonValueNull>();

		// A selector exports in editor syntax ("$Position.Z"), which import parses back whole, ExtraNames included (#1267).
		if (AsSelectorProp(Prop)) return MakeShared<FJsonValueString>(PCGSelectorText(Addr));
		if (FStructProperty* SP = CastField<FStructProperty>(Prop))
		{
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			for (TFieldIterator<FProperty> It(SP->Struct); It; ++It)
			{
				FProperty* Inner = *It;
				if (!Inner || IsInstancedObjectProp(Inner)) continue;
				const void* InnerAddr = Inner->ContainerPtrToValuePtr<void>(Addr);
				Obj->SetField(Inner->GetName(), SerializePropForExport(Inner, InnerAddr));
			}
			return MakeShared<FJsonValueObject>(Obj);
		}
		if (FArrayProperty* AP = CastField<FArrayProperty>(Prop))
		{
			TArray<TSharedPtr<FJsonValue>> Items;
			FScriptArrayHelper H(AP, Addr);
			for (int32 i = 0; i < H.Num(); ++i)
			{
				Items.Add(SerializePropForExport(AP->Inner, H.GetRawPtr(i)));
			}
			return MakeShared<FJsonValueArray>(Items);
		}
		if (FBoolProperty* BP = CastField<FBoolProperty>(Prop))
		{
			return MakeShared<FJsonValueBoolean>(BP->GetPropertyValue(Addr));
		}
		if (FNumericProperty* NP = CastField<FNumericProperty>(Prop))
		{
			if (NP->IsFloatingPoint())
			{
				return MakeShared<FJsonValueNumber>(NP->GetFloatingPointPropertyValue(Addr));
			}
			return MakeShared<FJsonValueNumber>((double)NP->GetSignedIntPropertyValue(Addr));
		}
		if (FObjectProperty* OP = CastField<FObjectProperty>(Prop))
		{
			UObject* Ref = OP->GetObjectPropertyValue(Addr);
			return MakeShared<FJsonValueString>(Ref ? Ref->GetPathName() : TEXT(""));
		}
		FString Out;
		Prop->ExportTextItem_Direct(Out, Addr, nullptr, nullptr, PPF_None);
		return MakeShared<FJsonValueString>(Out);
	}
}

void FPCGHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	// Reports parameters its handlers never read (#1057).
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("pcg"));

	// #1057: a handler registered with a spec declares its parameters here and
	// nowhere else; the TS surface is generated from a recording of these.
	// create_pcg_graph and add_pcg_volume are contract-exempt: their values
	// would create a graph or spawn a volume before anything failed.
	using EType = EMCPParamType;
	auto GraphPath = []()
	{
		return MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("PCGGraph asset path")).Alias(TEXT("path"));
	};
	auto SourceNode = []()
	{
		return MCPParam::Required(TEXT("sourceNode"), EType::String, TEXT("Node the edge leaves")).Alias(TEXT("sourceNodeName"));
	};
	auto TargetNode = []()
	{
		return MCPParam::Required(TEXT("targetNode"), EType::String, TEXT("Node the edge enters")).Alias(TEXT("targetNodeName"));
	};
	// The component actions name their actor one way or the other, never both.
	const FMCPParamSpec SpecActorLabel = MCPSharedParam::ActorLabel().Describe(TEXT("Editor label of the actor holding the PCG component; a label naming several actors is refused"));
	const FMCPParamSpec SpecActorPath = MCPSharedParam::ActorPath();
	const FMCPSpecRules ActorChoice = MCPSpec::ExactlyOne({ { TEXT("actorLabel") }, { TEXT("actorPath") } });

	Registry.RegisterHandler(TEXT("list_pcg_graphs"), &ListPCGGraphs, {
		MCPParam::Optional(TEXT("cursor"), EType::String, TEXT("Resume a paged read: pass back the 'nextCursor' from the previous page, unmodified")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Rows to return on this page (default 200, max 2000)")),
	});
	Registry.RegisterHandler(TEXT("get_pcg_components"), &GetPCGComponents, TArray<FMCPParamSpec>());
	Registry.RegisterHandler(TEXT("create_pcg_graph"), &CreatePCGGraph, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Graph asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Folder for the new graph (default /Game/PCG)")).Alias(TEXT("path")),
		MCPSharedParam::OnConflict().Describe(TEXT("When the graph exists: skip (default, report it) | error")),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a graph under the contract values; nothing it reads fails first")));
	Registry.RegisterHandler(TEXT("read_pcg_graph"), &ReadPCGGraph, {
		GraphPath(),
	});
	Registry.RegisterHandler(TEXT("add_pcg_node"), &AddPCGNode, {
		GraphPath(),
		MCPParam::Required(TEXT("nodeType"), EType::String, TEXT("PCG settings class of the node to add")),
		MCPParam::Optional(TEXT("posX"), EType::Number, TEXT("Graph editor X position for the new node")),
		MCPParam::Optional(TEXT("posY"), EType::Number, TEXT("Graph editor Y position for the new node")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Engine name for the node (default: engine-assigned). An existing node of the same class with this name is reported as existed; another class is refused")),
	});
	Registry.RegisterHandler(TEXT("connect_pcg_nodes"), &ConnectPCGNodes, {
		GraphPath(),
		SourceNode(),
		MCPParam::Optional(TEXT("sourcePin"), EType::String, TEXT("Output pin label. connect_nodes defaults to the first output pin, disconnect_nodes to any")).Alias(TEXT("sourcePinLabel")),
		TargetNode(),
		MCPParam::Optional(TEXT("targetPin"), EType::String, TEXT("Input pin label. connect_nodes defaults to the first input pin, disconnect_nodes to any")).Alias(TEXT("targetPinLabel")),
	});
	Registry.RegisterHandler(TEXT("disconnect_pcg_nodes"), &DisconnectPCGNodes, {
		GraphPath(),
		SourceNode(),
		TargetNode(),
		MCPParam::Optional(TEXT("sourcePin"), EType::String, TEXT("Output pin label. connect_nodes defaults to the first output pin, disconnect_nodes to any")).Alias(TEXT("sourcePinLabel")),
		MCPParam::Optional(TEXT("targetPin"), EType::String, TEXT("Input pin label. connect_nodes defaults to the first input pin, disconnect_nodes to any")).Alias(TEXT("targetPinLabel")),
	});
	// #1828: Custom HLSL node source and UPCGGraph::ValidateEdge.
	RegisterCustomHLSLHandlers(Registry);
	Registry.RegisterHandler(TEXT("remove_pcg_node"), &RemovePCGNode, {
		GraphPath(),
		MCPParam::Required(TEXT("nodeName"), EType::String, TEXT("Engine name of the node, as read_graph reports it")),
	});
	// Called once per branch by the contract test: a settings object, then the
	// single-property pair. Either way the graph load fails first.
	Registry.RegisterHandler(TEXT("set_pcg_node_settings"), &SetPCGNodeSettings, {
		GraphPath(),
		MCPParam::Required(TEXT("nodeName"), EType::String, TEXT("Engine name of the node, as read_graph reports it")),
		MCPParam::Optional(TEXT("settings"), EType::Object, TEXT("{propertyPath: value}; dotted paths and nested structs supported")),
		MCPParam::Optional(TEXT("propertyName"), EType::String, TEXT("One property to write instead of a settings object")),
		MCPParam::Optional(TEXT("propertyValue"), EType::String, TEXT("The value for propertyName, as UE export text")),
	}, MCPSpec::ExactlyOne({ { TEXT("settings") }, { TEXT("propertyName"), TEXT("propertyValue") } }));
	// #1365: wait and timeoutSeconds are honoured by the MCP server, which polls get_pcg_generation_state.
	const FMCPParamSpec SpecWait = MCPParam::Optional(TEXT("wait"), EType::Boolean, TEXT("Return only once this run finishes (default false); the result gains wait {state, durationMs}")).Default(false);
	const FMCPParamSpec SpecWaitTimeout = MCPParam::Optional(TEXT("timeoutSeconds"), EType::Number, TEXT("Longest wait in seconds (default 600)")).Min(0).Default(600.0);
	Registry.RegisterHandler(TEXT("execute_pcg_graph"), &ExecutePCGGraph, {
		SpecActorLabel, SpecActorPath,
		MCPParam::Optional(TEXT("seed"), EType::Integer, TEXT("Write the component's Seed before generating; the old one is reported as previousSeed")),
		SpecWait, SpecWaitTimeout,
	}, ActorChoice);
	Registry.RegisterHandler(TEXT("add_pcg_volume"), &SpawnPCGVolume, {
		MCPParam::Optional(TEXT("graphPath"), EType::String, TEXT("PCGGraph to assign to the volume's component")),
		MCPParam::Optional(TEXT("location"), EType::Vec3, TEXT("World location {x,y,z} (default origin); wins over transform.location")),
		MCPParam::Optional(TEXT("transform"), EType::Object, TEXT("Actor transform; scale multiplies the extent")).WithFields({
			MCPParam::OptionalField(TEXT("location"), EType::Vec3, TEXT("World location")),
			MCPParam::OptionalField(TEXT("rotation"), EType::Rotator, TEXT("World rotation")),
			MCPParam::OptionalField(TEXT("scale"), EType::Vec3, TEXT("Actor scale (default 1)")),
			MCPParam::OptionalField(TEXT("scale3D"), EType::Vec3, TEXT("Same as scale")),
		}),
		MCPParam::Optional(TEXT("extent"), EType::Vec3, TEXT("Half-size of the volume box {x,y,z} before scale (default 500 on each axis)")),
		MCPParam::Optional(TEXT("label"), EType::String, TEXT("Editor label. Also the idempotency key: an existing actor with this label is reported rather than duplicated")),
		MCPSharedParam::OnConflict().Describe(TEXT("When the label exists: skip (default, report it) | error")),
	}, MCPSpec::ContractExempt(TEXT("Spawns a volume under the contract values; nothing it reads fails first")));
	Registry.RegisterHandler(TEXT("read_pcg_node_settings"), &ReadPCGNodeSettings, {
		GraphPath(),
		MCPParam::Required(TEXT("nodeName"), EType::String, TEXT("Engine name of the node, as read_graph reports it")),
	});
	Registry.RegisterHandler(TEXT("get_pcg_component_details"), &GetPCGComponentDetails, {
		SpecActorLabel, SpecActorPath,
	}, ActorChoice);
	Registry.RegisterHandler(TEXT("set_static_mesh_spawner_meshes"), &SetStaticMeshSpawnerMeshes, {
		GraphPath(),
		MCPParam::Required(TEXT("nodeName"), EType::String, TEXT("Engine name of the node, as read_graph reports it")),
		MCPParam::Required(TEXT("entries"), EType::Array, TEXT("Weighted mesh entries")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("mesh"), EType::String, TEXT("StaticMesh, package or object path; an entry without one is skipped, and one that does not load refuses the call")),
			MCPParam::OptionalField(TEXT("weight"), EType::Number, TEXT("Relative pick weight (default 1), truncated to a whole number")),
		}),
		MCPParam::Optional(TEXT("replace"), EType::Boolean, TEXT("Overwrite existing MeshEntries (default true)")),
	});
	// #146: force_regenerate / cleanup / toggle_graph on PCG components
	Registry.RegisterHandler(TEXT("force_regenerate_pcg"), &ForceRegeneratePCG, {
		SpecActorLabel, SpecActorPath,
		SpecWait, SpecWaitTimeout,
	}, ActorChoice);
	Registry.RegisterHandler(TEXT("get_pcg_generation_state"), &GetPCGGenerationState, {
		SpecActorLabel, SpecActorPath,
		MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("This PCG component (default: the actor's first, the one execute regenerates)")),
	}, ActorChoice);
	Registry.RegisterHandler(TEXT("cleanup_pcg"), &CleanupPCG, {
		SpecActorLabel, SpecActorPath,
		MCPParam::Optional(TEXT("removeComponents"), EType::Boolean, TEXT("Remove the managed spawned components too (default true)")),
	}, ActorChoice);
	Registry.RegisterHandler(TEXT("toggle_pcg_graph"), &ToggleGraphPCG, {
		SpecActorLabel, SpecActorPath,
		MCPParam::Optional(TEXT("graphPath"), EType::String, TEXT("PCGGraph to assign (default: re-apply the component's current graph)")),
	}, ActorChoice);

	// #213: bulk JSON-driven graph authoring (mirrors material.import_graph).
	Registry.RegisterHandler(TEXT("import_pcg_graph"), &ImportGraph, {
		GraphPath(),
		MCPParam::Required(TEXT("nodes"), EType::Array, TEXT("[{name, class, posX?, posY?, settings?, subgraph?, parameter?}]")).Items(EType::Object),
		MCPParam::Optional(TEXT("connections"), EType::Array, TEXT("[{from, fromPin?, to, toPin?}]")).Items(EType::Object),
		MCPParam::Optional(TEXT("replace"), EType::Boolean, TEXT("Wipe existing user nodes first (default false)")),
		MCPParam::Optional(TEXT("removeNodes"), EType::Array, TEXT("Without replace: node names to remove before importing; a missing name is skipped")).Items(EType::String),
		MCPParam::Optional(TEXT("removeConnections"), EType::Array, TEXT("Without replace: edges [{from, fromPin, to, toPin}] to cut before importing")).Items(EType::Object),
	});
	Registry.RegisterHandler(TEXT("export_pcg_graph"), &ExportGraph, {
		GraphPath(),
		MCPParam::Optional(TEXT("includeSettings"), EType::Boolean, TEXT("Include per-node editable settings in the response (default true)")),
	});

	// #1087: give instance nodes their own settings so the editor can edit them.
	Registry.RegisterHandler(TEXT("unwrap_pcg_instance_nodes"), &UnwrapInstanceNodes, {
		GraphPath(),
		MCPParam::Optional(TEXT("nodeName"), EType::String, TEXT("Only this node (default: every node in the graph)")),
	});
	// #1244: PCG Assemblies.
	Registry.RegisterHandler(TEXT("export_level_to_pcg_asset"), &ExportLevelToAsset, {
		MCPParam::Required(TEXT("levelPath"), EType::String, TEXT("Saved level (.umap) to export, package or object path")),
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("The PCG data asset's own path (an object path, or an existing asset's package path, updated in place), or else the folder for it (default: the level's folder)")),
		MCPParam::Optional(TEXT("assetName"), EType::String, TEXT("Asset name (default: <LevelName>_PCG)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after export (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("update_pcg_level_assets"), &UpdateLevelAssets, {
		MCPParam::Required(TEXT("assetPaths"), EType::Array, TEXT("PCG data assets to re-export from their source levels")).Items(EType::String),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the assets after export (default true)")).Default(true),
	});
	// #1253: subgraph assignment and parameter overrides.
	Registry.RegisterHandler(TEXT("set_pcg_subgraph"), &SetSubgraph, {
		GraphPath(),
		MCPParam::Required(TEXT("nodeName"), EType::String, TEXT("Engine name of the Subgraph node, as read_graph reports it")),
		MCPParam::Required(TEXT("subgraphPath"), EType::String, TEXT("PCGGraph or PCGGraphInstance to run; \"\" clears it")),
	});
	Registry.RegisterHandler(TEXT("set_pcg_subgraph_parameters"), &SetSubgraphParameters, {
		GraphPath(),
		MCPParam::Required(TEXT("nodeName"), EType::String, TEXT("Engine name of the Subgraph node")),
		MCPParam::Required(TEXT("parameters"), EType::Object, TEXT("{parameterName: value}; null clears that override")),
	});
	// #1264: graph user parameters and graph instance assets.
	Registry.RegisterHandler(TEXT("set_pcg_graph_parameters"), &SetGraphParameters, {
		GraphPath(),
		MCPParam::Optional(TEXT("graphParameters"), EType::Array, TEXT("Parameters to add or change, by name")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("Parameter name")),
			MCPParam::OptionalField(TEXT("type"), EType::String, TEXT("bool | int32 | int64 | float | double | name | string | text | vector | vector2d | vector4 | rotator | transform | quat | color | object | class | enum | struct; required for a new parameter, and a different type retypes an existing one")),
			MCPParam::OptionalField(TEXT("typeObject"), EType::String, TEXT("Class for object/class (default Object), the enum for enum, the struct for struct")),
			MCPParam::OptionalField(TEXT("default"), EType::Any, TEXT("Default value, JSON or UE export text")),
		}),
		MCPParam::Optional(TEXT("removeParameters"), EType::Array, TEXT("Parameter names to remove")).Items(EType::String),
	}, MCPSpec::AtLeastOne({ { TEXT("graphParameters") }, { TEXT("removeParameters") } }));
	Registry.RegisterHandler(TEXT("create_pcg_graph_instance"), &CreateGraphInstance, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Graph instance asset name")),
		MCPParam::Required(TEXT("graphPath"), EType::String, TEXT("PCGGraph or PCGGraphInstance the instance runs")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Folder for the new instance (default /Game/PCG)")),
		MCPParam::Optional(TEXT("overrides"), EType::Object, TEXT("{parameterName: value} overrides to set on the new instance")),
		MCPSharedParam::OnConflict(),
	});
	Registry.RegisterHandler(TEXT("set_pcg_graph_instance_overrides"), &SetGraphInstanceOverrides, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("PCGGraphInstance asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("overrides"), EType::Object, TEXT("{parameterName: value}; null clears that override")),
	});
	// #1309: generated output of any actor's PCG component.
	Registry.RegisterHandler(TEXT("read_pcg_generated_output"), &ReadGeneratedOutput, {
		SpecActorLabel, SpecActorPath,
		MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("Only this PCG component (default: every PCG component on the actor)")),
		MCPParam::Optional(TEXT("pin"), EType::String, TEXT("Only data on this output pin")),
		MCPParam::Optional(TEXT("attributes"), EType::Array, TEXT("Selectors to read per entry: $Position, $Density, $Position.Z, MyAttr (default: the point properties and every metadata attribute)")).Items(EType::String),
		MCPParam::Optional(TEXT("offset"), EType::Integer, TEXT("First entry to return (default 0)")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Entries to return per data (default 100, max 10000)")),
		MCPParam::Optional(TEXT("nodeName"), EType::String, TEXT("Read this node's output from inspection instead of the component's final output; turns inspection on when it is off (UE 5.8+)")),
		MCPParam::Optional(TEXT("graphPath"), EType::String, TEXT("Graph holding nodeName, for a node in a subgraph (default: the component's graph)")),
		MCPParam::Optional(TEXT("includeLocalComponents"), EType::Boolean, TEXT("Also read a partitioned component's local components (default true)")),
	}, ActorChoice);
	// A component's graph and its parameter overrides, on a placed actor or on a Blueprint's component template,
	// which is the write a construction script rerun keeps.
	const FMCPParamSpec SpecBlueprintPath = MCPParam::Optional(TEXT("blueprintPath"), EType::String, TEXT("Blueprint whose PCG component template is written; every placed instance rebuilds from it"));
	const FMCPParamSpec SpecComponentName = MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("PCG component: the Blueprint's component variable name or the placed actor's component name (default: the only PCG component)"));
	const FMCPSpecRules ComponentTargetChoice = MCPSpec::ExactlyOne({ { TEXT("blueprintPath") }, { TEXT("actorLabel") }, { TEXT("actorPath") } });
	Registry.RegisterHandler(TEXT("get_pcg_component_parameters"), &GetComponentParameters, {
		SpecBlueprintPath, SpecActorLabel, SpecActorPath, SpecComponentName,
	}, ComponentTargetChoice);
	Registry.RegisterHandler(TEXT("set_pcg_component_parameters"), &SetComponentParameters, {
		SpecBlueprintPath, SpecActorLabel, SpecActorPath, SpecComponentName,
		MCPParam::Required(TEXT("overrides"), EType::Object, TEXT("{parameterName: value}; null clears that override")),
	}, ComponentTargetChoice);
	Registry.RegisterHandler(TEXT("set_pcg_component_graph"), &SetComponentGraph, {
		SpecBlueprintPath, SpecActorLabel, SpecActorPath, SpecComponentName,
		MCPParam::Required(TEXT("graphPath"), EType::String, TEXT("PCGGraph or PCGGraphInstance assigned through UPCGComponent::SetGraph; \"\" clears it")),
	}, ComponentTargetChoice);
	// #1318: the graph's own pins, on its input or output node.
	Registry.RegisterHandler(TEXT("pve_export"), &PveExport, {
		MCPParam::Optional(TEXT("op"), EType::String, TEXT("support | settings | execute | export (default) | state | cancel")),
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("Procedural Vegetation asset, or the graph inside it; every op but support needs it")),
		MCPParam::Optional(TEXT("exportNode"), EType::String, TEXT("One Export node by the name op=settings reports; empty exports every Export node")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the created assets (default false)")),
		MCPParam::Optional(TEXT("overwriteExisting"), EType::Boolean, TEXT("Allow replacing existing assets where the node's Asset Replace Policy is Replace (default false)")),
	}, MCPSpec::ContractExempt(TEXT("runs the optional UE 5.9 Procedural Vegetation Editor plugin's export")));
	Registry.RegisterHandler(TEXT("set_pcg_graph_pins"), &SetGraphPins, {
		GraphPath(),
		MCPParam::Required(TEXT("side"), EType::String, TEXT("input | output: the graph node whose pins change")),
		MCPParam::Required(TEXT("pins"), EType::Array, TEXT("Pins matched by label")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("label"), EType::String, TEXT("Pin label; edges are wired by it")),
			MCPParam::OptionalField(TEXT("type"), EType::String, TEXT("EPCGDataType name: Any (default for a new pin), Point, Spatial, Param, PolyLine, Surface...; omitted keeps an existing pin's type")),
			MCPParam::OptionalField(TEXT("tooltip"), EType::String, TEXT("Pin tooltip")),
			MCPParam::OptionalField(TEXT("allowMultipleData"), EType::Boolean, TEXT("Accept more than one data (default true)")),
			MCPParam::OptionalField(TEXT("allowMultipleConnections"), EType::Boolean, TEXT("Accept more than one edge (default true)")),
		}),
		MCPParam::Optional(TEXT("mode"), EType::String, TEXT("append (default: add, or update a pin with the same label) | replace (the pins become exactly this list) | remove (labels only)")),
	});
}

TSharedPtr<FJsonValue> FPCGHandlers::ListPCGGraphs(const TSharedPtr<FJsonObject>& Params)
{
	// T3: paged.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params, TEXT("list_pcg_graphs"), /*DefaultLimit*/ 200, /*MaxLimit*/ 2000, Page))
	{
		return Err;
	}

	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	TArray<FAssetData> Assets;
	AR.GetAssetsByClass(FTopLevelAssetPath(TEXT("/Script/PCG"), TEXT("PCGGraph")), Assets, true);

	TArray<MCPPagination::FPageRow> Rows;
	Rows.Reserve(Assets.Num());
	for (const FAssetData& Asset : Assets)
	{
		TSharedPtr<FJsonObject> AssetObj = MakeShared<FJsonObject>();
		AssetObj->SetStringField(TEXT("name"), Asset.AssetName.ToString());
		AssetObj->SetStringField(TEXT("path"), Asset.GetObjectPathString());
		// The asset's object path is the page anchor.
		Rows.Add({ Asset.GetObjectPathString(), MakeShared<FJsonValueObject>(AssetObj) });
	}
	// The registry returns assets in scan order, which is not a contract.
	Rows.Sort([](const MCPPagination::FPageRow& A, const MCPPagination::FPageRow& B)
		{ return A.Id < B.Id; });

	auto Result = MCPSuccess();
	MCPPagination::EmitPage(Page, Rows, TEXT("graphs"), Result);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::GetPCGComponents(const TSharedPtr<FJsonObject>& Params)
{
	REQUIRE_EDITOR_WORLD(World);

	TArray<TSharedPtr<FJsonValue>> CompArray;
	for (TActorIterator<AActor> ActorIt(World); ActorIt; ++ActorIt)
	{
		AActor* Actor = *ActorIt;
		if (!Actor) continue;

		TArray<UPCGComponent*> PCGComps;
		Actor->GetComponents<UPCGComponent>(PCGComps);
		for (UPCGComponent* PCGComp : PCGComps)
		{
			if (!PCGComp) continue;
			TSharedPtr<FJsonObject> CompObj = MakeShared<FJsonObject>();
			CompObj->SetStringField(TEXT("actorName"), Actor->GetActorLabel());
			CompObj->SetStringField(TEXT("actorClass"), Actor->GetClass()->GetName());
			CompObj->SetStringField(TEXT("componentName"), PCGComp->GetName());
			if (PCGComp->GetGraph())
			{
				CompObj->SetStringField(TEXT("graphName"), PCGComp->GetGraph()->GetName());
			}
			CompArray.Add(MakeShared<FJsonValueObject>(CompObj));
		}
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("components"), CompArray);
	Result->SetNumberField(TEXT("count"), CompArray.Num());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::CreatePCGGraph(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;

	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/PCG"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	auto Created = MCPCreateAssetIdempotent<UPCGGraph>(Name, PackagePath, OnConflict, TEXT("PCGGraph"), nullptr);
	if (Created.EarlyReturn) return Created.EarlyReturn;

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Created.Asset, SaveError);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), Created.Asset->GetPathName());
	Result->SetStringField(TEXT("name"), Name);
	MCPSetDeleteAssetRollback(Result, Created.Asset->GetPathName());
	MCPNoteSaveOutcome(Result, Created.Asset->GetPathName(), bSaved, SaveError);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::ReadPCGGraph(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("name"), Graph->GetName());
	Result->SetStringField(TEXT("path"), AssetPath);

	const auto& Nodes = Graph->GetNodes();
	TArray<TSharedPtr<FJsonValue>> NodeArray;
	for (const UPCGNode* Node : Nodes)
	{
		if (!Node) continue;
		TSharedPtr<FJsonObject> NodeObj = MakeShared<FJsonObject>();
		NodeObj->SetStringField(TEXT("name"), Node->GetName());
		NodeObj->SetStringField(TEXT("title"), Node->GetNodeTitle(EPCGNodeTitleType::ListView).ToString());
		MCPPCG::SetPinLabelFields(Node, NodeObj);
		NodeArray.Add(MakeShared<FJsonValueObject>(NodeObj));
	}

	Result->SetArrayField(TEXT("nodes"), NodeArray);
	Result->SetNumberField(TEXT("nodeCount"), NodeArray.Num());

	// #239: surface the implicit DefaultInputNode / DefaultOutputNode so
	// callers can wire to them via connect_pcg_nodes. They aren't part of
	// GetNodes() but their names are required to thread the PCG component's
	// bounds into samplers (e.g. SurfaceSampler.BoundingShape <- graph input).
	auto SerializeImplicitNode = [](const UPCGNode* Node) -> TSharedPtr<FJsonObject>
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		if (!Node) return Obj;
		Obj->SetStringField(TEXT("name"), Node->GetName());
		Obj->SetStringField(TEXT("title"), Node->GetNodeTitle(EPCGNodeTitleType::ListView).ToString());
		MCPPCG::SetPinLabelFields(Node, Obj);
		return Obj;
	};
	if (const UPCGNode* InputNode = Graph->GetInputNode())
	{
		Result->SetObjectField(TEXT("inputNode"), SerializeImplicitNode(InputNode));
	}
	if (const UPCGNode* OutputNode = Graph->GetOutputNode())
	{
		Result->SetObjectField(TEXT("outputNode"), SerializeImplicitNode(OutputNode));
	}

	// #217: include edges so callers can verify wiring without dropping into
	// Python. Walk every node's output pins and serialise each edge as
	// {from, fromPin, to, toPin}. Input/Output graph nodes participate too.
	auto EmitEdgesFromNode = [](const UPCGNode* From, TArray<TSharedPtr<FJsonValue>>& OutEdges)
	{
		if (!From) return;
		for (const TObjectPtr<UPCGPin>& OutPin : From->GetOutputPins())
		{
			if (!OutPin) continue;
			for (const TObjectPtr<UPCGEdge>& Edge : OutPin->Edges)
			{
				if (!Edge) continue;
				const UPCGPin* OtherPin = Edge->InputPin == OutPin ? Edge->OutputPin.Get() : Edge->InputPin.Get();
				const UPCGNode* ToNode = OtherPin ? OtherPin->Node.Get() : nullptr;
				if (!OtherPin || !ToNode) continue;
				TSharedPtr<FJsonObject> EdgeObj = MakeShared<FJsonObject>();
				EdgeObj->SetStringField(TEXT("from"), From->GetName());
				EdgeObj->SetStringField(TEXT("fromPin"), OutPin->Properties.Label.ToString());
				EdgeObj->SetStringField(TEXT("to"), ToNode->GetName());
				EdgeObj->SetStringField(TEXT("toPin"), OtherPin->Properties.Label.ToString());
				OutEdges.Add(MakeShared<FJsonValueObject>(EdgeObj));
			}
		}
	};

	TArray<TSharedPtr<FJsonValue>> EdgeArray;
	if (const UPCGNode* InputNode = Graph->GetInputNode())
	{
		EmitEdgesFromNode(InputNode, EdgeArray);
	}
	for (const UPCGNode* Node : Nodes)
	{
		EmitEdgesFromNode(Node, EdgeArray);
	}
	Result->SetArrayField(TEXT("edges"), EdgeArray);
	Result->SetNumberField(TEXT("edgeCount"), EdgeArray.Num());

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::AddPCGNode(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString NodeType;
	if (auto Err = RequireString(Params, TEXT("nodeType"), NodeType)) return Err;

	// Every parameter is read before anything can fail (#1057).
	double PosX = 0, PosY = 0;
	const bool bHasPosX = TryGetNumberParam(Params, TEXT("posX"), PosX);
	const bool bHasPosY = TryGetNumberParam(Params, TEXT("posY"), PosY);
	const bool bHasPosition = bHasPosX || bHasPosY;
	const FString WantedName = OptionalString(Params, TEXT("name"));

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));

	UClass* SettingsClass = FindPCGSettingsClass(NodeType);
	if (!SettingsClass) return MCPClassNotFoundError(NodeType, TEXT("nodeType"));

	// A requested name already in the graph is that node when the class matches, and a refusal otherwise (#1331).
	if (const UPCGNode* Existing = WantedName.IsEmpty() ? nullptr : MCPPCG::FindNode(Graph, WantedName))
	{
		const UClass* Has = Existing->GetSettings() ? Existing->GetSettings()->GetClass() : nullptr;
		if (Has != SettingsClass || MCPPCG::IsGraphIONode(Graph, Existing))
		{
			return MCPError(FString::Printf(TEXT("'%s' already exists as a %s; nothing was added."), *WantedName, Has ? *Has->GetName() : TEXT("node without settings")));
		}
		auto Existed = MCPSuccess();
		MCPSetExisted(Existed);
		Existed->SetStringField(TEXT("assetPath"), AssetPath);
		Existed->SetStringField(TEXT("nodeName"), WantedName);
		Existed->SetStringField(TEXT("nodeType"), NodeType);
		return MCPResult(Existed);
	}

	if (auto Blocked = MCPAssetWriteBlockedError(Graph, AssetPath, TEXT("add a node to this PCG graph"))) return Blocked;

	// #157: mutate inside a transaction, outer the settings to the graph so they
	// serialize with the package, and save the exact Graph instance mutated.
	FScopedTransaction Transaction(NSLOCTEXT("UEMCPBridge", "AddPCGNode", "Add PCG Node"));
	Graph->Modify();

	UPCGSettings* DefaultSettings = NewObject<UPCGSettings>(Graph, SettingsClass, NAME_None, RF_Transactional);
	if (!DefaultSettings)
	{
		return MCPError(TEXT("Failed to create PCG settings instance"));
	}

	// The node owns its settings, as the PCG editor's default node creation
	// does. AddNodeInstance would wrap them in a UPCGSettingsInstance, which
	// the details panel shows read-only (#1087).
	UPCGNode* NewNode = Graph->AddNode(DefaultSettings);
	if (!NewNode)
	{
		return MCPError(TEXT("Failed to add node to PCG graph"));
	}

	// AddNode does not manage ownership: parent the settings to the node so
	// duplicating or renaming the graph carries them along.
	if (DefaultSettings->GetOuter() != NewNode && !DefaultSettings->GetOuter()->IsA<UPackage>())
	{
		DefaultSettings->Rename(nullptr, NewNode, REN_DontCreateRedirectors | REN_DoNotDirty);
	}
	DefaultSettings->PostEditChange();

	if (!WantedName.IsEmpty() && !ClaimNodeName(Graph, NewNode, WantedName))
	{
		Graph->RemoveNode(NewNode);
		return MCPError(FString::Printf(TEXT("Another object under the graph holds the name '%s'; nothing was added."), *WantedName));
	}

	if (bHasPosition)
	{
		NewNode->PositionX = (int32)PosX;
		NewNode->PositionY = (int32)PosY;
	}

	NewNode->PostEditChange();
	Graph->PostEditChange();
	if (UPackage* Pkg = Graph->GetOutermost()) { Pkg->MarkPackageDirty(); }

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Graph, SaveError);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	const FString NewNodeName = NewNode->GetName();
	Result->SetStringField(TEXT("nodeName"), NewNodeName);
	Result->SetStringField(TEXT("nodeType"), NodeType);
	Result->SetStringField(TEXT("nodeTitle"), NewNode->GetNodeTitle(EPCGNodeTitleType::ListView).ToString());

	// Rollback: remove_pcg_node
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetStringField(TEXT("nodeName"), NewNodeName);
	MCPSetRollback(Result, TEXT("remove_pcg_node"), Payload);
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::ConnectPCGNodes(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString SourceNodeName;
	if (auto Err = RequireString(Params, TEXT("sourceNode"), SourceNodeName)) return Err;

	FString TargetNodeName;
	if (auto Err = RequireString(Params, TEXT("targetNode"), TargetNodeName)) return Err;

	// Pin labels if specified, otherwise the first available pins are used.
	// Read before anything can fail (#1057).
	const FString SourcePinLabel = OptionalString(Params, TEXT("sourcePin"));
	const FString TargetPinLabel = OptionalString(Params, TEXT("targetPin"));

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));

	UPCGNode* SourceNode = MCPPCG::FindNode(Graph, SourceNodeName);
	if (!SourceNode) return MCPPCG::NodeNotFoundError(Graph, SourceNodeName, TEXT("Source node"));
	UPCGNode* TargetNode = MCPPCG::FindNode(Graph, TargetNodeName);
	if (!TargetNode) return MCPPCG::NodeNotFoundError(Graph, TargetNodeName, TEXT("Target node"));

	// UE 5.7: Pin and edge APIs refactored; use Graph->AddEdge() with node+label
	// Resolve the pin labels to use for the connection
	FName ResolvedSourcePinLabel = NAME_None;
	FName ResolvedTargetPinLabel = NAME_None;

	if (SourcePinLabel.IsEmpty())
	{
		// Use the first output pin's label
		const TArray<TObjectPtr<UPCGPin>>& OutPins = SourceNode->GetOutputPins();
		if (OutPins.Num() > 0 && OutPins[0])
		{
			ResolvedSourcePinLabel = OutPins[0]->Properties.Label;
		}
	}
	else
	{
		ResolvedSourcePinLabel = FName(*SourcePinLabel);
	}

	if (TargetPinLabel.IsEmpty())
	{
		// Use the first input pin's label
		const TArray<TObjectPtr<UPCGPin>>& InPins = TargetNode->GetInputPins();
		if (InPins.Num() > 0 && InPins[0])
		{
			ResolvedTargetPinLabel = InPins[0]->Properties.Label;
		}
	}
	else
	{
		ResolvedTargetPinLabel = FName(*TargetPinLabel);
	}

	if (ResolvedSourcePinLabel == NAME_None)
	{
		return MCPError(FString::Printf(TEXT("Source node '%s' has no output pins."), *SourceNodeName));
	}
	if (ResolvedTargetPinLabel == NAME_None)
	{
		return MCPError(FString::Printf(TEXT("Target node '%s' has no input pins."), *TargetNodeName));
	}
	// A label the node does not have is refused with the labels it does have.
	if (!MCPPCG::HasPinLabel(SourceNode->GetOutputPins(), ResolvedSourcePinLabel))
	{
		return MCPPCG::PinNotFoundError(SourceNode, ResolvedSourcePinLabel, /*bOutput*/ true);
	}
	if (!MCPPCG::HasPinLabel(TargetNode->GetInputPins(), ResolvedTargetPinLabel))
	{
		return MCPPCG::PinNotFoundError(TargetNode, ResolvedTargetPinLabel, /*bOutput*/ false);
	}

	// Idempotency, and a correctness guard on the rollback: if this edge is
	// already here, this call creates nothing, so it must not hand back a
	// disconnect that would cut a wire it did not make.
	for (const TObjectPtr<UPCGPin>& OutPin : SourceNode->GetOutputPins())
	{
		if (!OutPin || OutPin->Properties.Label != ResolvedSourcePinLabel) continue;
		for (const TObjectPtr<UPCGEdge>& Edge : OutPin->Edges)
		{
			if (!Edge || !Edge->OutputPin || Edge->OutputPin->Node != TargetNode) continue;
			if (Edge->OutputPin->Properties.Label != ResolvedTargetPinLabel) continue;

			auto Existed = MCPSuccess();
			MCPSetExisted(Existed);
			Existed->SetStringField(TEXT("assetPath"), AssetPath);
			Existed->SetStringField(TEXT("sourceNodeName"), SourceNodeName);
			Existed->SetStringField(TEXT("targetNodeName"), TargetNodeName);
			Existed->SetStringField(TEXT("sourcePinLabel"), ResolvedSourcePinLabel.ToString());
			Existed->SetStringField(TEXT("targetPinLabel"), ResolvedTargetPinLabel.ToString());
			Existed->SetBoolField(TEXT("edgeVerified"), true);
			Existed->SetBoolField(TEXT("rollbackPossible"), false);
			Existed->SetStringField(TEXT("rollbackNote"),
				TEXT("The edge was already here, so this call created nothing. No disconnect is offered: running one would cut a wire this call did not make."));
			return MCPResult(Existed);
		}
	}

	if (auto Blocked = MCPAssetWriteBlockedError(Graph, AssetPath, TEXT("connect nodes in this PCG graph"))) return Blocked;
	FScopedTransaction Transaction(NSLOCTEXT("UEMCPBridge", "ConnectPCGNodes", "Connect PCG Nodes"));
	Graph->Modify();
	SourceNode->Modify();
	TargetNode->Modify();

	// #1828: a refused edge says why. 5.9's TryAddEdge reports the reason itself;
	// before it, AddEdge only returns null, so the same checks run afterwards to name it.
#if UE_MCP_HAS_5_9_API
	FText ConnectReason;
	const EPCGGraphConnectionResult Connected = Graph->TryAddEdge(SourceNode, ResolvedSourcePinLabel, TargetNode, ResolvedTargetPinLabel, ConnectReason);
	if (Connected != EPCGGraphConnectionResult::Success)
	{
		Transaction.Cancel();
		FMCPPCGEdgeCheck Check;
		Check.Result = StaticEnum<EPCGGraphConnectionResult>()->GetNameStringByValue(static_cast<int64>(Connected));
		Check.Reason = ConnectReason.ToString();
		return MCPPCGEdgeRefusal(Check, SourceNodeName, ResolvedSourcePinLabel, TargetNodeName, ResolvedTargetPinLabel);
	}
#else
	UPCGNode* ResultNode = Graph->AddEdge(SourceNode, ResolvedSourcePinLabel, TargetNode, ResolvedTargetPinLabel);
	if (!ResultNode)
	{
		Transaction.Cancel();
		FMCPPCGEdgeCheck Check = MCPPCGValidateEdge(Graph, SourceNode, ResolvedSourcePinLabel, TargetNode, ResolvedTargetPinLabel);
		if (Check.IsSuccess())
		{
			Check.Result = TEXT("Rejected");
			Check.Reason = TEXT("UPCGGraph::AddEdge refused the edge without a reason this engine reports.");
		}
		return MCPPCGEdgeRefusal(Check, SourceNodeName, ResolvedSourcePinLabel, TargetNodeName, ResolvedTargetPinLabel);
	}
#endif

	// #304: AddEdge has shipped variants that report success while failing to
	// instantiate the UPCGEdge object on the pin. Verify by walking the source
	// pin's Edges array post-call. If the edge is missing, surface the failure
	// instead of returning a green response that maps to a phantom connection.
	auto FindPinByLabel = [](const TArray<TObjectPtr<UPCGPin>>& Pins, FName Label) -> UPCGPin*
	{
		for (const TObjectPtr<UPCGPin>& P : Pins)
		{
			if (P && P->Properties.Label == Label) return P;
		}
		return nullptr;
	};
	UPCGPin* SrcPin = FindPinByLabel(SourceNode->GetOutputPins(), ResolvedSourcePinLabel);
	UPCGPin* DstPin = FindPinByLabel(TargetNode->GetInputPins(), ResolvedTargetPinLabel);
	bool bEdgeVerified = false;
	if (SrcPin && DstPin)
	{
		for (const TObjectPtr<UPCGEdge>& Edge : SrcPin->Edges)
		{
			if (Edge && Edge->InputPin == SrcPin && Edge->OutputPin == DstPin)
			{
				bEdgeVerified = true;
				break;
			}
		}
	}
	if (!bEdgeVerified)
	{
		return MCPError(FString::Printf(
			TEXT("AddEdge returned success but no UPCGEdge was found on '%s.%s' -> '%s.%s'. ")
			TEXT("Pin labels likely mismatch the node's declared pins."),
			*SourceNodeName, *ResolvedSourcePinLabel.ToString(),
			*TargetNodeName, *ResolvedTargetPinLabel.ToString()));
	}

	SourceNode->PostEditChange();
	TargetNode->PostEditChange();
	Graph->PostEditChange();
	if (UPackage* Pkg = Graph->GetOutermost()) { Pkg->MarkPackageDirty(); }

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Graph, SaveError);

	auto Result = MCPSuccess();
	// The edge did not exist a moment ago - the pre-check above returned early
	// if it had - so this call is the one that made it.
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("sourceNodeName"), SourceNodeName);
	Result->SetStringField(TEXT("targetNodeName"), TargetNodeName);
	Result->SetStringField(TEXT("sourcePinLabel"), ResolvedSourcePinLabel.ToString());
	Result->SetStringField(TEXT("targetPinLabel"), ResolvedTargetPinLabel.ToString());
	Result->SetBoolField(TEXT("edgeVerified"), true);

	// Rollback: disconnect the freshly-added edge.
	TSharedPtr<FJsonObject> RollbackPayload = MakeShared<FJsonObject>();
	RollbackPayload->SetStringField(TEXT("assetPath"), AssetPath);
	RollbackPayload->SetStringField(TEXT("sourceNode"), SourceNodeName);
	RollbackPayload->SetStringField(TEXT("targetNode"), TargetNodeName);
	RollbackPayload->SetStringField(TEXT("sourcePin"), ResolvedSourcePinLabel.ToString());
	RollbackPayload->SetStringField(TEXT("targetPin"), ResolvedTargetPinLabel.ToString());
	MCPSetRollback(Result, TEXT("disconnect_pcg_nodes"), RollbackPayload);
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);

	return MCPResult(Result);
}

// #346: per-edge removal through UPCGGraph::RemoveEdge, so the graph recompiles.
TSharedPtr<FJsonValue> FPCGHandlers::DisconnectPCGNodes(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString SourceNodeName;
	if (auto Err = RequireString(Params, TEXT("sourceNode"), SourceNodeName)) return Err;

	FString TargetNodeName;
	if (auto Err = RequireString(Params, TEXT("targetNode"), TargetNodeName)) return Err;

	// Read before anything can fail (#1057). Empty matches any pin.
	const FString SourcePinLabel = OptionalString(Params, TEXT("sourcePin"));
	const FString TargetPinLabel = OptionalString(Params, TEXT("targetPin"));

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));

	UPCGNode* SourceNode = MCPPCG::FindNode(Graph, SourceNodeName);
	if (!SourceNode) return MCPPCG::NodeNotFoundError(Graph, SourceNodeName, TEXT("Source node"));
	UPCGNode* TargetNode = MCPPCG::FindNode(Graph, TargetNodeName);
	if (!TargetNode) return MCPPCG::NodeNotFoundError(Graph, TargetNodeName, TEXT("Target node"));
	// A label the node does not have would otherwise read as already disconnected.
	if (!SourcePinLabel.IsEmpty() && !MCPPCG::HasPinLabel(SourceNode->GetOutputPins(), FName(*SourcePinLabel)))
	{
		return MCPPCG::PinNotFoundError(SourceNode, FName(*SourcePinLabel), /*bOutput*/ true);
	}
	if (!TargetPinLabel.IsEmpty() && !MCPPCG::HasPinLabel(TargetNode->GetInputPins(), FName(*TargetPinLabel)))
	{
		return MCPPCG::PinNotFoundError(TargetNode, FName(*TargetPinLabel), /*bOutput*/ false);
	}

	if (auto Blocked = MCPAssetWriteBlockedError(Graph, AssetPath, TEXT("disconnect nodes in this PCG graph"))) return Blocked;
	FScopedTransaction Transaction(NSLOCTEXT("UEMCPBridge", "DisconnectPCGNodes", "Disconnect PCG Nodes"));
	Graph->Modify();
	SourceNode->Modify();
	TargetNode->Modify();

	int32 RemovedCount = 0;
	// Which edges actually went. With both pin labels omitted this call can cut
	// several at once, and a rollback record carries one connect - so the list is
	// what makes the difference visible instead of implied.
	TArray<TSharedPtr<FJsonValue>> RemovedEdgeList;
	FString FirstRemovedSourcePin, FirstRemovedTargetPin;
	for (const TObjectPtr<UPCGPin>& OutPin : SourceNode->GetOutputPins())
	{
		if (!OutPin) continue;
		if (!SourcePinLabel.IsEmpty() && OutPin->Properties.Label != FName(*SourcePinLabel)) continue;

		// RemoveEdge mutates the Edges array; collect the target labels first.
		TArray<FName> ToRemove;
		for (const TObjectPtr<UPCGEdge>& Edge : OutPin->Edges)
		{
			if (!Edge || !Edge->OutputPin) continue;
			UPCGNode* EdgeDstNode = Edge->OutputPin->Node;
			if (EdgeDstNode != TargetNode) continue;
			if (!TargetPinLabel.IsEmpty() && Edge->OutputPin->Properties.Label != FName(*TargetPinLabel)) continue;
			ToRemove.Add(Edge->OutputPin->Properties.Label);
		}
		for (const FName& TargetLabel : ToRemove)
		{
			// The graph's own RemoveEdge notifies a structural change, which recompiles the graph and
			// drops cached results; editing the pins' Edges arrays directly left both stale.
			if (!Graph->RemoveEdge(SourceNode, OutPin->Properties.Label, TargetNode, TargetLabel))
			{
				return MCPError(FString::Printf(TEXT("UPCGGraph::RemoveEdge refused %s.%s -> %s.%s after %d edge(s) were removed"),
					*SourceNodeName, *OutPin->Properties.Label.ToString(), *TargetNodeName, *TargetLabel.ToString(), RemovedCount));
			}
			const FString CutSourcePin = OutPin->Properties.Label.ToString();
			const FString CutTargetPin = TargetLabel.ToString();
			TSharedPtr<FJsonObject> Cut = MakeShared<FJsonObject>();
			Cut->SetStringField(TEXT("sourcePinLabel"), CutSourcePin);
			Cut->SetStringField(TEXT("targetPinLabel"), CutTargetPin);
			RemovedEdgeList.Add(MakeShared<FJsonValueObject>(Cut));
			if (RemovedCount == 0)
			{
				FirstRemovedSourcePin = CutSourcePin;
				FirstRemovedTargetPin = CutTargetPin;
			}
			RemovedCount++;
		}
	}

	if (RemovedCount == 0)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetStringField(TEXT("assetPath"), AssetPath);
		Noop->SetStringField(TEXT("sourceNodeName"), SourceNodeName);
		Noop->SetStringField(TEXT("targetNodeName"), TargetNodeName);
		Noop->SetNumberField(TEXT("removedEdges"), 0);
		Noop->SetBoolField(TEXT("alreadyDisconnected"), true);
		// No connect is offered here. Nothing was cut, so a replayed
		// connect_pcg_nodes would CREATE an edge this call never removed, on
		// whichever pins the resolver picks by default.
		Noop->SetBoolField(TEXT("rollbackPossible"), false);
		Noop->SetStringField(TEXT("rollbackNote"),
			TEXT("No edge matched, so nothing was removed and there is nothing to undo. connect_pcg_nodes is deliberately NOT offered as the inverse: it would add a wire this call never cut."));
		return MCPResult(Noop);
	}

	SourceNode->PostEditChange();
	TargetNode->PostEditChange();
	Graph->PostEditChange();
	if (UPackage* Pkg = Graph->GetOutermost()) { Pkg->MarkPackageDirty(); }
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Graph, SaveError);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("sourceNodeName"), SourceNodeName);
	Result->SetStringField(TEXT("targetNodeName"), TargetNodeName);
	Result->SetNumberField(TEXT("removedEdges"), RemovedCount);
	Result->SetArrayField(TEXT("removedEdgeList"), RemovedEdgeList);

	// Rollback: re-add the edge, naming both pins explicitly so the replay lands
	// on the same slots rather than on whichever pins connect_pcg_nodes would
	// pick by default.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetStringField(TEXT("sourceNode"), SourceNodeName);
	Payload->SetStringField(TEXT("targetNode"), TargetNodeName);
	Payload->SetStringField(TEXT("sourcePin"), FirstRemovedSourcePin);
	Payload->SetStringField(TEXT("targetPin"), FirstRemovedTargetPin);
	MCPSetRollback(Result, TEXT("connect_pcg_nodes"), Payload);
	Result->SetBoolField(TEXT("rollbackLossy"), RemovedCount > 1);
	if (RemovedCount > 1)
	{
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("%d edges were cut because the pin labels were left open, and the rollback restores only the first one (%s -> %s). Replay the rest from removedEdgeList with connect_pcg_nodes."),
			RemovedCount, *FirstRemovedSourcePin, *FirstRemovedTargetPin));
	}
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::RemovePCGNode(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString NodeName;
	if (auto Err = RequireString(Params, TEXT("nodeName"), NodeName)) return Err;

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));

	UPCGNode* FoundNode = MCPPCG::FindNode(Graph, NodeName);
	if (MCPPCG::IsGraphIONode(Graph, FoundNode))
	{
		return MCPError(FString::Printf(
			TEXT("'%s' is this graph's %s node, which the graph owns and cannot be removed. Disconnect its edges with disconnect_nodes, or edit its pins with set_node_settings (Pins)."),
			*NodeName, FoundNode == Graph->GetInputNode() ? TEXT("input") : TEXT("output")));
	}

	if (!FoundNode)
	{
		// Idempotent: node already absent
		auto Noop = MCPSuccess();
		Noop->SetStringField(TEXT("assetPath"), AssetPath);
		Noop->SetStringField(TEXT("nodeName"), NodeName);
		Noop->SetBoolField(TEXT("alreadyDeleted"), true);
		return MCPResult(Noop);
	}

	// Read what is about to be lost: the settings class is what a replacement
	// node can be built from, and the edges are what it cannot.
	const UPCGSettings* RemovedSettings = FoundNode->GetSettings();
	const FString RemovedSettingsClassPath = RemovedSettings ? RemovedSettings->GetClass()->GetPathName() : FString();
	const int32 RemovedPosX = FoundNode->PositionX;
	const int32 RemovedPosY = FoundNode->PositionY;

	TArray<TSharedPtr<FJsonValue>> SeveredEdges;
	for (const TObjectPtr<UPCGPin>& OutPin : FoundNode->GetOutputPins())
	{
		if (!OutPin) continue;
		for (const TObjectPtr<UPCGEdge>& Edge : OutPin->Edges)
		{
			if (!Edge || !Edge->OutputPin || !Edge->OutputPin->Node) continue;
			TSharedPtr<FJsonObject> Cut = MakeShared<FJsonObject>();
			Cut->SetStringField(TEXT("from"), NodeName);
			Cut->SetStringField(TEXT("fromPin"), OutPin->Properties.Label.ToString());
			Cut->SetStringField(TEXT("to"), Edge->OutputPin->Node->GetName());
			Cut->SetStringField(TEXT("toPin"), Edge->OutputPin->Properties.Label.ToString());
			SeveredEdges.Add(MakeShared<FJsonValueObject>(Cut));
		}
	}
	for (const TObjectPtr<UPCGPin>& InPin : FoundNode->GetInputPins())
	{
		if (!InPin) continue;
		for (const TObjectPtr<UPCGEdge>& Edge : InPin->Edges)
		{
			if (!Edge || !Edge->InputPin || !Edge->InputPin->Node) continue;
			TSharedPtr<FJsonObject> Cut = MakeShared<FJsonObject>();
			Cut->SetStringField(TEXT("from"), Edge->InputPin->Node->GetName());
			Cut->SetStringField(TEXT("fromPin"), Edge->InputPin->Properties.Label.ToString());
			Cut->SetStringField(TEXT("to"), NodeName);
			Cut->SetStringField(TEXT("toPin"), InPin->Properties.Label.ToString());
			SeveredEdges.Add(MakeShared<FJsonValueObject>(Cut));
		}
	}

	if (auto Blocked = MCPAssetWriteBlockedError(Graph, AssetPath, TEXT("remove a node from this PCG graph"))) return Blocked;
	FScopedTransaction Transaction(NSLOCTEXT("UEMCPBridge", "RemovePCGNode", "Remove PCG Node"));
	Graph->Modify();

	Graph->RemoveNode(FoundNode);

	Graph->PostEditChange();
	if (UPackage* Pkg = Graph->GetOutermost()) { Pkg->MarkPackageDirty(); }

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Graph, SaveError);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("removedNodeName"), NodeName);
	Result->SetBoolField(TEXT("deleted"), true);
	Result->SetStringField(TEXT("removedNodeType"), RemovedSettingsClassPath);
	Result->SetArrayField(TEXT("severedEdges"), SeveredEdges);

	if (!RemovedSettingsClassPath.IsEmpty())
	{
		// Rollback: put a node of the same settings class back at the same spot.
		// add_pcg_node resolves a full class path through MCPResolveClass, so
		// the class this node really had is the one recreated. What it cannot do
		// is restore the settings values or the edges, both of which are listed
		// above for a caller that has to rebuild them.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), AssetPath);
		Payload->SetStringField(TEXT("nodeType"), RemovedSettingsClassPath);
		Payload->SetNumberField(TEXT("posX"), RemovedPosX);
		Payload->SetNumberField(TEXT("posY"), RemovedPosY);
		MCPSetRollback(Result, TEXT("add_pcg_node"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The rollback adds a fresh node of the same class at the same position, with DEFAULT settings and no wiring. This node's settings values and its %d edge(s) do not come back - the edges are listed in severedEdges, replay them with connect_pcg_nodes. The replacement also gets a new engine-assigned name, so '%s' will not exist again and anything holding that name has to be re-pointed. To undo a node removal exactly, snapshot with export_pcg_graph first and restore with import_pcg_graph replace=true."),
			SeveredEdges.Num(), *NodeName));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The removed node carried no settings object, so there is no class for add_pcg_node to recreate it from. Restore the graph from an export_pcg_graph snapshot with import_pcg_graph replace=true."));
	}
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::SetPCGNodeSettings(const TSharedPtr<FJsonObject>& Params)
{
	// 'path' is the spec's alias, renamed to assetPath before this runs.
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString NodeName;
	if (auto Err = RequireString(Params, TEXT("nodeName"), NodeName)) return Err;

	// Accept either a 'settings' object (key-value pairs) or individual 'propertyName'/'propertyValue'
	const TSharedPtr<FJsonObject>* SettingsObj = nullptr;
	FString PropertyName;
	FString PropertyValue;
	bool bUseSettingsObject = TryGetObjectParam(Params, TEXT("settings"), SettingsObj) && SettingsObj && (*SettingsObj).IsValid();
	bool bUseSingleProperty = !bUseSettingsObject && TryGetStringParam(Params, TEXT("propertyName"), PropertyName);

	if (!bUseSettingsObject && !bUseSingleProperty)
	{
		return MCPError(TEXT("Missing 'settings' object or 'propertyName'/'propertyValue' parameters"));
	}

	if (bUseSingleProperty && !TryGetStringParam(Params, TEXT("propertyValue"), PropertyValue))
	{
		return MCPError(TEXT("Missing 'propertyValue' parameter"));
	}

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));

	UPCGNode* FoundNode = MCPPCG::FindNode(Graph, NodeName);
	if (!FoundNode) return MCPPCG::NodeNotFoundError(Graph, NodeName);

	// Get the settings object from the node
	UPCGSettings* Settings = const_cast<UPCGSettings*>(FoundNode->GetSettings());
	if (!Settings)
	{
		return MCPError(TEXT("Node has no settings object"));
	}

	// #149: JSON values drive a recursive property setter that handles
	// TSet/TArray, nested struct objects, UObject/class references by path,
	// and dotted property names (e.g. "SplineMeshDescriptor.StaticMesh").
	TArray<TPair<FString, TSharedPtr<FJsonValue>>> PropertiesToSet;
	if (bUseSettingsObject)
	{
		for (const auto& Pair : (*SettingsObj)->Values)
		{
			PropertiesToSet.Add(TPair<FString, TSharedPtr<FJsonValue>>(FString(*Pair.Key), Pair.Value));
		}
	}
	else
	{
		// Wrap the string value in a JsonValueString so we run through the same path.
		PropertiesToSet.Add(TPair<FString, TSharedPtr<FJsonValue>>(PropertyName, MakeShared<FJsonValueString>(PropertyValue)));
	}
	// {MeshSelectorParameters: {AttributeName: "Mesh"}} writes into the selector the node owns, one field per key.
	ExpandInstancedFieldObjects(Settings, PropertiesToSet);

	// JSON object order must not decide which selector receives the dotted fields.
	PropertiesToSet.StableSort([](const auto& A, const auto& B)
	{
		return IsSpawnerInstancedTypeKey(A.Key) && !IsSpawnerInstancedTypeKey(B.Key);
	});
	TArray<FString> AppliedKeys;

	TSharedPtr<FJsonObject> SetResults = MakeShared<FJsonObject>();
	// The previous value of every property this call lands, as UE export text.
	// SetJsonOnProperty's last resort imports export text from a JSON string, so
	// what is read out here goes back in through the very same setter.
	TSharedPtr<FJsonObject> PreviousSettings = MakeShared<FJsonObject>();
	int32 UncapturedCount = 0;
	TArray<FString> Errors;

	// Refuse, before anything changes, a path handed to an instanced object
	// property: the node would point at an object another node owns.
	TArray<TSharedPtr<FJsonValue>> Refusals;
	for (const auto& Prop : PropertiesToSet)
	{
		const FString Refusal = InstancedPathRefusal(Settings, NodeName, Prop.Key, Prop.Value);
		if (!Refusal.IsEmpty()) Refusals.Add(MakeShared<FJsonValueString>(Refusal));
	}
	if (Refusals.Num() > 0) return InstancedPathRefusalError(AssetPath, Refusals);

	if (auto Blocked = MCPAssetWriteBlockedError(Graph, AssetPath, TEXT("change this PCG node's settings"))) return Blocked;
	TSharedPtr<FJsonObject> CapturedSettings = MakeShared<FJsonObject>();
	for (const auto& Prop : PropertiesToSet)
	{
		// Capture the original object before any type write can replace it; the dotted-path
		// walker used by the setter resolves nested and indexed keys to the leaf
		// the original object actually owns.
		FProperty* LeafProp = nullptr;
		void* LeafAddr = nullptr;
		UObject* LeafOwner = nullptr;
		FString ResolveErr;
		FString PreviousText;
		const bool bCaptured = MCPJsonProperty::ResolveDottedPath(Settings, Prop.Key, LeafProp, LeafAddr, LeafOwner, ResolveErr)
			&& LeafProp != nullptr && LeafAddr != nullptr;
		if (bCaptured)
		{
			LeafProp->ExportText_Direct(PreviousText, LeafAddr, LeafAddr, LeafOwner, PPF_None);
			if (!PreviousText.IsEmpty()) CapturedSettings->SetStringField(Prop.Key, PreviousText);
		}
	}

	Settings->Modify();
	// A write that renames or removes pins (a maths op going binary to unary) drops their edges (#1298).
	const TArray<MCPPCG::FEdgeKey> EdgesBefore = MCPPCG::CollectNodeEdges(FoundNode);

	// A spawner selector already stale is replaced before a dotted key writes
	// into it, and again after any write of its type.
	TArray<FString> Recreated;
	RepairSpawnerInstancedParams(Settings, Recreated);

	for (const auto& Prop : PropertiesToSet)
	{
		FString SubErr;
		if (SetPCGSettingFromJson(Settings, Prop.Key, Prop.Value, SubErr))
		{
			FinishPCGSettingWrite(Settings, Prop.Key, Recreated, AppliedKeys);
			SetResults->SetField(Prop.Key, Prop.Value);
			const bool bReplacedOwner = Recreated.ContainsByPredicate([&Prop](const FString& Name)
			{
				return Prop.Key.Equals(Name, ESearchCase::IgnoreCase)
					|| Prop.Key.StartsWith(Name + TEXT("."), ESearchCase::IgnoreCase)
					|| Prop.Key.StartsWith(Name + TEXT("["), ESearchCase::IgnoreCase);
			});
			FString PreviousText;
			if (!bReplacedOwner && CapturedSettings->TryGetStringField(Prop.Key, PreviousText))
			{
				PreviousSettings->SetStringField(Prop.Key, PreviousText);
			}
			else ++UncapturedCount;
		}
		else
		{
			Errors.Add(FString::Printf(TEXT("Property '%s': %s"), *Prop.Key, *SubErr));
		}
	}

	MCPNotifyPCGSettingsChanged(Settings, AppliedKeys);

	Graph->PostEditChange();
	if (UPackage* Pkg = Graph->GetOutermost()) { Pkg->MarkPackageDirty(); }

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Graph, SaveError);

	auto Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("nodeName"), NodeName);
	Result->SetObjectField(TEXT("setProperties"), SetResults);
	Result->SetObjectField(TEXT("previousProperties"), PreviousSettings);
	if (Recreated.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> RecreatedArr;
		for (const FString& Name : Recreated) RecreatedArr.Add(MakeShared<FJsonValueString>(Name));
		Result->SetArrayField(TEXT("recreatedInstancedParameters"), RecreatedArr);
	}
	if (SetResults->Values.Num() > 0 || Recreated.Num() > 0) MCPSetUpdated(Result);
	else Result->SetBoolField(TEXT("unchanged"), true);
	// The pins after the write: some settings rebuild them, and edges are wired by these labels.
	TArray<TSharedPtr<FJsonValue>> InLabels, OutLabels;
	for (const UPCGPin* Pin : FoundNode->GetInputPins()) if (Pin) InLabels.Add(MakeShared<FJsonValueString>(Pin->Properties.Label.ToString()));
	for (const UPCGPin* Pin : FoundNode->GetOutputPins()) if (Pin) OutLabels.Add(MakeShared<FJsonValueString>(Pin->Properties.Label.ToString()));
	Result->SetArrayField(TEXT("inputPins"), InLabels);
	Result->SetArrayField(TEXT("outputPins"), OutLabels);
	TArray<FString> WrittenKeys;
	for (const auto& Pair : SetResults->Values) WrittenKeys.Add(FString(*Pair.Key));
	const TSharedPtr<FJsonObject> Selectors = ResolvedSelectors(Settings, WrittenKeys);
	if (Selectors->Values.Num() > 0) Result->SetObjectField(TEXT("resolvedSelectors"), Selectors);
	const TArray<TSharedPtr<FJsonValue>> RemovedEdges = MCPPCG::DroppedEdges(EdgesBefore, MCPPCG::CollectNodeEdges(FoundNode));
	Result->SetArrayField(TEXT("removedEdges"), RemovedEdges);
	TArray<TSharedPtr<FJsonValue>> Warnings;
	TSharedPtr<FJsonObject> ReadBack = MakeShared<FJsonObject>();
	for (const auto& Pair : SetResults->Values)
	{
		FString Stored;
		bool bMerged = false;
		if (!ReadBackSetting(Settings, FString(*Pair.Key), Pair.Value, Stored, bMerged)) continue;
		ReadBack->SetStringField(FString(*Pair.Key), Stored);
		if (bMerged)
		{
			Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(
				TEXT("'%s': the stored value differs from the text given, because fields the text left out kept their previous values. readBack has what is stored; name those fields explicitly to clear them."),
				*FString(*Pair.Key))));
		}
	}
	Result->SetObjectField(TEXT("readBack"), ReadBack);
	if (RemovedEdges.Num() > 0)
	{
		Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(
			TEXT("The write changed the node's pins and %d edge(s) were dropped; removedEdges lists them for connect_nodes."), RemovedEdges.Num())));
	}
	if (Errors.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> ErrorArray;
		for (const FString& Err : Errors)
		{
			ErrorArray.Add(MakeShared<FJsonValueString>(Err));
		}
		Result->SetArrayField(TEXT("errors"), ErrorArray);
		// A failure always carries its reason in 'error', not only in the array (#1324).
		Result->SetStringField(TEXT("error"), FString::Printf(TEXT("%d of %d propert(ies) on '%s' were not set: %s"),
			Errors.Num(), PropertiesToSet.Num(), *NodeName, *FString::Join(Errors, TEXT("; "))));
	}
	Result->SetBoolField(TEXT("success"), Errors.Num() == 0);
	if (Warnings.Num() > 0) Result->SetArrayField(TEXT("warnings"), Warnings);

	if (PreviousSettings->Values.Num() > 0)
	{
		// Rollback: the same call, carrying the values read off the node a moment
		// ago. Only the properties that were actually written appear, so a
		// rollback never touches a key this call left alone.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), AssetPath);
		Payload->SetStringField(TEXT("nodeName"), NodeName);
		Payload->SetObjectField(TEXT("settings"), PreviousSettings);
		MCPSetRollback(Result, TEXT("set_pcg_node_settings"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), UncapturedCount > 0 || Recreated.Num() > 0 || RemovedEdges.Num() > 0);
		FString Note;
		if (RemovedEdges.Num() > 0) Note = TEXT("The edges in removedEdges do not come back with the settings; replay them with connect_nodes.");
		if (UncapturedCount > 0)
		{
			Note += FString::Printf(
				TEXT(" %d written propert(ies) could not be captured from the original object, or belong to a recreated instance, and are excluded from the rollback. previousProperties contains only the values the inverse can restore."),
				UncapturedCount);
		}
		if (Recreated.Num() > 0)
		{
			Note += TEXT(" The replaced instanced subobjects in recreatedInstancedParameters do not come back: the rollback restores their type with a fresh default instance, so contents such as mesh entries have to be rewritten.");
		}
		if (!Note.IsEmpty()) Result->SetStringField(TEXT("rollbackNote"), Note.TrimStart());
	}
	else if (SetResults->Values.Num() > 0)
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("None of the written properties could be read back before the write, so no inverse call is offered rather than one that would write something else. Snapshot with export_pcg_graph and restore with import_pcg_graph replace=true if this has to be undone."));
	}
	// Recorded last: a save failure has to override the success computed above.
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::ExecutePCGGraph(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorLabel;
	double Seed = 0;
	const bool bHasSeed = TryGetNumberParam(Params, TEXT("seed"), Seed);
	// The MCP server does the waiting; the handler echoes the request so the result shows it was seen (#1365).
	const bool bWait = OptionalBool(Params, TEXT("wait"), false);
	const double WaitTimeout = OptionalNumber(Params, TEXT("timeoutSeconds"), 600.0);

	REQUIRE_EDITOR_WORLD(World);

	TSharedPtr<FJsonValue> ActorErr;
	AActor* FoundActor = MCPResolveActor(World, Params, ActorErr);
	if (!FoundActor) return ActorErr;
	ActorLabel = FoundActor->GetActorLabel();

	// Get PCG component from the actor
	UPCGComponent* PCGComp = FoundActor->FindComponentByClass<UPCGComponent>();
	if (!PCGComp)
	{
		return MCPError(FString::Printf(TEXT("No PCGComponent found on actor: %s"), *ActorLabel));
	}
	if (PCGComponentBusy(PCGComp)) return PCGGenerationInProgressError(PCGComp, ActorLabel);

	// What the component looked like before: whether it already held generated
	// content, and the seed that content was built from. Both decide which
	// inverse is honest.
	//
	// bGenerated is only meaningful on a NON-partitioned component: the engine
	// documents it as always false for partitionable actors, where the real
	// generation lives on the local components the partition subsystem owns. So
	// a partitioned component is a third state - "cannot tell" - and must not be
	// read as "nothing was generated", which would hand back a cleanup_pcg
	// rollback that destroys content while calling itself lossless.
	const bool bPartitioned = PCGComp->IsPartitioned();
	const bool bWasGenerated = PCGComp->bGenerated;
	const int32 PreviousSeed = PCGComp->Seed;

	// Set seed if provided
	if (bHasSeed)
	{
		PCGComp->Seed = (int32)Seed;
	}

	// Trigger generation. It completes on later ticks; the run record answers
	// when, through get_pcg_component_details.
	const int64 RunId = StartPCGRun(PCGComp);
	PCGComp->Generate();
	SettlePCGRunStart(PCGComp);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), FoundActor->GetPathName());
	Result->SetStringField(TEXT("componentName"), PCGComp->GetName());
	Result->SetNumberField(TEXT("runId"), (double)RunId);
	Result->SetField(TEXT("lastRun"), PCGRunJson(PCGComp));
	if (bWait) Result->SetNumberField(TEXT("waitRequestedSeconds"), WaitTimeout);
	if (PCGComp->GetGraph())
	{
		Result->SetStringField(TEXT("graphName"), PCGComp->GetGraph()->GetName());
	}
	Result->SetNumberField(TEXT("seed"), PCGComp->Seed);
	Result->SetNumberField(TEXT("previousSeed"), PreviousSeed);
	Result->SetBoolField(TEXT("wasGenerated"), bWasGenerated);
	Result->SetBoolField(TEXT("partitioned"), bPartitioned);

	if (bPartitioned)
	{
		// Generation state is not readable here, so neither inverse can be
		// offered honestly: cleanup_pcg would destroy content that may have
		// predated this call, and regenerating repeats the destruction.
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("This component is partitioned, so bGenerated is always false on it and whether it already held generated content cannot be read: the real generation lives on the local components the PCG partition subsystem owns. cleanup_pcg is not offered as the inverse because on a partitioned component it would destroy content this call may not have created. Undo it by regenerating with the seed reported in previousSeed, once you have confirmed what the partition held."));
	}
	else if (!bWasGenerated)
	{
		// Nothing was generated before, so clearing the output is an exact
		// return to the previous state.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("actorPath"), FoundActor->GetPathName());
		Payload->SetBoolField(TEXT("removeComponents"), true);
		MCPSetRollback(Result, TEXT("cleanup_pcg"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), PCGComp->Seed != PreviousSeed);
		if (PCGComp->Seed != PreviousSeed)
		{
			Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
				TEXT("cleanup_pcg removes the content this call generated, which is the state the component was in. It does not put the seed back: this call changed it from %d to %d, and cleanup does not write seeds."),
				PreviousSeed, PCGComp->Seed));
		}
	}
	else if (PCGComp->Seed != PreviousSeed)
	{
		// Content existed and this call rebuilt it under a DIFFERENT seed, so
		// the seed is real state that can be put back. Re-running with the old
		// seed restores it and rebuilds equivalent content from the same graph.
		// The instances that were destroyed, and any hand edits to them, are not
		// recoverable, which is what makes it lossy rather than exact.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("actorPath"), FoundActor->GetPathName());
		Payload->SetNumberField(TEXT("seed"), PreviousSeed);
		MCPSetRollback(Result, TEXT("execute_pcg_graph"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The component already held generated content, which this call destroyed and rebuilt under seed %d. The rollback puts seed %d back and regenerates from it, which reproduces equivalent content from the same graph rather than restoring what was there: the destroyed actors and components are gone, and any hand edits made to them do not come back."),
			PCGComp->Seed, PreviousSeed));
	}
	else
	{
		// Content existed and the seed did not change, so a replay would only
		// destroy and rebuild the same content a second time. That is not an
		// inverse, and force_regenerate_pcg says the same thing about the same
		// situation - the two must not disagree.
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The component already held generated content and the seed did not change, so this call destroyed and rebuilt it from the same graph and seed. There is no inverse: running this action again repeats the destruction, and cleanup_pcg would leave the component empty rather than as it was. The content is equivalent to what was there, so this only matters where the generated actors had been edited by hand."));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::SpawnPCGVolume(const TSharedPtr<FJsonObject>& Params)
{
	REQUIRE_EDITOR_WORLD(World);

	const FString Label = OptionalString(Params, TEXT("label"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	if (auto Existing = MCPCheckActorLabelExists(World, Label, OnConflict, TEXT("PCGVolume")))
	{
		return Existing;
	}

	// #218: location and extent are nested {x,y,z} objects; an axis left out keeps its default.
	// transform carries location/rotation/scale (scale3D is the FTransform
	// spelling); a top-level location wins over transform.location.
	FTransform SpawnTransform = OptionalTransform(Params, TEXT("transform"));
	const TSharedPtr<FJsonObject>* TransformObj = nullptr;
	const TSharedPtr<FJsonObject>* Scale3DObj = nullptr;
	if (TryGetObjectParam(Params, TEXT("transform"), TransformObj) && TransformObj && (*TransformObj).IsValid()
		&& (*TransformObj)->TryGetObjectField(TEXT("scale3D"), Scale3DObj) && Scale3DObj && (*Scale3DObj).IsValid())
	{
		FVector Scale = FVector::OneVector;
		ReadVec3Fields(*Scale3DObj, Scale);
		SpawnTransform.SetScale3D(Scale);
	}
	SpawnTransform.SetLocation(OptionalVec3(Params, TEXT("location"), SpawnTransform.GetLocation()));
	const FVector Extent = OptionalVec3(Params, TEXT("extent"), FVector(500.0, 500.0, 500.0));
	const FString GraphPath = OptionalString(Params, TEXT("graphPath"));

	// Spawn PCG Volume actor
	APCGVolume* PCGVolumeActor = World->SpawnActor<APCGVolume>(APCGVolume::StaticClass(), SpawnTransform);
	if (!PCGVolumeActor)
	{
		return MCPError(TEXT("Failed to spawn PCGVolume actor"));
	}

	// The cube builder resets scale (and can snap location), so the caller's
	// transform goes back on after the brush is built.
	UEMCP::BuildVolumeAsCube(World, PCGVolumeActor, Extent);
	PCGVolumeActor->SetActorTransform(SpawnTransform);
	PCGVolumeActor->PostEditChange();

	if (!Label.IsEmpty())
	{
		PCGVolumeActor->SetActorLabel(Label);
	}

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	TSharedPtr<FJsonObject> RBPayload = MakeShared<FJsonObject>();
	RBPayload->SetStringField(TEXT("actorLabel"), PCGVolumeActor->GetActorLabel());
	MCPSetRollback(Result, TEXT("delete_actor"), RBPayload);

	if (!GraphPath.IsEmpty())
	{
		UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(GraphPath);
		if (Graph)
		{
			UPCGComponent* PCGComp = PCGVolumeActor->FindComponentByClass<UPCGComponent>();
			if (PCGComp)
			{
				PCGComp->SetGraph(Graph);
				Result->SetStringField(TEXT("graphPath"), GraphPath);
				Result->SetStringField(TEXT("graphName"), Graph->GetName());
			}
		}
		else
		{
			Result->SetStringField(TEXT("warning"), FString::Printf(TEXT("PCGGraph not found: %s - volume spawned without graph"), *GraphPath));
		}
	}

	Result->SetStringField(TEXT("actorName"), PCGVolumeActor->GetActorLabel());
	Result->SetStringField(TEXT("actorClass"), PCGVolumeActor->GetClass()->GetName());

	// Read back off the actor, so the report is what landed rather than what was asked.
	const FTransform Placed = PCGVolumeActor->GetActorTransform();
	Result->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(Placed.GetLocation()));
	Result->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Placed.Rotator()));
	Result->SetObjectField(TEXT("scale"), MCPVec3ToJsonObject(Placed.GetScale3D()));
	Result->SetObjectField(TEXT("extent"), MCPVec3ToJsonObject(Extent));
	Result->SetObjectField(TEXT("scaledExtent"), MCPVec3ToJsonObject(Extent * Placed.GetScale3D().GetAbs()));

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::ReadPCGNodeSettings(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString NodeName;
	if (auto Err = RequireString(Params, TEXT("nodeName"), NodeName)) return Err;

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));

	UPCGNode* FoundNode = MCPPCG::FindNode(Graph, NodeName);
	if (!FoundNode) return MCPPCG::NodeNotFoundError(Graph, NodeName);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("nodeName"), FoundNode->GetName());
	Result->SetStringField(TEXT("nodeTitle"), FoundNode->GetNodeTitle(EPCGNodeTitleType::ListView).ToString());

	// Read the settings object properties
	const UPCGSettings* Settings = FoundNode->GetSettings();
	if (!Settings)
	{
		Result->SetStringField(TEXT("note"), TEXT("Node has no settings object"));
		return MCPResult(Result);
	}

	Result->SetStringField(TEXT("settingsClass"), Settings->GetClass()->GetName());

	// #214 / #215: also emit a fully-keyed structured form alongside the
	// ExportText round-trip. UScriptStruct::ExportText skips fields equal to
	// the struct's CDO, so callers that diffed write/read couldn't see whether
	// a key was actually applied (e.g. ActorSelection=ByTag, bMustOverlapSelf=false).
	// The structured form recurses into struct fields and emits every key.
	std::function<TSharedPtr<FJsonValue>(FProperty*, const void*)> SerializeProp;
	SerializeProp = [&SerializeProp](FProperty* Prop, const void* Addr) -> TSharedPtr<FJsonValue>
	{
		if (!Prop || !Addr) return MakeShared<FJsonValueNull>();

		if (FStructProperty* SP = CastField<FStructProperty>(Prop))
		{
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			for (TFieldIterator<FProperty> It(SP->Struct); It; ++It)
			{
				FProperty* Inner = *It;
				if (!Inner) continue;
				const void* InnerAddr = Inner->ContainerPtrToValuePtr<void>(Addr);
				Obj->SetField(Inner->GetName(), SerializeProp(Inner, InnerAddr));
			}
			return MakeShared<FJsonValueObject>(Obj);
		}
		if (FArrayProperty* AP = CastField<FArrayProperty>(Prop))
		{
			TArray<TSharedPtr<FJsonValue>> Items;
			FScriptArrayHelper H(AP, Addr);
			for (int32 i = 0; i < H.Num(); ++i)
			{
				Items.Add(SerializeProp(AP->Inner, H.GetRawPtr(i)));
			}
			return MakeShared<FJsonValueArray>(Items);
		}
		if (FBoolProperty* BP = CastField<FBoolProperty>(Prop))
		{
			return MakeShared<FJsonValueBoolean>(BP->GetPropertyValue(Addr));
		}
		if (FNumericProperty* NP = CastField<FNumericProperty>(Prop))
		{
			if (NP->IsFloatingPoint())
			{
				return MakeShared<FJsonValueNumber>(NP->GetFloatingPointPropertyValue(Addr));
			}
			return MakeShared<FJsonValueNumber>((double)NP->GetSignedIntPropertyValue(Addr));
		}
		if (FObjectProperty* OP = CastField<FObjectProperty>(Prop))
		{
			UObject* Ref = OP->GetObjectPropertyValue(Addr);
			return MakeShared<FJsonValueString>(Ref ? Ref->GetPathName() : TEXT(""));
		}
		// Enums and remaining scalars: ExportTextItem with no Defaults emits the literal.
		FString Out;
		Prop->ExportTextItem_Direct(Out, Addr, nullptr, nullptr, PPF_None);
		return MakeShared<FJsonValueString>(Out);
	};

	// Enumerate all editable properties on the settings
	TSharedPtr<FJsonObject> PropertiesObj = MakeShared<FJsonObject>();
	for (TFieldIterator<FProperty> PropIt(Settings->GetClass()); PropIt; ++PropIt)
	{
		FProperty* Property = *PropIt;
		if (!Property) continue;

		// Only include properties that are editable and visible
		if (!Property->HasAnyPropertyFlags(CPF_Edit)) continue;

		FString PropertyName = Property->GetName();
		FString PropertyValue;
		const void* PropertyAddr = Property->ContainerPtrToValuePtr<void>(Settings);
		Property->ExportTextItem_Direct(PropertyValue, PropertyAddr, nullptr, nullptr, PPF_None);

		TSharedPtr<FJsonObject> PropObj = MakeShared<FJsonObject>();
		PropObj->SetStringField(TEXT("value"), PropertyValue);
		PropObj->SetStringField(TEXT("type"), Property->GetCPPType());
		PropObj->SetField(TEXT("structured"), SerializeProp(Property, PropertyAddr));
		// An instanced subobject (a spawner's mesh selector or packer) is expanded, not left as a path (#1303).
		const FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Property);
		if (const UObject* Instanced = (ObjProp && IsInstancedObjectProp(Property)) ? ObjProp->GetObjectPropertyValue(PropertyAddr) : nullptr)
		{
			TSharedPtr<FJsonObject> InstancedObj = MakeShared<FJsonObject>();
			InstancedObj->SetStringField(TEXT("class"), Instanced->GetClass()->GetName());
			TSharedPtr<FJsonObject> InstancedProps = MakeShared<FJsonObject>();
			for (TFieldIterator<FProperty> It(Instanced->GetClass()); It; ++It)
			{
				if (!It->HasAnyPropertyFlags(CPF_Edit)) continue;
				InstancedProps->SetField(It->GetName(), SerializeProp(*It, It->ContainerPtrToValuePtr<void>(Instanced)));
			}
			InstancedObj->SetObjectField(TEXT("properties"), InstancedProps);
			if (const UPCGMeshSelectorWeighted* Weighted = Cast<UPCGMeshSelectorWeighted>(Instanced))
			{
				TArray<TSharedPtr<FJsonValue>> Entries;
				for (const FPCGMeshSelectorWeightedEntry& Entry : Weighted->MeshEntries)
				{
					TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
					Row->SetStringField(TEXT("mesh"), Entry.Descriptor.StaticMesh.ToString());
					Row->SetNumberField(TEXT("weight"), Entry.Weight);
					TArray<TSharedPtr<FJsonValue>> Materials;
					for (const auto& Material : Entry.Descriptor.OverrideMaterials) Materials.Add(MakeShared<FJsonValueString>(Material.ToString()));
					Row->SetArrayField(TEXT("materialOverrides"), Materials);
					Entries.Add(MakeShared<FJsonValueObject>(Row));
				}
				InstancedObj->SetArrayField(TEXT("meshEntries"), Entries);
			}
			PropObj->SetObjectField(TEXT("instanced"), InstancedObj);
		}
		PropertiesObj->SetObjectField(PropertyName, PropObj);
	}

	Result->SetObjectField(TEXT("settings"), PropertiesObj);

	// List input/output pins
	TArray<TSharedPtr<FJsonValue>> InputPinsArray;
	const TArray<TObjectPtr<UPCGPin>>& InPins = FoundNode->GetInputPins();
	for (const TObjectPtr<UPCGPin>& Pin : InPins)
	{
		if (!Pin) continue;
		TSharedPtr<FJsonObject> PinObj = MakeShared<FJsonObject>();
		PinObj->SetStringField(TEXT("label"), Pin->Properties.Label.ToString());
		InputPinsArray.Add(MakeShared<FJsonValueObject>(PinObj));
	}
	Result->SetArrayField(TEXT("inputPins"), InputPinsArray);

	TArray<TSharedPtr<FJsonValue>> OutputPinsArray;
	const TArray<TObjectPtr<UPCGPin>>& OutPins = FoundNode->GetOutputPins();
	for (const TObjectPtr<UPCGPin>& Pin : OutPins)
	{
		if (!Pin) continue;
		TSharedPtr<FJsonObject> PinObj = MakeShared<FJsonObject>();
		PinObj->SetStringField(TEXT("label"), Pin->Properties.Label.ToString());
		OutputPinsArray.Add(MakeShared<FJsonValueObject>(PinObj));
	}
	Result->SetArrayField(TEXT("outputPins"), OutputPinsArray);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::GetPCGComponentDetails(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorLabel;

	REQUIRE_EDITOR_WORLD(World);

	TSharedPtr<FJsonValue> ActorErr;
	AActor* FoundActor = MCPResolveActor(World, Params, ActorErr);
	if (!FoundActor) return ActorErr;
	ActorLabel = FoundActor->GetActorLabel();

	// Get all PCG components on the actor
	TArray<UPCGComponent*> PCGComps;
	FoundActor->GetComponents<UPCGComponent>(PCGComps);

	if (PCGComps.Num() == 0)
	{
		return MCPError(FString::Printf(TEXT("No PCGComponent found on actor: %s"), *ActorLabel));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), FoundActor->GetPathName());
	Result->SetStringField(TEXT("actorClass"), FoundActor->GetClass()->GetName());

	TArray<TSharedPtr<FJsonValue>> ComponentsArray;
	for (UPCGComponent* PCGComp : PCGComps)
	{
		if (!PCGComp) continue;

		TSharedPtr<FJsonObject> CompObj = MakeShared<FJsonObject>();
		CompObj->SetStringField(TEXT("componentName"), PCGComp->GetName());
		CompObj->SetNumberField(TEXT("seed"), PCGComp->Seed);
		CompObj->SetBoolField(TEXT("activated"), PCGComp->bActivated);
		// A component the Blueprint's construction script builds is rebuilt from its template on every rerun.
		const bool bBlueprintOwned = PCGComp->CreationMethod == EComponentCreationMethod::SimpleConstructionScript
			|| PCGComp->CreationMethod == EComponentCreationMethod::UserConstructionScript;
		CompObj->SetBoolField(TEXT("blueprintOwned"), bBlueprintOwned);
		if (bBlueprintOwned)
		{
			CompObj->SetStringField(TEXT("warning"), TEXT("Built by the Blueprint's construction script: graph or parameter edits on this placed actor can be discarded on reconstruction. Write them to the Blueprint with set_component_graph or set_component_parameters and blueprintPath."));
		}

		// Completion status. bGenerated is always false on a partitioned
		// component; there the local component counts carry the state.
		CompObj->SetBoolField(TEXT("isGenerating"), PCGComp->IsGenerating());
		CompObj->SetBoolField(TEXT("isCleaningUp"), PCGComp->IsCleaningUp());
		CompObj->SetBoolField(TEXT("generated"), PCGComp->bGenerated);
		CompObj->SetBoolField(TEXT("partitioned"), PCGComp->IsPartitioned());
		if (PCGComp->IsPartitioned())
		{
			const FPCGLocalComponentCounts Locals = CountPCGLocalComponents(PCGComp);
			CompObj->SetBoolField(TEXT("localComponentsKnown"), Locals.bKnown);
			if (Locals.bKnown)
			{
				CompObj->SetNumberField(TEXT("localComponentCount"), Locals.Count);
				CompObj->SetNumberField(TEXT("localComponentsGenerating"), Locals.Generating);
			}
		}
		CompObj->SetField(TEXT("lastRun"), PCGRunJson(PCGComp));

		// Generation trigger
		FString GenTriggerStr;
		switch (PCGComp->GenerationTrigger)
		{
		case EPCGComponentGenerationTrigger::GenerateOnLoad:
			GenTriggerStr = TEXT("GenerateOnLoad");
			break;
		case EPCGComponentGenerationTrigger::GenerateOnDemand:
			GenTriggerStr = TEXT("GenerateOnDemand");
			break;
		default:
			GenTriggerStr = TEXT("Unknown");
			break;
		}
		CompObj->SetStringField(TEXT("generationTrigger"), GenTriggerStr);

		// Graph details
		UPCGGraph* Graph = const_cast<UPCGGraph*>(PCGComp->GetGraph());
		if (Graph)
		{
			TSharedPtr<FJsonObject> GraphObj = MakeShared<FJsonObject>();
			GraphObj->SetStringField(TEXT("name"), Graph->GetName());
			GraphObj->SetStringField(TEXT("path"), Graph->GetPathName());
			GraphObj->SetNumberField(TEXT("nodeCount"), Graph->GetNodes().Num());
			CompObj->SetObjectField(TEXT("graph"), GraphObj);
		}

		// Location info
		FVector CompLocation = PCGComp->GetOwner() ? PCGComp->GetOwner()->GetActorLocation() : FVector::ZeroVector;
		TSharedPtr<FJsonObject> LocObj = MakeShared<FJsonObject>();
		LocObj->SetNumberField(TEXT("x"), CompLocation.X);
		LocObj->SetNumberField(TEXT("y"), CompLocation.Y);
		LocObj->SetNumberField(TEXT("z"), CompLocation.Z);
		CompObj->SetObjectField(TEXT("location"), LocObj);

		ComponentsArray.Add(MakeShared<FJsonValueObject>(CompObj));
	}

	Result->SetArrayField(TEXT("components"), ComponentsArray);
	Result->SetNumberField(TEXT("componentCount"), ComponentsArray.Num());
	return MCPResult(Result);
}

// #1365: the cheap state wait_for_generation polls. Observing binds the completion delegates, so a
// generation started by anything (a project UFUNCTION, the editor) is counted once it ends.
TSharedPtr<FJsonValue> FPCGHandlers::GetPCGGenerationState(const TSharedPtr<FJsonObject>& Params)
{
	const FString ComponentName = OptionalString(Params, TEXT("componentName"));
	REQUIRE_EDITOR_WORLD(World);
	TSharedPtr<FJsonValue> ActorErr;
	AActor* Actor = MCPResolveActor(World, Params, ActorErr);
	if (!Actor) return ActorErr;
	UPCGComponent* Comp = nullptr;
	TArray<UPCGComponent*> Comps;
	Actor->GetComponents<UPCGComponent>(Comps);
	for (UPCGComponent* C : Comps)
	{
		if (C && (ComponentName.IsEmpty() || C->GetName() == ComponentName)) { Comp = C; break; }
	}
	if (!Comp)
	{
		return MCPError(FString::Printf(TEXT("No PCGComponent%s on actor %s."),
			ComponentName.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" named '%s'"), *ComponentName), *Actor->GetActorLabel()));
	}
	const FPCGRunRecord& Run = ObservePCGComponent(Comp);
	const FPCGLocalComponentCounts Locals = CountPCGLocalComponents(Comp);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("actorLabel"), Actor->GetActorLabel());
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Result->SetStringField(TEXT("componentName"), Comp->GetName());
	Result->SetBoolField(TEXT("busy"), PCGComponentBusy(Comp));
	Result->SetBoolField(TEXT("isGenerating"), Comp->IsGenerating());
	Result->SetBoolField(TEXT("isCleaningUp"), Comp->IsCleaningUp());
	Result->SetBoolField(TEXT("generated"), Comp->bGenerated);
	Result->SetBoolField(TEXT("partitioned"), Comp->IsPartitioned());
	if (Locals.bKnown) Result->SetNumberField(TEXT("localComponentsGenerating"), Locals.Generating);
	Result->SetNumberField(TEXT("finishCount"), (double)Run.FinishCount);
	if (Run.FinishCount > 0)
	{
		Result->SetStringField(TEXT("lastFinishState"), Run.LastFinishState);
		Result->SetStringField(TEXT("lastFinishUtc"), Run.LastFinishUtc.ToIso8601());
	}
	Result->SetField(TEXT("lastRun"), PCGRunJson(Comp));
	return MCPResult(Result);
}

// ─── #145 set_static_mesh_spawner_meshes ────────────────────────────
// Populates the MeshEntries array on a PCGStaticMeshSpawner node's
// weighted mesh selector. set_pcg_node_settings can't reach into
// instanced subobject properties (MeshSelectorParameters.MeshEntries),
// so this dedicated helper handles the common scatter-graph authoring case.
TSharedPtr<FJsonValue> FPCGHandlers::SetStaticMeshSpawnerMeshes(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString NodeName;
	if (auto Err = RequireString(Params, TEXT("nodeName"), NodeName)) return Err;

	const TArray<TSharedPtr<FJsonValue>>* EntriesArr = nullptr;
	if (!TryGetArrayParam(Params, TEXT("entries"), EntriesArr) || !EntriesArr)
	{
		return MCPError(TEXT("Missing 'entries' array - each item should be {mesh: <path>, weight?: <int>}"));
	}
	// Read before anything can fail (#1057).
	const bool bReplace = OptionalBool(Params, TEXT("replace"), true);

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));

	UPCGNode* FoundNode = MCPPCG::FindNode(Graph, NodeName);
	if (!FoundNode) return MCPPCG::NodeNotFoundError(Graph, NodeName);

	UPCGStaticMeshSpawnerSettings* SpawnerSettings = Cast<UPCGStaticMeshSpawnerSettings>(const_cast<UPCGSettings*>(FoundNode->GetSettings()));
	if (!SpawnerSettings)
	{
		return MCPError(FString::Printf(TEXT("Node '%s' is not a PCGStaticMeshSpawner"), *NodeName));
	}

	// Ensure the selector is UPCGMeshSelectorWeighted; instantiate if missing/mismatched.
	// Swapping the selector destroys the previous one outright, which is a change
	// this action cannot undo - record what it was so the note can name it.
	UPCGMeshSelectorWeighted* WeightedSelector = Cast<UPCGMeshSelectorWeighted>(SpawnerSettings->MeshSelectorParameters);

	// The selector is an instanced subobject and must belong to these settings.
	// One owned elsewhere (an import that wrote a path to another node's
	// selector) would have this call edit that other node's entries.
	if (WeightedSelector && WeightedSelector->GetOuter() != SpawnerSettings)
	{
		TSharedPtr<FJsonObject> Err = MCPErrorObject(FString::Printf(
			TEXT("The weighted mesh selector on '%s' is owned by '%s', not by this node's settings, so nothing was changed. Write MeshSelectorType with set_pcg_node_settings to give the node its own selector, then retry."),
			*NodeName, WeightedSelector->GetOuter() ? *WeightedSelector->GetOuter()->GetPathName() : TEXT("(nothing)")));
		Err->SetStringField(TEXT("assetPath"), AssetPath);
		Err->SetStringField(TEXT("nodeName"), NodeName);
		Err->SetBoolField(TEXT("selectorOuterIsSettings"), false);
		return MakeShared<FJsonValueObject>(Err);
	}

	if (auto Blocked = MCPAssetWriteBlockedError(Graph, AssetPath, TEXT("set this spawner's meshes"))) return Blocked;
	TArray<FPCGMeshSelectorWeightedEntry> Rebuilt;
	if (!bReplace && WeightedSelector)
	{
		Rebuilt = WeightedSelector->MeshEntries;
	}

	int32 Added = 0;
	TArray<FString> Unresolved;
	for (const TSharedPtr<FJsonValue>& V : *EntriesArr)
	{
		const TSharedPtr<FJsonObject>* EObj = nullptr;
		if (!V.IsValid() || !V->TryGetObject(EObj) || !EObj) continue;
		FString MeshPath;
		if (!(*EObj)->TryGetStringField(TEXT("mesh"), MeshPath) || MeshPath.IsEmpty()) continue;

		int32 Weight = 1;
		double WeightD = 1.0;
		if ((*EObj)->TryGetNumberField(TEXT("weight"), WeightD)) Weight = FMath::Max(0, (int32)WeightD);

		// Resolved through the asset loader, so a bare package path becomes the object path the spawner needs.
		// A raw FSoftObjectPath of "/Pkg/Mesh" names a package, not an object, and spawns nothing (#1242).
		UStaticMesh* Mesh = LoadAssetByPath<UStaticMesh>(MeshPath);
		if (!Mesh)
		{
			Unresolved.Add(MeshPath);
			continue;
		}
		FPCGMeshSelectorWeightedEntry Entry(TSoftObjectPtr<UStaticMesh>(Mesh), Weight);
		Rebuilt.Add(MoveTemp(Entry));
		Added++;
	}
	if (Unresolved.Num() > 0)
	{
		return MCPError(FString::Printf(
			TEXT("Nothing was changed: these entries do not load as a StaticMesh: %s"),
			*FString::Join(Unresolved, TEXT(", "))));
	}


	SpawnerSettings->Modify();

	FString ReplacedSelectorClass;
	if (!WeightedSelector)
	{
		if (SpawnerSettings->MeshSelectorParameters)
		{
			ReplacedSelectorClass = SpawnerSettings->MeshSelectorParameters->GetClass()->GetName();
		}
		// Through the engine setter, which also covers a type already set to
		// weighted over a stale selector (SetMeshSelectorType alone returns early).
		SpawnerSettings->MeshSelectorType = UPCGMeshSelectorWeighted::StaticClass();
		TArray<FString> Recreated;
		RepairSpawnerInstancedParams(SpawnerSettings, Recreated);
		WeightedSelector = Cast<UPCGMeshSelectorWeighted>(SpawnerSettings->MeshSelectorParameters);
	}
	if (!WeightedSelector)
	{
		return MCPError(TEXT("Failed to configure UPCGMeshSelectorWeighted on spawner"));
	}

	// The entry list as found, in the only shape this action can be handed back:
	// {mesh, weight}. That is NOT the whole entry. Each one carries a full
	// FPCGSoftISMComponentDescriptor - material overrides, collision profile,
	// cull distances, component tags - and the parser below rebuilds an entry
	// from the mesh and weight alone, defaulting the rest. Since the rollback
	// replays with replace=true, restoring the list DISCARDS every descriptor,
	// so a non-empty previous list always makes the rollback lossy.
	TArray<TSharedPtr<FJsonValue>> PreviousEntries;
	bool bPreviousEntryHadNoMesh = false;
	for (const FPCGMeshSelectorWeightedEntry& Existing : WeightedSelector->MeshEntries)
	{
		TSharedPtr<FJsonObject> EntryJson = MakeShared<FJsonObject>();
		EntryJson->SetStringField(TEXT("mesh"), Existing.Descriptor.StaticMesh.ToString());
		EntryJson->SetNumberField(TEXT("weight"), Existing.Weight);
		PreviousEntries.Add(MakeShared<FJsonValueObject>(EntryJson));
		if (Existing.Descriptor.StaticMesh.IsNull()) bPreviousEntryHadNoMesh = true;
	}
	const bool bDescriptorsWillBeLost = PreviousEntries.Num() > 0;


	WeightedSelector->Modify();
	WeightedSelector->MeshEntries = MoveTemp(Rebuilt);
	WeightedSelector->RefreshDisplayNames();

	// Without the change notification, components using this graph keep their last generation until forced.
	SpawnerSettings->PostEditChange();
	FoundNode->PostEditChange();
	Graph->PostEditChange();

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Graph, SaveError);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("nodeName"), NodeName);
	Result->SetBoolField(TEXT("selectorOuterIsSettings"), WeightedSelector->GetOuter() == SpawnerSettings);
	Result->SetNumberField(TEXT("entriesAdded"), Added);
	Result->SetNumberField(TEXT("totalEntries"), WeightedSelector->MeshEntries.Num());
	Result->SetBoolField(TEXT("replaced"), bReplace);
	Result->SetArrayField(TEXT("previousEntries"), PreviousEntries);

	// Rollback: write the entry list back exactly as it was found, with
	// replace=true so the entries this call appended or overwrote are gone
	// rather than merged with the restored ones.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetStringField(TEXT("nodeName"), NodeName);
	Payload->SetArrayField(TEXT("entries"), PreviousEntries);
	Payload->SetBoolField(TEXT("replace"), true);
	MCPSetRollback(Result, TEXT("set_static_mesh_spawner_meshes"), Payload);
	const bool bLossy = bDescriptorsWillBeLost || bPreviousEntryHadNoMesh || !ReplacedSelectorClass.IsEmpty();
	Result->SetBoolField(TEXT("rollbackLossy"), bLossy);
	if (!ReplacedSelectorClass.IsEmpty())
	{
		Result->SetStringField(TEXT("replacedMeshSelectorClass"), ReplacedSelectorClass);
	}
	if (bLossy)
	{
		FString Note;
		if (bDescriptorsWillBeLost)
		{
			Note += FString::Printf(
				TEXT("The rollback restores the mesh and weight of the %d entr(ies) that were here, and replays with replace=true, which rebuilds each entry from {mesh, weight} alone. Every entry's ISM descriptor is therefore DISCARDED: material overrides, collision profile, cull distances and component tags all return to their defaults. "),
				PreviousEntries.Num());
		}
		if (bPreviousEntryHadNoMesh)
		{
			Note += TEXT("One or more entries had no static mesh set; an entry with an empty mesh is skipped on the way back in and its slot in the list disappears. ");
		}
		if (!ReplacedSelectorClass.IsEmpty())
		{
			Note += FString::Printf(
				TEXT("This node also used a %s mesh selector, which was replaced outright by a weighted one. The previous selector and its configuration do not come back - that object is gone and this action only writes weighted entries. Set the selector type in the PCG editor to undo it."),
				*ReplacedSelectorClass);
		}
		Result->SetStringField(TEXT("rollbackNote"), Note.TrimEnd());
	}
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	return MCPResult(Result);
}

namespace
{
	// Locate a UPCGComponent by actor label. Returns error JsonValue on failure.
	// #983: takes the parameter bag so it can read actorPath, and refuses a
	// label that names more than one actor rather than regenerating whichever
	// PCG volume the iterator reached first.
	TSharedPtr<FJsonValue> FindPCGComponentByLabel(const TSharedPtr<FJsonObject>& Params, UPCGComponent*& OutComp, AActor*& OutActor)
	{
		OutComp = nullptr;
		OutActor = nullptr;

		REQUIRE_EDITOR_WORLD(World);

		TSharedPtr<FJsonValue> ActorErr;
		OutActor = MCPResolveActor(World, Params, ActorErr);
		if (!OutActor) return ActorErr;
		const FString ActorLabel = OutActor->GetActorLabel();
		OutComp = OutActor->FindComponentByClass<UPCGComponent>();
		if (!OutComp) return MCPError(FString::Printf(TEXT("No PCGComponent on actor: %s"), *ActorLabel));
		return nullptr;
	}
}

// ─── #146 force_regenerate / cleanup / toggle_graph ──────────────────
// The set-graph-to-null + re-set workaround is the only reliable way to
// unstick a PCG component whose graph state desynced from the executor
// (common after editor restart or graph edits). The feedback log showed
// this pattern worked consistently; raw Generate(true) alone did not.
TSharedPtr<FJsonValue> FPCGHandlers::ForceRegeneratePCG(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorLabel;
	const bool bWait = OptionalBool(Params, TEXT("wait"), false);
	const double WaitTimeout = OptionalNumber(Params, TEXT("timeoutSeconds"), 600.0);

	UPCGComponent* PCGComp = nullptr; AActor* Actor = nullptr;
	if (auto Err = FindPCGComponentByLabel(Params, PCGComp, Actor)) return Err;
	ActorLabel = Actor->GetActorLabel();

	UPCGGraph* OriginalGraph = PCGComp->GetGraph();
	if (!OriginalGraph)
	{
		return MCPError(FString::Printf(TEXT("PCGComponent on '%s' has no graph assigned"), *ActorLabel));
	}
	// Recovery must remain available when the component is stuck generating.
	PCGComp->CancelGeneration();

	// bGenerated is always false on a partitioned component (the engine says so
	// on the flag itself), so it cannot be read as "nothing was generated" here.
	const bool bPartitioned = PCGComp->IsPartitioned();
	const bool bWasGenerated = PCGComp->bGenerated;

	// Full reset: clear → re-assign → cleanup → generate. UE 5.7's
	// UPCGComponent::Cleanup takes a single bRemoveComponents arg.
	PCGComp->SetGraph(nullptr);
	PCGComp->SetGraph(OriginalGraph);
	PCGComp->Cleanup(/*bRemoveComponents*/ true);
	const int64 RunId = StartPCGRun(PCGComp);
	PCGComp->Generate(/*bForce*/ true);
	SettlePCGRunStart(PCGComp);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Result->SetStringField(TEXT("componentName"), PCGComp->GetName());
	Result->SetNumberField(TEXT("runId"), (double)RunId);
	Result->SetField(TEXT("lastRun"), PCGRunJson(PCGComp));
	Result->SetStringField(TEXT("graphName"), OriginalGraph->GetName());
	Result->SetStringField(TEXT("graphPath"), OriginalGraph->GetPathName());
	Result->SetBoolField(TEXT("regenerated"), true);
	if (bWait) Result->SetNumberField(TEXT("waitRequestedSeconds"), WaitTimeout);
	Result->SetBoolField(TEXT("wasGenerated"), bWasGenerated);
	Result->SetBoolField(TEXT("partitioned"), bPartitioned);

	if (bPartitioned)
	{
		// Generation state is unreadable on a partitioned component, so
		// cleanup_pcg cannot be offered: it would destroy content this call may
		// not have created, while reporting the undo as exact.
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("This component is partitioned, so bGenerated is always false on it and whether it already held generated content cannot be read: the real generation lives on the local components the PCG partition subsystem owns. cleanup_pcg is not offered as the inverse because on a partitioned component it would destroy content this call may not have created."));
	}
	else if (!bWasGenerated)
	{
		// Nothing had been generated, so clearing the output puts the component
		// back exactly where it was.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("actorPath"), Actor->GetPathName());
		Payload->SetBoolField(TEXT("removeComponents"), true);
		MCPSetRollback(Result, TEXT("cleanup_pcg"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), false);
	}
	else
	{
		// No inverse. The graph and seed did not change, so the content is
		// equivalent to what was destroyed - but the destroyed instances are
		// gone, and running this action again would only destroy and rebuild
		// them a second time rather than restore anything. cleanup_pcg would
		// leave the component empty, which is not the state it was in.
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The component already held generated content, which this call destroyed and rebuilt from the same graph and seed. There is no inverse: regenerating again repeats the destruction, and cleanup_pcg would leave the component empty rather than as it was. The content is equivalent to what was there, so this only matters where the generated actors had been edited by hand."));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::CleanupPCG(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorLabel;

	const bool bRemoveComponents = OptionalBool(Params, TEXT("removeComponents"), true);

	UPCGComponent* PCGComp = nullptr; AActor* Actor = nullptr;
	if (auto Err = FindPCGComponentByLabel(Params, PCGComp, Actor)) return Err;
	ActorLabel = Actor->GetActorLabel();
	// bGenerated is always false on a partitioned component, so it must not be
	// reported as "nothing was removed" there: the content it cleaned lives on
	// the local components the partition subsystem owns.
	const bool bPartitioned = PCGComp->IsPartitioned();
	const bool bWasGenerated = PCGComp->bGenerated;
	const bool bHasGraph = PCGComp->GetGraph() != nullptr;
	PCGComp->Cleanup(bRemoveComponents);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Result->SetStringField(TEXT("componentName"), PCGComp->GetName());
	Result->SetBoolField(TEXT("removeComponents"), bRemoveComponents);
	Result->SetBoolField(TEXT("cleaned"), true);
	Result->SetBoolField(TEXT("wasGenerated"), bWasGenerated);
	Result->SetBoolField(TEXT("partitioned"), bPartitioned);

	if (bPartitioned && bHasGraph)
	{
		// Whether anything was removed is unreadable here, so this must not
		// claim "unchanged". Regenerating is still the intended inverse of a
		// cleanup on a partitioned component, with the caveat spelled out.
		MCPSetUpdated(Result);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("actorPath"), Actor->GetPathName());
		MCPSetRollback(Result, TEXT("force_regenerate_pcg"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("This component is partitioned, so bGenerated is always false on it and whether this call removed anything cannot be read: the real generation lives on the local components the PCG partition subsystem owns. The rollback regenerates from the component's graph and seed, which are unchanged. It reproduces equivalent content rather than restoring the exact instances, and if the partition happened to hold nothing it CREATES content where there was none."));
	}
	else if (bPartitioned)
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("This component is partitioned, so whether this call removed anything cannot be read, and it has no graph assigned, so nothing can regenerate what it may have removed."));
	}
	else if (!bWasGenerated)
	{
		// Nothing had been generated, so nothing was removed.
		Result->SetBoolField(TEXT("unchanged"), true);
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The component held no generated content, so this call removed nothing and there is nothing to undo."));
	}
	else if (bHasGraph)
	{
		MCPSetUpdated(Result);
		// PCG output is a function of the graph and the seed, both untouched by a
		// cleanup, so regenerating reproduces equivalent content.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("actorPath"), Actor->GetPathName());
		MCPSetRollback(Result, TEXT("force_regenerate_pcg"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The rollback regenerates from the component's graph and seed, which are unchanged, so the content that comes back is equivalent to what was removed. It is not the same content: the actors and components that were destroyed are gone, so any edit made to them by hand after they were generated does not come back."));
	}
	else
	{
		MCPSetUpdated(Result);
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The component has no graph assigned, so nothing can regenerate the content this call removed. Assign a graph with toggle_pcg_graph before regenerating."));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::ToggleGraphPCG(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorLabel;

	FString GraphPath;
	TryGetStringParam(Params, TEXT("graphPath"), GraphPath);

	UPCGComponent* PCGComp = nullptr; AActor* Actor = nullptr;
	if (auto Err = FindPCGComponentByLabel(Params, PCGComp, Actor)) return Err;
	ActorLabel = Actor->GetActorLabel();

	// If the caller supplies graphPath, load and use that; otherwise re-apply the current graph.
	UPCGGraph* TargetGraph = nullptr;
	if (!GraphPath.IsEmpty())
	{
		TargetGraph = LoadAssetByPath<UPCGGraph>(GraphPath);
		if (!TargetGraph) return MCPAssetLoadError(GraphPath, TEXT("PCGGraph"));
	}
	else
	{
		TargetGraph = PCGComp->GetGraph();
		if (!TargetGraph) return MCPError(FString::Printf(TEXT("No graph on '%s' and no graphPath provided"), *ActorLabel));
	}

	// The graph the component had. When the caller named a different one this is
	// the only thing that undoes the swap; when they named none, this call is a
	// deliberate re-apply of the same graph and changes no state at all.
	UPCGGraph* PreviousGraph = PCGComp->GetGraph();

	PCGComp->SetGraph(nullptr);
	PCGComp->SetGraph(TargetGraph);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Result->SetStringField(TEXT("componentName"), PCGComp->GetName());
	Result->SetStringField(TEXT("graphName"), TargetGraph->GetName());
	Result->SetStringField(TEXT("graphPath"), TargetGraph->GetPathName());
	Result->SetBoolField(TEXT("toggled"), true);
	if (PreviousGraph)
	{
		Result->SetStringField(TEXT("previousGraphPath"), PreviousGraph->GetPathName());
	}

	if (PreviousGraph == TargetGraph)
	{
		// Cleared and re-set the same graph: a reinit kick, not a state change.
		Result->SetBoolField(TEXT("unchanged"), true);
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The component's graph assignment is the one it already had; clearing and re-setting it forces a reinit and leaves no state change to undo."));
	}
	else if (PreviousGraph)
	{
		MCPSetUpdated(Result);
		// Rollback: assign the graph it had, through the same action.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("actorPath"), Actor->GetPathName());
		Payload->SetStringField(TEXT("graphPath"), PreviousGraph->GetPathName());
		MCPSetRollback(Result, TEXT("toggle_pcg_graph"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), false);
	}
	else
	{
		MCPSetUpdated(Result);
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The component had no graph assigned before this call, and toggle_pcg_graph cannot clear an assignment: it requires a graph to set, and with no graphPath it re-applies the current one. Clear it with editor(set_property) on the component if the change has to be undone."));
	}
	return MCPResult(Result);
}

// ─── #213 import_pcg_graph / export_pcg_graph ────────────────────────
// Bulk JSON-driven graph authoring. Mirrors material.import_graph: one tool
// call replaces N add_node + M connect_nodes + K set_node_settings round-trips.
// Operates directly on the runtime UPCGGraph (no editor-graph required).
TSharedPtr<FJsonValue> FPCGHandlers::ImportGraph(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	const TArray<TSharedPtr<FJsonValue>>* NodesArr = nullptr;
	if (!TryGetArrayParam(Params, TEXT("nodes"), NodesArr) || !NodesArr)
	{
		return MCPError(TEXT("Missing 'nodes' array"));
	}
	// Read before anything can fail (#1057).
	const bool bReplace = OptionalBool(Params, TEXT("replace"), false);
	const TArray<TSharedPtr<FJsonValue>>* ConnsArr = nullptr;
	const bool bHasConnections = TryGetArrayParam(Params, TEXT("connections"), ConnsArr) && ConnsArr;
	// Removals run first; they are what the minimal rollback of an additive import replays (#1331).
	TSet<FString> RemoveNodeNames;
	const TArray<TSharedPtr<FJsonValue>>* RemoveNodesArr = nullptr;
	if (TryGetArrayParam(Params, TEXT("removeNodes"), RemoveNodesArr) && RemoveNodesArr)
	{
		for (const TSharedPtr<FJsonValue>& V : *RemoveNodesArr)
		{
			FString Name;
			if (V.IsValid() && V->TryGetString(Name) && !Name.IsEmpty()) RemoveNodeNames.Add(Name);
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* RemoveConnsArr = nullptr;
	const bool bHasRemoveConns = TryGetArrayParam(Params, TEXT("removeConnections"), RemoveConnsArr) && RemoveConnsArr;

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));

	// Refuse, before anything changes, a path handed to an instanced object
	// property (a spawner's mesh selector): the new node would point at an object
	// another node owns. Checked against the class default, which has the same
	// properties the new settings will.
	TArray<TSharedPtr<FJsonValue>> Refusals;
	for (const TSharedPtr<FJsonValue>& V : *NodesArr)
	{
		const TSharedPtr<FJsonObject>* NodeObj = nullptr;
		const TSharedPtr<FJsonObject>* SettingsObj = nullptr;
		FString LocalName, ClassName;
		if (!V.IsValid() || !V->TryGetObject(NodeObj) || !NodeObj || !(*NodeObj).IsValid()) continue;
		(*NodeObj)->TryGetStringField(TEXT("name"), LocalName);
		(*NodeObj)->TryGetStringField(TEXT("class"), ClassName);
		UClass* SettingsClass = FindPCGSettingsClass(ClassName);
		if (!SettingsClass || !(*NodeObj)->TryGetObjectField(TEXT("settings"), SettingsObj) || !SettingsObj || !(*SettingsObj).IsValid()) continue;
		for (const auto& Pair : (*SettingsObj)->Values)
		{
			const FString Refusal = InstancedPathRefusal(SettingsClass->GetDefaultObject(), LocalName, FString(*Pair.Key), Pair.Value);
			if (!Refusal.IsEmpty()) Refusals.Add(MakeShared<FJsonValueString>(Refusal));
		}
	}
	if (Refusals.Num() > 0) return InstancedPathRefusalError(AssetPath, Refusals);

	// Without replace, a name the graph already has is that node: same class updates it in place, any other
	// class refuses the call before anything changes, so no edge can land on an engine-named duplicate (#1262).
	{
		TArray<FString> Conflicts;
		TSet<FString> Named;
		for (const TSharedPtr<FJsonValue>& V : *NodesArr)
		{
			const TSharedPtr<FJsonObject>* NodeObj = nullptr;
			FString LocalName, ClassName;
			if (!V.IsValid() || !V->TryGetObject(NodeObj) || !NodeObj || !(*NodeObj).IsValid()) continue;
			if (!(*NodeObj)->TryGetStringField(TEXT("name"), LocalName) || LocalName.IsEmpty()) continue;
			(*NodeObj)->TryGetStringField(TEXT("class"), ClassName);
			if (Named.Contains(LocalName))
			{
				Conflicts.Add(FString::Printf(TEXT("'%s' is named twice"), *LocalName));
				continue;
			}
			Named.Add(LocalName);
			const UPCGNode* Existing = (bReplace || RemoveNodeNames.Contains(LocalName)) ? nullptr : MCPPCG::FindNode(Graph, LocalName);
			if (!Existing) continue;
			const UClass* Wanted = FindPCGSettingsClass(ClassName);
			const UClass* Has = Existing->GetSettings() ? Existing->GetSettings()->GetClass() : nullptr;
			if (MCPPCG::IsGraphIONode(Graph, Existing) || !Wanted || Wanted != Has)
			{
				Conflicts.Add(FString::Printf(TEXT("'%s' already exists as a %s, not a %s"), *LocalName,
					Has ? *Has->GetName() : TEXT("node without settings"), Wanted ? *Wanted->GetName() : *ClassName));
			}
		}
		if (Conflicts.Num() > 0)
		{
			TSharedPtr<FJsonObject> Err = MCPErrorObject(FString::Printf(
				TEXT("Nothing was changed: %s. Give new nodes unused names, use the existing node's class to update it in place, or pass replace=true."),
				*FString::Join(Conflicts, TEXT("; "))));
			Err->SetStringField(TEXT("reason"), TEXT("node_name_conflict"));
			return MakeShared<FJsonValueObject>(Err);
		}
	}

	if (auto Blocked = MCPAssetWriteBlockedError(Graph, AssetPath, TEXT("import into this PCG graph"))) return Blocked;

	// Snapshot the graph before touching it. export_pcg_graph and this action
	// speak the same vocabulary by design (#213), so the export IS the inverse
	// payload: replayed with replace=true it wipes whatever this import leaves
	// and rebuilds what was here. That works for an additive import too, since
	// replacing with the previous contents removes the nodes it added.
	//
	// Cost, stated rather than hidden: ExportGraph walks a process-wide
	// TObjectIterator<UEdGraphNode> to recover hand-laid-out editor positions,
	// so every import now pays one object-iterator pass. That is small beside
	// what an import already does - instantiate N settings objects, rebuild the
	// edges, PostEditChange and save the package - and it buys the only exact
	// inverse this action can have, so it is taken unconditionally rather than
	// behind a flag the TS surface would have to grow.
	TSharedPtr<FJsonObject> Snapshot;
	if (bReplace)
	{
		TSharedPtr<FJsonValue> Exported = ExportGraph(Params);
		const TSharedPtr<FJsonObject>* ExportedObj = nullptr;
		if (Exported.IsValid() && Exported->TryGetObject(ExportedObj) && ExportedObj && (*ExportedObj).IsValid()
			&& (*ExportedObj)->HasField(TEXT("nodes")))
		{
			Snapshot = *ExportedObj;
		}
	}

	FScopedTransaction Transaction(NSLOCTEXT("UEMCPBridge", "ImportPCGGraph", "Import PCG Graph"));
	Graph->Modify();

	int32 Removed = 0;
	if (bReplace)
	{
		// Snapshot first; RemoveNode mutates the graph's node list.
		TArray<UPCGNode*> Existing;
		for (UPCGNode* Node : Graph->GetNodes())
		{
			if (Node) Existing.Add(Node);
		}
		for (UPCGNode* Node : Existing)
		{
			MoveNodeNameAside(Node);
			Graph->RemoveNode(Node);
			++Removed;
		}
	}

	// User-supplied JSON `name` is a local identifier only; the engine assigns
	// the actual UPCGNode name on creation. Edges reference these local names.
	TMap<FString, UPCGNode*> ByLocalName;
	TArray<TSharedPtr<FJsonValue>> Warnings;
	TArray<TSharedPtr<FJsonValue>> Upserted;
	int32 ImportFailures = 0;
	int32 ConnectionsRemoved = 0;

	if (!bReplace && bHasRemoveConns)
	{
		for (const TSharedPtr<FJsonValue>& V : *RemoveConnsArr)
		{
			const TSharedPtr<FJsonObject>* CObj = nullptr;
			FString From, To, FromPin, ToPin;
			if (!V.IsValid() || !V->TryGetObject(CObj) || !CObj) continue;
			(*CObj)->TryGetStringField(TEXT("from"), From);
			(*CObj)->TryGetStringField(TEXT("to"), To);
			(*CObj)->TryGetStringField(TEXT("fromPin"), FromPin);
			(*CObj)->TryGetStringField(TEXT("toPin"), ToPin);
			UPCGNode* Src = MCPPCG::FindNode(Graph, From);
			UPCGNode* Dst = MCPPCG::FindNode(Graph, To);
			if (Src && Dst && Graph->RemoveEdge(Src, FName(*FromPin), Dst, FName(*ToPin))) ++ConnectionsRemoved;
		}
	}
	if (!bReplace)
	{
		for (const FString& Name : RemoveNodeNames)
		{
			UPCGNode* Node = MCPPCG::FindNode(Graph, Name);
			if (!Node) continue;
			if (MCPPCG::IsGraphIONode(Graph, Node))
			{
				++ImportFailures;
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("removeNodes: '%s' is the graph's input or output node and stays"), *Name)));
				continue;
			}
			MoveNodeNameAside(Node);
			Graph->RemoveNode(Node);
			++Removed;
		}
	}
	TArray<TSharedPtr<FJsonValue>> RollbackNodes;
	TArray<FString> CreatedNames;
	TArray<TSharedPtr<FJsonValue>> CreatedEdges;
	int32 NodesCreated = 0;
	int32 SettingsApplied = 0;

	for (const TSharedPtr<FJsonValue>& V : *NodesArr)
	{
		const TSharedPtr<FJsonObject>* NodeObj = nullptr;
		if (!V.IsValid() || !V->TryGetObject(NodeObj) || !NodeObj || !(*NodeObj).IsValid())
		{
			++ImportFailures;
			Warnings.Add(MakeShared<FJsonValueString>(TEXT("node: expected an object")));
			continue;
		}

		FString LocalName;
		(*NodeObj)->TryGetStringField(TEXT("name"), LocalName);

		FString ClassName;
		if (!(*NodeObj)->TryGetStringField(TEXT("class"), ClassName) || ClassName.IsEmpty())
		{
			++ImportFailures;
			Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("node '%s': missing 'class'"), *LocalName)));
			continue;
		}

		UClass* SettingsClass = FindPCGSettingsClass(ClassName);
		if (!SettingsClass)
		{
			++ImportFailures;
			Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("node '%s': class not found or invalid: %s"), *LocalName, *ClassName)));
			continue;
		}

		// The pre-pass refused a same-name node of another class, so a match here is an in-place update.
		UPCGNode* Node = (!bReplace && !LocalName.IsEmpty()) ? MCPPCG::FindNode(Graph, LocalName) : nullptr;
		UPCGSettings* NodeSettings = Node ? const_cast<UPCGSettings*>(Node->GetSettings()) : nullptr;
		const bool bUpsert = NodeSettings != nullptr;
		if (bUpsert)
		{
			Node->Modify();
			// What this entry is about to overwrite, as an import entry the rollback replays.
			TSharedPtr<FJsonObject> Previous = MakeShared<FJsonObject>();
			Previous->SetStringField(TEXT("name"), Node->GetName());
			Previous->SetStringField(TEXT("class"), NodeSettings->GetClass()->GetName());
			if ((*NodeObj)->HasField(TEXT("posX"))) Previous->SetNumberField(TEXT("posX"), Node->PositionX);
			if ((*NodeObj)->HasField(TEXT("posY"))) Previous->SetNumberField(TEXT("posY"), Node->PositionY);
			const TSharedPtr<FJsonObject>* Incoming = nullptr;
			if ((*NodeObj)->TryGetObjectField(TEXT("settings"), Incoming) && Incoming)
			{
				TSharedPtr<FJsonObject> PrevSettings = MakeShared<FJsonObject>();
				for (const auto& Pair : (*Incoming)->Values)
				{
					FProperty* Leaf = nullptr;
					void* Addr = nullptr;
					UObject* Owner = nullptr;
					FString Err, Text;
					if (!MCPJsonProperty::ResolveDottedPath(NodeSettings, FString(*Pair.Key), Leaf, Addr, Owner, Err) || !Leaf || !Addr) continue;
					if (AsSelectorProp(Leaf)) PrevSettings->SetStringField(FString(*Pair.Key), PCGSelectorText(Addr));
					else
					{
						Leaf->ExportText_Direct(Text, Addr, Addr, Owner, PPF_None);
						PrevSettings->SetStringField(FString(*Pair.Key), Text);
					}
				}
				Previous->SetObjectField(TEXT("settings"), PrevSettings);
			}
			if ((*NodeObj)->HasField(TEXT("subgraph"))) ExportSubgraphSettings(NodeSettings, Previous);
			RollbackNodes.Add(MakeShared<FJsonValueObject>(Previous));
		}
		else
		{
			NodeSettings = NewObject<UPCGSettings>(Graph, SettingsClass, NAME_None, RF_Transactional);
			if (!NodeSettings)
			{
				++ImportFailures;
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("node '%s': failed to instantiate settings"), *LocalName)));
				continue;
			}

			// Node-owned settings stay editable in the PCG editor (#1087).
			Node = Graph->AddNode(NodeSettings);
			if (!Node)
			{
				++ImportFailures;
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("node '%s': AddNode failed"), *LocalName)));
				continue;
			}

			if (NodeSettings->GetOuter() != Node && !NodeSettings->GetOuter()->IsA<UPackage>())
			{
				NodeSettings->Rename(nullptr, Node, REN_DontCreateRedirectors | REN_DoNotDirty);
			}

			// #236: the new node takes the local name unless another object under the graph holds it.
			if (!LocalName.IsEmpty() && !ClaimNodeName(Graph, Node, LocalName))
			{
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("node '%s': name collision, kept engine-assigned '%s'"), *LocalName, *Node->GetName())));
			}
		}

		double PosX = 0, PosY = 0;
		if ((*NodeObj)->TryGetNumberField(TEXT("posX"), PosX)) Node->PositionX = (int32)PosX;
		if ((*NodeObj)->TryGetNumberField(TEXT("posY"), PosY)) Node->PositionY = (int32)PosY;

		// Apply settings via the same dotted-path JSON setter used by
		// set_pcg_node_settings (#149).
		const TSharedPtr<FJsonObject>* SettingsObj = nullptr;
		if ((*NodeObj)->TryGetObjectField(TEXT("settings"), SettingsObj) && SettingsObj && (*SettingsObj).IsValid())
		{
			NodeSettings->Modify();
			TArray<FString> AppliedKeys;
			TArray<FString> Recreated;
			TArray<TPair<FString, TSharedPtr<FJsonValue>>> PropertiesToSet;
			for (const auto& Pair : (*SettingsObj)->Values)
			{
				PropertiesToSet.Emplace(FString(*Pair.Key), Pair.Value);
			}
			ExpandInstancedFieldObjects(NodeSettings, PropertiesToSet);
			PropertiesToSet.StableSort([](const auto& A, const auto& B)
			{
				return IsSpawnerInstancedTypeKey(A.Key) && !IsSpawnerInstancedTypeKey(B.Key);
			});
			for (const auto& Pair : PropertiesToSet)
			{
				const FString& SettingName = Pair.Key;
				FString SubErr;
				if (SetPCGSettingFromJson(NodeSettings, SettingName, Pair.Value, SubErr))
				{
					++SettingsApplied;
					FinishPCGSettingWrite(NodeSettings, SettingName, Recreated, AppliedKeys);
				}
				else
				{
					++ImportFailures;
					Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("node '%s' setting '%s': %s"), *LocalName, *SettingName, *SubErr)));
				}
			}
			MCPNotifyPCGSettingsChanged(NodeSettings, AppliedKeys);
		}

		FString SubgraphError;
		if (!ImportSubgraphSettings(NodeSettings, *NodeObj, SubgraphError))
		{
			++ImportFailures;
			Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("node '%s': %s"), *LocalName, *SubgraphError)));
		}
		FString ParameterError;
		if (!ImportUserParameterNode(NodeSettings, *NodeObj, ParameterError))
		{
			++ImportFailures;
			Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("node '%s': %s"), *LocalName, *ParameterError)));
		}

		Node->PostEditChange();

		if (!LocalName.IsEmpty())
		{
			ByLocalName.Add(LocalName, Node);
		}
		if (bUpsert) Upserted.Add(MakeShared<FJsonValueString>(Node->GetName()));
		else
		{
			++NodesCreated;
			CreatedNames.Add(Node->GetName());
		}
	}

	// Connections. Resolve names via the local-name map first, then fall back
	// to the graph's own nodes (Input/Output/already-existing) by engine name.
	int32 ConnectionsMade = 0;
	if (bHasConnections)
	{
		auto Resolve = [&](const FString& Name) -> UPCGNode*
		{
			if (UPCGNode** Found = ByLocalName.Find(Name); Found && *Found) return *Found;
			return MCPPCG::FindNode(Graph, Name);
		};

		auto FirstOutputPin = [](UPCGNode* N) -> FName
		{
			if (!N) return NAME_None;
			const auto& Pins = N->GetOutputPins();
			return (Pins.Num() > 0 && Pins[0]) ? Pins[0]->Properties.Label : NAME_None;
		};

		auto FirstInputPin = [](UPCGNode* N) -> FName
		{
			if (!N) return NAME_None;
			const auto& Pins = N->GetInputPins();
			return (Pins.Num() > 0 && Pins[0]) ? Pins[0]->Properties.Label : NAME_None;
		};

		for (const TSharedPtr<FJsonValue>& V : *ConnsArr)
		{
			const TSharedPtr<FJsonObject>* CObj = nullptr;
			if (!V.IsValid() || !V->TryGetObject(CObj) || !CObj || !(*CObj).IsValid())
			{
				++ImportFailures;
				Warnings.Add(MakeShared<FJsonValueString>(TEXT("connection: expected an object")));
				continue;
			}

			FString From, To, FromPin, ToPin;
			(*CObj)->TryGetStringField(TEXT("from"), From);
			(*CObj)->TryGetStringField(TEXT("to"), To);
			(*CObj)->TryGetStringField(TEXT("fromPin"), FromPin);
			(*CObj)->TryGetStringField(TEXT("toPin"), ToPin);

			UPCGNode* SrcNode = Resolve(From);
			UPCGNode* DstNode = Resolve(To);
			if (!SrcNode)
			{
				++ImportFailures;
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("connection: source not found: %s"), *From)));
				continue;
			}
			if (!DstNode)
			{
				++ImportFailures;
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("connection: target not found: %s"), *To)));
				continue;
			}

			const FName SrcPinName = FromPin.IsEmpty() ? FirstOutputPin(SrcNode) : FName(*FromPin);
			const FName DstPinName = ToPin.IsEmpty() ? FirstInputPin(DstNode) : FName(*ToPin);

			if (SrcPinName == NAME_None || DstPinName == NAME_None)
			{
				++ImportFailures;
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("connection %s.%s -> %s.%s: pin not resolvable"), *From, *FromPin, *To, *ToPin)));
				continue;
			}

			SrcNode->Modify();
			DstNode->Modify();
#if UE_MCP_HAS_5_9_API
			// 5.9's TryAddEdge says why an edge is refused, as pcg(connect_nodes) reports it (#1828).
			FText RefusedBecause;
			const EPCGGraphConnectionResult Added = Graph->TryAddEdge(SrcNode, SrcPinName, DstNode, DstPinName, RefusedBecause);
			if (Added != EPCGGraphConnectionResult::Success)
			{
				++ImportFailures;
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("connection %s.%s -> %s.%s: %s (%s)"), *From, *SrcPinName.ToString(), *To, *DstPinName.ToString(),
					*StaticEnum<EPCGGraphConnectionResult>()->GetNameStringByValue(static_cast<int64>(Added)), *RefusedBecause.ToString())));
				continue;
			}
#else
			if (!Graph->AddEdge(SrcNode, SrcPinName, DstNode, DstPinName))
			{
				++ImportFailures;
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("connection %s.%s -> %s.%s: AddEdge failed (incompatible or duplicate?)"), *From, *SrcPinName.ToString(), *To, *DstPinName.ToString())));
				continue;
			}
#endif
			// #304: verify the UPCGEdge object was actually instantiated. Some
			// pin/label combinations return success from AddEdge while leaving
			// no edge in either pin's Edges array; those phantom connections
			// were previously counted toward connectionsMade and made the
			// import look healthier than the on-disk asset.
			UPCGPin* VerifySrcPin = nullptr;
			UPCGPin* VerifyDstPin = nullptr;
			for (const TObjectPtr<UPCGPin>& P : SrcNode->GetOutputPins())
			{
				if (P && P->Properties.Label == SrcPinName) { VerifySrcPin = P; break; }
			}
			for (const TObjectPtr<UPCGPin>& P : DstNode->GetInputPins())
			{
				if (P && P->Properties.Label == DstPinName) { VerifyDstPin = P; break; }
			}
			bool bVerified = false;
			if (VerifySrcPin && VerifyDstPin)
			{
				for (const TObjectPtr<UPCGEdge>& Edge : VerifySrcPin->Edges)
				{
					if (Edge && Edge->InputPin == VerifySrcPin && Edge->OutputPin == VerifyDstPin)
					{
						bVerified = true;
						break;
					}
				}
			}
			if (bVerified)
			{
				++ConnectionsMade;
				CreatedEdges.Add(MCPPCG::FEdgeKey{ SrcNode->GetName(), SrcPinName.ToString(), DstNode->GetName(), DstPinName.ToString() }.ToJson());
			}
			else
			{
				++ImportFailures;
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(
					TEXT("connection %s.%s -> %s.%s: AddEdge returned success but no UPCGEdge persisted (pin label mismatch?)"),
					*From, *SrcPinName.ToString(), *To, *DstPinName.ToString())));
			}
		}
	}

	Graph->PostEditChange();
	if (UPackage* Pkg = Graph->GetOutermost()) { Pkg->MarkPackageDirty(); }
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Graph, SaveError);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetBoolField(TEXT("replace"), bReplace);
	Result->SetNumberField(TEXT("nodesRemoved"), Removed);
	Result->SetNumberField(TEXT("nodesCreated"), NodesCreated);
	Result->SetNumberField(TEXT("nodesUpdated"), Upserted.Num());
	if (ConnectionsRemoved > 0) Result->SetNumberField(TEXT("connectionsRemoved"), ConnectionsRemoved);
	if (Upserted.Num() > 0) Result->SetArrayField(TEXT("updatedNodes"), Upserted);
	Result->SetNumberField(TEXT("connectionsMade"), ConnectionsMade);
	Result->SetNumberField(TEXT("settingsApplied"), SettingsApplied);
	if (Warnings.Num() > 0) Result->SetArrayField(TEXT("warnings"), Warnings);
	if (ImportFailures > 0)
	{
		// Renamed nodes still land; only missing nodes, settings or edges fail the import.
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("The import could not apply %d node(s), setting(s) or connection(s). See warnings and rollbackNote."),
			ImportFailures));
	}

	if (Snapshot.IsValid())
	{
		// Rollback: import the snapshot taken before the write, with replace=true
		// so what this call built is torn out rather than merged with it. The
		// snapshot came from export_pcg_graph, whose nodes/connections shape is
		// the shape this action reads.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), AssetPath);
		Payload->SetBoolField(TEXT("replace"), true);
		Payload->SetField(TEXT("nodes"), Snapshot->TryGetField(TEXT("nodes")));
		if (Snapshot->HasField(TEXT("connections")))
		{
			Payload->SetField(TEXT("connections"), Snapshot->TryGetField(TEXT("connections")));
		}
		MCPSetRollback(Result, TEXT("import_pcg_graph"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The rollback rebuilds the graph from a snapshot taken before this call: each node's class, name, position, every edge, and the settings the export captured. A name another object under the graph still holds falls back to an engine-assigned one, listed in that call's warnings. Settings the export cannot see (properties not flagged editable) return to their class default. Subgraph assignments and parameter overrides are restored from the subgraph snapshot. Other instanced subobjects such as a spawner's mesh selector are not exported, so they come back as the class default and their contents (mesh entries) have to be rewritten, e.g. with set_static_mesh_spawner_meshes."));
	}
	else if (!bReplace)
	{
		// Rollback of an additive import: remove what it created, cut the edges it added between nodes that
		// stay, and write back the values it overwrote on nodes it updated. Sized by the change, not the graph (#1331).
		TArray<TSharedPtr<FJsonValue>> RemoveNames;
		TSet<FString> Created(CreatedNames);
		for (const FString& Name : CreatedNames) RemoveNames.Add(MakeShared<FJsonValueString>(Name));
		TArray<TSharedPtr<FJsonValue>> CutEdges;
		for (const TSharedPtr<FJsonValue>& Edge : CreatedEdges)
		{
			const TSharedPtr<FJsonObject>& E = Edge->AsObject();
			if (!Created.Contains(E->GetStringField(TEXT("from"))) && !Created.Contains(E->GetStringField(TEXT("to")))) CutEdges.Add(Edge);
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), AssetPath);
		Payload->SetBoolField(TEXT("replace"), false);
		Payload->SetArrayField(TEXT("nodes"), RollbackNodes);
		Payload->SetArrayField(TEXT("removeNodes"), RemoveNames);
		Payload->SetArrayField(TEXT("removeConnections"), CutEdges);
		MCPSetRollback(Result, TEXT("import_pcg_graph"), Payload);
		const bool bLossy = Removed > 0 || ConnectionsRemoved > 0;
		Result->SetBoolField(TEXT("rollbackLossy"), bLossy);
		if (bLossy)
		{
			Result->SetStringField(TEXT("rollbackNote"), TEXT("Nodes and edges this call removed through removeNodes or removeConnections do not come back. Snapshot with export_pcg_graph first if they have to."));
		}
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The graph could not be exported before the import, so there is no snapshot to restore from and no other call undoes a bulk import."));
	}
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	return MCPResult(Result);
}


TSharedPtr<FJsonValue> FPCGHandlers::ExportGraph(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	// Read before anything can fail (#1057).
	const bool bIncludeSettings = OptionalBool(Params, TEXT("includeSettings"), true);

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));

	// #235: editor layout (NodePosX/NodePosY) lives on UPCGEditorGraphNodeBase
	// in the asset's UPCGEditorGraph. The runtime UPCGNode::PositionX/Y is
	// only populated when the node was authored through this bridge - the PCG
	// editor never writes back to it. Build a lookup so editor-authored
	// graphs round-trip their hand-laid-out positions.
	// Use reflection instead of including private PCG editor graph-node headers.
	TMap<const UPCGNode*, const UEdGraphNode*> EditorNodeByPCGNode;
	for (TObjectIterator<UEdGraphNode> It; It; ++It)
	{
		const UEdGraphNode* EdNode = *It;
		if (!EdNode || EdNode->IsTemplate()) continue;
		const FObjectPropertyBase* PCGNodeProp = FindFProperty<FObjectPropertyBase>(EdNode->GetClass(), TEXT("PCGNode"));
		if (!PCGNodeProp) continue;
		const UPCGNode* PCGN = Cast<UPCGNode>(PCGNodeProp->GetObjectPropertyValue_InContainer(EdNode));
		if (!PCGN) continue;
		if (PCGN->GetTypedOuter<UPCGGraph>() == Graph)
		{
			EditorNodeByPCGNode.Add(PCGN, EdNode);
		}
	}

	TArray<TSharedPtr<FJsonValue>> NodesArr;
	for (const UPCGNode* Node : Graph->GetNodes())
	{
		if (!Node) continue;

		TSharedPtr<FJsonObject> NodeObj = MakeShared<FJsonObject>();
		NodeObj->SetStringField(TEXT("name"), Node->GetName());

		double PosX = Node->PositionX;
		double PosY = Node->PositionY;
		if (const UEdGraphNode* const* EdNodePtr = EditorNodeByPCGNode.Find(Node); EdNodePtr && *EdNodePtr)
		{
			PosX = (*EdNodePtr)->NodePosX;
			PosY = (*EdNodePtr)->NodePosY;
		}
		NodeObj->SetNumberField(TEXT("posX"), PosX);
		NodeObj->SetNumberField(TEXT("posY"), PosY);
		// Read only: import_graph ignores them, and wires connections by these labels.
		MCPPCG::SetPinLabelFields(Node, NodeObj);

		const UPCGSettings* Settings = Node->GetSettings();
		if (Settings)
		{
			NodeObj->SetStringField(TEXT("class"), Settings->GetClass()->GetName());

			if (bIncludeSettings)
			{
				ExportSubgraphSettings(Settings, NodeObj);
				ExportUserParameterNode(Settings, NodeObj);
				TSharedPtr<FJsonObject> SettingsOut = MakeShared<FJsonObject>();
				TArray<TSharedPtr<FJsonValue>> OmittedInstanced;
				for (TFieldIterator<FProperty> It(Settings->GetClass()); It; ++It)
				{
					FProperty* Prop = *It;
					if (!Prop || !Prop->HasAnyPropertyFlags(CPF_Edit)) continue;
					if (IsInstancedObjectProp(Prop))
					{
						if (Prop->GetFName() != FName(TEXT("SubgraphInstance")) || !NodeObj->HasField(TEXT("subgraph")))
						{
							OmittedInstanced.Add(MakeShared<FJsonValueString>(Prop->GetName()));
						}
						continue;
					}
					const void* Addr = Prop->ContainerPtrToValuePtr<void>(Settings);
					SettingsOut->SetField(Prop->GetName(), SerializePropForExport(Prop, Addr));
				}
				NodeObj->SetObjectField(TEXT("settings"), SettingsOut);
				if (OmittedInstanced.Num() > 0)
				{
					NodeObj->SetArrayField(TEXT("omittedInstancedProperties"), OmittedInstanced);
				}
			}
		}

		NodesArr.Add(MakeShared<FJsonValueObject>(NodeObj));
	}

	// Edges - same shape as read_pcg_graph (#217), reused so import/export speak
	// the same vocabulary. Walk every output pin, including Input/Output specials.
	auto EmitEdgesFromNode = [](const UPCGNode* From, TArray<TSharedPtr<FJsonValue>>& OutEdges)
	{
		if (!From) return;
		for (const TObjectPtr<UPCGPin>& OutPin : From->GetOutputPins())
		{
			if (!OutPin) continue;
			for (const TObjectPtr<UPCGEdge>& Edge : OutPin->Edges)
			{
				if (!Edge) continue;
				const UPCGPin* OtherPin = Edge->InputPin == OutPin ? Edge->OutputPin.Get() : Edge->InputPin.Get();
				const UPCGNode* ToNode = OtherPin ? OtherPin->Node.Get() : nullptr;
				if (!OtherPin || !ToNode) continue;
				TSharedPtr<FJsonObject> EdgeObj = MakeShared<FJsonObject>();
				EdgeObj->SetStringField(TEXT("from"), From->GetName());
				EdgeObj->SetStringField(TEXT("fromPin"), OutPin->Properties.Label.ToString());
				EdgeObj->SetStringField(TEXT("to"), ToNode->GetName());
				EdgeObj->SetStringField(TEXT("toPin"), OtherPin->Properties.Label.ToString());
				OutEdges.Add(MakeShared<FJsonValueObject>(EdgeObj));
			}
		}
	};

	TArray<TSharedPtr<FJsonValue>> ConnsArr;
	if (const UPCGNode* InputNode = Graph->GetInputNode())
	{
		EmitEdgesFromNode(InputNode, ConnsArr);
	}
	for (const UPCGNode* Node : Graph->GetNodes())
	{
		EmitEdgesFromNode(Node, ConnsArr);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("name"), Graph->GetName());
	Result->SetArrayField(TEXT("nodes"), NodesArr);
	Result->SetArrayField(TEXT("connections"), ConnsArr);
	Result->SetNumberField(TEXT("nodeCount"), NodesArr.Num());
	Result->SetNumberField(TEXT("connectionCount"), ConnsArr.Num());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FPCGHandlers::UnwrapInstanceNodes(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const FString OnlyNode = OptionalString(Params, TEXT("nodeName"));

	UPCGGraph* Graph = LoadAssetByPath<UPCGGraph>(AssetPath);
	if (!Graph) return MCPAssetLoadError(AssetPath, TEXT("PCGGraph"));
	if (MCPIsProtectedAssetPath(Graph->GetPathName()))
	{
		return MCPProtectedPathError(Graph->GetPathName());
	}

	TArray<UPCGNode*> Targets;
	if (!OnlyNode.IsEmpty())
	{
		UPCGNode* Node = MCPPCG::FindNode(Graph, OnlyNode);
		if (!Node) return MCPPCG::NodeNotFoundError(Graph, OnlyNode);
		Targets.Add(Node);
	}
	else
	{
		for (UPCGNode* Node : Graph->GetNodes())
		{
			if (Node) Targets.Add(Node);
		}
	}

	auto CountEdges = [](const UPCGNode* Node) -> int32
	{
		int32 Count = 0;
		for (const TObjectPtr<UPCGPin>& Pin : Node->GetInputPins()) { if (Pin) Count += Pin->Edges.Num(); }
		for (const TObjectPtr<UPCGPin>& Pin : Node->GetOutputPins()) { if (Pin) Count += Pin->Edges.Num(); }
		return Count;
	};

	if (auto Blocked = MCPAssetWriteBlockedError(Graph, AssetPath, TEXT("unwrap instance nodes in this PCG graph"))) return Blocked;
	FScopedTransaction Transaction(NSLOCTEXT("UEMCPBridge", "UnwrapPCGInstanceNodes", "Unwrap PCG Instance Nodes"));
	Graph->Modify();

	TArray<TSharedPtr<FJsonValue>> Unwrapped;
	TArray<TSharedPtr<FJsonValue>> Warnings;
	int32 AlreadyOwned = 0;
	for (UPCGNode* Node : Targets)
	{
		if (!Node->IsInstance())
		{
			++AlreadyOwned;
			continue;
		}

		UPCGSettingsInterface* Wrapper = Node->GetSettingsInterface();
		UPCGSettings* Inner = Node->GetSettings();
		if (!Wrapper || !Inner)
		{
			Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("node '%s': instance has no settings to unwrap"), *Node->GetName())));
			continue;
		}

		const int32 EdgesBefore = CountEdges(Node);
		Node->Modify();

		// Settings the node already owns are adopted as they are. Anything else
		// (a shared settings asset, or settings outered to the wrapper) is copied
		// into the node, because SetSettingsInterface discards the wrapper.
		const bool bCopied = Inner->GetOuter() != Node;
		UPCGSettings* Owned = Inner;
		if (bCopied)
		{
			Owned = DuplicateObject<UPCGSettings>(Inner, Node);
			if (!Owned)
			{
				Warnings.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("node '%s': failed to copy settings %s"), *Node->GetName(), *Inner->GetPathName())));
				continue;
			}
		}
		Owned->SetFlags(RF_Transactional);
		Owned->Modify();
		Owned->bEnabled = Wrapper->bEnabled;

		// Same settings class, so the pins and the edges on them are unchanged.
		Node->SetSettingsInterface(Owned, /*bUpdatePins=*/false);
		Node->PostEditChange();

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("nodeName"), Node->GetName());
		Row->SetStringField(TEXT("settingsClass"), Owned->GetClass()->GetName());
		Row->SetStringField(TEXT("settingsPath"), Owned->GetPathName());
		Row->SetBoolField(TEXT("copiedSettings"), bCopied);
		if (bCopied) Row->SetStringField(TEXT("copiedFrom"), Inner->GetPathName());
		Row->SetNumberField(TEXT("edgesBefore"), EdgesBefore);
		Row->SetNumberField(TEXT("edgesAfter"), CountEdges(Node));
		Unwrapped.Add(MakeShared<FJsonValueObject>(Row));
	}

	bool bSaved = false;
	FString SaveError;
	if (Unwrapped.Num() > 0)
	{
		Graph->PostEditChange();
		if (UPackage* Pkg = Graph->GetOutermost()) { Pkg->MarkPackageDirty(); }
		bSaved = SaveAssetPackageChecked(Graph, SaveError);
	}

	auto Result = MCPSuccess();
	if (Unwrapped.Num() > 0) MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetArrayField(TEXT("unwrapped"), Unwrapped);
	Result->SetNumberField(TEXT("unwrappedCount"), Unwrapped.Num());
	Result->SetNumberField(TEXT("alreadyOwnedCount"), AlreadyOwned);
	Result->SetBoolField(TEXT("unchanged"), Unwrapped.Num() == 0);
	if (Warnings.Num() > 0) Result->SetArrayField(TEXT("warnings"), Warnings);
	MCPSetNoRollback(Result, TEXT("Unwrapping discards the UPCGSettingsInstance wrappers, and no bridge action builds instance nodes to restore them. Editor undo reverts it."));
	if (Unwrapped.Num() > 0) MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	else Result->SetBoolField(TEXT("saved"), false);
	return MCPResult(Result);
}
