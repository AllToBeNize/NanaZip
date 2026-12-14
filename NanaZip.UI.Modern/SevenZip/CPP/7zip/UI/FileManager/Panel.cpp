// Panel.cpp

#include "StdAfx.h"

#include <WindowsX.h>
#include <uxtheme.h>
#pragma comment(lib, "uxtheme.lib")
// #include <stdio.h>

#include "../../../Common/IntToString.h"
#include "../../../Common/StringConvert.h"

#include "../../../Windows/FileName.h"
#include "../../../Windows/ErrorMsg.h"
#include "../../../Windows/PropVariant.h"
#include "../../../Windows/Thread.h"

#include "../../PropID.h"

#include "resource.h"
#include "../GUI/ExtractRes.h"

#include "../Common/ArchiveName.h"
#include "../Common/CompressCall.h"
#include "../Common/ZipRegistry.h"

#include "../Agent/IFolderArchive.h"

#include "App.h"
#include "ExtractCallback.h"
#include "FSFolder.h"
#include "FormatUtils.h"
#include "Panel.h"
#include "RootFolder.h"
// **************** NanaZip Modification Start ****************
#include <K7Base.h>
#include <K7User.h>
// **************** NanaZip Modification End ****************

#include "PropertyNameRes.h"

// **************** NanaZip Modification Start ****************
#include <NanaZip.Modern.h>
#include <Mile.Xaml.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Input.h>

namespace winrt
{
    using Windows::UI::Xaml::Hosting::DesktopWindowXamlSource;
    using Windows::UI::Xaml::Hosting::
        DesktopWindowXamlSourceTakeFocusRequestedEventArgs;
    using Windows::UI::Xaml::Input::KeyboardNavigationMode;
}

extern void K7ModernTakeFocusRequestedHandler(
    winrt::DesktopWindowXamlSource const& sender,
    winrt::DesktopWindowXamlSourceTakeFocusRequestedEventArgs const& e);
// **************** NanaZip Modification End ****************

using namespace NWindows;
using namespace NControl;

#ifndef _UNICODE
extern bool g_IsNT;
#endif

static const UINT_PTR kTimerID = 1;
static const UINT kTimerElapse = 1000;

static DWORD kStyles[4] = { LVS_ICON, LVS_SMALLICON, LVS_LIST, LVS_REPORT };

// static const int kCreateFolderID = 101;

extern HINSTANCE g_hInstance;
extern DWORD g_ComCtl32Version;

static const int AddressBarHeight = 36;
static const int StatusBarHeight = 32;

void CPanel::Release()
{
  // It's for unloading COM dll's: don't change it.
  CloseOpenFolders();
  _sevenZipContextMenu.Release();
  _systemContextMenu.Release();
}

CPanel::~CPanel()
{
  CloseOpenFolders();
}

HWND CPanel::GetParent() const
{
  HWND h = CWindow2::GetParent();
  return (h == 0) ? _mainWindow : h;
}

#define kClassName L"NanaZip::Panel"


HRESULT CPanel::Create(HWND mainWindow, HWND parentWindow, UINT id,
    const UString &currentFolderPrefix,
    const UString &arcFormat,
    CPanelCallback *panelCallback, CAppState *appState,
    bool needOpenArc,
    COpenResult &openRes)
{
  _mainWindow = mainWindow;
  _processTimer = true;
  _processNotify = true;
  _processStatusBar = true;

  _panelCallback = panelCallback;
  _appState = appState;
  // _index = index;
  _baseID = id;
  // _comboBoxID = _baseID + 3;
  // _statusBarID = _comboBoxID + 1;

  UString cfp = currentFolderPrefix;

  if (!currentFolderPrefix.IsEmpty())
    if (currentFolderPrefix[0] == L'.')
    {
      FString cfpF;
      if (NFile::NDir::MyGetFullPathName(us2fs(currentFolderPrefix), cfpF))
        cfp = fs2us(cfpF);
    }

  RINOK(BindToPath(cfp, arcFormat, openRes));

  if (needOpenArc && !openRes.ArchiveIsOpened)
    return S_OK;

  if (!CreateEx(0, kClassName, 0, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
      0, 0, _xSize, 260,
      parentWindow, (HMENU)(UINT_PTR)id, g_hInstance))
    return E_FAIL;
  PanelCreated = true;

  return S_OK;
}

// extern UInt32 g_NumMessages;

LRESULT CPanel::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  // g_NumMessages++;
  switch (message)
  {
    case WM_SETCURSOR:
      if ((HWND)wParam == (HWND)*this && LOWORD(lParam) == HTCLIENT)
      {
        POINT pt;
        ::GetCursorPos(&pt);
        ::ScreenToClient(*this, &pt);
        if (::PtInRect(&_treeDivider, pt))
        {
          ::SetCursor(::LoadCursor(nullptr, IDC_SIZEWE));
          return TRUE;
        }
      }
      break;
    case WM_LBUTTONDOWN:
    {
      const POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
      if (!::PtInRect(&_treeDivider, pt))
        break;
      ::SetCapture(*this);
      if (::GetCapture() == (HWND)*this)
        _treeDragOffset = pt.x - _treeDivider.left;
      return 0;
    }
    case WM_MOUSEMOVE:
      if (_treeDragOffset >= 0)
      {
        RECT rc;
        GetClientRect(&rc);
        const int x = GET_X_LPARAM(lParam) - _treeDragOffset;
        _treeWidthDip = MyMax(1, MulDiv(x, USER_DEFAULT_SCREEN_DPI, _treeDpi));
        LayoutFolderPanes(rc.right, _treeDivider.top, RECT_SIZE_Y(_treeDivider));
        _treeWidthDip = MulDiv(_treeDivider.left, USER_DEFAULT_SCREEN_DPI, _treeDpi);
        return 0;
      }
      break;
    case WM_LBUTTONUP:
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED:
      if (_treeDragOffset >= 0)
      {
        _treeDragOffset = -1;
        if (::GetCapture() == (HWND)*this)
          ::ReleaseCapture();
        return 0;
      }
      break;
    case WM_ERASEBKGND:
      if (!::IsRectEmpty(&_treeDivider))
      {
        ::FillRect((HDC)wParam, &_treeDivider, ::GetSysColorBrush(COLOR_3DFACE));
        return TRUE;
      }
      break;
    case kShiftSelectMessage:
      OnShiftSelectMessage();
      return 0;
    case kReLoadMessage:
      RefreshListCtrl(_selectedState);
      return 0;
    case kSetFocusToListView:
      _listView.SetFocus();
      return 0;
    case kNavigateFolderTree:
      NavigateFolderTree();
      return 0;
    case kOpenItemChanged:
      return OnOpenItemChanged(lParam);
    case kRefresh_StatusBar:
      if (_processStatusBar)
        Refresh_StatusBar();
      return 0;
    #ifdef UNDER_CE
    case kRefresh_HeaderComboBox:
      LoadFullPathAndShow();
      return 0;
    #endif
    case WM_TIMER:
      OnTimer();
      return 0;
    case WM_CONTEXTMENU:
      if (OnContextMenu(HANDLE(wParam), GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)))
        return 0;
      break;
    /*
    case WM_DROPFILES:
      CompressDropFiles(HDROP(wParam));
      return 0;
    */
  }
  return CWindow2::OnMessage(message, wParam, lParam);
}

