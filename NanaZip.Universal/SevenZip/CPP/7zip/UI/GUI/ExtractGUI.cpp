// ExtractGUI.cpp

#include "StdAfx.h"

#include "../../../Common/IntToString.h"
#include "../../../Common/StringConvert.h"

#include "../../../Windows/FileDir.h"
#include "../../../Windows/FileFind.h"
#include "../../../Windows/FileName.h"
#include "../../../Windows/Thread.h"

#include "../FileManager/ExtractCallback.h"
#include "../FileManager/FormatUtils.h"
#include "../FileManager/LangUtils.h"
#include "../FileManager/resourceGui.h"
#include "../FileManager/OverwriteDialogRes.h"

#include "../Common/ArchiveExtractCallback.h"
#include "../Common/OpenArchive.h"
#include "../Common/PropIDUtils.h"

#include "../Explorer/MyMessages.h"

#include "resource2.h"
#include "ExtractRes.h"

#include "ExtractDialog.h"
#include "ExtractGUI.h"
#include "HashGUI.h"

#include "../FileManager/PropertyNameRes.h"

using namespace NWindows;
using namespace NFile;
using namespace NDir;

static const wchar_t * const kIncorrectOutDir = L"Incorrect output directory path";

#ifndef Z7_SFX

// Probe the directory only. Never ask for a password or extract data here.
// If reading the headers takes too long, keep the password controls available.
class CPasswordProbe final: public IOpenCallbackUI
{
  const DWORD _start = ::GetTickCount();
public:
  HRESULT Open_CheckBreak() Z7_override
    { return ::GetTickCount() - _start > 650 ? E_ABORT : S_OK; }
  HRESULT Open_SetTotal(const UInt64 *, const UInt64 *) Z7_override { return Open_CheckBreak(); }
  HRESULT Open_SetCompleted(const UInt64 *, const UInt64 *) Z7_override { return Open_CheckBreak(); }
  HRESULT Open_Finished() Z7_override { return Open_CheckBreak(); }
  #ifndef Z7_NO_CRYPTO
  HRESULT Open_CryptoGetTextPassword(BSTR *password) Z7_override
    { *password = nullptr; return E_ABORT; }
  #endif
};

static bool InspectArchives(CExtractDialog &dialog, CCodecs *codecs, const CObjectVector<COpenType> &types,
    const CIntVector &excluded, const UStringVector &paths, const CExtractOptions &options)
{
  if (options.StdInMode || paths.IsEmpty())
    return false;
  CPasswordProbe probe;
  FOR_VECTOR (i, paths)
  {
    COpenOptions op;
    op.codecs = codecs;
    op.types = &types;
    op.excludedFormats = &excluded;
    op.props = &options.Properties;
    op.filePath = paths[i];
    CArchiveLink link;
    if (link.Open_Strict(op, &probe) != S_OK || link.PasswordWasAsked || link.Arcs.IsEmpty())
      return false;
    if (paths.Size() == 1)
    {
      const CArc &arc = *link.GetArc();
      dialog.ArchiveName = arc.DefaultName;
      dialog.RootKnown = arc.Archive && !arc.ErrorInfo.ErrorFlags &&
          GetSingleRootFolder(arc, dialog.RootFolder, &probe) == S_OK;
    }
    FOR_VECTOR (j, link.Arcs)
    {
      const CArc &arc = link.Arcs[j];
      if (arc.ErrorInfo.ErrorFlags || arc.ErrorInfo.UnexpecedEnd || !arc.Archive)
        return false;
      // These handlers don't expose kpidEncrypted because the format has no password field.
      const UString format(codecs->GetFormatNamePtr(arc.FormatIndex));
      if (format == L"tar" || format == L"gzip" || format == L"bzip2" || format == L"xz" ||
          format == L"zstd" || format == L"lzma" || format == L"Cpio" || format == L"Iso")
        continue;
      UInt32 count = 0;
      if (arc.Archive->GetNumberOfItems(&count) != S_OK)
        return false;
      for (UInt32 k = 0; k < count; ++k)
      {
        if ((k & 255) == 0 && probe.Open_CheckBreak() != S_OK)
          return false;
        NCOM::CPropVariant encrypted;
        if (arc.Archive->GetProperty(k, kpidEncrypted, &encrypted) != S_OK ||
            encrypted.vt != VT_BOOL || encrypted.boolVal != VARIANT_FALSE)
          return false;
      }
    }
  }
  return true;
}

static void AddValuePair(UString &s, UINT resourceID, UInt64 value, bool addColon = true)
{
  AddLangString(s, resourceID);
  if (addColon)
    s.Add_Colon();
  s.Add_Space();
  s.Add_UInt64(value);
  s.Add_LF();
}

static void AddSizePair(UString &s, UINT resourceID, UInt64 value)
{
  AddLangString(s, resourceID);
  s += ": ";
  AddSizeValue(s, value);
  s.Add_LF();
}

