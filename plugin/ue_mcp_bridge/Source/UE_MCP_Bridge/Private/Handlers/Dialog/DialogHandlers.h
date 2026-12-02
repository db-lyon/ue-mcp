#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"
#include "Dom/JsonObject.h"
#include "Misc/CoreDelegates.h"

class SButton;
class SCheckBox;
class SWindow;

/**
 * What a window is, to a caller waiting on the editor (#1118).
 *
 * The two prompt kinds are not the same fact and were being treated as one.
 * Only a modal parks the game thread, so only a modal can justify refusing a
 * call that would otherwise have run.
 */
enum class EMCPPromptKind : uint8
{
	/** Not a question: a workspace window, a menu, a tooltip, a notification. */
	NotAPrompt,
	/** On Slate's modal stack. The game thread is inside the modal loop and
	 *  nothing else runs until a button is pressed. */
	Modal,
	/** Regular, parented, not modal, hosting no docked tabs: the shape of a
	 *  prompt the editor raised without AddModalWindow. Reported, because a
	 *  quit must never be sent at an unanswered question, but the engine keeps
	 *  ticking behind it and bridge calls keep working. */
	Parented,
};

class FDialogHandlers
{
public:
	/** Whether pressing this button opens an IDE: respond_to_dialog and the policies never press one. */
	static bool OpensAnIde(const FString& ButtonLabel, const FString& Message);

	static void RegisterHandlers(class FMCPHandlerRegistry& Registry);

	/** Arm a policy the way set_dialog_policy does, for the startup policies the
	 *  launch configures. Its answer is set_dialog_policy's: success, or an error
	 *  naming the response keywords it accepts. */
	static TSharedPtr<FJsonValue> ArmPolicy(const FString& Pattern, const FString& Response);

	// Call once during module startup to hook FCoreDelegates::ModalMessageDialog
	static void InstallDialogHook();

	// Call during module shutdown to restore the original delegate
	static void RemoveDialogHook();

	/**
	 * Answer the modal WINDOW currently blocking the editor from the armed
	 * policies, by pressing one of its buttons.
	 *
	 * EVERY policy this can act on was armed by a caller through
	 * set_dialog_policy. There is deliberately no way to add one from inside
	 * the module: a dialog is a question for a person, and the only button this
	 * plugin ever presses is one somebody named.
	 *
	 * This is the second half of the policy mechanism and the one that was
	 * missing. FCoreDelegates::ModalMessageDialog only carries dialogs raised
	 * through FMessageDialog::Open; the editor's own Slate modals never touch
	 * that delegate, so no policy could ever answer one. The shutdown "Save
	 * Content" prompt is exactly that shape: FileHelpers builds it through
	 * FPackagesDialogModule (Editor/UnrealEd/Public/FileHelpers.h names the
	 * title NSLOCTEXT("PackagesDialogModule", "PackagesDialogTitle", "Save
	 * Content")) and shows it with FSlateApplication::AddModalWindow, and its
	 * buttons are Save Selected / Don't Save / Cancel, which are not
	 * EAppReturnType values at all.
	 *
	 * Called from Slate's modal-loop tick, which keeps firing while the game
	 * thread sits inside the modal loop. Game thread only. Returns true when a
	 * button was actually pressed.
	 */
	static bool ApplyPolicyToActiveModal();

	/**
	 * Describe the modal window currently blocking the editor, if any. Game
	 * thread only (it walks the Slate widget tree). Shared with
	 * FMCPEngineStatus, which captures the same description into its snapshot
	 * so an out-of-band caller can see the dialog that is blocking the very
	 * request it is waiting on.
	 */
	static bool DescribeActiveModal(
		FString& OutTitle,
		FString& OutMessage,
		TArray<FString>& OutButtons,
		bool* OutBlocksGameThread = nullptr);

	/**
	 * The input of the modal DescribeActiveModal describes, as list_dialogs
	 * reports it under `form`: its tables (columns, and rows with an id, cells
	 * and checkbox state), its checkboxes, text fields and combos. Combo
	 * options are left out, since reading them ticks the picker's menu. Null
	 * when no modal is up. Game thread only; FMCPEngineStatus captures it into
	 * the snapshot's modal.form.
	 */
	static TSharedPtr<FJsonObject> DescribeActiveModalForm();

	/**
	 * One modal's buttons, in the order Slate laid them out. Public only so the
	 * file-local label matchers in DialogHandlers.cpp can name it; nothing
	 * outside that file uses it.
	 */
	struct FModalButton
	{
		TSharedPtr<SButton> Button;
		FString Label;
	};

