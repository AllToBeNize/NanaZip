using Microsoft.Win32;
using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Reflection;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;

namespace NanaZip.Setup
{
    // Shared with the file manager's lightweight startup check.
    internal sealed class UpdatePreferences
    {
        internal const string Key = @"Software\NanaZipPreview.Local\Updates";
        readonly RegistryKey settings;
        internal UpdatePreferences(RegistryKey key) { settings = key; }

        internal bool Disabled
        {
            get { return (int)settings.GetValue("Disabled", 0) != 0; }
            set
            {
                settings.SetValue("Disabled", value ? 1 : 0);
                if (!value) settings.DeleteValue("NextCheck", false);
            }
        }

        internal bool Due(DateTime now)
        {
            long delay = (long)settings.GetValue("NextCheck", 0L) - now.ToFileTimeUtc();
            return !Disabled && (delay <= 0 || delay > TimeSpan.TicksPerDay);
        }

        internal void Defer(DateTime now, int hours = 24)
        {
            settings.SetValue("NextCheck", now.AddHours(hours).ToFileTimeUtc(), RegistryValueKind.QWord);
        }

        internal bool ShouldAlert(Release release)
        {
            return !Disabled && release != null && release.Version > Release.Current &&
                !release.Version.ToString().Equals(settings.GetValue("SkippedVersion"));
        }

        internal void Skip(Release release)
        {
            settings.SetValue("SkippedVersion", release.Version.ToString());
        }

        internal void RemindLater(Release release)
        {
            if (release.Version.ToString().Equals(settings.GetValue("SkippedVersion")))
                settings.DeleteValue("SkippedVersion", false);
            Defer(DateTime.UtcNow);
        }
    }

    [DataContract]
    internal sealed class Release
    {
        internal const string Repository = "AllToBeNize/NanaZip";
        const string Endpoint = "https://api.github.com/repos/" + Repository + "/releases/latest";
        internal const string ReleasesPage = "https://github.com/" + Repository + "/releases";
        const string Installer = "NanaZip-Setup-x64.exe";
        internal static readonly Version Current = Assembly.GetExecutingAssembly().GetName().Version;

        [DataMember(Name = "tag_name", IsRequired = true)] string tag { get; set; }
        [DataMember(Name = "draft", IsRequired = true)] bool draft { get; set; }
        [DataMember(Name = "prerelease", IsRequired = true)] bool preview { get; set; }
        [DataMember(Name = "body")] internal string Notes { get; set; }
        [DataMember(Name = "assets")] Asset[] assets { get; set; }

        [DataContract]
        sealed class Asset
        {
            [DataMember(Name = "name")] internal string Name { get; set; }
            [DataMember(Name = "size")] internal long Size { get; set; }
            [DataMember(Name = "digest")] internal string Digest { get; set; }
            [DataMember(Name = "state")] internal string State { get; set; }
        }

        Asset package;
        internal Version Version { get; private set; }
        internal string Page { get { return ReleasesPage + "/tag/" + tag; } }
        internal bool CanInstall { get { return package != null; } }

        internal static Release Read(Stream input)
        {
            var release = (Release)new DataContractJsonSerializer(typeof(Release)).ReadObject(input);
            if (release == null || release.draft || release.preview) return null;
            Version v;
            if (!Regex.IsMatch(release.tag ?? "", @"\A[vV]?[0-9]{1,5}(?:\.[0-9]{1,5}){1,3}\z") ||
                !Version.TryParse(release.tag.TrimStart('v', 'V'), out v) ||
                new[] { v.Major, v.Minor, v.Build, v.Revision }.Any(n => n >= 65535))
                throw new InvalidDataException("无法识别发布版本号。");
            release.Version = new Version(v.Major, v.Minor, Math.Max(v.Build, 0), Math.Max(v.Revision, 0));
            release.package = (release.assets ?? new Asset[0]).FirstOrDefault(a => a != null &&
                a.Name == Installer && a.State == "uploaded" && a.Size > 0 && a.Size <= 256L * 1024 * 1024 &&
                Regex.IsMatch(a.Digest ?? "", @"\Asha256:[0-9a-fA-F]{64}\z"));
            return release;
        }

        internal static HttpClient Client()
        {
            ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
            var client = new HttpClient(new HttpClientHandler { AllowAutoRedirect = false, UseCookies = false });
            client.DefaultRequestHeaders.UserAgent.ParseAdd("NanaZipPreview/" + Current);
            client.Timeout = TimeSpan.FromSeconds(15);
            client.MaxResponseContentBufferSize = 2 * 1024 * 1024;
            return client;
        }

