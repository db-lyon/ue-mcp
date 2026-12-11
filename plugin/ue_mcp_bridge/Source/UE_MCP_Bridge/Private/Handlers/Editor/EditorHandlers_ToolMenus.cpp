// Editor tool-menu surface (#2107): enumerate registered menus with their
// sections and entries, remove entries, sections or whole menus for a UI
// simplification pass, and read the Content Browser data sources. The Python
// binding has no entries iterator, so none of this was reachable before.
//
// Translation-unit partition of FEditorHandlers; registration lives in
// EditorHandlers.cpp.

#include "EditorHandlers.h"
#include "HandlerUtils.h"

#include "Editor.h"
#include "EditorSubsystem.h"
#include "ToolMenus.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"
#include "ToolMenuEntry.h"
#include "UObject/UnrealType.h"

namespace
{
	/** Every registered menu name, read off UToolMenus' private Menus map by reflection. */
	TArray<FName> MCPToolMenuNames(UToolMenus* Menus)
	{
		TArray<FName> Names;
		FMapProperty* MapProp = CastField<FMapProperty>(UToolMenus::StaticClass()->FindPropertyByName(TEXT("Menus")));
		if (!MapProp || !CastField<FNameProperty>(MapProp->KeyProp)) return Names;
		FScriptMapHelper Helper(MapProp, MapProp->ContainerPtrToValuePtr<void>(Menus));
		for (FScriptMapHelper::FIterator It(Helper); It; ++It)
		{
			Names.Add(*reinterpret_cast<const FName*>(Helper.GetKeyPtr(It)));
		}
		Names.Sort(FNameLexicalLess());
		return Names;
	}

	const TCHAR* MCPToolMenuBlockType(EMultiBlockType T)
	{
		switch (T)
		{
		case EMultiBlockType::ButtonRow: return TEXT("ButtonRow");
		case EMultiBlockType::EditableText: return TEXT("EditableText");
		case EMultiBlockType::Heading: return TEXT("Heading");
		case EMultiBlockType::MenuEntry: return TEXT("MenuEntry");
		case EMultiBlockType::Separator: return TEXT("Separator");
		case EMultiBlockType::ToolBarButton: return TEXT("ToolBarButton");
		case EMultiBlockType::ToolBarComboButton: return TEXT("ToolBarComboButton");
		case EMultiBlockType::Widget: return TEXT("Widget");
		default: return TEXT("None");
		}
	}

	/**
	 * A label or tooltip, without running its getter. A bound attribute is a
	 * delegate into the owning module, written to run while its menu is open;
	 * called cold it can read state that does not exist yet (the Rewind
	 * Debugger's menu labels dereference a null pointer), so it is reported as
	 * dynamic instead.
	 */
	FString MCPToolMenuText(const TAttribute<FText>& Attr, bool& bOutDynamic)
	{
		if (Attr.IsBound())
		{
			bOutDynamic = true;
			return FString();
		}
		return Attr.Get().ToString();
	}

