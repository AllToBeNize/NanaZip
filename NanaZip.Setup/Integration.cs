using Microsoft.Win32;
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;

namespace NanaZip.Setup
{
    // The registered candidates and Windows' selected application are separate.
    internal sealed class Integration
    {
        internal const string App = "NanaZip Preview";
        internal const string Manager = "NanaZip.Modern.FileManager.exe";
        internal const string Helper = "NanaZip.Associations.exe";
        internal const string Id = "NanaZipPreview.Local";
        const string Cap = @"Software\" + Id + @"\Capabilities";
        const string Files = Cap + @"\FileAssociations";
        const string Classes = @"Software\Classes\";
        const string Application = Classes + @"Applications\" + Manager;
        const string Apps = @"Software\RegisteredApplications";
        const string Clsid = "{469D94E9-6AF4-4395-B396-99B1308F8CE5}";
        const string Server = Classes + @"CLSID\" + Clsid;
        const string Verb = @"\shell\" + Id;
        const string Uninstall = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\NanaZipPreview.Local_is1";
        internal static readonly string[] Common = "zip 7z rar tar gz tgz bz2 xz zst zipx lz4 tbz2 txz tzst".Split(' ');
        internal static readonly string[] Others = "001 arj br bzip2 cab cpio gzip lha liz lz lz5 lzma lzma2 taz tbz tlz tlz4 tlz5 tpz tz tzstd xar z zstd".Split(' ');
        internal static readonly string[] Special = "iso wim vhd msi".Split(' ');
        internal static readonly string[] Formats = Common.Concat(Others).Concat(Special).ToArray();
        readonly RegistryKey hive;
        internal Integration(RegistryKey currentUser) { hive = currentUser; }

        internal string InstalledPath { get { return Read(Uninstall, "InstallLocation").TrimEnd('\\'); } }
        internal bool Configured { get { return Read(Apps, App) == Cap; } }
        internal bool MenuEnabled { get { return Read(Classes + "*" + Verb, "ExplorerCommandHandler") == Clsid; } }
        internal bool Registered(string ext) { return Read(Files, "." + ext) == Id + "." + ext; }

        [DllImport("shlwapi.dll", CharSet = CharSet.Unicode)]
        static extern int AssocQueryStringW(uint flags, uint what, string ext, string verb, StringBuilder text, ref uint length);
        [DllImport("shell32.dll")]
        static extern void SHChangeNotify(int change, uint flags, IntPtr item1, IntPtr item2);

        internal static bool IsDefault(string ext)
        {
            var text = new StringBuilder(2048);
            uint length = (uint)text.Capacity;
            // ASSOCSTR_PROGID, then ASSOCSTR_EXECUTABLE for Open With choices.
            if (AssocQueryStringW(0, 20, "." + ext, null, text, ref length) == 0 &&
                string.Equals(text.ToString(), Id + "." + ext, StringComparison.OrdinalIgnoreCase))
                return true;
            length = (uint)text.Capacity;
            return AssocQueryStringW(0, 2, "." + ext, null, text, ref length) == 0 &&
                string.Equals(Path.GetFileName(text.ToString()), Manager, StringComparison.OrdinalIgnoreCase);
        }

        string Read(string key, string name)
        {
            using (var k = hive.OpenSubKey(key))
                return k == null ? "" : k.GetValue(name, "") as string ?? "";
        }

        void Put(string key, string name, string value)
        {
            using (var k = hive.CreateSubKey(key)) k.SetValue(name, value, RegistryValueKind.String);
        }

        void Remove(string key, string name)
        {
            using (var k = hive.OpenSubKey(key, true))
                if (k != null) k.DeleteValue(name, false);
        }