	/**
	 * One tickable row of a modal that offers a per-item choice.
	 *
	 * The Save Content prompt is the case this exists for: it is not one
	 * question but N, a checkbox per unsaved package, and "Save Selected"
	 * honours whatever is ticked. Reporting only the buttons made it look like
	 * an all-or-nothing choice, so a person could save everything or nothing
	 * and never the two files they actually wanted.
	 *
	 * Cells are the row's text in Slate order, which for the save prompt is
	 * asset name, package path, class path.
	 */
	struct FModalItem
	{
		TSharedPtr<SCheckBox> Box;
		TArray<FString> Cells;
		bool bChecked = false;
		/** The text labelling the box from before it in its own row, such as a
		 *  details panel's property name. Empty for a row-leading box, whose
		 *  label is the text after it. */
		FString FieldLabel;
		/** Whether the texts after this box are its cells: true for a row that
		 *  starts with its box, false for a box labelled from before it. */
		bool bOwnsFollowingText = true;
		/** The box sits in a list's column header: its select-all box. */
		bool bInHeader = false;
	};

	/**
	 * One drop-down picker of a modal: an SComboBox, an STextComboBox (which
	 * wraps one) or another SComboButton whose menu is a list of options, such
	 * as the DataTable Options dialog's row type picker.
	 *
	 * Options are read from the picker's own list rows, so they are the labels
	 * a person sees; a picker that builds its menu only when opened has no
	 * rows to read, and reports that rather than a guess.
	 */
	struct FModalCombo
	{
		/** The SMenuAnchor the picker is: SComboButton and every subclass of it. */
		TSharedPtr<class SWidget> Anchor;
		FString Label;
		/** The text the picker shows for its current selection. */
		FString Value;
		bool bEnabled = true;
	};

	/** One editable text field of a modal: an SEditableText, normally inside
	 *  an SEditableTextBox, such as a details panel's string property. */
	struct FModalTextField
	{
		/** The SEditableText itself, which owns the edit and the commit. */
		TSharedPtr<class SWidget> Editable;
		/** The widget type a person would name: SEditableTextBox, SSearchBox, ... */
		FString WidgetType;
		FString Label;
		FString Value;
		FString Hint;
		bool bReadOnly = false;
		bool bEnabled = true;
	};

	/** The fields of a modal besides its buttons and tickable rows. */
	struct FModalFields
	{
		TArray<FModalCombo> Combos;
		TArray<FModalTextField> TextFields;
	};

	/** What this window is, to a caller waiting on the editor (#1078/#1118).
	 *
	 *  On NotAPrompt, OutSkipReason carries the sentence list_dialogs reports
	 *  under notTreatedAsDialogs, and is empty for a window that was never a
	 *  candidate. */
	static EMCPPromptKind ClassifyWindow(const TSharedRef<class SWindow>& Window, FString* OutSkipReason = nullptr);

	/** Is this one of the editor's own progress windows (a slow task's, a
	 *  build's), or a modal already emptied for closing? (#1851)
	 *
	 *  Those sit on Slate's modal stack without the modal loop: the game thread
	 *  keeps running the work they report, so they are neither a prompt nor a
	 *  reason to refuse a call. OutReason carries the sentence list_dialogs
	 *  reports under notTreatedAsDialogs. */
	static bool IsProgressWindow(const TSharedRef<class SWindow>& Window, FString* OutReason = nullptr);

	/** Is the editor waiting on an answer from this window? (#1078)
	 *
	 *  True for either prompt kind. Whether the game thread is PARKED behind
	 *  it is a different question, which ClassifyWindow answers and this cannot
	 *  (#1118). */
	static bool IsBlockingWindow(const TSharedRef<class SWindow>& Window, FString* OutSkipReason = nullptr);

	/** The wire name of a prompt kind, as list_dialogs reports it. */
	static const TCHAR* PromptKindName(EMCPPromptKind Kind);

	/** One dialog the editor raised and the answer it got, for a handler that
	 *  failed because of it and has to say so (#1334). */
	struct FAnsweredDialog
	{
		int32 Serial = 0;
		FString Title;
		FString Message;
		FString Answer;
		/** "policy" when an armed policy answered, "person" otherwise. */
		FString AnsweredBy;
	};

	/** Serial of the most recent answered dialog; pass it to AnsweredDialogsSince. */
	static int32 GetAnsweredDialogSerial();

