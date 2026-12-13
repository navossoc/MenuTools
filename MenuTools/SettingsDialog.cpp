#include "framework.h"
#include "SettingsDialog.h"
#include "MenuTools.h"
#include "Startup.h"

#include <CommCtrl.h>
#include <ShellAPI.h>
#include <Uxtheme.h>
#include <algorithm>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")

namespace
{
	// Pages of the window, one per tab
	enum Page
	{
		PAGE_GENERAL,
		PAGE_MENU_ITEMS,
		PAGE_SHORTCUTS,
		PAGE_MOUSE,
		PAGE_EXCLUSIONS,
		PAGE_COUNT
	};

	const struct
	{
		LPCTSTR title;
		int idd;
	} kPages[PAGE_COUNT] = {
		{ _T("General"), IDD_SETTINGS_GENERAL },
		{ _T("Menu Items"), IDD_SETTINGS_MENUITEMS },
		{ _T("Shortcuts"), IDD_SETTINGS_SHORTCUTS },
		{ _T("Mouse"), IDD_SETTINGS_MOUSE },
		{ _T("Exclusions"), IDD_SETTINGS_EXCLUSIONS }
	};

	// Text of each item of the system menu, in the order of MenuItemId
	const LPCTSTR kMenuItems[MT_ITEM_ID_COUNT] = {
		_T("Priority"),
		_T("Transparency"),
		_T("Always on Top"),
		_T("Minimize to Tray"),
		_T("Roll-up")
	};

	// Text of each action of the keyboard shortcuts, in the order of HotkeyAction
	const LPCTSTR kHotkeyActions[HK_COUNT] = {
		_T("Always on Top"),
		_T("Minimize to Tray"),
		_T("Roll-up"),
		_T("Increase Transparency"),
		_T("Decrease Transparency"),
		_T("Reset Transparency")
	};

	// Text of each middle click action, in the order of MiddleClickAction
	const LPCTSTR kMiddleClickActions[] = {
		_T("Do nothing"),
		_T("Roll-up"),
		_T("Minimize to tray"),
		_T("Always on top")
	};

	// State of the open window
	struct DialogState
	{
		HINSTANCE hInstance;
		AppSettings* pSettings;
		SettingsDialog::ApplyCallback onApply;
		BOOL bStartupTask;
		HWND hPages[PAGE_COUNT];
		HotkeyBinding hotkeys[HK_COUNT]; // edited in the Shortcuts page
	};

	// Posted by the pages to the window when a control changes, to update the Apply button
	const UINT WM_SETTINGS_CHANGED = WM_APP + 1;

	// The open window, so only one is shown
	HWND hCurrent = NULL;

	// Exclusions page: the buttons are enabled when they can do something
	void UpdateExclusionButtons(HWND hPage)
	{
		EnableWindow(GetDlgItem(hPage, IDC_SET_EXCL_ADD), GetWindowTextLength(GetDlgItem(hPage, IDC_SET_EXCL_NAME)) > 0);
		EnableWindow(GetDlgItem(hPage, IDC_SET_EXCL_REMOVE), SendDlgItemMessage(hPage, IDC_SET_EXCLUSIONS, LB_GETCURSEL, 0, 0) != LB_ERR);
	}

	void AddExclusion(HWND hPage)
	{
		WCHAR szName[MAX_PATH] = {};
		GetDlgItemTextW(hPage, IDC_SET_EXCL_NAME, szName, MAX_PATH);

		// A full path is reduced to the file name
		const std::wstring name = SettingsManager::NormalizeProcessName(szName);
		if (name.empty())
		{
			return;
		}

		HWND hList = GetDlgItem(hPage, IDC_SET_EXCLUSIONS);
		LRESULT index = SendMessageW(hList, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)name.c_str());
		if (index == LB_ERR)
		{
			if (SendMessage(hList, LB_GETCOUNT, 0, 0) >= (LRESULT)MT_MAX_EXCLUSIONS)
			{
				// TODO: L10n
				MessageBox(GetParent(hPage), _T("The list of excluded processes is full (64)."), _T("MenuTools"), MB_OK | MB_ICONWARNING);
				return;
			}
			index = SendMessageW(hList, LB_ADDSTRING, 0, (LPARAM)name.c_str());
		}
		SendMessage(hList, LB_SETCURSEL, index, 0);