#endif

class CThreadExtracting: public CProgressThreadVirt
{
  HRESULT ProcessVirt() Z7_override;
public:
  /*
  #ifdef Z7_EXTERNAL_CODECS
  const CExternalCodecs *externalCodecs;
  #endif
  */

  CCodecs *codecs;
  CExtractCallbackImp *ExtractCallbackSpec;
  const CObjectVector<COpenType> *FormatIndices;
  const CIntVector *ExcludedFormatIndices;

  UStringVector *ArchivePaths;
  UStringVector *ArchivePathsFull;
  const NWildcard::CCensorNode *WildcardCensor;
  const CExtractOptions *Options;

  #ifndef Z7_SFX
  CHashBundle *HashBundle;
  virtual void ProcessWasFinished_GuiVirt() Z7_override;
  #endif

  CMyComPtr<IFolderArchiveExtractCallback> FolderArchiveExtractCallback;
  UString Title;

  CPropNameValPairs Pairs;
};


#ifndef Z7_SFX
void CThreadExtracting::ProcessWasFinished_GuiVirt()
{
  if (HashBundle && !Pairs.IsEmpty())
    ShowHashResults(Pairs, *this);
}
#endif

HRESULT CThreadExtracting::ProcessVirt()
{
  // **************** NanaZip Modification Start ****************
  //CDecompressStat Stat;
  CDecompressStat &Stat = ExtractCallbackSpec->Stat;
  // **************** NanaZip Modification End ****************
  
  #ifndef Z7_SFX
  /*
  if (HashBundle)
    HashBundle->Init();
  */
  #endif

  HRESULT res = Extract(
      /*
      #ifdef Z7_EXTERNAL_CODECS
      externalCodecs,
      #endif
      */
      codecs,
      *FormatIndices, *ExcludedFormatIndices,
      *ArchivePaths, *ArchivePathsFull,
      *WildcardCensor, *Options,
      ExtractCallbackSpec, ExtractCallbackSpec, FolderArchiveExtractCallback,
      #ifndef Z7_SFX
        HashBundle,
      #endif
      FinalMessage.ErrorMessage.Message, Stat);
  
  #ifndef Z7_SFX
  if (res == S_OK && ExtractCallbackSpec->IsOK())
  {
    if (HashBundle)
    {
      AddValuePair(Pairs, IDS_ARCHIVES_COLON, Stat.NumArchives);
      AddSizeValuePair(Pairs, IDS_PROP_PACKED_SIZE, Stat.PackSize);
      AddHashBundleRes(Pairs, *HashBundle);
    }
    else if (Options->TestMode)
    {
      UString s;
    
      AddValuePair(s, IDS_ARCHIVES_COLON, Stat.NumArchives, false);
      AddSizePair(s, IDS_PROP_PACKED_SIZE, Stat.PackSize);

      if (Stat.NumFolders != 0)
        AddValuePair(s, IDS_PROP_FOLDERS, Stat.NumFolders);
      AddValuePair(s, IDS_PROP_FILES, Stat.NumFiles);
      AddSizePair(s, IDS_PROP_SIZE, Stat.UnpackSize);
      if (Stat.NumAltStreams != 0)
      {
        s.Add_LF();
        AddValuePair(s, IDS_PROP_NUM_ALT_STREAMS, Stat.NumAltStreams);
        AddSizePair(s, IDS_PROP_ALT_STREAMS_SIZE, Stat.AltStreams_UnpackSize);
      }
      s.Add_LF();
      AddLangString(s, IDS_MESSAGE_NO_ERRORS);
      FinalMessage.OkMessage.Title = Title;
      FinalMessage.OkMessage.Message = s;
    }
  }
  #endif

  return res;
}



