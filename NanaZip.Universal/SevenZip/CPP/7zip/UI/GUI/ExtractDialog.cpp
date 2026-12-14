// ExtractDialog.cpp

#include "StdAfx.h"

#ifndef Z7_SFX
#include <wincrypt.h>
#include <dpapi.h>
#include <wchar.h>
#pragma comment(lib, "crypt32.lib")
#include "../../../Windows/Registry.h"
#endif

#include "../../../Common/StringConvert.h"
#include "../../../Common/Wildcard.h"

#include "../../../Windows/FileName.h"
#include "../../../Windows/FileDir.h"
#include "../../../Windows/ResourceString.h"

// **************** NanaZip Modification Start ****************
//#ifndef Z7_NO_REGISTRY
//#include "../FileManager/HelpUtils.h"
//#endif
// **************** NanaZip Modification End ****************


#include "../FileManager/BrowseDialog.h"
#include "../FileManager/LangUtils.h"
#include "../FileManager/resourceGui.h"
#include "../Common/Extract.h"
#include "../Common/ExtractingFilePath.h"

#include "ExtractDialog.h"
#include "ExtractDialogRes.h"
#include "ExtractRes.h"

using namespace NWindows;
using namespace NFile;
using namespace NName;

extern HINSTANCE g_hInstance;

#ifndef Z7_SFX

static const UInt32 kPathMode_IDs[] =
{
  IDS_EXTRACT_PATHS_FULL,
  IDS_EXTRACT_PATHS_NO,
  IDS_EXTRACT_PATHS_ABS
};

static const UInt32 kOverwriteMode_IDs[] =
{
  IDS_EXTRACT_OVERWRITE_ASK,
  IDS_EXTRACT_OVERWRITE_WITHOUT_PROMPT,
  IDS_EXTRACT_OVERWRITE_SKIP_EXISTING,
  IDS_EXTRACT_OVERWRITE_RENAME,
  IDS_EXTRACT_OVERWRITE_RENAME_EXISTING
};

static const
  // NExtract::NPathMode::EEnum
  int
  kPathModeButtonsVals[] =
{
  NExtract::NPathMode::kFullPaths,
  NExtract::NPathMode::kNoPaths,
  NExtract::NPathMode::kAbsPaths
};

static const
  int
  // NExtract::NOverwriteMode::EEnum
  kOverwriteButtonsVals[] =
{
  NExtract::NOverwriteMode::kAsk,
  NExtract::NOverwriteMode::kOverwrite,
  NExtract::NOverwriteMode::kSkip,
  NExtract::NOverwriteMode::kRename,
  NExtract::NOverwriteMode::kRenameExisting
};

#endif

#ifdef Z7_LANG

static const UInt32 kLangIDs[] =
{
  IDT_EXTRACT_EXTRACT_TO,
  IDT_EXTRACT_PREVIEW,
  IDX_PASSWORD_REMEMBER,
  IDR_EXTRACT_SMART,
  IDR_EXTRACT_DIRECT,
  IDG_EXTRACT_DESTINATION,
  IDG_EXTRACT_OPTIONS,
  IDT_EXTRACT_PATH_MODE,
  IDT_EXTRACT_OVERWRITE_MODE,
  // IDX_EXTRACT_ALT_STREAMS,
  IDX_EXTRACT_NT_SECUR,
  IDX_EXTRACT_ELIM_DUP,
  // **************** NanaZip Modification Start ****************
  IDX_EXTRACT_OPEN_FOLDER,
  // **************** NanaZip Modification End ****************
  IDG_PASSWORD,
  IDX_PASSWORD_SHOW
};
#endif

// static const int kWildcardsButtonIndex = 2;

#ifndef Z7_NO_REGISTRY
static const unsigned kHistorySize = 16;
#endif

#ifndef Z7_SFX

// it's used in CompressDialog also
void AddComboItems(NControl::CComboBox &combo, const UInt32 *langIDs, unsigned numItems, const int *values, int curVal);
void AddComboItems(NControl::CComboBox &combo, const UInt32 *langIDs, unsigned numItems, const int *values, int curVal)
{
  unsigned curSel = 0;
  for (unsigned i = 0; i < numItems; i++)
  {
    UString s = LangString(langIDs[i]);
    s.RemoveChar(L'&');
    combo.AddString_SetItemData(s, (LPARAM)i);
    if (values[i] == curVal)
      curSel = i;
  }
  combo.SetCurSel(curSel);
}