LRESULT CMyListView::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  if (message == WM_CHAR)
  {
    UINT scanCode = (UINT)((lParam >> 16) & 0xFF);
    bool extended = ((lParam & 0x1000000) != 0);
    UINT virtualKey = MapVirtualKey(scanCode, 1);
    if (virtualKey == VK_MULTIPLY || virtualKey == VK_ADD ||
        virtualKey == VK_SUBTRACT)
      return 0;
    if ((wParam == '/' && extended)
        || wParam == '\\' || wParam == '/')
    {
      _panel->OpenDrivesFolder();
      return 0;
    }
  }
  else if (message == WM_SYSCHAR)
  {
    // For Alt+Enter Beep disabling
    UINT scanCode = (UINT)(lParam >> 16) & 0xFF;
    UINT virtualKey = MapVirtualKey(scanCode, 1);
    if (virtualKey == VK_RETURN || virtualKey == VK_MULTIPLY ||
        virtualKey == VK_ADD || virtualKey == VK_SUBTRACT)
      return 0;
  }
  /*
  else if (message == WM_SYSKEYDOWN)
  {
    // return 0;
  }
  */
  else if (message == WM_KEYDOWN)
  {
    bool alt = IsKeyDown(VK_MENU);
    bool ctrl = IsKeyDown(VK_CONTROL);
    bool shift = IsKeyDown(VK_SHIFT);
    switch (wParam)
    {
      /*
      case VK_RETURN:
      {
        if (shift && !alt && !ctrl)
        {
          _panel->OpenSelectedItems(false);
          return 0;
        }
        break;
      }
      */
      case VK_NEXT:
      {
        if (ctrl && !alt && !shift)
        {
          _panel->OpenFocusedItemAsInternal();
          return 0;
        }
        break;
      }
      case VK_PRIOR:
      if (ctrl && !alt && !shift)
      {
        _panel->OpenParentFolder();
        return 0;
      }
    }
  }
  #ifdef UNDER_CE
  else if (message == WM_KEYUP)
  {
    if (wParam == VK_F2) // it's VK_TSOFT2
    {
      // Activate Menu
      ::PostMessage(g_HWND, WM_SYSCOMMAND, SC_KEYMENU, 0);
      return 0;
    }
  }
  #endif
  else if (message == WM_SETFOCUS)
  {
    _panel->_lastFocusedIsList = true;
    _panel->_panelCallback->PanelWasFocused();
  }
  return CListView2::OnMessage(message, wParam, lParam);
}

/*
static LRESULT APIENTRY ComboBoxSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
  CWindow tempDialog(hwnd);
  CMyComboBox *w = (CMyComboBox *)(tempDialog.GetUserDataLongPtr());
  if (w == NULL)
    return 0;
  return w->OnMessage(message, wParam, lParam);
}

LRESULT CMyComboBox::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  return CallWindowProc(_origWindowProc, *this, message, wParam, lParam);
}

#ifndef UNDER_CE

static LRESULT APIENTRY ComboBoxEditSubclassProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
  CWindow tempDialog(hwnd);
  CMyComboBoxEdit *w = (CMyComboBoxEdit *)(tempDialog.GetUserDataLongPtr());
  if (w == NULL)
    return 0;
  return w->OnMessage(message, wParam, lParam);
}
#endif

LRESULT CMyComboBoxEdit::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  // See MSDN / Subclassing a Combo Box / Creating a Combo-box Toolbar
  switch (message)
  {
    case WM_SYSKEYDOWN:
      switch (wParam)
      {
        case VK_F1:
        case VK_F2:
        {
          // check ALT
          if ((lParam & (1<<29)) == 0)
            break;
          bool alt = IsKeyDown(VK_MENU);
          bool ctrl = IsKeyDown(VK_CONTROL);
          bool shift = IsKeyDown(VK_SHIFT);
          if (alt && !ctrl && !shift)
          {
            _panel->_panelCallback->SetFocusToPath(wParam == VK_F1 ? 0 : 1);
            return 0;
          }
          break;
        }
      }
      break;
    case WM_KEYDOWN:
      switch (wParam)
      {
        case VK_TAB:
          // SendMessage(hwndMain, WM_ENTER, 0, 0);
          _panel->SetFocusToList();
          return 0;
        case VK_F9:
        {
          bool alt = IsKeyDown(VK_MENU);
          bool ctrl = IsKeyDown(VK_CONTROL);
          bool shift = IsKeyDown(VK_SHIFT);
          if (!alt && !ctrl && !shift)
          {
            g_App.SwitchOnOffOnePanel();
            return 0;
          }
          break;
        }
      }
      break;
    case WM_CHAR:
      switch (wParam)
      {
        case VK_TAB:
        case VK_ESCAPE:
          return 0;
      }
  }
  #ifndef _UNICODE
  if (g_IsNT)
    return CallWindowProcW(_origWindowProc, *this, message, wParam, lParam);
  else
  #endif
    return CallWindowProc(_origWindowProc, *this, message, wParam, lParam);
}
*/