	TSharedPtr<FJsonObject> MCPToolMenuDescribe(const UToolMenu* Menu, bool bEntries)
	{
		TSharedPtr<FJsonObject> M = MakeShared<FJsonObject>();
		M->SetStringField(TEXT("name"), Menu->MenuName.ToString());
		M->SetStringField(TEXT("parent"), Menu->MenuParent.ToString());
		M->SetNumberField(TEXT("sectionCount"), Menu->Sections.Num());
		if (!bEntries) return M;
		TArray<TSharedPtr<FJsonValue>> Sections;
		for (const FToolMenuSection& Section : Menu->Sections)
		{
			TSharedPtr<FJsonObject> S = MakeShared<FJsonObject>();
			S->SetStringField(TEXT("name"), Section.Name.ToString());
			bool bSectionDynamic = false;
			S->SetStringField(TEXT("label"), MCPToolMenuText(Section.Label, bSectionDynamic));
			if (bSectionDynamic) S->SetBoolField(TEXT("dynamicLabel"), true);
			TArray<TSharedPtr<FJsonValue>> Entries;
			for (const FToolMenuEntry& Entry : Section.Blocks)
			{
				TSharedPtr<FJsonObject> E = MakeShared<FJsonObject>();
				E->SetStringField(TEXT("name"), Entry.Name.ToString());
				E->SetStringField(TEXT("type"), MCPToolMenuBlockType(Entry.Type));
				bool bDynamic = false;
				E->SetStringField(TEXT("label"), MCPToolMenuText(Entry.Label, bDynamic));
				E->SetStringField(TEXT("tooltip"), MCPToolMenuText(Entry.ToolTip, bDynamic));
				if (bDynamic) E->SetBoolField(TEXT("dynamicText"), true);
				if (Entry.IsSubMenu()) E->SetBoolField(TEXT("subMenu"), true);
				Entries.Add(MakeShared<FJsonValueObject>(E));
			}
			S->SetArrayField(TEXT("entries"), Entries);
			Sections.Add(MakeShared<FJsonValueObject>(S));
		}
		M->SetArrayField(TEXT("sections"), Sections);
		return M;
	}

	/** Call a no-argument UFUNCTION that returns TArray<FName>. */
	bool MCPToolMenuCallNameArray(UObject* Obj, const TCHAR* FunctionName, TArray<FString>& Out)
	{
		UFunction* Func = Obj ? Obj->FindFunction(FName(FunctionName)) : nullptr;
		if (!Func) return false;
		TArray<uint8> Buffer;
		Buffer.SetNumZeroed(FMath::Max<int32>(Func->ParmsSize, 1));
		for (TFieldIterator<FProperty> It(Func); It && It->HasAnyPropertyFlags(CPF_Parm); ++It) It->InitializeValue_InContainer(Buffer.GetData());
		Obj->ProcessEvent(Func, Buffer.GetData());
		bool bRead = false;
		if (FArrayProperty* Ret = CastField<FArrayProperty>(Func->GetReturnProperty()))
		{
			if (CastField<FNameProperty>(Ret->Inner))
			{
				FScriptArrayHelper Helper(Ret, Ret->ContainerPtrToValuePtr<void>(Buffer.GetData()));
				for (int32 i = 0; i < Helper.Num(); ++i) Out.Add(reinterpret_cast<const FName*>(Helper.GetRawPtr(i))->ToString());
				bRead = true;
			}
		}
		for (TFieldIterator<FProperty> It(Func); It && It->HasAnyPropertyFlags(CPF_Parm); ++It) It->DestroyValue_InContainer(Buffer.GetData());
		return bRead;
	}
}

TSharedPtr<FJsonValue> FEditorHandlers::DumpToolMenus(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("menuPath"), TEXT("namePattern"), TEXT("includeEntries"), TEXT("limit") });
	const FString MenuPath = OptionalString(Params, TEXT("menuPath"));
	const FString Pattern = OptionalString(Params, TEXT("namePattern"));
	const int32 Limit = FMath::Clamp(OptionalInt(Params, TEXT("limit"), 200), 1, 5000);
	UToolMenus* Menus = UToolMenus::Get();
	if (!Menus) return MCPError(TEXT("The ToolMenus system is not available"));

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	if (!MenuPath.IsEmpty())
	{
		UToolMenu* Menu = Menus->FindMenu(FName(*MenuPath));
		if (!Menu)
		{
			return MCPError(FString::Printf(TEXT("No menu '%s' is registered. dump_tool_menus with namePattern lists the names (ContentBrowser, LevelEditor.MainMenu, ...)"), *MenuPath));
		}
		Result->SetObjectField(TEXT("menu"), MCPToolMenuDescribe(Menu, true));
		return MCPResult(Result);
	}

	const bool bEntries = OptionalBool(Params, TEXT("includeEntries"), false);
	TArray<FName> Names = MCPToolMenuNames(Menus);
	TArray<TSharedPtr<FJsonValue>> Rows;
	int32 Matched = 0;
	for (const FName& Name : Names)
	{
		const FString S = Name.ToString();
		if (!Pattern.IsEmpty() && !S.MatchesWildcard(Pattern) && !S.Contains(Pattern)) continue;
		++Matched;
		if (Rows.Num() >= Limit) continue;
		if (UToolMenu* Menu = Menus->FindMenu(Name)) Rows.Add(MakeShared<FJsonValueObject>(MCPToolMenuDescribe(Menu, bEntries)));
	}
	Result->SetNumberField(TEXT("registered"), Names.Num());
	Result->SetNumberField(TEXT("matched"), Matched);
	Result->SetBoolField(TEXT("truncated"), Matched > Rows.Num());
	Result->SetArrayField(TEXT("menus"), Rows);
	return MCPResult(Result);
}