// it's used in CompressDialog also
bool GetBoolsVal(const CBoolPair &b1, const CBoolPair &b2);
bool GetBoolsVal(const CBoolPair &b1, const CBoolPair &b2)
{
  if (b1.Def) return b1.Val;
  if (b2.Def) return b2.Val;
  return b1.Val;
}

void CExtractDialog::CheckButton_TwoBools(UINT id, const CBoolPair &b1, const CBoolPair &b2)
{
  CheckButton(id, GetBoolsVal(b1, b2));
}

void CExtractDialog::GetButton_Bools(UINT id, CBoolPair &b1, CBoolPair &b2)
{
  const bool val = IsButtonCheckedBool(id);
  const bool oldVal = GetBoolsVal(b1, b2);
  if (val != oldVal)
    b1.Def = b2.Def = true;
  b1.Val = b2.Val = val;
}

#endif

bool CExtractDialog::OnInit()
{
  #ifdef Z7_LANG
  {
    UString s;
    LangString_OnlyFromLangFile(IDD_EXTRACT, s);
    if (s.IsEmpty())
      GetText(s);
    if (!ArcPath.IsEmpty())
    {
      s += " - ";
      s += ExtractFileNameFromPath(ArcPath);
    }
    SetText(s);
    // LangSetWindowText(*this, IDD_EXTRACT);
    LangSetDlgItems(*this, kLangIDs, Z7_ARRAY_SIZE(kLangIDs));
    LangSetDlgItemText(*this, IDB_EXTRACT_SET_PATH, IDB_EXTRACT_BROWSE_LABEL);
    LangSetDlgItemText(*this, IDX_EXTRACT_NAME_ENABLE, IDR_EXTRACT_SUBFOLDER);
    LangSetDlgItemText(*this, IDOK, IDD_EXTRACT);
  }
  #endif
  
  #ifndef Z7_SFX
  if (ShowPasswordRow)
  {
    _passwordList.Attach(GetItem(IDE_EXTRACT_PASSWORD));
    _passwordControl.Attach(::GetWindow(_passwordList, GW_CHILD));
    _passwordControl.SetPasswordChar(TEXT('*'));
    LoadPasswordList();
    _passwordControl.SetText(Password);
  }
  else
  {
    // Use dialog units so the footer keeps its spacing at any text size or DPI.
    RECT row = { 0, 0, 0, 30 };
    ::MapDialogRect(*this, &row);
    const int passwordIds[] = { IDG_PASSWORD, IDE_EXTRACT_PASSWORD,
        IDX_PASSWORD_SHOW, IDX_PASSWORD_REMEMBER };
    for (int id : passwordIds)
      ShowItem_Bool(id, false);
    const int footerIds[] = { IDX_EXTRACT_OPEN_FOLDER, IDOK, IDCANCEL };
    for (int id : footerIds)
    {
      HWND child = GetItem(id);
      RECT rc;
      ::GetWindowRect(child, &rc);
      ::MapWindowPoints(nullptr, *this, (POINT *)&rc, 2);
      ::SetWindowPos(child, nullptr, rc.left, rc.top - row.bottom, 0, 0,
          SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOSIZE);
    }
    RECT rc;
    ::GetWindowRect(*this, &rc);
    ::SetWindowPos(*this, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top - row.bottom,
        SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE);
  }
  _pathName.Attach(GetItem(IDE_EXTRACT_NAME));
  #endif

  #ifdef Z7_NO_REGISTRY
  
  PathMode = NExtract::NPathMode::kFullPaths;
  OverwriteMode = NExtract::NOverwriteMode::kAsk;
  
  #else
  
  _info.Load();

  if (_info.PathMode == NExtract::NPathMode::kCurPaths)
    _info.PathMode = NExtract::NPathMode::kFullPaths;

  if (!PathMode_Force && _info.PathMode_Force)
    PathMode = _info.PathMode;
  if (!OverwriteMode_Force && _info.OverwriteMode_Force)
    OverwriteMode = _info.OverwriteMode;

  // CheckButton_TwoBools(IDX_EXTRACT_ALT_STREAMS, AltStreams, _info.AltStreams);
  CheckButton_TwoBools(IDX_EXTRACT_NT_SECUR,    NtSecurity, _info.NtSecurity);
  CheckButton(IDX_EXTRACT_ELIM_DUP, (!ElimDup.Def && !_info.ElimDup.Def) ||
      GetBoolsVal(ElimDup, _info.ElimDup));
  // **************** NanaZip Modification Start ****************
  CheckButton_TwoBools(IDX_EXTRACT_OPEN_FOLDER, OpenFolder, _info.OpenFolder);
  // **************** NanaZip Modification End ****************

  if (ShowPasswordRow)
  {
    CheckButton(IDX_PASSWORD_SHOW, _info.ShowPassword.Val);
    CheckButton(IDX_PASSWORD_REMEMBER, _info.RememberPassword.Val);
    UpdatePasswordControl();
  }

  #endif

  _path.Attach(GetItem(IDC_EXTRACT_PATH));

  UString pathPrefix = DirPath;

  #ifndef Z7_SFX

  // **************** NanaZip Modification Start ****************
  #if 0 // ******** Annotated 7-Zip Mainline Source Code snippet Start ********
  if (_info.SplitDest.Val)
  {
    CheckButton(IDX_EXTRACT_NAME_ENABLE, true);
    UString pathName;
    SplitPathToParts_Smart(DirPath, pathPrefix, pathName);
    if (pathPrefix.IsEmpty())
      pathPrefix = pathName;
    else
      _pathName.SetText(pathName);
  }
  else
    ShowItem_Bool(IDE_EXTRACT_NAME, false);
  #endif // ******** Annotated 7-Zip Mainline Source Code snippet End ********
  UString pathName;
  SplitPathToParts_Smart(DirPath, pathPrefix, pathName);
  const bool canSplit = !pathPrefix.IsEmpty() && DirPath.Len() > GetRootPrefixSize(DirPath);
  if (!canSplit)
    pathPrefix = DirPath;
  else
  {
    if (!pathName.IsEmpty() && IsPathSepar(pathName.Back()))
      pathName.DeleteBack();
    _pathName.SetText(pathName);
  }
  if (!ArcPath.IsEmpty() && ArcPath.ReverseFind_PathSepar() >= 0)
    pathPrefix = ArcPath.Left(ArcPath.ReverseFind_PathSepar() + 1);
  const bool smart = (!SmartExtract.Def && !_info.SmartDest.Def && !_info.SplitDest.Def)
      || GetBoolsVal(SmartExtract, _info.SmartDest);
  CheckButton(smart ? IDR_EXTRACT_SMART :
      (canSplit && _info.SplitDest.Val ? IDX_EXTRACT_NAME_ENABLE : IDR_EXTRACT_DIRECT), true);
  UpdateDestinationControls();
  // **************** NanaZip Modification End ****************

  #endif

  #ifndef Z7_NO_REGISTRY
  for (unsigned i = 0; i < _info.Paths.Size() && i < kHistorySize; i++)
    _path.AddString(_info.Paths[i]);
  _path.SetCurSel(-1);
  #endif

  // Populating the editable combo can clear its edit field.
  _path.SetText(pathPrefix);

  #ifndef Z7_SFX

  _pathMode.Attach(GetItem(IDC_EXTRACT_PATH_MODE));
  _overwriteMode.Attach(GetItem(IDC_EXTRACT_OVERWRITE_MODE));

  AddComboItems(_pathMode, kPathMode_IDs, Z7_ARRAY_SIZE(kPathMode_IDs), kPathModeButtonsVals, PathMode);
  AddComboItems(_overwriteMode, kOverwriteMode_IDs, Z7_ARRAY_SIZE(kOverwriteMode_IDs), kOverwriteButtonsVals, OverwriteMode);
  _previewReady = true;
  UpdatePreview();

  #endif

  HICON icon = LoadIcon(g_hInstance, MAKEINTRESOURCE(IDI_ICON));
  SetIcon(ICON_BIG, icon);
 
  // CWindow filesWindow = GetItem(IDC_EXTRACT_RADIO_FILES);
  // filesWindow.Enable(_enableFilesButton);

  NormalizePosition();

  return CModalDialog::OnInit();
}