bool CPanel::OnCreate(CREATESTRUCT * /* createStruct */)
{
  // _virtualMode = false;
  // _sortIndex = 0;
  _sortID = kpidName;
  _ascending = true;
  _lastFocusedIsList = true;

  DWORD style = WS_CHILD | WS_VISIBLE; //  | WS_BORDER ; // | LVS_SHAREIMAGELISTS; //  | LVS_SHOWSELALWAYS;

  style |= LVS_SHAREIMAGELISTS;
  // style  |= LVS_AUTOARRANGE;
  style |= WS_CLIPCHILDREN;
  style |= WS_CLIPSIBLINGS;

  const UInt32 kNumListModes = ARRAY_SIZE(kStyles);
  if (_ListViewMode >= kNumListModes)
    _ListViewMode = kNumListModes - 1;

  style |= kStyles[_ListViewMode]
    | WS_TABSTOP
    | LVS_EDITLABELS;
  if (_mySelectMode)
    style |= LVS_SINGLESEL;

  /*
  if (_virtualMode)
    style |= LVS_OWNERDATA;
  */

  DWORD exStyle;
  exStyle = WS_EX_CLIENTEDGE;

  if (!_listView.CreateEx(exStyle, style, 0, 0, 116, 260,
      *this, (HMENU)(UINT_PTR)(_baseID + 1), g_hInstance, NULL))
    return false;

  _listView.SetUnicodeFormat();
  _listView._panel = this;
  _listView.SetWindowProc();

  _listView.SetImageList(GetSysImageList(true), LVSIL_SMALL);
  _listView.SetImageList(GetSysImageList(false), LVSIL_NORMAL);

  // _exStyle |= LVS_EX_HEADERDRAGDROP;
  // DWORD extendedStyle = _listView.GetExtendedListViewStyle();
  // extendedStyle |= _exStyle;
  //  _listView.SetExtendedListViewStyle(extendedStyle);
  SetExtendedStyle();

  _listView.Show(SW_SHOW);
  _listView.InvalidateRect(NULL, true);
  _listView.Update();

  // Ensure that the common control DLL is loaded.
  INITCOMMONCONTROLSEX icex;

  icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
  icex.dwICC  = ICC_BAR_CLASSES | ICC_TREEVIEW_CLASSES;
  InitCommonControlsEx(&icex);

  _folderTree = ::CreateWindowExW(0, WC_TREEVIEWW, nullptr,
      WS_CHILD | WS_TABSTOP | WS_CLIPSIBLINGS | TVS_HASBUTTONS | TVS_LINESATROOT |
      TVS_SHOWSELALWAYS | TVS_FULLROWSELECT | TVS_NOHSCROLL | TVS_DISABLEDRAGDROP,
      0, 0, 0, 0, *this, (HMENU)(UINT_PTR)(_baseID + 2), g_hInstance, nullptr);
  if (_folderTree)
  {
    ::SetWindowTheme(_folderTree, L"Explorer", nullptr);
    TreeView_SetBkColor(_folderTree, ListView_GetBkColor((HWND)_listView));
    TreeView_SetTextColor(_folderTree, ListView_GetTextColor((HWND)_listView));
    TreeView_SetImageList(_folderTree, GetSysImageList(true), TVSIL_NORMAL);
    TreeView_SetExtendedStyle(_folderTree, TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER);
    ::SendMessageW(_folderTree, WM_SETFONT, ::SendMessageW(_listView, WM_GETFONT, 0, 0), FALSE);
  }

  TBBUTTON tbb [ ] =
  {
    // {0, 0, TBSTATE_ENABLED, BTNS_SEP, 0L, 0},
    {0, kParentFolderID, TBSTATE_ENABLED, BTNS_BUTTON, { 0, 0 }, 0, 0 },
    // {0, 0, TBSTATE_ENABLED, BTNS_SEP, 0L, 0},
    // {VIEW_NEWFOLDER, kCreateFolderID, TBSTATE_ENABLED, BTNS_BUTTON, 0L, 0},
  };

  ::SetWindowLongW(
      *this,
      GWL_EXSTYLE,
      ::GetWindowLongW(*this, GWL_EXSTYLE) | WS_EX_CONTROLPARENT);

  _addressBarControl = winrt::NanaZip::Modern::AddressBar{};
  _addressBarWindow = ::CreateWindowEx(
      WS_EX_NOREDIRECTIONBITMAP,
      L"Mile.Xaml.ContentWindow",
      nullptr,
      WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP,
      0,
      0,
      0,
      0,
      *this,
      nullptr,
      nullptr,
      winrt::get_abi(_addressBarControl)
  );
  ::SetWindowPos(
      _addressBarWindow,
      HWND_TOP,
      0,
      0,
      0,
      0,
      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

  {
      winrt::DesktopWindowXamlSource XamlSource = nullptr;
      winrt::copy_from_abi(
          XamlSource,
          ::GetPropW(_addressBarWindow, L"XamlWindowSource"));

      XamlSource.Content().TabFocusNavigation(
          winrt::KeyboardNavigationMode::Local);
      XamlSource.TakeFocusRequested(
          &::K7ModernTakeFocusRequestedHandler);
  }

  _sysImageList = GetSysImageList(true);

  _addressBarControl.UpButtonClicked(
      [this](auto&&, auto&&)
      {
          this->OpenParentFolder();
          this->SetFocusToList();
      });

  _addressBarControl.QuerySubmitted({ this, &CPanel::OnAddressBarQuerySubmitted });

  _addressBarControl.GotFocus(
      [&](auto&&, auto&&)
      {
          _panelCallback->PanelWasFocused();
      }
  );

  _items =
      winrt::single_threaded_observable_vector<
      winrt::NanaZip::Modern::AddressBarItem>();
  _addressBarControl.ItemsSource(_items);
  _addressBarControl.DropDownOpened({ this, &CPanel::OnDropDownOpened });

  _addressBarControl.KeyUp(
      [&]
      (
          auto&&,
          winrt::Windows::UI::Xaml::Input::KeyRoutedEventArgs
          const& args
      )
      {
          if (args.Key() == winrt::Windows::System::VirtualKey::Escape)
          {
              _addressBarControl.Text(_currentFolderPrefix.Ptr());
              PostMsg(kSetFocusToListView);
          }
      }
  );

  _statusBarWindow = ::CreateWindowExW(
      WS_EX_NOREDIRECTIONBITMAP,
      L"Mile.Xaml.ContentWindow",
      nullptr,
      WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
      0,
      0,
      0,
      0,
      *this,
      nullptr,
      nullptr,
      ::K7ModernCreateMainWindowStatusBarPage(*this));

  {
      winrt::DesktopWindowXamlSource XamlSource = nullptr;
      winrt::copy_from_abi(
          XamlSource,
          ::GetPropW(_statusBarWindow, L"XamlWindowSource"));

      XamlSource.Content().TabFocusNavigation(
          winrt::KeyboardNavigationMode::Local);
      XamlSource.TakeFocusRequested(
          &::K7ModernTakeFocusRequestedHandler);
  }

  // #ifndef UNDER_CE
  // if (g_ComCtl32Version >= MAKELONG(71, 4))
  // #endif
  // {
  //   icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
  //   icex.dwICC  = ICC_COOL_CLASSES | ICC_BAR_CLASSES;
  //   InitCommonControlsEx(&icex);

  //   // if there is no CCS_NOPARENTALIGN, there is space of some pixels after rebar (Incorrect GetWindowRect ?)

  //   _headerReBar.Attach(::CreateWindowEx(WS_EX_TOOLWINDOW,
  //     REBARCLASSNAME,
  //     NULL, WS_VISIBLE | WS_BORDER | WS_CHILD |
  //     WS_CLIPCHILDREN | WS_CLIPSIBLINGS
  //     | CCS_NODIVIDER
  //     | CCS_NOPARENTALIGN
  //     | CCS_TOP
  //     | CCS_NORESIZE
  //     | RBS_VARHEIGHT
  //     | RBS_BANDBORDERS
  //     ,0,0,0,0, *this, NULL, g_hInstance, NULL));
  // }

  // DWORD toolbarStyle =  WS_CHILD | WS_VISIBLE ;
  // if (_headerReBar)
  // {
  //   toolbarStyle |= 0
  //     // | WS_CLIPCHILDREN
  //     // | WS_CLIPSIBLINGS

  //     | TBSTYLE_TOOLTIPS
  //     | CCS_NODIVIDER
  //     | CCS_NORESIZE
  //     | TBSTYLE_FLAT
  //     ;
  // }

  // _headerToolBar.Attach(::CreateToolbarEx ((*this), toolbarStyle,
  //     _baseID + 2, 11,
  //     g_hInstance,
  //     IDB_VIEW_SMALL_COLOR,
  //     nullptr, 0,
  //     0, 0, 0, 0, sizeof(TBBUTTON)));

  // TBADDBITMAP ToolbarAddBitmap;
  // ToolbarAddBitmap.hInst = g_hInstance;
  // ToolbarAddBitmap.nID = IDB_PARENT_FOLDER;
  // SendMessageW(
  //   _headerToolBar,
  //   TB_ADDBITMAP,
  //   (WPARAM)1,
  //   (LPARAM)&ToolbarAddBitmap);

  // SendMessageW(
  //   _headerToolBar,
  //   TB_ADDBUTTONS,
  //   ARRAY_SIZE(tbb),
  //   (LPARAM)&tbb);

  // #ifndef UNDER_CE
  // // Load ComboBoxEx class
  // icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
  // icex.dwICC = ICC_USEREX_CLASSES;
  // InitCommonControlsEx(&icex);
  // #endif

  // _headerComboBox.CreateEx(0,
  //     #ifdef UNDER_CE
  //     WC_COMBOBOXW
  //     #else
  //     WC_COMBOBOXEXW
  //     #endif
  //     , NULL,
  //   WS_BORDER | WS_VISIBLE |WS_CHILD | CBS_DROPDOWN | CBS_AUTOHSCROLL,
  //     0, 0, 100, 520,
  //     ((_headerReBar == 0) ? (HWND)*this : _headerToolBar),
  //     (HMENU)(UINT_PTR)(_comboBoxID),
  //     g_hInstance, NULL);
  //
  // #ifndef UNDER_CE
  // _headerComboBox.SetUnicodeFormat(true);
  // _headerComboBox.SetImageList(GetSysImageList(true));
  // _headerComboBox.SetExtendedStyle(CBES_EX_PATHWORDBREAKPROC, CBES_EX_PATHWORDBREAKPROC);
  // /*
  // _headerComboBox.SetUserDataLongPtr(LONG_PTR(&_headerComboBox));
  // _headerComboBox._panel = this;
  // _headerComboBox._origWindowProc =
  //     (WNDPROC)_headerComboBox.SetLongPtr(GWLP_WNDPROC,
  //     LONG_PTR(ComboBoxSubclassProc));
  // */
  // _comboBoxEdit.Attach(_headerComboBox.GetEditControl());
  // // _comboBoxEdit.SendMessage(CCM_SETUNICODEFORMAT, (WPARAM)(BOOL)TRUE, 0);
  // _comboBoxEdit.SetUserDataLongPtr(LONG_PTR(&_comboBoxEdit));
  // _comboBoxEdit._panel = this;
  //  #ifndef _UNICODE
  //  if (g_IsNT)
  //    _comboBoxEdit._origWindowProc =
  //     (WNDPROC)_comboBoxEdit.SetLongPtrW(GWLP_WNDPROC, LONG_PTR(ComboBoxEditSubclassProc));
  //  else
  //  #endif
  //    _comboBoxEdit._origWindowProc =
  //     (WNDPROC)_comboBoxEdit.SetLongPtr(GWLP_WNDPROC, LONG_PTR(ComboBoxEditSubclassProc));
  // #endif

  // if (_headerReBar)
  // {
  //   REBARINFO     rbi;
  //   rbi.cbSize = sizeof(REBARINFO);  // Required when using this struct.
  //   rbi.fMask  = 0;
  //   rbi.himl   = (HIMAGELIST)NULL;
  //   _headerReBar.SetBarInfo(&rbi);

  //   // Send the TB_BUTTONSTRUCTSIZE message, which is required for
  //   // backward compatibility.
  //   // _headerToolBar.SendMessage(TB_BUTTONSTRUCTSIZE, (WPARAM)sizeof(TBBUTTON), 0);
  //   SIZE size;
  //   _headerToolBar.GetMaxSize(&size);

  //   REBARBANDINFO rbBand;
  //   rbBand.cbSize = sizeof(REBARBANDINFO);  // Required
  //   rbBand.fMask = RBBIM_STYLE | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_SIZE;
  //   rbBand.fStyle = RBBS_NOGRIPPER;
  //   rbBand.cxMinChild = size.cx;
  //   rbBand.cyMinChild = size.cy;
  //   rbBand.cyChild = size.cy;
  //   rbBand.cx = size.cx;
  //   rbBand.hwndChild  = _headerToolBar;
  //   _headerReBar.InsertBand(-1, &rbBand);

  //   RECT rc;
  //   ::GetWindowRect(_headerComboBox, &rc);
  //   rbBand.cxMinChild = 30;
  //   rbBand.cyMinChild = rc.bottom - rc.top;
  //   rbBand.cx = 1000;
  //   rbBand.hwndChild  = _headerComboBox;
  //   _headerReBar.InsertBand(-1, &rbBand);
  //   // _headerReBar.MaximizeBand(1, false);
  // }
  // _statusBar.Create(WS_CHILD | WS_VISIBLE, L"Status", (*this), _statusBarID);
  // _statusBar2.Create(WS_CHILD | WS_VISIBLE, L"Status", (*this), _statusBarID + 1);

  // const int sizes[] = {220, 320, 420, -1};
  // _statusBar.SetParts(4, sizes);
  // _statusBar2.SetParts(5, sizes);

  /*
  RECT rect;
  GetClientRect(&rect);
  OnSize(0, RECT_SIZE_X(rect), RECT_SIZE_Y(rect));
  */

  SetTimer(kTimerID, kTimerElapse);

  // InitListCtrl();
  RefreshListCtrl();

  return true;
}

void CPanel::OnDestroy()
{
  SaveListViewInfo();
  CWindow2::OnDestroy();
}

HTREEITEM CPanel::AddTreeFolder(HTREEITEM parent, const UString &path,
    const UString &name, bool hasChildren)
{
  TVINSERTSTRUCTW entry = {};
  entry.hParent = parent;
  entry.hInsertAfter = TVI_LAST;
  entry.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_CHILDREN | TVIF_IMAGE | TVIF_SELECTEDIMAGE;
  entry.item.pszText = const_cast<wchar_t *>(name.Ptr());
  entry.item.lParam = _treePaths.Size();
  entry.item.cChildren = hasChildren ? 1 : 0;
  entry.item.iImage = entry.item.iSelectedImage = _extToIconMap.GetIconIndex(
      !parent && _treeIsArchive ? FILE_ATTRIBUTE_NORMAL : FILE_ATTRIBUTE_DIRECTORY, name);
  HTREEITEM item = TreeView_InsertItem(_folderTree, &entry);
  if (item)
    _treePaths.Add(path);
  return item;
}

UString CPanel::TreePath(HTREEITEM item) const
{
  TVITEMW info = {};
  info.hItem = item;
  info.mask = TVIF_PARAM;
  if (item && TreeView_GetItem(_folderTree, &info) &&
      (UINT_PTR)info.lParam < _treePaths.Size())
    return _treePaths[(unsigned)info.lParam];
  return UString();
}

// Resolve against the active folder, never reopen an archive by its display path.
// Only strings survive a refresh, so closing a nested archive can unload its DLL.
CMyComPtr<IFolderFolder> CPanel::ResolveTreeFolder(const UString &path) const
{
  if (!_folder || _treePaths.IsEmpty() || !path.IsPrefixedBy(_treePaths[0]))
    return nullptr;
  CMyComPtr<IFolderFolder> folder = _folder;
  UString base = _currentFolderPrefix;
  while (!path.IsPrefixedBy(base))
  {
    if (base.Len() <= _treePaths[0].Len())
      return nullptr;
    base.DeleteBack();
    base.DeleteFrom(base.ReverseFind_PathSepar() + 1);
    CMyComPtr<IFolderFolder> parent;
    if (folder->BindToParentFolder(&parent) != S_OK || !parent)
      return nullptr;
    folder = parent;
  }
  for (unsigned pos = base.Len(); pos < path.Len();)
  {
    UString name = path.Ptr(pos);
    const int end = name.Find(WCHAR_PATH_SEPARATOR);
    if (end <= 0)
      return nullptr;
    name.DeleteFrom(end);
    CMyComPtr<IFolderFolder> child;
    if (folder->BindToFolder(name.Ptr(), &child) != S_OK || !child)
      return nullptr;
    folder = child;
    pos += end + 1;
  }
  return folder;
}

void CPanel::LoadTreeChildren(HTREEITEM item)
{
  if (!item || TreeView_GetChild(_folderTree, item))
    return;
  const UString path = TreePath(item);
  CMyComPtr<IFolderFolder> folder = ResolveTreeFolder(path);
  if (!folder || (folder != _folder && folder->LoadItems() != S_OK))
    return;

  UInt32 count = 0;
  if (folder->GetNumberOfItems(&count) != S_OK)
    return;
  for (UInt32 i = 0; i < count; ++i)
  {
    NCOM::CPropVariant isDir, label;
    if (folder->GetProperty(i, kpidIsDir, &isDir) != S_OK ||
        isDir.vt != VT_BOOL || !isDir.boolVal ||
        folder->GetProperty(i, kpidName, &label) != S_OK || label.vt != VT_BSTR || !label.bstrVal)
      continue;
    const UString name(label.bstrVal);
    if (name.IsEmpty() || name == L"." || name == L".." || name.Find(L'\\') >= 0 || name.Find(L'/') >= 0)
      continue;
    UString subPath = path + name;
    subPath.Add_PathSepar();
    NCOM::CPropVariant dirs;
    const bool leaf = _treeIsArchive && folder->GetProperty(i, kpidNumSubDirs, &dirs) == S_OK &&
        ((dirs.vt == VT_UI4 && !dirs.ulVal) || (dirs.vt == VT_UI8 && !dirs.uhVal.QuadPart));
    AddTreeFolder(item, subPath, name, !leaf);
  }
  if (TreeView_GetChild(_folderTree, item))
    TreeView_SortChildren(_folderTree, item, FALSE);
  else
  {
    TVITEMW info = {};
    info.mask = TVIF_CHILDREN;
    info.hItem = item;
    TreeView_SetItem(_folderTree, &info);
  }
}

void CPanel::RefreshFolderTree()
{
  if (!_folderTree)
    return;
  const bool archive = !_parentFolders.IsEmpty();
  UString root;
  if (!_flatMode && !_currentFolderPrefix.IsEmpty() && (archive || IsFSFolder()))
  {
    root = _currentFolderPrefix;
    if (archive)
    {
      const UString inside = GetFolderPath(_folder);
      if (inside.Len() <= root.Len())
        root.DeleteFrom(root.Len() - inside.Len());
    }
    else if (!_treeIsArchive && !_treePaths.IsEmpty() && root.IsPrefixedBy(_treePaths[0]))
      root = _treePaths[0];
  }

  const bool wasEmpty = _treePaths.IsEmpty();
  if (wasEmpty || root != _treePaths[0] || archive != _treeIsArchive ||
      _treeCurrent == _currentFolderPrefix)
  {
    TreeView_DeleteAllItems(_folderTree);
    _treePaths.Clear();
    _treeIsArchive = archive;
    if (!root.IsEmpty())
    {
      UString name = root;
      name.DeleteBack();
      name.DeleteFrontal(name.ReverseFind_PathSepar() + 1);
      AddTreeFolder(nullptr, root, name, true);
    }
  }
  _treeCurrent = _currentFolderPrefix;
  if (wasEmpty != _treePaths.IsEmpty())
  {
    RECT rc;
    GetClientRect(&rc);
    ChangeWindowSize(RECT_SIZE_X(rc), RECT_SIZE_Y(rc));
  }

  HTREEITEM item = TreeView_GetRoot(_folderTree);
  while (item)
  {
    LoadTreeChildren(item);
    TreeView_Expand(_folderTree, item, TVE_EXPAND);
    if (TreePath(item) == _treeCurrent)
    {
      TreeView_SelectItem(_folderTree, item);
      TreeView_EnsureVisible(_folderTree, item);
      break;
    }
    item = TreeView_GetChild(_folderTree, item);
    while (item && !_treeCurrent.IsPrefixedBy(TreePath(item)))
      item = TreeView_GetNextSibling(_folderTree, item);
  }
}

void CPanel::NavigateFolderTree()
{
  const UString path = TreePath(TreeView_GetSelection(_folderTree));
  if (path.IsEmpty() || path == _currentFolderPrefix)
    return;
  CDisableTimerProcessing disableTimer(*this);
  CMyComPtr<IFolderFolder> folder = ResolveTreeFolder(path);
  if (folder)
    SetNewFolder(folder);
  RefreshListCtrl();
}

void CPanel::LayoutFolderPanes(int width, int top, int height)
{
  const UINT dpi = ::GetDpiForWindow(*this);
  auto scale = [dpi](int value) { return MulDiv(value, dpi, USER_DEFAULT_SCREEN_DPI); };
  const bool visible = _folderTree && !_treePaths.IsEmpty() && width >= scale(520);
  const int gap = visible ? scale(6) : 0;
  const int preferred = _treeWidthDip ? scale(_treeWidthDip) : MyMin(width / 4, scale(244));
  const int treeWidth = visible ? MyMax(scale(110), MyMin(preferred, width - gap - scale(300))) : 0;
  const int left = treeWidth + gap;
  if (_treeDragOffset >= 0 && visible && treeWidth == _treeDivider.left &&
      top == _treeDivider.top && top + height == _treeDivider.bottom)
  {
    RECT rc;
    GetClientRect(&rc);
    RECT listRect;
    _listView.GetWindowRect(&listRect);
    if (RECT_SIZE_X(listRect) == rc.right - left)
      return;
  }
  if (!visible && _treeDragOffset >= 0)
  {
    _treeDragOffset = -1;
    if (::GetCapture() == (HWND)*this)
      ::ReleaseCapture();
  }
  if (_folderTree && dpi != _treeDpi)
  {
    _treeDpi = dpi;
    TreeView_SetItemHeight(_folderTree, scale(28));
    TreeView_SetIndent(_folderTree, scale(18));
  }
  ::SetRect(&_treeDivider, treeWidth, top, left, top + height);

  // Commit both panes together. Never copy pixels from the old list/header position.
  const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOREDRAW;
  const UINT treeFlags = flags | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW);
  HDWP batch = ::BeginDeferWindowPos(2);
  if (batch && _folderTree)
    batch = ::DeferWindowPos(batch, _folderTree, nullptr, 0, top, treeWidth, height, treeFlags);
  if (batch)
    batch = ::DeferWindowPos(batch, _listView, nullptr, left, top, width - left, height, flags);
  if (!batch || !::EndDeferWindowPos(batch))
  {
    if (_folderTree)
      ::SetWindowPos(_folderTree, nullptr, 0, top, treeWidth, height, treeFlags);
    ::SetWindowPos(_listView, nullptr, left, top, width - left, height, flags);
  }
  FitNameColumn();
  const RECT area = { 0, top, width, top + height };
  ::RedrawWindow(*this, &area, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME |
      RDW_ALLCHILDREN | (_treeDragOffset >= 0 ? RDW_UPDATENOW : 0));
}