namespace
{
	/** Entries remove_menu_entries took out, per menu, so restore can put them back. */
	struct FMCPRemovedMenuEntry
	{
		FName Section;
		FToolMenuEntry Entry;
	};
	TMap<FName, TArray<FMCPRemovedMenuEntry>>& MCPRemovedMenuEntries()
	{
		static TMap<FName, TArray<FMCPRemovedMenuEntry>> Removed;
		return Removed;
	}
}

TSharedPtr<FJsonValue> FEditorHandlers::RemoveMenuEntries(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("menuPath"), TEXT("entryNames"), TEXT("section"), TEXT("wholeMenu"), TEXT("restore") });
	FString MenuPath;
	if (auto Err = RequireString(Params, TEXT("menuPath"), MenuPath)) return Err;
	const FString SectionName = OptionalString(Params, TEXT("section"));
	const bool bWhole = OptionalBool(Params, TEXT("wholeMenu"), false);

	if (OptionalBool(Params, TEXT("restore"), false))
	{
		// The inverse of an entry removal: put back what this session took out of the menu.
		UToolMenus* RestoreMenus = UToolMenus::Get();
		UToolMenu* RestoreMenu = RestoreMenus ? RestoreMenus->FindMenu(FName(*MenuPath)) : nullptr;
		if (!RestoreMenu) return MCPError(FString::Printf(TEXT("No menu '%s' is registered; dump_tool_menus lists them"), *MenuPath));
		TArray<FMCPRemovedMenuEntry> Pending;
		MCPRemovedMenuEntries().RemoveAndCopyValue(RestoreMenu->MenuName, Pending);
		TArray<FString> Restored;
		int32 AlreadyPresent = 0;
		for (const FMCPRemovedMenuEntry& Item : Pending)
		{
			FToolMenuSection& Section = RestoreMenu->FindOrAddSection(Item.Section);
			if (Section.FindEntry(Item.Entry.Name)) { ++AlreadyPresent; continue; }
			Section.AddEntry(Item.Entry);
			Restored.Add(FString::Printf(TEXT("%s.%s"), *Item.Section.ToString(), *Item.Entry.Name.ToString()));
		}
		RestoreMenus->RefreshAllWidgets();
		TSharedPtr<FJsonObject> RestoreResult = MCPSuccess();
		RestoreResult->SetArrayField(TEXT("restored"), MCPStringListToJson(Restored));
		RestoreResult->SetNumberField(TEXT("alreadyPresent"), AlreadyPresent);
		RestoreResult->SetBoolField(TEXT("changed"), Restored.Num() > 0);
		return MCPResult(RestoreResult);
	}
	TArray<FString> EntryNames;
	const TArray<TSharedPtr<FJsonValue>>* EntryValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("entryNames"), EntryValues) && EntryValues)
	{
		for (const TSharedPtr<FJsonValue>& V : *EntryValues) EntryNames.Add(V->AsString());
	}
	if (!bWhole && SectionName.IsEmpty() && EntryNames.Num() == 0)
	{
		return MCPError(TEXT("Say what to remove: entryNames, section (the whole section, or the section the entries are in), or wholeMenu: true"));
	}
	UToolMenus* Menus = UToolMenus::Get();
	UToolMenu* Menu = Menus ? Menus->FindMenu(FName(*MenuPath)) : nullptr;
	if (!Menu) return MCPError(FString::Printf(TEXT("No menu '%s' is registered; dump_tool_menus lists them"), *MenuPath));

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	TArray<TSharedPtr<FJsonValue>> Removed;
	TArray<FString> NotFound;
	if (bWhole)
	{
		Menus->RemoveMenu(Menu->MenuName);
		Removed.Add(MakeShared<FJsonValueString>(MenuPath));
	}
	else if (EntryNames.Num() == 0)
	{
		if (!Menu->FindSection(FName(*SectionName))) return MCPError(FString::Printf(TEXT("Menu '%s' has no section '%s'"), *MenuPath, *SectionName));
		Menus->RemoveSection(Menu->MenuName, FName(*SectionName));
		Removed.Add(MakeShared<FJsonValueString>(SectionName));
	}
	else
	{
		for (const FString& EntryName : EntryNames)
		{
			bool bFound = false;
			for (FToolMenuSection& Section : Menu->Sections)
			{
				if (!SectionName.IsEmpty() && Section.Name != FName(*SectionName)) continue;
				if (const FToolMenuEntry* Existing = Section.FindEntry(FName(*EntryName)))
				{
					MCPRemovedMenuEntries().FindOrAdd(Menu->MenuName).Add({ Section.Name, *Existing });
					Menus->RemoveEntry(Menu->MenuName, Section.Name, FName(*EntryName));
					Removed.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s.%s"), *Section.Name.ToString(), *EntryName)));
					bFound = true;
					break;
				}
			}
			if (!bFound) NotFound.Add(EntryName);
		}
	}
	Menus->RefreshAllWidgets();
	Result->SetArrayField(TEXT("removed"), Removed);
	Result->SetArrayField(TEXT("notFound"), MCPStringListToJson(NotFound));
	Result->SetBoolField(TEXT("changed"), Removed.Num() > 0);
	Result->SetStringField(TEXT("note"), TEXT("In memory only: the menus come back when the editor restarts or the owning module registers them again."));
	if (bWhole || EntryNames.Num() == 0)
	{
		MCPSetNoRollback(Result, TEXT("A removed section or menu is not kept, so it cannot be put back in this session; restarting the editor restores it"));
	}
	else if (Removed.Num() > 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("menuPath"), MenuPath);
		Payload->SetBoolField(TEXT("restore"), true);
		MCPSetRollback(Result, TEXT("remove_menu_entries"), Payload);
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FEditorHandlers::ListContentBrowserDataSources(const TSharedPtr<FJsonObject>& Params)
{
	UClass* SubsystemClass = LoadClass<UEditorSubsystem>(nullptr, TEXT("/Script/ContentBrowserData.ContentBrowserDataSubsystem"));
	UEditorSubsystem* Subsystem = (GEditor && SubsystemClass) ? GEditor->GetEditorSubsystemBase(SubsystemClass) : nullptr;
	if (!Subsystem) return MCPError(TEXT("The ContentBrowserData subsystem is not available in this editor"));
	TArray<FString> Available, Active;
	MCPToolMenuCallNameArray(Subsystem, TEXT("GetAvailableDataSources"), Available);
	MCPToolMenuCallNameArray(Subsystem, TEXT("GetActiveDataSources"), Active);
	TArray<FString> Functions;
	for (TFieldIterator<UFunction> It(SubsystemClass, EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		if (It->HasAnyFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintPure)) Functions.Add(It->GetName());
	}
	Functions.Sort();
	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetArrayField(TEXT("availableDataSources"), MCPStringListToJson(Available));
	Result->SetArrayField(TEXT("activeDataSources"), MCPStringListToJson(Active));
	Result->SetArrayField(TEXT("functions"), MCPStringListToJson(Functions));
	return MCPResult(Result);
}