        void FileTypes(string dir, HashSet<string> selection, bool uninstall)
        {
            string icon = "\"" + Path.Combine(dir, Manager) + "\",0";
            string command = "\"" + Path.Combine(dir, Manager) + "\" \"%1\" -open";
            if (!uninstall)
            {
                Put(Cap, "ApplicationName", App);
                Put(Cap, "ApplicationDescription", "使用 NanaZip 浏览、压缩和解压文件。");
                Put(Cap, "ApplicationIcon", icon);
                Put(Apps, App, Cap);
                Put(Application, "FriendlyAppName", App);
                Put(Application + @"\DefaultIcon", "", icon);
                Put(Application + @"\shell\open\command", "", command);
            }
            foreach (string type in Formats)
            {
                string ext = "." + type, prog = Id + ext;
                string key = Classes + prog, openWith = Classes + ext + @"\OpenWithProgids";
                if (selection.Contains(type))
                {
                    Put(key, "", "NanaZip " + type.ToUpperInvariant() + " 压缩文件");
                    Put(key + @"\Application", "ApplicationName", App);
                    Put(key + @"\Application", "ApplicationIcon", icon);
                    Put(key + @"\DefaultIcon", "", icon);
                    Put(key + @"\shell\open\command", "", command);
                    Put(openWith, prog, "");
                    Put(Application + @"\SupportedTypes", ext, "");
                    Put(Files, ext, prog);
                }
                else
                {
                    if (Registered(type)) Remove(Files, ext);
                    Remove(openWith, prog);
                    Remove(Application + @"\SupportedTypes", ext);
                    if (Read(Classes + ext, "") == prog) Remove(Classes + ext, "");
                    // Don't invalidate a protected default. Windows owns UserChoice.
                    string choice = @"Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\" + ext + @"\UserChoice";
                    if (!uninstall && string.Equals(Read(choice, "ProgId"), prog, StringComparison.OrdinalIgnoreCase))
                    {
                        if (Read(key, "") != "")
                        {
                            Put(key + @"\shell\open\command", "", command);
                            Put(key + @"\DefaultIcon", "", icon);
                            Put(key + @"\Application", "ApplicationIcon", icon);
                        }
                        continue;
                    }
                    hive.DeleteSubKeyTree(key, false);
                }
            }
            if (uninstall)
            {
                if (Read(Apps, App) == Cap) Remove(Apps, App);
                hive.DeleteSubKeyTree(Cap, false);
                if (Read(Application + @"\shell\open\command", "") == command)
                    hive.DeleteSubKeyTree(Application, false);
            }
        }

        void ShellMenu(string dir, bool enabled)
        {
            string dll = Path.Combine(dir, "NanaZip.ShellExtension.dll");
            if (enabled)
            {
                Put(Server + @"\InprocServer32", "", dll);
                Put(Server + @"\InprocServer32", "ThreadingModel", "Apartment");
            }
            foreach (string scope in new[] { "*", "Directory" })
            {
                string verb = Classes + scope + Verb;
                if (enabled)
                {
                    Put(verb, "MUIVerb", App);
                    Put(verb, "Icon", "\"" + Path.Combine(dir, Manager) + "\",0");
                    Put(verb, "MultiSelectModel", "Player");
                    Put(verb, "ExplorerCommandHandler", Clsid);
                }
                else if (Read(verb, "ExplorerCommandHandler") == Clsid)
                    hive.DeleteSubKeyTree(verb, false);
            }
            if (!enabled && string.Equals(Read(Server + @"\InprocServer32", ""), dll, StringComparison.OrdinalIgnoreCase))
                hive.DeleteSubKeyTree(Server, false);
        }

        internal void Apply(string dir, IEnumerable<string> selection, bool menu, bool uninstall = false)
        {
            if (uninstall && !string.Equals(Read(Cap, "ApplicationIcon"),
                "\"" + Path.Combine(dir, Manager) + "\",0", StringComparison.OrdinalIgnoreCase)) return;
            if (!uninstall && (!File.Exists(Path.Combine(dir, Manager)) ||
                (menu && !File.Exists(Path.Combine(dir, "NanaZip.ShellExtension.dll")))))
                throw new FileNotFoundException("找不到 NanaZip 主程序或右键菜单组件。请重新运行安装程序。");
            FileTypes(dir, new HashSet<string>(selection), uninstall);
            ShellMenu(dir, menu);
            if (hive == Registry.CurrentUser)
                SHChangeNotify(0x08000000, 0, IntPtr.Zero, IntPtr.Zero);
        }
    }
}