void CPanel::ChangeWindowSize(int xSize, int ySize)
{
  if ((HWND)*this == 0)
    return;
  int kHeaderSize;
  int kStatusBarSize;
  // int kStatusBar2Size;
  // RECT rect;

  // kHeaderSize = RECT_SIZE_Y(rect);
  kHeaderSize = MulDiv(AddressBarHeight, ::GetDpiForWindow(*this), USER_DEFAULT_SCREEN_DPI);

  // _statusBar.GetWindowRect(&rect);
  // kStatusBarSize = RECT_SIZE_Y(rect);
  kStatusBarSize = MulDiv(StatusBarHeight, ::GetDpiForWindow(*this), USER_DEFAULT_SCREEN_DPI);

  // _statusBar2.GetWindowRect(&rect);
  // kStatusBar2Size = RECT_SIZE_Y(rect);

  int yListViewSize = MyMax(ySize - kHeaderSize - kStatusBarSize, 0);
  const int kStartXPos = 32;
  /*
  if (_headerReBar)
  {
      int ControlDpi = ::GetDpiForWindow(_headerReBar);

      REBARBANDINFO rbBand = { 0 };
      rbBand.cbSize = sizeof(REBARBANDINFO);
      rbBand.fMask = RBBIM_CHILDSIZE;
      rbBand.cxMinChild = ::MulDiv(30, ControlDpi, USER_DEFAULT_SCREEN_DPI);
      rbBand.cyMinChild = ::MulDiv(24, ControlDpi, USER_DEFAULT_SCREEN_DPI);
      _headerReBar.SetBandInfo(1, &rbBand);
  }
  else
  {
    _headerToolBar.Move(0, 0, xSize, 0);
    _headerComboBox.Move(kStartXPos, 2,
        MyMax(xSize - kStartXPos - 10, kStartXPos), 0);
  }
  */

  LayoutFolderPanes(xSize, kHeaderSize, yListViewSize);
  if (_statusBarWindow)
  {
      ::SetWindowPos(
          _statusBarWindow,
          nullptr,
          0,
          kHeaderSize + yListViewSize,
          xSize,
          kStatusBarSize,
          SWP_SHOWWINDOW
      );
  }

  //_statusBar.Move(0, kHeaderSize + yListViewSize, xSize, kStatusBarSize);
  // _statusBar2.MoveWindow(0, kHeaderSize + yListViewSize + kStatusBarSize, xSize, kStatusBar2Size);
  // _statusBar.MoveWindow(0, 100, xSize, kStatusBarSize);
  // _statusBar2.MoveWindow(0, 200, xSize, kStatusBar2Size);
}

