using Microsoft.Win32;
using System;
using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Reflection;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Runtime.InteropServices;
using System.Windows.Threading;
using System.Windows.Interop;
using System.Windows.Markup;
using System.Windows.Media.Imaging;

namespace NanaZip.Setup
{
    internal sealed class UpdateWindow
    {
        readonly UpdatePreferences preferences;
        readonly HttpClient client;
        readonly CancellationTokenSource stop = new CancellationTokenSource();
        readonly Window window;
        Release release;
        bool downloading;

        T Item<T>(string name) where T : FrameworkElement { return (T)window.FindName(name); }
        Button Action { get { return Item<Button>("Action"); } }
        Button Later { get { return Item<Button>("Later"); } }
        Button Skip { get { return Item<Button>("Skip"); } }
        TextBlock Title { get { return Item<TextBlock>("TitleText"); } }
        TextBlock Message { get { return Item<TextBlock>("Message"); } }
        Button Toggle { get { return Item<Button>("Toggle"); } }
        ProgressBar Progress { get { return Item<ProgressBar>("Progress"); } }
        readonly DispatcherTimer dismiss = new DispatcherTimer { Interval = TimeSpan.FromSeconds(20) };
        readonly System.Drawing.Rectangle workArea = System.Windows.Forms.Screen.FromPoint(
            System.Windows.Forms.Cursor.Position).WorkingArea;

        [DllImport("user32.dll")]
        static extern IntPtr GetWindowLongPtrW(IntPtr window, int index);
        [DllImport("user32.dll")]
        static extern IntPtr SetWindowLongPtrW(IntPtr window, int index, IntPtr style);

        void Position()
        {
            var source = PresentationSource.FromVisual(window);
            if (source == null || window.ActualHeight == 0) return;
            var edge = source.CompositionTarget.TransformFromDevice.Transform(
                new Point(workArea.Right, workArea.Bottom));
            window.Left = edge.X - window.ActualWidth - 4;
            window.Top = edge.Y - window.ActualHeight - 4;
        }

        void RestartTimer()
        {
            dismiss.Stop();
            if (!downloading && !window.IsMouseOver && window.IsVisible) dismiss.Start();
        }

        void ShowPreference()
        {
            Toggle.Content = preferences.Disabled ? "开启自动检查" : "关闭自动检查";
            Later.Content = release != null && !preferences.Disabled ? "下次提醒" : "关闭";
        }

        internal static int Run(bool automatic)
        {
            try
            {
                using (var key = Registry.CurrentUser.CreateSubKey(UpdatePreferences.Key))
                using (var client = Release.Client())
                using (var gate = new Mutex(false, @"Local\NanaZipPreview.ReleaseCheck"))
                {
                    var preferences = new UpdatePreferences(key);
                    Release available = null;
                    if (automatic)
                    {
                        // Hold the gate across metadata lookup, including simultaneous file opens.
                        try { if (!gate.WaitOne(0)) return 0; }
                        catch (AbandonedMutexException) { }
                        try
                        {
                            if (!preferences.Due(DateTime.UtcNow)) return 0;
                            preferences.Defer(DateTime.UtcNow, 1);
                            available = Release.Latest(client, CancellationToken.None).GetAwaiter().GetResult();
                            preferences.Defer(DateTime.UtcNow);
                            if (!preferences.ShouldAlert(available)) return 0;
                        }
                        finally { gate.ReleaseMutex(); }
                    }
                    bool first;
                    using (var visible = new Mutex(true, @"Local\NanaZipPreview.UpdateToast", out first))
                    {
                        if (!first) return 0;
                        var app = new Application();
                        var dialog = new UpdateWindow(preferences, client);
                        return dialog.Show(app, available);
                    }
                }
            }
            catch (Exception)
            {
                // A background check must never interrupt the user with a modal error.
                return 1;
            }
        }

        internal UpdateWindow(UpdatePreferences preferences, HttpClient client)
        {
            this.preferences = preferences;
            this.client = client;
            var binary = Assembly.GetExecutingAssembly();
            using (var stream = binary.GetManifestResourceStream("Updates"))
                window = (Window)XamlReader.Load(stream);
            using (var icon = System.Drawing.Icon.ExtractAssociatedIcon(binary.Location))
            {
                window.Icon = Imaging.CreateBitmapSourceFromHIcon(icon.Handle, Int32Rect.Empty,
                    BitmapSizeOptions.FromEmptyOptions());
                Item<Image>("Logo").Source = window.Icon;
            }
            window.SourceInitialized += (s, e) =>
            {
                IntPtr handle = new WindowInteropHelper(window).Handle;
                const int exStyle = -20, noActivate = 0x08000000, toolWindow = 0x80;
                long style = GetWindowLongPtrW(handle, exStyle).ToInt64();
                SetWindowLongPtrW(handle, exStyle, new IntPtr(style | noActivate | toolWindow));
            };
            window.SizeChanged += (s, e) => Position();
            window.Loaded += (s, e) => { Position(); window.Opacity = 1; RestartTimer(); };
            window.MouseEnter += (s, e) => dismiss.Stop();
            window.MouseLeave += (s, e) => RestartTimer();
            dismiss.Tick += (s, e) => window.Close();
            Item<Button>("Close").Click += (s, e) => window.Close();
            Item<TextBlock>("VersionText").Text = "当前版本  " + Release.Current + "    ·    x64";
            ShowPreference();
            Toggle.Click += (s, e) =>
            {
                if (!Save(() => preferences.Disabled = !preferences.Disabled)) return;
                ShowPreference();
                Message.Text = preferences.Disabled ? "自动检查已关闭。可随时在“选项 → 集成”里重新开启。" :
                    "自动检查已开启。NanaZip 运行时每天检查一次。";
                RestartTimer();
            };
            Item<Button>("Page").Click += (s, e) =>
            {
                try
                {
                    Process.Start(new ProcessStartInfo(release == null ? Release.ReleasesPage : release.Page)
                        { UseShellExecute = true });
                }
                catch (Exception ex) { Message.Text = ex.Message; }
            };
            Skip.Click += (s, e) => { if (Save(() => preferences.Skip(release))) window.Close(); };
            Later.Click += (s, e) =>
            {
                if (downloading) { stop.Cancel(); return; }
                if (release == null || preferences.Disabled ||
                    Save(() => preferences.RemindLater(release))) window.Close();
            };
            Action.Click += async (s, e) =>
            {
                if (release == null) await Check();
                else await Install();
            };
            window.Closing += (s, e) =>
            {
                dismiss.Stop();
                stop.Cancel();
                if (downloading) e.Cancel = true;
            };
        }