		SetDlgItemText(hPage, IDC_SET_EXCL_NAME, _T(""));
		SetFocus(GetDlgItem(hPage, IDC_SET_EXCL_NAME));
		UpdateExclusionButtons(hPage);
	}

	void RemoveExclusion(HWND hPage)
	{
		HWND hList = GetDlgItem(hPage, IDC_SET_EXCLUSIONS);
		const LRESULT index = SendMessage(hList, LB_GETCURSEL, 0, 0);
		if (index == LB_ERR)
		{
			return;
		}

		SendMessage(hList, LB_DELETESTRING, index, 0);

		// Select the next one, so several can be removed in a row
		const LRESULT count = SendMessage(hList, LB_GETCOUNT, 0, 0);
		if (count > 0)
		{
			SendMessage(hList, LB_SETCURSEL, (index < count) ? index : count - 1, 0);
		}
		UpdateExclusionButtons(hPage);
	}

	// Menu items page: the buttons are enabled when the selected item can be moved
	void UpdateMenuItemButtons(HWND hPage)
	{
		HWND hList = GetDlgItem(hPage, IDC_SET_MENU_ITEMS);
		const int selected = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
		EnableWindow(GetDlgItem(hPage, IDC_SET_MENU_UP), selected > 0);
		EnableWindow(GetDlgItem(hPage, IDC_SET_MENU_DOWN), selected >= 0 && selected < ListView_GetItemCount(hList) - 1);
	}

	// Sets the item and the check box of a row
	void SetMenuItemRow(HWND hList, int index, LPARAM id, BOOL bChecked)
	{
		LVITEM item = {};
		item.mask = LVIF_TEXT | LVIF_PARAM;
		item.iItem = index;
		item.pszText = const_cast<LPTSTR>(kMenuItems[id]);
		item.lParam = id;
		ListView_SetItem(hList, &item);
		ListView_SetCheckState(hList, index, bChecked);
	}

	// Moves the selected item up (-1) or down (+1)
	void MoveMenuItem(HWND hPage, int delta)
	{
		HWND hList = GetDlgItem(hPage, IDC_SET_MENU_ITEMS);
		const int from = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
		const int to = from + delta;
		if (from < 0 || to < 0 || to >= ListView_GetItemCount(hList))
		{
			return;
		}

		// Swap the rows
		LVITEM itemFrom = {};
		itemFrom.mask = LVIF_PARAM;
		itemFrom.iItem = from;
		LVITEM itemTo = itemFrom;
		itemTo.iItem = to;
		if (!ListView_GetItem(hList, &itemFrom) || !ListView_GetItem(hList, &itemTo))
		{
			return;
		}
		const BOOL bCheckedFrom = ListView_GetCheckState(hList, from);
		const BOOL bCheckedTo = ListView_GetCheckState(hList, to);
		SetMenuItemRow(hList, from, itemTo.lParam, bCheckedTo);
		SetMenuItemRow(hList, to, itemFrom.lParam, bCheckedFrom);

		// The selection follows the moved item
		ListView_SetItemState(hList, to, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
		ListView_EnsureVisible(hList, to, FALSE);
		SetFocus(hList);
		UpdateMenuItemButtons(hPage);
	}

	// Puts the items back in their default order, keeping their check boxes and the selected item
	void ResetMenuItemOrder(HWND hPage)
	{
		HWND hList = GetDlgItem(hPage, IDC_SET_MENU_ITEMS);
		BOOL bChecked[MT_ITEM_ID_COUNT] = {};
		int selectedId = -1;
		const int count = ListView_GetItemCount(hList);
		for (int i = 0; i < count; i++)
		{
			LVITEM item = {};
			item.mask = LVIF_PARAM | LVIF_STATE;
			item.stateMask = LVIS_SELECTED;
			item.iItem = i;
			if (ListView_GetItem(hList, &item) && item.lParam >= 0 && item.lParam < MT_ITEM_ID_COUNT)
			{
				bChecked[item.lParam] = ListView_GetCheckState(hList, i);
				if (item.state & LVIS_SELECTED)
				{
					selectedId = (int)item.lParam;
				}
			}
		}

		for (int id = 0; id < MT_ITEM_ID_COUNT && id < count; id++)
		{
			SetMenuItemRow(hList, id, id, bChecked[id]);
		}

		if (selectedId >= 0)
		{
			ListView_SetItemState(hList, selectedId, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
			ListView_EnsureVisible(hList, selectedId, FALSE);
		}
		UpdateMenuItemButtons(hPage);
	}

	DialogState* GetState(HWND hPage)
	{
		return (DialogState*)GetWindowLongPtr(GetParent(hPage), DWLP_USER);
	}

	// Shortcuts page: the text of the shortcut of an action in the list
	void UpdateShortcutRow(HWND hPage, const DialogState& state, int action)
	{
		const std::wstring text = SettingsManager::FormatHotkey(state.hotkeys[action]);
		ListView_SetItemText(GetDlgItem(hPage, IDC_SET_SHORTCUTS), action, 1, const_cast<LPWSTR>(text.empty() ? L"None" : text.c_str()));
	}

	int GetSelectedAction(HWND hPage)
	{
		const int action = ListView_GetNextItem(GetDlgItem(hPage, IDC_SET_SHORTCUTS), -1, LVNI_SELECTED);
		return (action >= 0 && action < HK_COUNT) ? action : -1;
	}

	// Shows the shortcut of the selected action in the box
	void ShowSelectedShortcut(HWND hPage, const DialogState& state)
	{
		const int action = GetSelectedAction(hPage);
		SetDlgItemTextW(hPage, IDC_SET_SHORTCUT_KEY, (action >= 0) ? SettingsManager::FormatHotkey(state.hotkeys[action]).c_str() : L"");
		EnableWindow(GetDlgItem(hPage, IDC_SET_SHORTCUT_KEY), action >= 0);
		EnableWindow(GetDlgItem(hPage, IDC_SET_SHORTCUT_CLEAR), action >= 0 && state.hotkeys[action].IsBound());
	}

	// Sets the shortcut of the selected action; another action with the same shortcut loses it
	void SetSelectedShortcut(HWND hPage, DialogState& state, const HotkeyBinding& hotkey)
	{
		const int action = GetSelectedAction(hPage);
		if (action < 0)
		{
			return;
		}

		for (int i = 0; i < HK_COUNT; i++)
		{
			if (i != action && hotkey.IsBound() && state.hotkeys[i].vk == hotkey.vk && state.hotkeys[i].modifiers == hotkey.modifiers)
			{
				state.hotkeys[i] = HotkeyBinding();
				UpdateShortcutRow(hPage, state, i);
			}
		}

		state.hotkeys[action] = hotkey;
		UpdateShortcutRow(hPage, state, action);
		ShowSelectedShortcut(hPage, state);

		// The keys are captured by the box, without a notification of the page
		PostMessage(GetParent(hPage), WM_SETTINGS_CHANGED, 0, 0);
	}

	// Box of the shortcut: the keys pressed in it become the shortcut of the selected action
	LRESULT CALLBACK ShortcutBoxProc(HWND hEdit, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
	{
		DialogState* pState = (DialogState*)dwRefData;
		const BOOL bCtrl = GetKeyState(VK_CONTROL) < 0;
		const BOOL bAlt = GetKeyState(VK_MENU) < 0;
		const BOOL bShift = GetKeyState(VK_SHIFT) < 0;
		const BOOL bWin = GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0;

		switch (message)
		{
		case WM_GETDLGCODE:
		{
			// Every key, except Tab, Enter and Esc without Ctrl, Alt or Win, used to move to the other controls and to
			// close the window
			const MSG* pMsg = (const MSG*)lParam;
			if (pMsg && pMsg->message == WM_KEYDOWN && (pMsg->wParam == VK_TAB || pMsg->wParam == VK_RETURN || pMsg->wParam == VK_ESCAPE) &&
				!bCtrl && !bAlt && !bWin)
			{
				break;
			}
			return DLGC_WANTALLKEYS | DLGC_WANTCHARS;
		}
		case WM_KEYDOWN:
		case WM_SYSKEYDOWN:
		{
			// The characters of the key are not typed in the box, and Alt with a letter doesn't press a button
			MSG msg;
			while (PeekMessage(&msg, hEdit, WM_CHAR, WM_DEADCHAR, PM_REMOVE) || PeekMessage(&msg, hEdit, WM_SYSCHAR, WM_SYSDEADCHAR, PM_REMOVE))
			{
			}

			// A modifier alone: wait for the key
			const UINT vk = (UINT)wParam;
			if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN)
			{
				return 0;
			}

			HWND hPage = GetParent(hEdit);
			const BOOL bModifier = bCtrl || bAlt || bShift || bWin;
			if (!bModifier && (vk == VK_BACK || vk == VK_DELETE))
			{
				// Backspace or Delete alone: no shortcut
				SetSelectedShortcut(hPage, *pState, HotkeyBinding());
			}
			else if (bModifier || (vk >= VK_F1 && vk <= VK_F24))
			{
				HotkeyBinding hotkey;
				hotkey.vk = vk;
				hotkey.modifiers = (bCtrl ? MOD_CONTROL : 0) | (bAlt ? MOD_ALT : 0) | (bShift ? MOD_SHIFT : 0) | (bWin ? MOD_WIN : 0);
				SetSelectedShortcut(hPage, *pState, hotkey);
			}
			else
			{
				// Other keys need a modifier, so they can still be typed in the other programs
				MessageBeep(MB_OK);
			}
			return 0;
		}
		case WM_CHAR:
		case WM_SYSCHAR:
		case WM_DEADCHAR:
		case WM_SYSDEADCHAR:
		case WM_KEYUP:
		case WM_SYSKEYUP:
		case WM_PASTE:
		case WM_CUT:
		case WM_CLEAR:
		case WM_UNDO:
		case WM_CONTEXTMENU:
			return 0;
		case WM_NCDESTROY:
			RemoveWindowSubclass(hEdit, ShortcutBoxProc, uIdSubclass);
			break;
		}

		return DefSubclassProc(hEdit, message, wParam, lParam);
	}

	void LoadControls(DialogState& state)
	{
		const AppSettings& settings = *state.pSettings;

		// General
		HWND hPage = state.hPages[PAGE_GENERAL];
		CheckDlgButton(hPage, IDC_SET_STARTUP, state.bStartupTask ? BST_CHECKED : BST_UNCHECKED);
		CheckDlgButton(hPage, IDC_SET_HIDETRAY, settings.hideTrayIcon ? BST_CHECKED : BST_UNCHECKED);

		// Helpers: shown only where the system has them
		CheckDlgButton(hPage, IDC_SET_HELPER_X86, settings.enableHelperX86 ? BST_CHECKED : BST_UNCHECKED);
		CheckDlgButton(hPage, IDC_SET_HELPER_X64, settings.enableHelperX64 ? BST_CHECKED : BST_UNCHECKED);
		ShowWindow(GetDlgItem(hPage, IDC_SET_HELPER_X86), Startup::IsHelperAvailable(IMAGE_FILE_MACHINE_I386) ? SW_SHOW : SW_HIDE);
		ShowWindow(GetDlgItem(hPage, IDC_SET_HELPER_X64), Startup::IsHelperAvailable(IMAGE_FILE_MACHINE_AMD64) ? SW_SHOW : SW_HIDE);

		bool bPortable = false;
		SetDlgItemTextW(hPage, IDC_SET_CONFIG_PATH, SettingsManager::GetConfigFilePath(&bPortable).c_str());
		SetDlgItemText(hPage, IDC_SET_CONFIG_MODE, bPortable ? _T("Mode: Portable (next to the executable)") : _T("Mode: Standard (%APPDATA%\\MenuTools)"));

		// Menu items, with a check box each
		hPage = state.hPages[PAGE_MENU_ITEMS];
		HWND hList = GetDlgItem(hPage, IDC_SET_MENU_ITEMS);
		ListView_SetExtendedListViewStyle(hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);

		RECT rcList;
		GetClientRect(hList, &rcList);
		LVCOLUMN column = {};
		column.mask = LVCF_WIDTH;
		column.cx = rcList.right - rcList.left;
		ListView_InsertColumn(hList, 0, &column);

		for (int i = 0; i < MT_ITEM_ID_COUNT; i++)
		{
			const UINT id = settings.menuOrder[i];
			LVITEM item = {};
			item.mask = LVIF_TEXT | LVIF_PARAM;
			item.iItem = i;
			item.pszText = const_cast<LPTSTR>(kMenuItems[id]);
			item.lParam = (LPARAM)id;
			const int index = ListView_InsertItem(hList, &item);
			ListView_SetCheckState(hList, index, (settings.menuItemsMask & MenuItemIdToFlag(id)) ? TRUE : FALSE);
		}
		ListView_SetItemState(hList, 0, LVIS_FOCUSED, LVIS_FOCUSED);
		UpdateMenuItemButtons(hPage);

		// Shortcuts: the action and its shortcut
		hPage = state.hPages[PAGE_SHORTCUTS];
		hList = GetDlgItem(hPage, IDC_SET_SHORTCUTS);
		ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT);

		GetClientRect(hList, &rcList);
		LVCOLUMN columns[2] = {};
		columns[0].mask = columns[1].mask = LVCF_WIDTH | LVCF_TEXT;
		columns[0].pszText = const_cast<LPTSTR>(_T("Action"));
		columns[0].cx = (rcList.right - rcList.left) / 2;
		columns[1].pszText = const_cast<LPTSTR>(_T("Shortcut"));
		columns[1].cx = (rcList.right - rcList.left) - columns[0].cx;
		ListView_InsertColumn(hList, 0, &columns[0]);
		ListView_InsertColumn(hList, 1, &columns[1]);

		for (int i = 0; i < HK_COUNT; i++)
		{
			LVITEM item = {};
			item.mask = LVIF_TEXT;
			item.iItem = i;
			item.pszText = const_cast<LPTSTR>(kHotkeyActions[i]);
			ListView_InsertItem(hList, &item);
			UpdateShortcutRow(hPage, state, i);
		}
		ListView_SetItemState(hList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
		ShowSelectedShortcut(hPage, state);
		SetWindowSubclass(GetDlgItem(hPage, IDC_SET_SHORTCUT_KEY), ShortcutBoxProc, 0, (DWORD_PTR)&state);

		// Mouse
		hPage = state.hPages[PAGE_MOUSE];
		for (LPCTSTR text : kMiddleClickActions)
		{
			SendDlgItemMessage(hPage, IDC_SET_MIDDLE, CB_ADDSTRING, 0, (LPARAM)text);
		}
		SendDlgItemMessage(hPage, IDC_SET_MIDDLE, CB_SETCURSEL, settings.middleClickAction, 0);

		// Exclusions
		hPage = state.hPages[PAGE_EXCLUSIONS];
		for (const std::wstring& name : settings.exclusions)
		{
			SendDlgItemMessageW(hPage, IDC_SET_EXCLUSIONS, LB_ADDSTRING, 0, (LPARAM)name.c_str());
		}
		UpdateExclusionButtons(hPage);
	}

	void ReadControls(const DialogState& state, AppSettings& settings)
	{
		// General
		HWND hPage = state.hPages[PAGE_GENERAL];
		settings.hideTrayIcon = IsDlgButtonChecked(hPage, IDC_SET_HIDETRAY) == BST_CHECKED;
		settings.enableHelperX86 = IsDlgButtonChecked(hPage, IDC_SET_HELPER_X86) == BST_CHECKED;
		settings.enableHelperX64 = IsDlgButtonChecked(hPage, IDC_SET_HELPER_X64) == BST_CHECKED;

		// Menu items
		hPage = state.hPages[PAGE_MENU_ITEMS];
		HWND hList = GetDlgItem(hPage, IDC_SET_MENU_ITEMS);
		settings.menuItemsMask = MT_ITEM_NONE;
		const int itemCount = ListView_GetItemCount(hList);
		for (int i = 0; i < itemCount; i++)
		{
			LVITEM item = {};
			item.mask = LVIF_PARAM;
			item.iItem = i;
			if (!ListView_GetItem(hList, &item))
			{
				continue;
			}
			if (i < MT_ITEM_ID_COUNT)
			{
				settings.menuOrder[i] = (uint8_t)item.lParam;
			}
			if (ListView_GetCheckState(hList, i))
			{
				settings.menuItemsMask |= MenuItemIdToFlag((UINT)item.lParam);
			}
		}

		// Shortcuts
		for (int i = 0; i < HK_COUNT; i++)
		{
			settings.hotkeys[i] = state.hotkeys[i];
		}

		// Mouse
		hPage = state.hPages[PAGE_MOUSE];
		const LRESULT action = SendDlgItemMessage(hPage, IDC_SET_MIDDLE, CB_GETCURSEL, 0, 0);
		settings.middleClickAction = (action >= MT_MIDDLE_DISABLED && action <= MT_MIDDLE_ALWAYS_ON_TOP) ? (uint32_t)action : MT_MIDDLE_ROLL_UP;

		// Exclusions
		hPage = state.hPages[PAGE_EXCLUSIONS];
		settings.exclusions.clear();
		const LRESULT count = SendDlgItemMessage(hPage, IDC_SET_EXCLUSIONS, LB_GETCOUNT, 0, 0);
		for (LRESULT i = 0; i < count; i++)
		{
			WCHAR szName[MAX_PATH] = {};
			if (SendDlgItemMessageW(hPage, IDC_SET_EXCLUSIONS, LB_GETTEXTLEN, i, 0) < MAX_PATH)
			{
				SendDlgItemMessageW(hPage, IDC_SET_EXCLUSIONS, LB_GETTEXT, i, (LPARAM)szName);
				settings.exclusions.push_back(szName);
			}
		}
	}

	// The settings shown differ from the saved ones; the exclusions in any order, since the list sorts them
	BOOL IsChanged(const DialogState& state)
	{
		const AppSettings& saved = *state.pSettings;
		AppSettings shown = saved;
		ReadControls(state, shown);

		std::vector<std::wstring> savedExclusions = saved.exclusions;
		std::vector<std::wstring> shownExclusions = shown.exclusions;
		std::sort(savedExclusions.begin(), savedExclusions.end());
		std::sort(shownExclusions.begin(), shownExclusions.end());

		const BOOL bStartupTask = IsDlgButtonChecked(state.hPages[PAGE_GENERAL], IDC_SET_STARTUP) == BST_CHECKED;
		return bStartupTask != state.bStartupTask ||
			   shown.hideTrayIcon != saved.hideTrayIcon ||
			   shown.enableHelperX86 != saved.enableHelperX86 ||
			   shown.enableHelperX64 != saved.enableHelperX64 ||
			   shown.menuItemsMask != saved.menuItemsMask ||
			   memcmp(shown.menuOrder, saved.menuOrder, sizeof(saved.menuOrder)) != 0 ||
			   shown.middleClickAction != saved.middleClickAction ||
			   memcmp(shown.hotkeys, saved.hotkeys, sizeof(saved.hotkeys)) != 0 ||
			   shownExclusions != savedExclusions;
	}

	// The Apply button is enabled only while there is something to apply
	void UpdateApplyButton(HWND hDlg, const DialogState& state)
	{
		HWND hApply = GetDlgItem(hDlg, IDC_SET_APPLY);
		const BOOL bChanged = IsChanged(state);

		// Don't leave the focus on a disabled button
		if (!bChanged && GetFocus() == hApply)
		{
			SendMessage(hDlg, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(hDlg, IDOK), TRUE);
		}
		EnableWindow(hApply, bChanged);
	}

	// Saves and applies the settings (OK or Apply)
	void Apply(HWND hDlg, DialogState& state)
	{
		// Start with Windows
		const BOOL bStartupTask = IsDlgButtonChecked(state.hPages[PAGE_GENERAL], IDC_SET_STARTUP) == BST_CHECKED;
		if (bStartupTask != state.bStartupTask)
		{
			if (!Startup::SetStartupTask(bStartupTask))
			{
				// TODO: L10n
				MessageBox(hDlg, _T("Failed to change the scheduled task to start with Windows."), _T("MenuTools"), MB_OK | MB_ICONWARNING);
			}

			// Show the real state
			state.bStartupTask = Startup::IsStartupTaskEnabled();
			CheckDlgButton(state.hPages[PAGE_GENERAL], IDC_SET_STARTUP, state.bStartupTask ? BST_CHECKED : BST_UNCHECKED);
		}

		// Shortcuts used by another program; the ones of MenuTools are suspended while this window is open
		std::wstring inUse;
		for (int i = 0; i < HK_COUNT; i++)
		{
			const HotkeyBinding& hotkey = state.hotkeys[i];
			if (!hotkey.IsBound())
			{
				continue;
			}

			if (RegisterHotKey(hDlg, 0xBFFF, hotkey.modifiers | MOD_NOREPEAT, hotkey.vk))
			{
				UnregisterHotKey(hDlg, 0xBFFF);
			}
			else
			{
				inUse += std::wstring(L"\n") + kHotkeyActions[i] + L": " + SettingsManager::FormatHotkey(hotkey);
			}
		}
		if (!inUse.empty())
		{
			// TODO: L10n
			MessageBoxW(hDlg, (L"These keyboard shortcuts are used by another program and will not work:\n" + inUse).c_str(), L"MenuTools", MB_OK | MB_ICONWARNING);
		}

		ReadControls(state, *state.pSettings);
		SettingsManager::Save(*state.pSettings);
		state.onApply(*state.pSettings);
		UpdateApplyButton(hDlg, state);
	}

	void ShowPage(DialogState& state, int page)
	{
		for (int i = 0; i < PAGE_COUNT; i++)
		{
			ShowWindow(state.hPages[i], (i == page) ? SW_SHOW : SW_HIDE);
		}
	}

	INT_PTR CALLBACK PageProc(HWND hPage, UINT message, WPARAM wParam, LPARAM lParam)
	{
		// A check box, a button, a combo box or a list view item changed: the Apply button follows it, once the
		// change is done
		if ((message == WM_COMMAND && (HIWORD(wParam) == BN_CLICKED || HIWORD(wParam) == CBN_SELCHANGE)) ||
			(message == WM_NOTIFY && ((LPNMHDR)lParam)->code == LVN_ITEMCHANGED))
		{
			PostMessage(GetParent(hPage), WM_SETTINGS_CHANGED, 0, 0);
		}

		switch (message)
		{
		case WM_INITDIALOG:
			// Same background as the tab control
			EnableThemeDialogTexture(hPage, ETDT_ENABLETAB);
			return FALSE;
		case WM_NOTIFY:
		{
			LPNMHDR pHeader = (LPNMHDR)lParam;
			if (pHeader->idFrom == IDC_SET_MENU_ITEMS && pHeader->code == LVN_ITEMCHANGED &&
				(((LPNMLISTVIEW)lParam)->uChanged & LVIF_STATE))
			{
				UpdateMenuItemButtons(hPage);
			}
			else if (pHeader->idFrom == IDC_SET_SHORTCUTS && pHeader->code == LVN_ITEMCHANGED &&
					 (((LPNMLISTVIEW)lParam)->uChanged & LVIF_STATE) && GetState(hPage))
			{
				ShowSelectedShortcut(hPage, *GetState(hPage));
			}
			break;
		}
		case WM_COMMAND:
			switch (LOWORD(wParam))
			{
			case IDC_SET_CONFIG_OPEN:
				ShellExecuteW(hPage, L"open", SettingsManager::GetConfigDirectory().c_str(), NULL, NULL, SW_SHOWNORMAL);
				return TRUE;
			case IDC_SET_MENU_UP:
				MoveMenuItem(hPage, -1);
				return TRUE;
			case IDC_SET_MENU_DOWN:
				MoveMenuItem(hPage, +1);
				return TRUE;
			case IDC_SET_MENU_RESET:
				ResetMenuItemOrder(hPage);
				return TRUE;
			case IDC_SET_SHORTCUT_CLEAR:
				if (GetState(hPage))
				{
					SetSelectedShortcut(hPage, *GetState(hPage), HotkeyBinding());
					SetFocus(GetDlgItem(hPage, IDC_SET_SHORTCUT_KEY));
				}
				return TRUE;
			case IDC_SET_EXCL_ADD:
				AddExclusion(hPage);
				return TRUE;
			case IDC_SET_EXCL_REMOVE:
				RemoveExclusion(hPage);
				return TRUE;
			case IDC_SET_EXCL_NAME:
				if (HIWORD(wParam) == EN_CHANGE)
				{
					UpdateExclusionButtons(hPage);
				}
				// Enter adds the name, instead of pressing OK
				else if (HIWORD(wParam) == EN_SETFOCUS || HIWORD(wParam) == EN_KILLFOCUS)
				{
					SendMessage(GetParent(hPage), DM_SETDEFID, (HIWORD(wParam) == EN_SETFOCUS) ? IDC_SET_EXCL_ADD : IDOK, 0);
				}
				return TRUE;
			case IDC_SET_EXCLUSIONS:
				if (HIWORD(wParam) == LBN_SELCHANGE)
				{
					UpdateExclusionButtons(hPage);
				}
				return TRUE;
			}
			break;
		}

		return FALSE;
	}

	INT_PTR CALLBACK DialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
	{
		DialogState* pState = (DialogState*)GetWindowLongPtr(hDlg, DWLP_USER);

		switch (message)
		{
		case WM_INITDIALOG:
		{
			SetWindowLongPtr(hDlg, DWLP_USER, lParam);
			pState = (DialogState*)lParam;
			hCurrent = hDlg;

			// Tabs, inserted before the display area is calculated, since it depends on their height
			HWND hTab = GetDlgItem(hDlg, IDC_SETTINGS_TAB);
			for (int i = 0; i < PAGE_COUNT; i++)
			{
				TCITEM item = {};
				item.mask = TCIF_TEXT;
				item.pszText = const_cast<LPTSTR>(kPages[i].title);
				TabCtrl_InsertItem(hTab, i, &item);
			}

			// Pages, placed in the display area of the tab control
			RECT rc;
			GetWindowRect(hTab, &rc);
			MapWindowPoints(NULL, hDlg, (LPPOINT)&rc, 2);
			TabCtrl_AdjustRect(hTab, FALSE, &rc);

			for (int i = 0; i < PAGE_COUNT; i++)
			{
				pState->hPages[i] = CreateDialogParam(pState->hInstance, MAKEINTRESOURCE(kPages[i].idd), hDlg, PageProc, 0);
				SetWindowPos(pState->hPages[i], HWND_TOP, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_HIDEWINDOW);
			}

			LoadControls(*pState);
			UpdateApplyButton(hDlg, *pState);
			ShowPage(*pState, PAGE_GENERAL);

			// Opened from the tray icon: bring it to the front
			SetForegroundWindow(hDlg);
			return TRUE;
		}
		case WM_SETTINGS_CHANGED:
			UpdateApplyButton(hDlg, *pState);
			return TRUE;
		case WM_NOTIFY:
		{
			LPNMHDR pHeader = (LPNMHDR)lParam;
			if (pHeader->idFrom == IDC_SETTINGS_TAB && pHeader->code == TCN_SELCHANGE)
			{
				ShowPage(*pState, TabCtrl_GetCurSel(pHeader->hwndFrom));
				return TRUE;
			}
			break;
		}
		case WM_COMMAND:
			switch (LOWORD(wParam))
			{
			case IDOK:
				Apply(hDlg, *pState);
				EndDialog(hDlg, IDOK);
				return TRUE;
			case IDC_SET_APPLY:
				Apply(hDlg, *pState);
				return TRUE;
			case IDCANCEL:
				EndDialog(hDlg, IDCANCEL);
				return TRUE;
			case IDC_SET_EXCL_ADD:
				// Enter in the name of an exclusion (the default button while it has the focus)
				AddExclusion(pState->hPages[PAGE_EXCLUSIONS]);
				UpdateApplyButton(hDlg, *pState);
				return TRUE;
			}
			break;
		}

		return FALSE;
	}
}

void SettingsDialog::Show(HINSTANCE hInstance, HWND hParent, AppSettings& settings, ApplyCallback onApply)
{
	// Already open: bring it to the front
	if (hCurrent)
	{
		SetForegroundWindow(hCurrent);
		return;
	}

	INITCOMMONCONTROLSEX icc = { sizeof(INITCOMMONCONTROLSEX), ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES };
	InitCommonControlsEx(&icc);

	DialogState state = { hInstance, &settings, onApply, Startup::IsStartupTaskEnabled(), {} };
	for (int i = 0; i < HK_COUNT; i++)
	{
		state.hotkeys[i] = settings.hotkeys[i];
	}
	DialogBoxParam(hInstance, MAKEINTRESOURCE(IDD_SETTINGS), hParent, DialogProc, (LPARAM)&state);
	hCurrent = NULL;
}

BOOL SettingsDialog::IsOpen()
{
	return hCurrent != NULL;
}
