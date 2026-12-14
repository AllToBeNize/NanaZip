# Build the per-user Preview installer. -SkipBuild reuses existing x64 Release binaries.
[CmdletBinding()]
param([switch]$SkipBuild, [version]$ReleaseVersion)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$previousCL = $env:_CL_
Push-Location $root
try {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) { throw 'Install Visual Studio with C++ and MSBuild.' }
    $kits = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
    $makePri = Get-ChildItem "$kits\bin\10.*\x64\makepri.exe" | Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
    if (!$makePri) { throw 'Windows SDK makepri.exe not found.' }
    if (!$SkipBuild) {
        $env:_CL_ = "$previousCL /wd4127"
        & "$vs\MSBuild\Current\Bin\amd64\MSBuild.exe" NanaZip.slnx -restore -t:NanaZipPackage -m:5 -p:PreferredToolArchitecture=x64 -p:Configuration=Release -p:Platform=x64 -p:GenerateAppxPackageOnBuild=false -p:AppxBundle=Never -verbosity:minimal
        if ($LASTEXITCODE) { throw 'Native build failed.' }
    }
    $nuget = if ($env:NUGET_PACKAGES) { $env:NUGET_PACKAGES } else { "$env:USERPROFILE\.nuget\packages" }
    $iscc = "$nuget\tools.innosetup\6.4.2\tools\ISCC.exe"
    if (!(Test-Path -LiteralPath $iscc)) {
        & dotnet restore NanaZip.ExtensionPackage\NanaZip.ExtensionPackage.Installer.proj
        if ($LASTEXITCODE) { throw 'Could not restore Inno Setup.' }
    }

    $bin = "$root\Output\Binaries\Release\x64"
    if (!$ReleaseVersion) {
        $ReleaseVersion = [version](Get-Item "$bin\NanaZip.Modern.FileManager.exe").VersionInfo.FileVersion
    }
    $version = [version]::new($ReleaseVersion.Major,$ReleaseVersion.Minor,[Math]::Max(0,$ReleaseVersion.Build),[Math]::Max(0,$ReleaseVersion.Revision))
    if (($version.Major,$version.Minor,$version.Build,$version.Revision | Measure-Object -Maximum).Maximum -ge 65535) {
        throw 'Release version components must be less than 65535.'
    }
    $versionFile = "$root\Output\Setup\ReleaseVersion.g.cs"
    [void][IO.Directory]::CreateDirectory("$root\Output\Setup")
    [IO.File]::WriteAllText($versionFile, ('[assembly: System.Reflection.AssemblyVersion("{0}")]' -f $version))
    $app = "$root\Output\Setup\App"
    if (Test-Path -LiteralPath $app) {
        Rename-Item -LiteralPath $app -NewName ("Previous-" + [guid]::NewGuid().ToString('N'))
    }
    [void][IO.Directory]::CreateDirectory("$app\NanaZip.Modern")
    foreach ($name in @(
        'K7Base.dll','K7User.dll','Mile.Xaml.Styles.SunValley.xbf','NanaZip.Codecs.dll',
        'NanaZip.Core.Console.sfx','NanaZip.Core.dll','NanaZip.Core.Windows.sfx',
        'NanaZip.Modern.dll','NanaZip.Modern.FileManager.exe','NanaZip.Modern.pri',
        'NanaZip.Modern.winmd','NanaZip.ShellExtension.dll','NanaZip.Universal.Console.exe',
        'NanaZip.Universal.Windows.exe','NanaZip.ZS.Codecs.dll'
    )) { Copy-Item -LiteralPath "$bin\$name" -Destination $app }
    Copy-Item -Path "$bin\NanaZip.Modern\*.xaml" -Destination "$app\NanaZip.Modern"
    Copy-Item -LiteralPath Assets\PreviewPackageAssets -Recurse -Destination "$app\Assets"
    Copy-Item -LiteralPath License.md,ReadMe.md,Documents\People.md,Documents\Policies.md,Output\Binaries\Release\NanaZipPackage\x64\AppxManifest.xml -Destination $app
    & $makePri.FullName New -ProjectRoot "$root\NanaZipPackage\" -ConfigXml "$root\Output\Objects\Release\NanaZipPackage\priconfig.xml" -OutputFile "$app\resources.pri" -IndexName 40174MouriNaruto.NanaZipPreview -Overwrite | Out-Null
    if ($LASTEXITCODE) { throw 'Resource indexing failed.' }

    $ref = "${env:ProgramFiles(x86)}\Reference Assemblies\Microsoft\Framework\.NETFramework\v4.8"
    $csc = "$vs\MSBuild\Current\Bin\Roslyn\csc.exe"
    $options = @(
        '/nologo','/target:winexe','/platform:x64','/optimize+','/utf8output','/codepage:65001',
        "/lib:$ref",'/r:PresentationCore.dll,PresentationFramework.dll,WindowsBase.dll,System.Xaml.dll,System.Drawing.dll,System.Windows.Forms.dll,System.Core.dll,Microsoft.CSharp.dll,System.Net.Http.dll,System.Runtime.Serialization.dll',
        '/win32manifest:NanaZip.Setup\Setup.manifest','/win32icon:Assets\NanaZipPreview.ico',
        '/resource:NanaZip.Setup\Wizard.xaml,Wizard','/resource:NanaZip.Setup\Updates.xaml,Updates',$versionFile
    )
    & $csc @options "/out:$app\NanaZip.Associations.exe" NanaZip.Setup\*.cs
    if ($LASTEXITCODE) { throw 'Association settings build failed.' }
    & $iscc /Q NanaZip.Setup\Installer.iss
    if ($LASTEXITCODE) { throw 'Installer payload build failed.' }
    & $csc @options /resource:Output\Setup\Payload.exe,Payload /out:Output\NanaZip-Setup-x64.exe NanaZip.Setup\*.cs
    if ($LASTEXITCODE) { throw 'Setup build failed.' }
    Get-Item -LiteralPath Output\NanaZip-Setup-x64.exe
} finally {
    $env:_CL_ = $previousCL
    Pop-Location
}