bool CPanel::OnSize(WPARAM /* wParam */, int xSize, int ySize)
{
  if ((HWND)*this == 0)
    return true;

  if (_addressBarWindow)
  {
      int ControlDpi = ::GetDpiForWindow(_addressBarWindow);
      ::SetWindowPos(
          _addressBarWindow,
          nullptr,
          0,
          0,
          xSize,
          ::MulDiv(AddressBarHeight, ControlDpi, USER_DEFAULT_SCREEN_DPI),
          SWP_SHOWWINDOW
      );
  }

  ChangeWindowSize(xSize, ySize);
  return true;
}

bool CPanel::OnNotifyReBar(LPNMHDR header, LRESULT & /* result */)
{
  switch (header->code)
  {
    case RBN_HEIGHTCHANGE:
    {
      RECT rect;
      GetWindowRect(&rect);
      ChangeWindowSize(RECT_SIZE_X(rect), RECT_SIZE_Y(rect));
      return false;
    }
  }
  return false;
}

/*
UInt32 g_OnNotify = 0;
UInt32 g_LVIF_TEXT = 0;
UInt32 g_Time = 0;

void Print_OnNotify(const char *name)
{
  char s[256];
  DWORD tim = GetTickCount();
  sprintf(s,
      "Time = %7u ms, Notify = %9u, TEXT = %9u, %s",
      tim - g_Time,
      g_OnNotify,
      g_LVIF_TEXT,
      name);
  g_Time = tim;
  OutputDebugStringA(s);
  g_OnNotify = 0;
  g_LVIF_TEXT = 0;
}
*/

