#pragma once

// Which clickable widgets in a dialog are its answers.
//
// Every walk that lists a dialog's buttons (list_dialogs, respond_to_dialog,
// the dialog policies, the status snapshot through DescribeActiveModal, and
// list_windows / press_window_button) asks this header, so they cannot
// disagree about what a button is. A dialog's answers are its push buttons.
// Plenty of other widgets are built from SButton without being an answer:
//
//   column header  SHeaderRow lays each sortable heading out as an SButton,
//                  so the Save Content prompt reported Asset, File and Type
//                  as buttons beside Save Selected, Don't Save and Cancel.
//   list row       anything generated into a list or tree row (SListPanel)
//                  belongs to that row: the row is input, reported as a table.
//   expander       a tree row's SExpanderArrow.
//   link           SHyperlink, which derives from SButton.
//   menu opener    the button inside a combo box or combo button opens its
//                  menu; the picker is reported as a field.
//   title bar      the window's own minimize, maximize and close buttons,
//                  which carried no label and took buttonIndex 0 to 2 from
//                  the dialog's answers.
//
// Matching is by widget type name, because Slate has no is-a test without
// RTTI and older engines do not declare widget classes.

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"

namespace MCPDialogWidgets
{
	/** SButton and the editor's SButton subclasses a dialog lays its answers out with. */
	inline bool IsPushButtonType(const FName& Type)
	{
		static const FName Button(TEXT("SButton"));
		static const FName Primary(TEXT("SPrimaryButton"));
		static const FName Simple(TEXT("SSimpleButton"));
		return Type == Button || Type == Primary || Type == Simple;
	}

	/** Is this the widget a column heading lives in? */
	inline bool IsHeaderType(const FName& Type)
	{
		static const FName HeaderRow(TEXT("SHeaderRow"));
		static const FName ColumnHeader(TEXT("STableColumnHeader"));
		return Type == HeaderRow || Type == ColumnHeader;
	}

	/** Is this the panel a list or tree view generates its rows into? */
	inline bool IsListPanelType(const FName& Type)
	{
		static const FName ListPanel(TEXT("SListPanel"));
		return Type == ListPanel;
	}

	/** SComboBox<T>, STextComboBox, SComboButton and their kin: a picker, never an answer. */
	inline bool IsMenuOpenerType(const FName& Type)
	{
		const FString Name = Type.ToString();
		return Name.StartsWith(TEXT("SComboBox")) || Name == TEXT("SComboButton") || Name == TEXT("SMenuAnchor")
			|| Name.EndsWith(TEXT("ComboBox")) || Name.EndsWith(TEXT("ComboButton"));
	}

	/**
	 * Is this widget, or anything inside it, not one of the dialog's answers?
	 * A walk keeps a depth counter of these and takes a push button as an
	 * answer only when the counter is zero.
	 */
	inline bool IsNonActionHost(const FName& Type)
	{
		static const FName Expander(TEXT("SExpanderArrow"));
		static const FName Hyperlink(TEXT("SHyperlink"));
		static const FName TitleBar(TEXT("SWindowTitleBar"));
		return IsHeaderType(Type) || IsListPanelType(Type) || IsMenuOpenerType(Type) || Type == Expander || Type == Hyperlink
			|| Type == TitleBar;
	}

	/**
	 * Is this widget one of the dialog's answers? The one-off form of the depth
	 * counter above, for a widget found without a walk: a push button with no
	 * non-action host above it.
	 */
	inline bool IsActionButton(const TSharedRef<SWidget>& Widget)
	{
		if (!IsPushButtonType(Widget->GetType()) || IsNonActionHost(Widget->GetType()))
		{
			return false;
		}
		TSharedPtr<SWidget> Current = Widget->GetParentWidget();
		for (int32 Depth = 0; Current.IsValid() && Depth < 256; ++Depth)
		{
			if (IsNonActionHost(Current->GetType()))
			{
				return false;
			}
			Current = Current->GetParentWidget();
		}
		return true;
	}
}