#ifndef Z7_SFX
namespace
{
// The archive labels and passwords are protected together, under the current user.
const unsigned kPasswordLimit = 12;
const wchar_t kPasswordKey[] = L"Software\\NanaZip\\Extraction";
const wchar_t kPasswordValue[] = L"ProtectedPasswords";

struct CPasswordHistory
{
  DATA_BLOB data = {};
  const wchar_t *labels[kPasswordLimit] = {};
  const wchar_t *passwords[kPasswordLimit] = {};
  unsigned count = 0;

  ~CPasswordHistory()
  {
    if (data.pbData)
    {
      ::SecureZeroMemory(data.pbData, data.cbData);
      ::LocalFree(data.pbData);
    }
  }

  bool Load()
  {
    NRegistry::CKey key;
    LONG result = key.Open(HKEY_CURRENT_USER, kPasswordKey, KEY_QUERY_VALUE);
    if (result == ERROR_FILE_NOT_FOUND)
      return true;
    if (result != ERROR_SUCCESS)
      return false;
    CByteBuffer bytes;
    result = key.QueryValue_Binary(kPasswordValue, bytes);
    if (result == ERROR_FILE_NOT_FOUND)
      return true;
    if (result != ERROR_SUCCESS || !bytes.Size() || bytes.Size() > (2u << 20))
      return false;
    DATA_BLOB encrypted = { (DWORD)bytes.Size(), bytes };
    if (!::CryptUnprotectData(&encrypted, nullptr, nullptr, nullptr, nullptr,
        CRYPTPROTECT_UI_FORBIDDEN, &data) || data.cbData % sizeof(wchar_t))
      return false;
    const wchar_t *p = (const wchar_t *)data.pbData;
    const wchar_t *end = p + data.cbData / sizeof(wchar_t);
    while (p < end)
    {
      if (count == kPasswordLimit)
        return false;
      labels[count] = p;
      const wchar_t *zero = wmemchr(p, 0, end - p);
      if (!zero || zero + 1 == end)
        return false;
      passwords[count] = p = zero + 1;
      zero = wmemchr(p, 0, end - p);
      if (!zero || zero == p)
        return false;
      ++count;
      p = zero + 1;
    }
    return true;
  }