bool CPanel::OnNotify(UINT /* controlID */, LPNMHDR header, LRESULT &result)
{
  /*
  g_OnNotify++;

  if (header->hwndFrom == _listView)
  {
    if (header->code == LVN_GETDISPINFOW)
    {
      LV_DISPINFOW *dispInfo = (LV_DISPINFOW *)header;
        if ((dispInfo->item.mask & LVIF_TEXT))
          g_LVIF_TEXT++;
    }
  }
  */

  if (!_processNotify)
    return false;

  if (header->hwndFrom == _folderTree)
  {
    if (header->code == TVN_ITEMEXPANDINGW)
    {
      const NMTREEVIEWW *change = (const NMTREEVIEWW *)header;
      if (change->action == TVE_EXPAND)
        LoadTreeChildren(change->itemNew.hItem);
    }
    else if (header->code == TVN_SELCHANGEDW)
      PostMsg(kNavigateFolderTree);
    else if (header->code == NM_SETFOCUS)
      _panelCallback->PanelWasFocused();
    else if (header->code == TVN_KEYDOWN && ((NMTVKEYDOWN *)header)->wVKey == VK_RETURN)
      PostMsg(kSetFocusToListView);
    return false;
  }
  else if (header->hwndFrom == _listView)
    return OnNotifyList(header, result);
  else if (::GetParent(header->hwndFrom) == _listView)
  {
    // NMHDR:code is UINT
    // NM_RCLICK is unsigned in windows sdk
    // NM_RCLICK is int      in MinGW
    if (header->code == (UINT)NM_RCLICK)
      return OnRightClick((MY_NMLISTVIEW_NMITEMACTIVATE *)header, result);
  }
  return false;
}

bool CPanel::OnCommand(int code, int itemID, LPARAM lParam, LRESULT &result)
{
  if (itemID == kParentFolderID)
  {
    OpenParentFolder();
    result = 0;
    return true;
  }
  /*
  if (itemID == kCreateFolderID)
  {
    CreateFolder();
    result = 0;
    return true;
  }
  */
  return CWindow2::OnCommand(code, itemID, lParam, result);
}



/*
void CPanel::MessageBox_Info(LPCWSTR message, LPCWSTR caption) const
  { ::MessageBoxW((HWND)*this, message, caption, MB_OK); }
void CPanel::MessageBox_Warning(LPCWSTR message) const
  { ::MessageBoxW((HWND)*this, message, L"NanaZip", MB_OK | MB_ICONWARNING); }
*/

void CPanel::MessageBox_Error_Caption(LPCWSTR message, LPCWSTR caption) const
  { ::MessageBoxW((HWND)*this, message, caption, MB_OK | MB_ICONSTOP); }

void CPanel::MessageBox_Error(LPCWSTR message) const
  { MessageBox_Error_Caption(message, L"NanaZip"); }

static UString ErrorHResult_To_Message(HRESULT errorCode)
{
  if (errorCode == 0)
    errorCode = E_FAIL;
  return HResultToMessage(errorCode);
}

void CPanel::MessageBox_Error_HRESULT_Caption(HRESULT errorCode, LPCWSTR caption) const
{
  MessageBox_Error_Caption(ErrorHResult_To_Message(errorCode), caption);
}

void CPanel::MessageBox_Error_HRESULT(HRESULT errorCode) const
  { MessageBox_Error_HRESULT_Caption(errorCode, L"NanaZip"); }

void CPanel::MessageBox_Error_2Lines_Message_HRESULT(LPCWSTR message, HRESULT errorCode) const
{
  UString m = message;
  m.Add_LF();
  m += ErrorHResult_To_Message(errorCode);
  MessageBox_Error(m);
}

void CPanel::MessageBox_LastError(LPCWSTR caption) const
  { MessageBox_Error_HRESULT_Caption(::GetLastError(), caption); }

void CPanel::MessageBox_LastError() const
  { MessageBox_LastError(L"NanaZip"); }

void CPanel::MessageBox_Error_LangID(UINT resourceID) const
  { MessageBox_Error(LangString(resourceID)); }

void CPanel::MessageBox_Error_UnsupportOperation() const
  { MessageBox_Error_LangID(IDS_OPERATION_IS_NOT_SUPPORTED); }




void CPanel::SetFocusToList()
{
  _listView.SetFocus();
  // SetCurrentPathText();
}

