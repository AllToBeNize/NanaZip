using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Interop;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Shapes;
using Microsoft.Win32;
using Path = System.IO.Path;

[assembly: AssemblyProduct("NanaZip Preview")]
[assembly: System.Runtime.Versioning.TargetFramework(".NETFramework,Version=v4.8")]
namespace NanaZip.Setup
{
    internal sealed class Wizard
    {
        static readonly Assembly Binary = Assembly.GetExecutingAssembly();
        static readonly string Here = Path.GetDirectoryName(Binary.Location);
        static readonly string Shortcut = Path.Combine(Environment.GetFolderPath(
            Environment.SpecialFolder.DesktopDirectory), Integration.App + ".lnk");
        readonly Integration system = new Integration(Registry.CurrentUser);
        readonly Dictionary<string, CheckBox> boxes = new Dictionary<string, CheckBox>();
        readonly Dictionary<string, Ellipse> marks = new Dictionary<string, Ellipse>();
        readonly Window window;
        readonly bool setup;
        bool busy, completed;
        T Find<T>(string name) where T : FrameworkElement { return (T)window.FindName(name); }
        Button Button(string name) { return Find<Button>(name); }
        CheckBox Check(string name) { return Find<CheckBox>(name); }
        TextBlock Text(string name) { return Find<TextBlock>(name); }
        TextBox Folder { get { return Find<TextBox>("Folder"); } }
        string[] Selected { get { return boxes.Where(p => p.Value.IsChecked == true).Select(p => p.Key).ToArray(); } }

        internal Wizard(bool updating)
        {
            setup = Binary.GetManifestResourceInfo("Payload") != null;
            using (var stream = Binary.GetManifestResourceStream("Wizard"))
                window = (Window)XamlReader.Load(stream);
            window.MaxHeight = SystemParameters.WorkArea.Height;
            window.MaxWidth = SystemParameters.WorkArea.Width;
            using (var icon = System.Drawing.Icon.ExtractAssociatedIcon(Binary.Location))
            {
                window.Icon = Imaging.CreateBitmapSourceFromHIcon(icon.Handle, Int32Rect.Empty,
                    System.Windows.Media.Imaging.BitmapSizeOptions.FromEmptyOptions());
                Find<Image>("Logo").Source = window.Icon;
            }
            string existing = system.InstalledPath;
            string local = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "Programs", "NanaZipPreview-x64");
            if (updating && existing == "" && system.Configured && File.Exists(Path.Combine(local, Integration.Manager)))
                existing = local;
            Folder.Text = setup ? (existing == "" ? local : existing) : Here;
            window.Title = setup ? "安装 NanaZip Preview" : "NanaZip Preview · 文件关联";
            Text("Heading").Text = setup ? "安装 NanaZip Preview" : "文件关联与默认应用";
            Text("Subtitle").Text = setup ? Binary.GetName().Version + "   ·   x64   ·   仅为当前用户安装" : "NanaZip Preview   ·   当前用户";
            if (!setup)
            {
                Find<StackPanel>("Location").Visibility = Visibility.Collapsed;
                window.Height -= 60;
            }
            if (setup && existing != "" && File.Exists(Path.Combine(existing, Integration.Manager)))
            {
                Folder.IsReadOnly = true;
                Button("Browse").IsEnabled = false;
                Text("Heading").Text = "更新 NanaZip Preview";
                Text("Subtitle").Text = Binary.GetName().Version + "   ·   更新前请关闭 NanaZip 窗口，现有设置将保留";
            }
            Button("Apply").Content = setup ? (Folder.IsReadOnly ? "更新" : "安装") : "应用";
            Check("Desktop").IsChecked = File.Exists(Shortcut);
            Check("Menu").IsChecked = !system.Configured || system.MenuEnabled;
            AddTypes("Popular", Integration.Common);
            AddTypes("More", Integration.Others);
            AddTypes("Extra", Integration.Special);
            Select(system.Configured ? Integration.Formats.Where(system.Registered) : Integration.Common);
            Button("All").Click += (s, e) => Select(Integration.Formats);
            Button("None").Click += (s, e) => Select(new string[0]);
            Button("Common").Click += (s, e) => Select(Integration.Common);
            Button("Browse").Click += Browse;
            Button("Defaults").Click += (s, e) => OpenDefaults();
            Button("Apply").Click += Save;
            Button("Cancel").Click += (s, e) => window.Close();
            window.Closing += (s, e) => { e.Cancel = busy; };
            window.Activated += (s, e) => { if (!busy) RefreshDefaults(); };
            RefreshDefaults();
        }