  // Skip one row for deletion, or prepend a new most-recently-used pair.
  bool Store(unsigned skip, const wchar_t *label = nullptr, const wchar_t *password = nullptr) const
  {
    NRegistry::CKey key;
    if (key.Create(HKEY_CURRENT_USER, kPasswordKey) != ERROR_SUCCESS)
      return false;
    const wchar_t *fields[2 * kPasswordLimit];
    unsigned n = 0;
    if (password)
    {
      fields[n++] = label;
      fields[n++] = password;
    }
    for (unsigned i = 0; i < count && n < 2 * kPasswordLimit; ++i)
      if (i != skip && (!password || wcscmp(passwords[i], password) != 0))
      {
        fields[n++] = labels[i];
        fields[n++] = passwords[i];
      }
    if (!n)
      return key.DeleteValue(kPasswordValue) == ERROR_SUCCESS;

    size_t chars = 0;
    for (unsigned i = 0; i < n; ++i)
      chars += wcslen(fields[i]) + 1;
    if (chars > (1u << 19))
      return false;
    CBuffer<wchar_t> plain(chars);
    wchar_t *out = plain;
    for (unsigned i = 0; i < n; ++i)
    {
      const size_t size = wcslen(fields[i]) + 1;
      wmemcpy(out, fields[i], size);
      out += size;
    }
    DATA_BLOB input = { (DWORD)(chars * sizeof(wchar_t)), (BYTE *)(wchar_t *)plain };
    DATA_BLOB encrypted = {};
    const BOOL ok = ::CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr,
        CRYPTPROTECT_UI_FORBIDDEN, &encrypted);
    ::SecureZeroMemory(input.pbData, input.cbData);
    if (!ok)
      return false;
    const LONG result = key.SetValue(kPasswordValue, encrypted.pbData, encrypted.cbData);
    ::LocalFree(encrypted.pbData);
    return result == ERROR_SUCCESS;
  }
};

void PasswordHistoryError(HWND owner)
{
  ::MessageBoxW(owner, LangString(IDS_PASSWORD_ERROR), L"NanaZip", MB_OK | MB_ICONWARNING);
}
}

void CExtractDialog::SavePassword(HWND owner, const UString &archive, const UString &password)
{
  CPasswordHistory history;
  const UString label = archive.IsEmpty() ? LangString(IDS_PASSWORD_MULTIPLE) : ExtractFileNameFromPath(archive);
  if (!history.Load() || !history.Store(kPasswordLimit, label, password))
    PasswordHistoryError(owner);
}

