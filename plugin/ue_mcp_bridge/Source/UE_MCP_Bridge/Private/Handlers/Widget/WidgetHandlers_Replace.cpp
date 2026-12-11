// replace_widget_class (#2222): swap a widget in a Widget Blueprint for one of
// another class in place. The new widget takes the old one's name (so its GUID,
// its variable, BindWidget members, property bindings and explicit navigation
// that name it keep working), its slot in the parent (so layout and sibling
// order stay), its children with their slot settings, and the properties the
// two classes share. By default it keeps the new class's style defaults, which
// is what migrating buttons to a styled subclass needs.

#include "WidgetHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "WidgetGuidMap.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetNavigation.h"
#include "Components/PanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/Widget.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace MCPWidgetReplace
{
	enum class ECopy : uint8 { NonStyle, All, None };

	const UClass* CommonAncestor(const UClass* A, const UClass* B)
	{
		for (const UClass* C = A; C; C = C->GetSuperClass())
		{
			if (B->IsChildOf(C)) return C;
		}
		return UWidget::StaticClass();
	}

	bool IsStyleProperty(const FProperty* Property)
	{
		FString Category = Property->GetMetaData(TEXT("Category"));
		Category.Split(TEXT("|"), &Category, nullptr);
		if (Category.Equals(TEXT("Appearance"), ESearchCase::IgnoreCase) || Category.Equals(TEXT("Style"), ESearchCase::IgnoreCase)) return true;
		const FStructProperty* Struct = CastField<FStructProperty>(Property);
		return Struct && Struct->Struct->GetName().EndsWith(TEXT("Style"));
	}

	/** Properties a copy may carry: edited on the class, held by value, and not
	 *  the slot or navigation, which are moved on their own. */
	bool IsCopyable(const FProperty* Property)
	{
		if (!Property->HasAnyPropertyFlags(CPF_Edit) || Property->HasAnyPropertyFlags(CPF_Transient | CPF_InstancedReference | CPF_EditConst)) return false;
		const FName Name = Property->GetFName();
		return Name != TEXT("Slot") && Name != TEXT("Navigation");
	}

	void CopySlot(UPanelSlot* From, UPanelSlot* To)
	{
		if (!From || !To) return;
		const UClass* Shared = CommonAncestor(From->GetClass(), To->GetClass());
		for (TFieldIterator<FProperty> It(Shared); It; ++It)
		{
			const FName Name = It->GetFName();
			if (Name == TEXT("Parent") || Name == TEXT("Content")) continue;
			if (It->HasAnyPropertyFlags(CPF_Transient) || !It->HasAnyPropertyFlags(CPF_Edit)) continue;
			It->CopyCompleteValue_InContainer(To, From);
		}
		To->SynchronizeProperties();
	}
}