void CPanel::SetFocusToLastRememberedItem()
{
  if (_lastFocusedIsList)
    SetFocusToList();
  /*
  else
    _headerComboBox.SetFocus();
    _addressBarControl.Focus(winrt::Windows::UI::Xaml::FocusState::Programmatic);
  */
}

UString CPanel::GetFolderTypeID() const
{
  {
    NCOM::CPropVariant prop;
    if (_folder->GetFolderProperty(kpidType, &prop) == S_OK)
      if (prop.vt == VT_BSTR)
        return (const wchar_t *)prop.bstrVal;
  }
  return UString();
}

bool CPanel::IsFolderTypeEqTo(const char *s) const
{
  return StringsAreEqual_Ascii(GetFolderTypeID(), s);
}

bool CPanel::IsRootFolder() const { return IsFolderTypeEqTo("RootFolder"); }
bool CPanel::IsFSFolder() const { return IsFolderTypeEqTo("FSFolder"); }
bool CPanel::IsFSDrivesFolder() const { return IsFolderTypeEqTo("FSDrives"); }
bool CPanel::IsAltStreamsFolder() const { return IsFolderTypeEqTo("AltStreamsFolder"); }
bool CPanel::IsArcFolder() const
{
  return GetFolderTypeID().IsPrefixedBy_Ascii_NoCase("NanaZip");
}

bool CPanel::IsHashFolder() const
{
  if (_folder)
  {
    NCOM::CPropVariant prop;
    if (_folder->GetFolderProperty(kpidIsHash, &prop) == S_OK)
      if (prop.vt == VT_BOOL)
        return VARIANT_BOOLToBool(prop.boolVal);
  }
  return false;
}

UString CPanel::GetFsPath() const
{
  if (IsFSDrivesFolder() && !IsDeviceDrivesPrefix() && !IsSuperDrivesPrefix())
    return UString();
  return _currentFolderPrefix;
}

UString CPanel::GetDriveOrNetworkPrefix() const
{
  if (!IsFSFolder())
    return UString();
  UString drive = GetFsPath();
  drive.DeleteFrom(NFile::NName::GetRootPrefixSize(drive));
  return drive;
}

void CPanel::SetListViewMode(UInt32 index)
{
  if (index >= 4)
    return;
  _ListViewMode = index;
  DWORD oldStyle = (DWORD)_listView.GetStyle();
  DWORD newStyle = kStyles[index];

  // DWORD tickCount1 = GetTickCount();
  if ((oldStyle & LVS_TYPEMASK) != newStyle)
    _listView.SetStyle((oldStyle & ~LVS_TYPEMASK) | newStyle);
  // RefreshListCtrlSaveFocused();
  /*
  DWORD tickCount2 = GetTickCount();
  char s[256];
  sprintf(s, "SetStyle = %5d",
      tickCount2 - tickCount1
      );
  OutputDebugStringA(s);
  */

}

void CPanel::ChangeFlatMode()
{
  _flatMode = !_flatMode;
  if (_parentFolders.Size() > 0)
    _flatModeForArc = _flatMode;
  else
    _flatModeForDisk = _flatMode;
  RefreshListCtrl_SaveFocused();
}

/*
void CPanel::Change_ShowNtfsStrems_Mode()
{
  _showNtfsStrems_Mode = !_showNtfsStrems_Mode;
  if (_parentFolders.Size() > 0)
    _showNtfsStrems_ModeForArc = _showNtfsStrems_Mode;
  else
    _showNtfsStrems_ModeForDisk = _showNtfsStrems_Mode;
  RefreshListCtrlSaveFocused();
}
*/

void CPanel::Post_Refresh_StatusBar()
{
  if (_processStatusBar)
    PostMsg(kRefresh_StatusBar);
}

// **************** NanaZip Modification Start ****************
void CPanel::AddToExistingArchive()
{
    if (!DoesItSupportOperations() || _parentFolders.Size() != 1)
    {
        MessageBox_Error_UnsupportOperation();
        return;
    }

    CFolderLink &Link = _parentFolders.Back();
    const UString &ArchivePath = Link.VirtualPath;

    // MyBrowseForFile doesn't have multiselect, so use IFileOpenDialog directly
    CMyComPtr<IFileOpenDialog> FileDialog;
    if (FAILED(::CoCreateInstance(
        CLSID_FileOpenDialog,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&FileDialog))))
    {
        return;
    }

    FILEOPENDIALOGOPTIONS DialogOptions;
    if (FAILED(FileDialog->GetOptions(&DialogOptions)))
    {
        return;
    }
    DialogOptions |= FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM;
    if (FAILED(FileDialog->SetOptions(DialogOptions)))
    {
        return;
    }
    {
        CMyComPtr<IShellItem> DefaultFolder;
        if (SUCCEEDED(::SHCreateItemFromParsingName(
            ArchivePath,
            nullptr,
            IID_PPV_ARGS(&DefaultFolder))))
        {
            FileDialog->SetDefaultFolder(DefaultFolder);
        }
    }

    CMyComPtr<IShellItemArray> Items;
    if (FAILED(FileDialog->Show(GetParent())) ||
        FAILED(FileDialog->GetResults(&Items)))
    {
        return;
    }

    UStringVector SelectedPaths;
    DWORD Count;
    if (FAILED(Items->GetCount(&Count)))
    {
        return;
    }
    for (DWORD i = 0; i < Count; ++i)
    {
        CMyComPtr<IShellItem> Item;
        if (SUCCEEDED(Items->GetItemAt(
            i,
            &Item)))
        {
            LPWSTR DisplayName = nullptr;
            if (SUCCEEDED(Item->GetDisplayName(
                SIGDN_FILESYSPATH,
                &DisplayName)))
            {
                SelectedPaths.Add(UString(DisplayName));
                ::CoTaskMemFree(DisplayName);
            }
        }
    }

    if (SelectedPaths.Size() == 0)
    {
        return;
    }
    // we can't use CompressFiles here, since that uses NanaZipG which doesn't
    // support adding files to an archive subdirectory, and there's no way to
    // just use the dialog from within FM without actually committing files
    CopyFromAsk(SelectedPaths);
}
// **************** NanaZip Modification End ****************

void CPanel::AddToArchive()
{
  CRecordVector<UInt32> indices;
  GetOperatedItemIndices(indices);
  if (!Is_IO_FS_Folder())
  {
    // **************** NanaZip Modification Start ****************
    // MessageBox_Error_UnsupportOperation();
    if (IsArcFolder())
    {
        AddToExistingArchive();
    }
    else
    {
        MessageBox_Error_UnsupportOperation();
    }
    // **************** NanaZip Modification End ****************
    return;
  }
  if (indices.Size() == 0)
  {
    MessageBox_Error_LangID(IDS_SELECT_FILES);
    return;
  }
  UStringVector names;

  const UString curPrefix = GetFsPath();
  UString destCurDirPrefix = curPrefix;
  if (IsFSDrivesFolder())
    destCurDirPrefix = ROOT_FS_FOLDER;

  FOR_VECTOR (i, indices)
    names.Add(curPrefix + GetItemRelPath2(indices[i]));

  const UString arcName = CreateArchiveName(names);

  HRESULT res = CompressFiles(destCurDirPrefix, arcName, L"",
      true, // addExtension
      names, false, true, false);
  if (res != S_OK)
  {
    if (destCurDirPrefix.Len() >= MAX_PATH)
      MessageBox_Error_LangID(IDS_MESSAGE_UNSUPPORTED_OPERATION_FOR_LONG_PATH_FOLDER);
  }
  // KillSelection();
}