        void AddTypes(string group, string[] types)
        {
            foreach (string type in types)
            {
                var box = new CheckBox { Content = type.ToUpperInvariant(), FontSize = 13 };
                var mark = new Ellipse { Fill = new SolidColorBrush(Color.FromRgb(18, 130, 87)),
                    Width = 7, Height = 7, Margin = new Thickness(4, 0, 0, 0) };
                var item = new StackPanel { Orientation = Orientation.Horizontal };
                item.Children.Add(box);
                item.Children.Add(mark);
                Find<UniformGrid>(group).Children.Add(item);
                boxes.Add(type, box);
                marks.Add(type, mark);
                box.Checked += (s, e) => UpdateStatus();
                box.Unchecked += (s, e) => UpdateStatus();
            }
        }

        void Select(IEnumerable<string> selection)
        {
            var chosen = new HashSet<string>(selection);
            foreach (var item in boxes) item.Value.IsChecked = chosen.Contains(item.Key);
            UpdateStatus();
        }

        void UpdateStatus()
        {
            Text("Status").Text = "已选择 " + Selected.Length + " / " + boxes.Count + " 种格式";
        }

        void RefreshDefaults()
        {
            var active = new HashSet<string>(Integration.Formats.Where(Integration.IsDefault));
            foreach (string ext in boxes.Keys)
            {
                bool selected = active.Contains(ext);
                marks[ext].Visibility = selected ? Visibility.Visible : Visibility.Collapsed;
                boxes[ext].ToolTip = "." + ext + (selected ? "   当前默认使用 NanaZip 打开" : "   当前默认应用不是 NanaZip");
            }
            Text("Legend").Text = "当前默认使用 NanaZip 打开  ·  " + active.Count + " 种";
            Button("Defaults").IsEnabled = system.Configured;
            if (!completed)
                Text("Hint").Text = "勾选后将 NanaZip 添加到“打开方式”。已有默认应用的格式，需要在 Windows 设置中确认切换。";
            else
            {
                var pending = Selected.Where(x => !active.Contains(x)).ToArray();
                var retained = active.Except(Selected).ToArray();
                Text("Hint").Text = pending.Length == 0 ? "已选格式均已使用 NanaZip 打开。" :
                    "仍需在 Windows 中确认 " + pending.Length + " 种格式，包括 " +
                    string.Join("、", pending.Take(5).Select(x => "." + x)) + (pending.Length > 5 ? " 等。" : "。");
                if (Selected.Length == 0) Text("Hint").Text = "已取消所有格式的注册。";
                if (retained.Length > 0) Text("Hint").Text += " 另有 " + retained.Length + " 种已取消勾选的格式仍需手动更换默认应用。";
            }
        }

        void Browse(object sender, RoutedEventArgs args)
        {
            using (var picker = new System.Windows.Forms.FolderBrowserDialog())
            {
                picker.Description = "选择安装位置";
                picker.SelectedPath = Folder.Text;
                if (picker.ShowDialog() == System.Windows.Forms.DialogResult.OK)
                {
                    string dir = picker.SelectedPath;
                    if (!File.Exists(Path.Combine(dir, Integration.Manager)) &&
                        (Path.GetPathRoot(dir) == dir || Directory.EnumerateFileSystemEntries(dir).Any()))
                        dir = Path.Combine(dir, "NanaZipPreview-x64");
                    Folder.Text = dir;
                }
            }
        }

        void OpenDefaults()
        {
            try
            {
                Process.Start(new ProcessStartInfo("ms-settings:defaultapps?registeredAppUser=" +
                    Uri.EscapeDataString(Integration.App)) { UseShellExecute = true });
            }
            catch (Exception ex) { MessageBox.Show(window, ex.Message, "无法打开默认应用"); }
        }