TSharedPtr<FJsonValue> FWidgetHandlers::ReplaceWidgetClass(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPWidgetReplace;
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("widgetName"), TEXT("newClass"), TEXT("copyProperties"), TEXT("dryRun"), TEXT("save") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString WidgetName;
	if (auto Err = RequireString(Params, TEXT("widgetName"), WidgetName)) return Err;
	FString NewClassName;
	if (auto Err = RequireString(Params, TEXT("newClass"), NewClassName)) return Err;
	const FString CopyWord = OptionalString(Params, TEXT("copyProperties"), TEXT("nonStyle"));
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), false);
	ECopy Copy = ECopy::NonStyle;
	if (CopyWord.Equals(TEXT("all"), ESearchCase::IgnoreCase)) Copy = ECopy::All;
	else if (CopyWord.Equals(TEXT("none"), ESearchCase::IgnoreCase)) Copy = ECopy::None;
	else if (!CopyWord.Equals(TEXT("nonStyle"), ESearchCase::IgnoreCase))
		return MCPError(FString::Printf(TEXT("copyProperties must be nonStyle, all or none, not '%s'"), *CopyWord));

	UClass* NewClass = MCPWidget::ResolveWidgetClass(NewClassName);
	if (!NewClass || !NewClass->IsChildOf(UWidget::StaticClass()))
		return MCPError(FString::Printf(TEXT("newClass '%s' is not a widget class"), *NewClassName));
	if (NewClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		return MCPError(FString::Printf(TEXT("newClass '%s' is abstract or deprecated"), *NewClass->GetPathName()));

	TSharedPtr<FJsonValue> ResolveError;
	UWidgetBlueprint* WidgetBP = MCPWidget::ResolveWidgetBlueprintOrError(AssetPath, ResolveError);
	if (!WidgetBP) return ResolveError;
	if (!WidgetBP->WidgetTree) return MCPWidget::MissingWidgetTreeError(AssetPath);
	UWidgetTree* Tree = WidgetBP->WidgetTree;
	UWidget* Old = MCPWidget::FindWidgetByName(Tree, WidgetName);
	if (!Old) return MCPError(FString::Printf(TEXT("Widget not found: '%s'"), *WidgetName));
	if (WidgetBP->GeneratedClass && NewClass->IsChildOf(WidgetBP->GeneratedClass))
		return MCPError(TEXT("newClass is this Widget Blueprint's own class, which cannot contain itself"));

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), WidgetBP->GetPathName());
	Result->SetStringField(TEXT("widgetName"), WidgetName);
	Result->SetStringField(TEXT("oldClass"), Old->GetClass()->GetPathName());
	Result->SetStringField(TEXT("newClass"), NewClass->GetPathName());
	if (Old->GetClass() == NewClass)
	{
		MCPSetExisted(Result);
		Result->SetBoolField(TEXT("unchanged"), true);
		MCPSetNoRollback(Result, TEXT("The widget already has this class; nothing changed."));
		return MCPResult(Result);
	}

	// ── Plan ─────────────────────────────────────────────────────────────────
	const UClass* Shared = CommonAncestor(Old->GetClass(), NewClass);
	TArray<FProperty*> ToCopy;
	TArray<TSharedPtr<FJsonValue>> Copied, KeptNewDefault, Lost;
	for (TFieldIterator<FProperty> It(Old->GetClass()); It; ++It)
	{
		FProperty* Property = *It;
		if (!IsCopyable(Property)) continue;
		const UClass* Owner = Property->GetOwnerClass();
		const FString Name = Property->GetName();
		if (!Owner || !Shared->IsChildOf(Owner))
		{
			// Declared below the shared ancestor: the new class has no such property.
			if (!Property->Identical_InContainer(Old, Old->GetClass()->GetDefaultObject())) Lost.Add(MakeShared<FJsonValueString>(Name));
			continue;
		}
		if (Copy == ECopy::None || (Copy == ECopy::NonStyle && IsStyleProperty(Property)))
		{
			KeptNewDefault.Add(MakeShared<FJsonValueString>(Name));
			continue;
		}
		ToCopy.Add(Property);
		Copied.Add(MakeShared<FJsonValueString>(Name));
	}

	UPanelWidget* OldPanel = Cast<UPanelWidget>(Old);
	TArray<UWidget*> Children;
	if (OldPanel)
	{
		for (int32 I = 0; I < OldPanel->GetChildrenCount(); ++I) if (UWidget* Child = OldPanel->GetChildAt(I)) Children.Add(Child);
	}
	const UPanelWidget* NewPanelCDO = Cast<UPanelWidget>(NewClass->GetDefaultObject());
	if (Children.Num() > 0 && (!NewPanelCDO || (Children.Num() > 1 && !NewPanelCDO->CanHaveMultipleChildren())))
	{
		return MCPError(FString::Printf(TEXT("'%s' has %d child widget(s), and %s %s, so they would be lost. Move them out first with move_widget, or pick a panel class."),
			*WidgetName, Children.Num(), *NewClass->GetName(),
			NewPanelCDO ? TEXT("holds one child") : TEXT("holds no children")));
	}

	TArray<TSharedPtr<FJsonValue>> Bindings;
	for (const FDelegateEditorBinding& Binding : WidgetBP->Bindings)
	{
		if (Binding.ObjectName != WidgetName) continue;
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("property"), Binding.PropertyName.ToString());
		const bool bKeeps = NewClass->FindPropertyByName(Binding.PropertyName) != nullptr
			|| NewClass->FindPropertyByName(FName(*(Binding.PropertyName.ToString() + TEXT("Delegate")))) != nullptr;
		Row->SetBoolField(TEXT("compatible"), bKeeps);
		Bindings.Add(MakeShared<FJsonValueObject>(Row));
	}

	UPanelWidget* Parent = Old->GetParent();
	const bool bIsRoot = Tree->RootWidget == Old;
	Result->SetStringField(TEXT("sharedClass"), Shared->GetName());
	Result->SetStringField(TEXT("parent"), Parent ? Parent->GetName() : (bIsRoot ? TEXT("(root)") : TEXT("")));
	Result->SetNumberField(TEXT("childIndex"), Parent ? Parent->GetChildIndex(Old) : INDEX_NONE);
	Result->SetNumberField(TEXT("childrenMoved"), Children.Num());
	Result->SetArrayField(TEXT("copiedProperties"), Copied);
	Result->SetArrayField(TEXT("keptNewDefaults"), KeptNewDefault);
	Result->SetArrayField(TEXT("lostProperties"), Lost);
	Result->SetArrayField(TEXT("bindings"), Bindings);
	Result->SetBoolField(TEXT("navigationKept"), Old->Navigation != nullptr);
	if (bDryRun)
	{
		Result->SetBoolField(TEXT("dryRun"), true);
		MCPSetNoRollback(Result, TEXT("Dry run; nothing changed."));
		return MCPResult(Result);
	}
	if (!Parent && !bIsRoot)
		return MCPError(FString::Printf(TEXT("'%s' is neither the root nor in a panel, so it has no place to swap into"), *WidgetName));

	// ── Swap ─────────────────────────────────────────────────────────────────
	const MCPWidgetGuidMap::FCompileBaseline Baseline = MCPWidgetGuidMap::CaptureBaseline(WidgetBP);
	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "ReplaceWidgetClass", "Replace Widget Class"));
	WidgetBP->Modify();
	Tree->SetFlags(RF_Transactional);
	Tree->Modify();
	Old->SetFlags(RF_Transactional);
	Old->Modify();
	if (Parent) Parent->Modify();

	const FName TempName = MakeUniqueObjectName(Tree, NewClass, FName(*(WidgetName + TEXT("_Replacing"))));
	UWidget* New = Tree->ConstructWidget<UWidget>(NewClass, TempName);
	if (!New) return MCPError(FString::Printf(TEXT("Could not construct a %s"), *NewClass->GetName()));
	New->SetFlags(RF_Transactional);
	for (FProperty* Property : ToCopy) Property->CopyCompleteValue_InContainer(New, Old);
	if (Old->Navigation) New->Navigation = DuplicateObject<UWidgetNavigation>(Old->Navigation, New);
	New->bIsVariable = Old->bIsVariable;
	New->SetDisplayLabel(Old->GetDisplayLabel());

	if (Parent)
	{
		Parent->ReplaceChildAt(Parent->GetChildIndex(Old), New);
		Old->Slot = nullptr;
	}
	else
	{
		Tree->RootWidget = New;
	}

	UPanelWidget* NewPanel = Cast<UPanelWidget>(New);
	for (UWidget* Child : Children)
	{
		Child->Modify();
		UPanelSlot* OldSlot = Child->Slot;
		OldPanel->RemoveChild(Child);
		UPanelSlot* NewSlot = NewPanel->AddChild(Child);
		CopySlot(OldSlot, NewSlot);
	}

	// The old widget leaves the tree; the new one takes its name.
	Old->Rename(*MakeUniqueObjectName(GetTransientPackage(), Old->GetClass(), FName(*(WidgetName + TEXT("_Replaced")))).ToString(), GetTransientPackage(), REN_DontCreateRedirectors);
	New->Rename(*WidgetName, nullptr, REN_DontCreateRedirectors);

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(WidgetBP);
	const MCPWidgetGuidMap::FSyncReport Sync = MCPWidgetGuidMap::CompileChecked(WidgetBP, Baseline);
	if (Sync.WasRefused()) return MCPWidgetGuidMap::BlockedError(AssetPath, Sync);
	Result->SetBoolField(TEXT("compiled"), Sync.bCompiled);
	if (Sync.CompileMessages.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Messages;
		for (const FString& M : Sync.CompileMessages) Messages.Add(MakeShared<FJsonValueString>(M));
		Result->SetArrayField(TEXT("compileMessages"), Messages);
	}
	if (!Sync.bCompiled)
	{
		Result->SetStringField(TEXT("warning"), TEXT("The swap is made but the blueprint does not compile: a graph node uses something the new class lacks. compileMessages names it; editor undo reverts the swap."));
	}
	if (bSave)
	{
		FString SaveError;
		const bool bSaved = MCPWidgetGuidMap::SaveIfCompiled(WidgetBP, Sync, SaveError);
		MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	}
	else
	{
		Result->SetBoolField(TEXT("saved"), false);
	}
	MCPSetUpdated(Result);
	// The inverse swaps back to the old class carrying every shared property.
	// Values only the old class had, and style values the new class's defaults
	// replaced, are not carried back; editor undo restores those exactly.
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), WidgetBP->GetPathName());
	Payload->SetStringField(TEXT("widgetName"), WidgetName);
	Payload->SetStringField(TEXT("newClass"), Result->GetStringField(TEXT("oldClass")));
	Payload->SetStringField(TEXT("copyProperties"), TEXT("all"));
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("replace_widget_class"), Payload);
	if (Lost.Num() > 0 || KeptNewDefault.Num() > 0)
	{
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"), TEXT("The swap back does not restore lostProperties or the old style values in keptNewDefaults; editor undo, which this edit is recorded in, does."));
	}
	return MCPResult(Result);
}