// function from ContextMenu.cpp
UString GetSubFolderNameForExtract(const UString &arcPath);

static UString GetSubFolderNameForExtract2(const UString &arcPath)
{
  int slashPos = arcPath.ReverseFind_PathSepar();
  UString s;
  UString name = arcPath;
  if (slashPos >= 0)
  {
    s = arcPath.Left((unsigned)(slashPos + 1));
    name = arcPath.Ptr((unsigned)(slashPos + 1));
  }
  s += GetSubFolderNameForExtract(name);
  return s;
}

void CPanel::GetFilePaths(const CRecordVector<UInt32> &indices, UStringVector &paths, bool allowFolders)
{
  const UString prefix = GetFsPath();
  FOR_VECTOR (i, indices)
  {
    int index = indices[i];
    if (!allowFolders && IsItem_Folder(index))
    {
      paths.Clear();
      break;
    }
    paths.Add(prefix + GetItemRelPath2(index));
  }
  if (paths.Size() == 0)
  {
    MessageBox_Error_LangID(IDS_SELECT_FILES);
    return;
  }
}

void CPanel::ExtractArchives(bool selectedOnly)
{
  if (_parentFolders.Size() > 0)
  {
    // **************** NanaZip Modification Start ****************
    // _panelCallback->OnCopy(false, false);
    CopyFromArchive(selectedOnly);
    // **************** NanaZip Modification End ****************
    return;
  }
  if (selectedOnly)
  {
    MessageBox_Error_LangID(3452);
    return;
  }
  CRecordVector<UInt32> indices;
  GetOperatedItemIndices(indices);
  UStringVector paths;
  GetFilePaths(indices, paths);
  if (paths.IsEmpty())
    return;

  UString outFolder = GetFsPath();
  if (indices.Size() == 1)
    outFolder += GetSubFolderNameForExtract2(GetItemRelPath(indices[0]));
  else
    outFolder += '*';
  outFolder.Add_PathSepar();

  CContextMenuInfo ci;
  ci.Load();

  ::ExtractArchives(paths, outFolder
      , true // showDialog
      , false // elimDup
      , ci.WriteZone
      );
}

// **************** NanaZip Modification Start ****************
void CPanel::CopyFromArchive(bool selectedOnly)
{
    if (selectedOnly)
    {
        CRecordVector<UInt32> indices;
        GetOperatedItemIndices(indices);
        if (indices.IsEmpty())
        {
            MessageBox_Error_LangID(3452);
            return;
        }
        if (_panelCallback->OnCopyOrExtract())
            return;
    }

    const UString archivePath = _parentFolders[0].VirtualPath;
    {
        UStringVector paths;
        paths.Add(archivePath);
        UString outFolder = ::GetSubFolderNameForExtract2(archivePath);

        CContextMenuInfo ci;
        ci.Load();

        ::ExtractArchives(
            paths,
            outFolder,
            true, // showDialog
            false, // elimDup
            ci.WriteZone);
    }
}
// **************** NanaZip Modification End ****************

/*
static void AddValuePair(UINT resourceID, UInt64 value, UString &s)
{
  AddLangString(s, resourceID);
  char sz[32];
  s += ": ";
  ConvertUInt64ToString(value, sz);
  s += sz;
  s.Add_LF();
}

// now we don't need CThreadTest, since now we call CopyTo for "test command

class CThreadTest: public CProgressThreadVirt
{
  HRESULT ProcessVirt();
public:
  CRecordVector<UInt32> Indices;
  CExtractCallbackImp *ExtractCallbackSpec;
  CMyComPtr<IFolderArchiveExtractCallback> ExtractCallback;
  CMyComPtr<IArchiveFolder> ArchiveFolder;
};

HRESULT CThreadTest::ProcessVirt()
{
  RINOK(ArchiveFolder->Extract(&Indices[0], Indices.Size(),
      true, // includeAltStreams
      false, // replaceAltStreamColon
      NExtract::NPathMode::kFullPathnames,
      NExtract::NOverwriteMode::kAskBefore,
      NULL, // path
      BoolToInt(true), // testMode
      ExtractCallback));
  if (ExtractCallbackSpec->IsOK())
  {
    UString s;
    AddValuePair(IDS_PROP_FOLDERS, ExtractCallbackSpec->NumFolders, s);
    AddValuePair(IDS_PROP_FILES, ExtractCallbackSpec->NumFiles, s);
    // AddValuePair(IDS_PROP_SIZE, ExtractCallbackSpec->UnpackSize, s);
    // AddSizePair(IDS_COMPRESSED_COLON, Stat.PackSize, s);
    s.Add_LF();
    AddLangString(s, IDS_MESSAGE_NO_ERRORS);
    FinalMessage.OkMessage.Message = s;
  }
  return S_OK;
}

static void AddSizePair(UInt32 langID, UInt64 value, UString &s)
{
  char sz[32];
  AddLangString(s, langID);
  s += L' ';
  ConvertUInt64ToString(value, sz);
  s += sz;
  ConvertUInt64ToString(value >> 20, sz);
  s += " (";
  s += sz;
  s += " MB)";
  s.Add_LF();
}
*/

void CPanel::TestArchives()
{
  CRecordVector<UInt32> indices;
  GetOperatedIndicesSmart(indices);
  CMyComPtr<IArchiveFolder> archiveFolder;
  _folder.QueryInterface(IID_IArchiveFolder, &archiveFolder);
  if (archiveFolder)
  {
    CCopyToOptions options;
    options.streamMode = true;
    options.showErrorMessages = true;
    options.testMode = true;

    UStringVector messages;
    HRESULT res = CopyTo(options, indices, &messages);
    if (res != S_OK)
    {
      if (res != E_ABORT)
        MessageBox_Error_HRESULT(res);
    }
    return;

    /*
    {
    CThreadTest extracter;

    extracter.ArchiveFolder = archiveFolder;
    extracter.ExtractCallbackSpec = new CExtractCallbackImp;
    extracter.ExtractCallback = extracter.ExtractCallbackSpec;
    extracter.ExtractCallbackSpec->ProgressDialog = &extracter.ProgressDialog;
    if (!_parentFolders.IsEmpty())
    {
      const CFolderLink &fl = _parentFolders.Back();
      extracter.ExtractCallbackSpec->PasswordIsDefined = fl.UsePassword;
      extracter.ExtractCallbackSpec->Password = fl.Password;
    }

    if (indices.IsEmpty())
      return;

    extracter.Indices = indices;

    UString title = LangString(IDS_PROGRESS_TESTING);

    extracter.ProgressDialog.CompressingMode = false;
    extracter.ProgressDialog.MainWindow = GetParent();
    extracter.ProgressDialog.MainTitle = "NanaZip"; // LangString(IDS_APP_TITLE);
    extracter.ProgressDialog.MainAddTitle = title + L' ';

    extracter.ExtractCallbackSpec->OverwriteMode = NExtract::NOverwriteMode::kAskBefore;
    extracter.ExtractCallbackSpec->Init();

    if (extracter.Create(title, GetParent()) != S_OK)
      return;

    }
    RefreshTitleAlways();
    return;
    */
  }

  if (!IsFSFolder())
  {
    MessageBox_Error_UnsupportOperation();
    return;
  }
  UStringVector paths;
  GetFilePaths(indices, paths, true);
  if (paths.IsEmpty())
    return;
  ::TestArchives(paths);
}