void CExtractDialog::LoadPasswordList()
{
  _passwordList.ResetContent();
  CPasswordHistory history;
  if (!history.Load())
  {
    _passwordList.AddString_SetItemData(LangString(IDS_PASSWORD_ERROR), 0);
    return;
  }
  if (!history.count)
    _passwordList.AddString_SetItemData(LangString(IDS_PASSWORD_NONE), 0);
  for (unsigned i = 0; i < history.count; ++i)
  {
    UString label;
    label.Add_UInt32(i + 1);
    label += ".  ";
    label += history.labels[i];
    _passwordList.AddString_SetItemData(label, i + 1);
  }
  if (history.count)
  {
    _passwordList.AddString_SetItemData(LangString(IDS_PASSWORD_DELETE), 101);
    _passwordList.AddString_SetItemData(LangString(IDS_PASSWORD_CLEAR), 201);
  }
}

void CExtractDialog::ApplyPasswordChoice()
{
  const int index = _passwordList.GetCurSel();
  if (index < 0)
    return;
  const LPARAM id = _passwordList.GetItemData(index);
  _passwordList.SetCurSel(-1);
  _passwordControl.SetText(_typedPassword);
  _typedPassword.Wipe_and_Empty();
  if (id <= 0)
    return;

  CPasswordHistory history;
  if (!history.Load())
  {
    PasswordHistoryError(*this);
    return;
  }
  if (id > 0 && id <= (LPARAM)history.count)
  {
    _passwordControl.SetText(history.passwords[id - 1]);
    _passwordControl.SetFocus();
    return;
  }
  if (id == 101)
  {
    HMENU menu = ::CreatePopupMenu();
    for (unsigned i = 0; i < history.count; ++i)
    {
      UString label(history.labels[i]);
      label.Replace(L"&", L"&&");
      ::AppendMenuW(menu, MF_STRING, i + 1, label);
    }
    RECT rc;
    ::GetWindowRect(_passwordList, &rc);
    const unsigned choice = (unsigned)::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY,
        rc.left, rc.bottom, 0, *this, nullptr);
    ::DestroyMenu(menu);
    if (!choice)
      return;
    if (!history.Store(choice - 1))
      PasswordHistoryError(*this);
  }
  else if (id == 201 && ::MessageBoxW(*this, LangString(IDS_PASSWORD_CONFIRM), L"NanaZip",
      MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
  {
    NRegistry::CKey key;
    if (key.Open(HKEY_CURRENT_USER, kPasswordKey, KEY_SET_VALUE) != ERROR_SUCCESS ||
        key.DeleteValue(kPasswordValue) != ERROR_SUCCESS)
      PasswordHistoryError(*this);
  }
  UString_Wipe text;
  _passwordControl.GetText(text);
  LoadPasswordList();
  _passwordControl.SetText(text);
}

static const UINT kApplyPasswordChoice = WM_APP + 41;

bool CExtractDialog::OnMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
  if (message == kApplyPasswordChoice && ShowPasswordRow)
  {
    ApplyPasswordChoice();
    return true;
  }
  return CModalDialog::OnMessage(message, wParam, lParam);
}

bool CExtractDialog::OnCommand(unsigned code, unsigned itemID, LPARAM lParam)
{
  if (itemID == IDE_EXTRACT_PASSWORD && ShowPasswordRow)
  {
    if (code == CBN_DROPDOWN)
      _passwordControl.GetText(_typedPassword);
    // A combo copies its label into the edit after the selection notification.
    if (code == CBN_SELENDOK || (code == CBN_SELCHANGE &&
        !::SendMessageW(_passwordList, CB_GETDROPPEDSTATE, 0, 0)))
      ::PostMessageW(*this, kApplyPasswordChoice, 0, 0);
  }
  if (itemID == IDC_EXTRACT_PATH && (code == CBN_EDITCHANGE || code == CBN_SELCHANGE))
    UpdatePreview(code == CBN_SELCHANGE);
  if ((itemID == IDE_EXTRACT_NAME && code == EN_CHANGE) ||
      (itemID == IDC_EXTRACT_PATH_MODE && code == CBN_SELCHANGE))
    UpdatePreview();
  return CModalDialog::OnCommand(code, itemID, lParam);
}