        internal static async Task<Release> Latest(HttpClient client, CancellationToken cancel)
        {
            using (var response = await client.GetAsync(Endpoint, cancel).ConfigureAwait(false))
            {
                if (response.StatusCode == HttpStatusCode.NotFound) return null;
                if (response.StatusCode != HttpStatusCode.OK)
                    throw new IOException("GitHub 返回 HTTP " + (int)response.StatusCode + "。");
                using (var input = await response.Content.ReadAsStreamAsync().ConfigureAwait(false))
                    return Read(input);
            }
        }

        // Use a fixed repository and filename. Only follow GitHub's HTTPS asset redirects.
        internal static bool Trusted(Uri url)
        {
            return url != null && url.IsAbsoluteUri && url.Scheme == Uri.UriSchemeHttps &&
                url.IsDefaultPort && url.UserInfo.Length == 0 && (url.Host == "github.com" ||
                url.Host == "release-assets.githubusercontent.com" || url.Host == "objects.githubusercontent.com" ||
                url.Host == "github-releases.githubusercontent.com");
        }

        internal async Task Download(HttpClient client, Stream file, IProgress<int> progress, CancellationToken cancel)
        {
            if (!CanInstall || Version <= Current) throw new InvalidDataException("此版本不可安装。");
            var url = new Uri(ReleasesPage + "/download/" + tag + "/" + Installer);
            for (int hop = 0; hop < 5 && Trusted(url); ++hop)
            {
                using (var response = await client.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, cancel).ConfigureAwait(false))
                {
                    if ((int)response.StatusCode >= 300 && (int)response.StatusCode < 400)
                    {
                        url = response.Headers.Location;
                        continue;
                    }
                    if (response.StatusCode != HttpStatusCode.OK)
                        throw new IOException("安装包下载失败，HTTP " + (int)response.StatusCode + "。");
                    using (var input = await response.Content.ReadAsStreamAsync().ConfigureAwait(false))
                    using (var hash = SHA256.Create())
                    using (cancel.Register(() => input.Dispose()))
                    {
                        var buffer = new byte[65536];
                        long total = 0;
                        int count;
                        while ((count = await input.ReadAsync(buffer, 0, buffer.Length, cancel).ConfigureAwait(false)) != 0)
                        {
                            total += count;
                            if (total > package.Size) throw new InvalidDataException("安装包大小不匹配。");
                            hash.TransformBlock(buffer, 0, count, null, 0);
                            await file.WriteAsync(buffer, 0, count, cancel).ConfigureAwait(false);
                            progress.Report((int)(100 * total / package.Size));
                        }
                        hash.TransformFinalBlock(new byte[0], 0, 0);
                        string digest = "sha256:" + BitConverter.ToString(hash.Hash).Replace("-", "");
                        if (total != package.Size || !digest.Equals(package.Digest, StringComparison.OrdinalIgnoreCase))
                            throw new InvalidDataException("安装包校验失败，已取消更新。");
                        return;
                    }
                }
            }
            throw new IOException("无法确认安装包的下载来源。");
        }

        internal async Task LaunchInstaller(HttpClient client, IProgress<int> progress, CancellationToken cancel)
        {
            string cache = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                Integration.Id, "Updates");
            Directory.CreateDirectory(cache);
            string temp = Path.Combine(cache, Guid.NewGuid().ToString("N") + ".tmp");
            string target = Path.Combine(cache, Installer);
            try
            {
                using (var file = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None, 65536, true))
                    await Download(client, file, progress, cancel);
                cancel.ThrowIfCancellationRequested();
                AssemblyName identity;
                try { identity = AssemblyName.GetAssemblyName(temp); }
                catch (BadImageFormatException) { throw new InvalidDataException("安装包格式无效，已取消更新。"); }
                if (identity.Version != Version || identity.Name != Path.GetFileNameWithoutExtension(Installer))
                    throw new InvalidDataException("安装包版本与发布标签不一致，已取消更新。");
                cancel.ThrowIfCancellationRequested();
                if (File.Exists(target)) File.Replace(temp, target, null);
                else File.Move(temp, target);
                Process.Start(new ProcessStartInfo(target, "--upgrade") { UseShellExecute = true, WorkingDirectory = cache });
            }
            finally { if (File.Exists(temp)) File.Delete(temp); }
        }
    }
}