HRESULT ExtractGUI(
    // DECL_EXTERNAL_CODECS_LOC_VARS
    CCodecs *codecs,
    const CObjectVector<COpenType> &formatIndices,
    const CIntVector &excludedFormatIndices,
    UStringVector &archivePaths,
    UStringVector &archivePathsFull,
    const NWildcard::CCensorNode &wildcardCensor,
    CExtractOptions &options,
    #ifndef Z7_SFX
    CHashBundle *hb,
    #endif
    bool showDialog,
    bool &messageWasDisplayed,
    CExtractCallbackImp *extractCallback,
    HWND hwndParent)
{
  messageWasDisplayed = false;

  CThreadExtracting extracter;
  /*
  #ifdef Z7_EXTERNAL_CODECS
  extracter.externalCodecs = _externalCodecs;
  #endif
  */
  extracter.codecs = codecs;
  extracter.FormatIndices = &formatIndices;
  extracter.ExcludedFormatIndices = &excludedFormatIndices;

  #ifndef Z7_SFX
  bool rememberPassword = false;
  UString passwordArchive;
  #endif
  if (!options.TestMode)
  {
    // The Explorer smart-extraction command bypasses the destination dialog.
    options.GroupLooseFiles = true;
    FString outputDir = options.OutputDir;
    #ifndef UNDER_CE
    if (outputDir.IsEmpty())
      GetCurrentDir(outputDir);
    #endif
    if (showDialog)
    {
      CExtractDialog dialog;
      FString outputDirFull;
      if (!MyGetFullPathName(outputDir, outputDirFull))
      {
        ShowErrorMessage(kIncorrectOutDir);
        messageWasDisplayed = true;
        return E_FAIL;
      }
      NName::NormalizeDirPathPrefix(outputDirFull);

      dialog.DirPath = fs2us(outputDirFull);

      dialog.OverwriteMode = options.OverwriteMode;
      dialog.OverwriteMode_Force = options.OverwriteMode_Force;
      dialog.PathMode = options.PathMode;
      dialog.PathMode_Force = options.PathMode_Force;
      dialog.ElimDup = options.ElimDup;
      // **************** NanaZip Modification Start ****************
      dialog.OpenFolder = options.OpenFolder;
      dialog.SmartExtract = options.SmartExtract;
      // **************** NanaZip Modification End ****************

      if (archivePathsFull.Size() == 1)
        dialog.ArcPath = archivePathsFull[0];

      #ifndef Z7_SFX
      // dialog.AltStreams = options.NtOptions.AltStreams;
      dialog.NtSecurity = options.NtOptions.NtSecurity;
      dialog.ShowPasswordRow = !InspectArchives(dialog, codecs, formatIndices,
          excludedFormatIndices, archivePathsFull, options);
      if (extractCallback->PasswordIsDefined)
        dialog.Password = extractCallback->Password;
      #endif

      if (dialog.Create(hwndParent) != IDOK)
        return E_ABORT;

      outputDir = us2fs(dialog.DirPath);

      options.OverwriteMode = dialog.OverwriteMode;
      options.PathMode = dialog.PathMode;
      options.ElimDup = dialog.ElimDup;
      // **************** NanaZip Modification Start ****************
      options.OpenFolder = dialog.OpenFolder;
      options.SmartExtract = dialog.SmartExtract;
      // **************** NanaZip Modification End ****************
      
      #ifndef Z7_SFX
      // options.NtOptions.AltStreams = dialog.AltStreams;
      options.NtOptions.NtSecurity = dialog.NtSecurity;
      extractCallback->Password = dialog.Password;
      extractCallback->PasswordIsDefined = !dialog.Password.IsEmpty();
      rememberPassword = dialog.RememberPassword;
      passwordArchive = dialog.ArcPath;
      dialog.Password.Wipe_and_Empty();
      #endif
    }
    if (!MyGetFullPathName(outputDir, options.OutputDir))
    {
      ShowErrorMessage(kIncorrectOutDir);
      messageWasDisplayed = true;
      return E_FAIL;
    }
    NName::NormalizeDirPathPrefix(options.OutputDir);
    
    /*
    if (!CreateComplexDirectory(options.OutputDir))
    {
      UString s = GetUnicodeString(NError::MyFormatMessage(GetLastError()));
      UString s2 = MyFormatNew(IDS_CANNOT_CREATE_FOLDER,
      #ifdef Z7_LANG
      0x02000603,
      #endif
      options.OutputDir);
      s2.Add_LF();
      s2 += s;
      MyMessageBox(s2);
      return E_FAIL;
    }
    */
  }
  
  UString title = LangString(options.TestMode ? IDS_PROGRESS_TESTING : IDS_PROGRESS_EXTRACTING);

  extracter.Title = title;
  extracter.ExtractCallbackSpec = extractCallback;
  extracter.ExtractCallbackSpec->ProgressDialog = &extracter;
  extracter.FolderArchiveExtractCallback = extractCallback;
  extracter.ExtractCallbackSpec->Init();

  extracter.CompressingMode = false;

  extracter.ArchivePaths = &archivePaths;
  extracter.ArchivePathsFull = &archivePathsFull;
  extracter.WildcardCensor = &wildcardCensor;
  extracter.Options = &options;
  #ifndef Z7_SFX
  extracter.HashBundle = hb;
  #endif

  extracter.IconID = IDI_ICON;

  RINOK(extracter.Create(title, hwndParent))
  messageWasDisplayed = extracter.ThreadFinishedOK && extracter.MessagesDisplayed;
  #ifndef Z7_SFX
  if (rememberPassword && extracter.Result == S_OK && extractCallback->IsOK() &&
      !extractCallback->Password.IsEmpty())
    CExtractDialog::SavePassword(hwndParent, passwordArchive, extractCallback->Password);
  #endif
  return extracter.Result;
}