void CExtractDialog::UpdatePreview(bool fromList)
{
  if (!_previewReady)
    return;
  UString path;
  if (fromList && _path.GetCurSel() >= 0)
    _path.GetLBText(_path.GetCurSel(), path);
  else
    _path.GetText(path);
  path.Trim();
  const int mode = _pathMode.GetCurSel();
  const bool smart = IsButtonCheckedBool(IDR_EXTRACT_SMART);
  const bool create = IsButtonCheckedBool(IDX_EXTRACT_NAME_ENABLE);
  if (mode >= 0 && kPathModeButtonsVals[mode] == NExtract::NPathMode::kAbsPaths)
    path = LangString(IDS_PREVIEW_ABSOLUTE);
  else if (!path.IsEmpty())
  {
    NormalizeDirPathPrefix(path);
    const bool flat = mode >= 0 && kPathModeButtonsVals[mode] == NExtract::NPathMode::kNoPaths;
    if (smart)
    {
      if (!RootKnown)
      {
        path += L"  (";
        path += LangString(ArcPath.IsEmpty() ? IDS_PREVIEW_MULTIPLE : IDS_PREVIEW_PENDING);
        path += L')';
      }
      else
        ResolveSmartFolder(path, flat || RootFolder.IsEmpty() ? ArchiveName : RootFolder, false);
    }
    else
    {
      UString name;
      if (create)
      {
        _pathName.GetText(name);
        name.Trim();
        if (name.IsEmpty())
        {
          ::SetDlgItemTextW(*this, IDT_EXTRACT_RESULT, LangString(IDS_PREVIEW_NAME));
          return;
        }
        path += name;
        NormalizeDirPathPrefix(path);
      }
      if (!flat && RootKnown && !RootFolder.IsEmpty() &&
          !(create && IsButtonCheckedBool(IDX_EXTRACT_ELIM_DUP) && name.IsEqualTo_NoCase(RootFolder)))
      {
        path += Get_Correct_FsFile_Name(RootFolder);
        NormalizeDirPathPrefix(path);
      }
    }
  }
  ::SetDlgItemTextW(*this, IDT_EXTRACT_RESULT, path);
}

void CExtractDialog::UpdateDestinationControls()
{
  const bool createFolder = IsButtonCheckedBool(IDX_EXTRACT_NAME_ENABLE);
  EnableItem(IDE_EXTRACT_NAME, createFolder);
  EnableItem(IDX_EXTRACT_ELIM_DUP, createFolder);
  UpdatePreview();
}

void CExtractDialog::UpdatePasswordControl()
{
  _passwordControl.SetPasswordChar(IsShowPasswordChecked() ? 0 : TEXT('*'));
  UString_Wipe password;
  _passwordControl.GetText(password);
  _passwordControl.SetText(password);
}
#endif

bool CExtractDialog::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
  switch (buttonID)
  {
    case IDB_EXTRACT_SET_PATH:
      OnButtonSetPath();
      return true;
    #ifndef Z7_SFX
    case IDX_EXTRACT_ELIM_DUP:
      UpdatePreview();
      return true;
    case IDR_EXTRACT_SMART:
    case IDR_EXTRACT_DIRECT:
    case IDX_EXTRACT_NAME_ENABLE:
      UpdateDestinationControls();
      return true;
    case IDX_PASSWORD_SHOW:
    {
      UpdatePasswordControl();
      return true;
    }
    #endif
  }
  return CModalDialog::OnButtonClicked(buttonID, buttonHWND);
}

void CExtractDialog::OnButtonSetPath()
{
  UString currentPath;
  _path.GetText(currentPath);
  UString title = LangString(IDS_EXTRACT_SET_FOLDER);
  UString resultPath;
  if (!MyBrowseForFolder(*this, title, currentPath, resultPath))
    return;
  #ifndef Z7_NO_REGISTRY
  _path.SetCurSel(-1);
  #endif
  _path.SetText(resultPath);
  #ifndef Z7_SFX
  UpdatePreview();
  #endif
}

void AddUniqueString(UStringVector &list, const UString &s);
void AddUniqueString(UStringVector &list, const UString &s)
{
  FOR_VECTOR (i, list)
    if (s.IsEqualTo_NoCase(list[i]))
      return;
  list.Add(s);
}