        static void Install(string dir)
        {
            if (!Path.IsPathRooted(dir) || dir.Length < 4 || dir[1] != ':' || dir[2] != '\\' ||
                dir.IndexOfAny(Path.GetInvalidPathChars()) >= 0 || dir.Contains("\"") ||
                !string.Equals(Path.GetFullPath(dir), dir, StringComparison.OrdinalIgnoreCase))
                throw new InvalidOperationException("请选择本地磁盘上的有效安装目录。");
            if (Directory.Exists(dir) && Directory.EnumerateFileSystemEntries(dir).Any() &&
                !(File.Exists(Path.Combine(dir, Integration.Manager)) && File.Exists(Path.Combine(dir, "NanaZip.Core.dll"))))
                throw new InvalidOperationException("该目录包含其他文件，请选择空目录或原有的 NanaZip 安装目录。");
            string temp = Path.Combine(Path.GetTempPath(), "NanaZip-" + Guid.NewGuid().ToString("N") + ".exe");
            try
            {
                using (var output = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                using (var input = Binary.GetManifestResourceStream("Payload")) input.CopyTo(output);
                var info = new ProcessStartInfo(temp, "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /NOCLOSEAPPLICATIONS /DIR=\"" + dir + "\"")
                { UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(temp), CreateNoWindow = true };
                using (var process = Process.Start(info))
                {
                    process.WaitForExit();
                    if (process.ExitCode != 0)
                        throw new InvalidOperationException("安装未完成（" + process.ExitCode + "）。请确认安装位置可写，关闭 NanaZip 后重试。");
                }
            }
            finally { if (File.Exists(temp)) File.Delete(temp); }
        }

        internal static void DesktopLink(string dir, bool enable)
        {
            if (!enable && !File.Exists(Shortcut)) return;
            dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
            dynamic link = shell.CreateShortcut(Shortcut);
            string target = Path.Combine(dir, Integration.Manager);
            if (File.Exists(Shortcut) && !string.Equals((string)link.TargetPath, target, StringComparison.OrdinalIgnoreCase))
            {
                if (enable) throw new IOException("桌面已有同名快捷方式，请先将它改名。");
                return;
            }
            if (enable)
            {
                link.TargetPath = target;
                link.WorkingDirectory = dir;
                link.Save();
            }
            else File.Delete(Shortcut);
        }

        async void Save(object sender, RoutedEventArgs args)
        {
            if (busy) return;
            if (completed) { window.Close(); return; }
            string dir = Folder.Text.Trim().TrimEnd('\\');
            string[] selected = Selected;
            bool menu = Check("Menu").IsChecked == true;
            bool desktop = Check("Desktop").IsChecked == true;
            busy = true;
            Find<StackPanel>("Options").IsEnabled = false;
            Button("Apply").IsEnabled = Button("Cancel").IsEnabled = false;
            Text("Status").Text = setup ? "正在安装…" : "正在保存…";
            try
            {
                if (setup)
                {
                    await Task.Run(() => Install(dir));
                    if (!string.Equals(system.InstalledPath, dir, StringComparison.OrdinalIgnoreCase))
                        throw new IOException("未能确认安装位置，请重新运行安装程序。");
                }
                system.Apply(dir, selected, menu);
                DesktopLink(dir, desktop);
                completed = true;
                Text("Heading").Text = setup ? "NanaZip 已安装" : "设置已保存";
                Text("Subtitle").Text = "已注册 " + selected.Length + " 种格式   ·   可在“默认应用”中确认打开方式";
                Button("Cancel").Visibility = Visibility.Collapsed;
                Button("Apply").Content = "完成";
                foreach (var item in new[] { "All", "None", "Common", "Browse", "Desktop", "Menu", "Folder" })
                    Find<FrameworkElement>(item).IsEnabled = false;
                foreach (var box in boxes.Values) box.IsHitTestVisible = box.Focusable = false;
                RefreshDefaults();
            }
            catch (Exception ex) { MessageBox.Show(window, ex.Message, "NanaZip", MessageBoxButton.OK, MessageBoxImage.Warning); }
            finally
            {
                busy = false;
                Find<StackPanel>("Options").IsEnabled = true;
                Button("Apply").IsEnabled = Button("Cancel").IsEnabled = true;
                UpdateStatus();
            }
        }

        [STAThread]
        static int Main(string[] args)
        {
            if (args.Length == 1 && (args[0] == "--auto-update" || args[0] == "--updates") &&
                Binary.GetManifestResourceInfo("Payload") == null)
                return UpdateWindow.Run(args[0] == "--auto-update");
            try
            {
                if (args.Length == 1 && args[0] == "--unregister" &&
                    string.Equals(Path.GetFileName(Binary.Location), Integration.Helper, StringComparison.OrdinalIgnoreCase))
                {
                    new Integration(Registry.CurrentUser).Apply(Here, new string[0], false, true);
                    DesktopLink(Here, false);
                    return 0;
                }
                var app = new Application();
                return app.Run(new Wizard(args.Length == 1 && args[0] == "--upgrade").window);
            }
            catch (Exception ex) { MessageBox.Show(ex.GetBaseException().Message, "NanaZip"); return 1; }
        }
    }
}