        bool Save(Action save)
        {
            try { save(); return true; }
            catch (Exception ex) { Message.Text = "未能保存更新设置。" + ex.Message; return false; }
        }

        internal int Show(Application app, Release available)
        {
            if (available == null) window.Loaded += async (s, e) => await Check();
            else Present(available);
            return app.Run(window);
        }

        async Task Check()
        {
            dismiss.Stop();
            Item<Border>("Actions").Visibility = Visibility.Collapsed;
            Action.Visibility = Visibility.Collapsed;
            Title.Text = "NanaZip 正在检查更新…";
            Message.Text = "正在连接 GitHub · " + Release.Repository;
            try
            {
                var result = await Release.Latest(client, stop.Token);
                if (stop.IsCancellationRequested) return;
                if (result != null && result.Version > Release.Current)
                    Present(result);
                else
                {
                    Title.Text = result == null ? "NanaZip 暂无正式版本" : "NanaZip 已是最新版本";
                    Message.Text = result == null ? "当前仓库还没有可用的正式发布版本。" :
                        "当前版本已是最新，无需更新。";
                }
                if (!preferences.Disabled) Save(() => preferences.Defer(DateTime.UtcNow));
            }
            catch (Exception ex)
            {
                if (stop.IsCancellationRequested) return;
                Title.Text = "NanaZip 暂时无法检查更新";
                Message.Text = ex is InvalidDataException || ex is IOException ?
                    ex.Message : "未能连接 GitHub，请检查网络后重试。";
                Action.Content = "重试";
                Item<Border>("Actions").Visibility = Visibility.Visible;
                Action.Visibility = Visibility.Visible;
            }
            finally { RestartTimer(); }
        }

        void Present(Release update)
        {
            release = update;
            Title.Text = "NanaZip 有新版本";
            Item<TextBlock>("VersionText").Text = Release.Current + "    →    " + release.Version;
            var notes = (release.Notes ?? "").Trim().TrimStart('#', ' ', '-', '*').Trim();
            Message.Text = !release.CanInstall ? "暂无可校验的安装包，请查看发布说明。" :
                notes.Length == 0 ? "更新包下载并校验后，将打开安装向导。" :
                notes.Length > 120 ? notes.Substring(0, 120) + "…" : notes;
            Item<Border>("Actions").Visibility = Visibility.Visible;
            Skip.Visibility = Visibility.Visible;
            ShowPreference();
            Later.ToolTip = preferences.Disabled ? null : "下次自动提醒将在 24 小时后进行。";
            Action.Content = "立即更新";
            Action.Visibility = release.CanInstall ? Visibility.Visible : Visibility.Collapsed;
        }

        async Task Install()
        {
            downloading = true;
            dismiss.Stop();
            Action.IsEnabled = Skip.IsEnabled = Toggle.IsEnabled = false;
            Later.Content = "取消下载";
            Later.ToolTip = null;
            Progress.Value = 0;
            Progress.Visibility = Visibility.Visible;
            Message.Text = "正在下载更新…";
            bool launched = false;
            using (var timeout = CancellationTokenSource.CreateLinkedTokenSource(stop.Token))
            {
                timeout.CancelAfter(TimeSpan.FromMinutes(5));
                try
                {
                    await release.LaunchInstaller(client, new Progress<int>(value =>
                    {
                        if (!downloading) return;
                        Progress.Value = value;
                        Message.Text = value < 100 ? "正在下载更新  " + value + "%" : "正在校验安装包…";
                    }), timeout.Token);
                    launched = true;
                }
                catch (Exception ex)
                {
                    Message.Text = timeout.IsCancellationRequested ? "下载超时，请重试。" :
                        "更新未完成。" + ex.GetBaseException().Message;
                }
                finally
                {
                    downloading = false;
                    Progress.Visibility = Visibility.Collapsed;
                    Action.IsEnabled = Skip.IsEnabled = Toggle.IsEnabled = true;
                    ShowPreference();
                    RestartTimer();
                }
            }
            if (launched || stop.IsCancellationRequested) window.Close();
        }
    }
}