void CExtractDialog::OnOK()
{
  #ifndef Z7_SFX
  int pathMode2 = kPathModeButtonsVals[_pathMode.GetCurSel()];
  if (PathMode != NExtract::NPathMode::kCurPaths ||
      pathMode2 != NExtract::NPathMode::kFullPaths)
    PathMode = (NExtract::NPathMode::EEnum)pathMode2;

  OverwriteMode = (NExtract::NOverwriteMode::EEnum)kOverwriteButtonsVals[_overwriteMode.GetCurSel()];

  // _filesMode = (NExtractionDialog::NFilesMode::EEnum)GetFilesMode();

  if (ShowPasswordRow)
  {
    _passwordControl.GetText(Password);
    RememberPassword = IsButtonCheckedBool(IDX_PASSWORD_REMEMBER);
  }

  #endif

  #ifndef Z7_NO_REGISTRY

  // GetButton_Bools(IDX_EXTRACT_ALT_STREAMS, AltStreams, _info.AltStreams);
  GetButton_Bools(IDX_EXTRACT_NT_SECUR,    NtSecurity, _info.NtSecurity);
  GetButton_Bools(IDX_EXTRACT_ELIM_DUP,    ElimDup,    _info.ElimDup);
  // **************** NanaZip Modification Start ****************
  GetButton_Bools(IDX_EXTRACT_OPEN_FOLDER, OpenFolder, _info.OpenFolder);
  GetButton_Bools(IDR_EXTRACT_SMART, SmartExtract, _info.SmartDest);
  _info.SmartDest.Def = _info.OpenFolder.Def = _info.NtSecurity.Def = true;
  _info.ElimDup.Def = true;
  // **************** NanaZip Modification End ****************

  if (ShowPasswordRow)
  {
    _info.RememberPassword.Val = RememberPassword;
    _info.RememberPassword.Def = true;
    _info.ShowPassword.Def = true;
    _info.ShowPassword.Val = IsShowPasswordChecked();
  }

  _info.PathMode_Force = _info.OverwriteMode_Force = true;
  _info.PathMode = (NExtract::NPathMode::EEnum)pathMode2;
  _info.OverwriteMode = OverwriteMode;


  #else
  
  ElimDup.Val = IsButtonCheckedBool(IDX_EXTRACT_ELIM_DUP);

  #endif
  
  UString s;
  
  #ifdef Z7_NO_REGISTRY
  
  _path.GetText(s);
  
  #else

  int currentItem = _path.GetCurSel();
  if (currentItem == CB_ERR)
  {
    _path.GetText(s);
    if (_path.GetCount() >= (int)kHistorySize)
      currentItem = _path.GetCount() - 1;
  }
  else
    _path.GetLBText(currentItem, s);
  
  #endif

  s.Trim();
  if (s.IsEmpty())
  {
    _path.SetFocus();
    ::MessageBeep(MB_ICONWARNING);
    return;
  }
  NName::NormalizeDirPathPrefix(s);
  
  #ifndef Z7_SFX
  
  const bool splitDest = IsButtonCheckedBool(IDX_EXTRACT_NAME_ENABLE);
  const UString historyPath = s;
  if (!splitDest)
    ElimDup.Val = false;
  if (splitDest)
  {
    UString pathName;
    _pathName.GetText(pathName);
    pathName.Trim();
    if (pathName.IsEmpty() || pathName == L"." || pathName == L".." ||
        pathName.Find(L'\\') >= 0 || pathName.Find(L'/') >= 0 || pathName.Find(L':') >= 0)
    {
      _pathName.SetFocus();
      ::MessageBeep(MB_ICONWARNING);
      return;
    }
    s += pathName;
    NName::NormalizeDirPathPrefix(s);
  }
  _info.SplitDest.Def = true;
  _info.SplitDest.Val = splitDest;

  #endif

  DirPath = s;
  
  #ifndef Z7_NO_REGISTRY
  _info.Paths.Clear();
  #ifndef Z7_SFX
  AddUniqueString(_info.Paths, historyPath);
  #endif
  for (int i = 0; i < _path.GetCount(); i++)
    if (i != currentItem)
    {
      UString sTemp;
      _path.GetLBText(i, sTemp);
      sTemp.Trim();
      AddUniqueString(_info.Paths, sTemp);
    }
  _info.Save();
  #endif
  
  CModalDialog::OnOK();
}

// **************** NanaZip Modification Start ****************
//#ifndef Z7_NO_REGISTRY
//#define kHelpTopic "fm/plugins/7-zip/extract.htm"
//void CExtractDialog::OnHelp()
//{
//  ShowHelpWindow(kHelpTopic);
//  CModalDialog::OnHelp();
//}
//#endif
// **************** NanaZip Modification End ****************