	/** Dialogs answered after Serial, oldest first. Game thread only. */
	static TArray<FAnsweredDialog> AnsweredDialogsSince(int32 Serial);

private:
	// Dialog policy: pattern -> response mapping
	struct FDialogPolicy
	{
		FString Pattern;
		EAppReturnType::Type Response = EAppReturnType::Ok;
		/**
		 * A literal button label to press on a Slate modal. The response
		 * keyword cannot name every button an editor dialog offers - there is
		 * no EAppReturnType for "Don't Save" - so a policy may carry the label
		 * instead. Empty means "resolve the button from Response".
		 */
		FString ButtonLabel;
		/** Response was given by the caller, not derived from ButtonLabel. */
		bool bResponseExplicit = true;
		/** Response holds a value: given, or derived from a label that names one. */
		bool bHasResponse = true;
	};

	// Handler implementations
	static TSharedPtr<FJsonValue> SetDialogPolicy(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ClearDialogPolicy(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetDialogPolicy(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ListDialogs(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RespondToDialog(const TSharedPtr<FJsonObject>& Params);


	// Window control (#1231): every open modal and floating window, addressed
	// by the windowId list_windows and list_dialogs report.
	static TSharedPtr<FJsonValue> ListWindows(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PressWindowButton(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CloseWindowById(const TSharedPtr<FJsonObject>& Params);

	/** The window the dialog gate refuses calls for, or null when it is open. */
	static TSharedPtr<SWindow> FindGatingWindow();

	// The hooked dialog handler
	static EAppReturnType::Type HandleModalDialog(EAppMsgCategory Category, EAppMsgType::Type MsgType, const FText& Text, const FText& Title);
	// FCoreDelegates::ModalMessageDialog (UE 5.7) signature includes an EAppMsgCategory.
	static EAppReturnType::Type HandleModalDialogV2(enum EAppMsgCategory Category, EAppMsgType::Type MsgType, const FText& Text, const FText& Title);

	// Convert string to EAppReturnType. bOutValid reports whether the keyword
	// was recognised, so a typo can be refused instead of silently meaning Ok.
	static EAppReturnType::Type ParseResponseType(const FString& ResponseStr, bool& bOutValid);
	static FString ValidResponseList();
	static FString ResponseTypeToString(EAppReturnType::Type Response);
	/** The policy's response keyword, or empty when it has none. */
	static FString PolicyResponseString(const FDialogPolicy& Policy);

	/**
	 * The answer a policy gives an FMessageDialog of this type. A buttonLabel
	 * is matched against the buttons that type offers; without one, or when it
	 * names none of them, an explicit response answers. False means the policy
	 * names nothing this dialog offers and the dialog is left for a person.
	 */
	static bool ResolveMessageDialogAnswer(const FDialogPolicy& Policy, EAppMsgType::Type MsgType, EAppReturnType::Type& OutAnswer, FString& OutReason);

	/** Record an answered dialog for AnsweredDialogsSince. */
	static void NoteAnsweredDialog(const FString& Title, const FString& Message, const FString& Answer, const TCHAR* AnsweredBy);

	// Shared modal walk. One traversal answers DescribeActiveModal,
	// list_dialogs, respond_to_dialog and the policy applier, so the four
	// cannot disagree about which buttons a dialog has.
	static TSharedPtr<SWindow> CollectActiveModal(FString& OutTitle, FString& OutMessage, TArray<FModalButton>& OutButtons, TArray<FModalItem>* OutItems = nullptr, EMCPPromptKind* OutKind = nullptr, FModalFields* OutFields = nullptr);


	/** First policy whose pattern appears in the title or the message. */
	static const FDialogPolicy* FindMatchingPolicy(const FString& Title, const FString& Message);

	/**
	 * Index of the button a policy resolves to, or INDEX_NONE with a reason.
	 * Never guesses: a policy that names nothing on the dialog presses nothing.
	 */
	static int32 ResolveButtonForPolicy(const FDialogPolicy& Policy, const TArray<FModalButton>& Buttons, FString& OutReason);

	// Active policies
	static TArray<FDialogPolicy> Policies;

	// The binding InstallDialogHook replaced, normally the editor's own Slate
	// dialog. A prompt no policy answers goes to it, so it stays a Slate modal
	// list_dialogs and respond_to_dialog can reach (#1272).
	static decltype(FCoreDelegates::ModalMessageDialog) PreviousModalMessageDialog;

	// Our own binding, so RemoveDialogHook restores only what it replaced.
	static FDelegateHandle OurDialogHandle;

	// Whether we've installed our hook
	static bool bHookInstalled;
};
