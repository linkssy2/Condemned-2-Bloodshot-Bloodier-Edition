using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Threading;
using Microsoft.Win32;

[assembly: AssemblyTitle("Condemned 2 Bloodshot: Bloodier Edition")]
[assembly: AssemblyProduct("Condemned 2 Bloodshot: Bloodier Edition")]
[assembly: AssemblyVersion("0.5.1.0")]

namespace Condemned2
{
    public sealed partial class Launcher
    {
        const string Product = "Condemned 2 Bloodshot: Bloodier Edition";
        internal const string ReleasePage = "https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases";
        readonly Window window;
        readonly string root, data;
        bool Managed { get { return data != root; } }
        readonly bool preview;
        readonly JavaScriptSerializer json = new JavaScriptSerializer { MaxJsonLength = 65536, RecursionLimit = 16 };
        readonly object logLock = new object();
        string iso, update, cancelFile, logFile, operation, error;
        bool ready, busy, cancelRequested, closing, initialized;
        bool checkingUpdates;
        string releaseUrl, updateVersion;
        long logBytes;
        StringBuilder pendingLog;
        bool previewMotion;
        Button selectedButton;
        FrameworkElement snapshotSurface;
        readonly string[] menuButtons = { "PrimaryButton", "BrowseIsoButton", "BrowseGameFolderButton", "BrowseUpdateButton", "RefreshButton", "CancelButton", "RussianButton", "CheckUpdatesButton", "ReleaseButton", "InstallUpdateButton", "FolderButton", "LogButton" };

        public Window Window { get { return window; } }
        T Get<T>(string name) where T : FrameworkElement { var element=(T)window.FindName(name); Localization.Track(element); return element; }
        internal bool Ready { get { return ready; } }
        internal bool Busy { get { return busy; } }

        public Launcher(string package, bool isPreview = false, bool completeUpdate = false)
        {
            root = System.IO.Path.GetFullPath(package);
            data = DataDirectory(root);
            Localization.ReadLanguage(data);
            preview = isPreview;
            using (Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Condemned2.MainWindow.xaml")) {
                if (stream == null) throw new IOException("The launcher interface is missing. Extract the complete package again.");
                window = (Window)XamlReader.Load(stream);
            }
            Localization.Refresh(window);
            using (Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Condemned2.Icon.ico")) {
                if (stream == null) throw new IOException("The launcher icon is missing. Extract the complete package again.");
                var icon = BitmapFrame.Create(stream, BitmapCreateOptions.None, BitmapCacheOption.OnLoad);
                icon.Freeze(); window.Icon = icon;
            }
            using (Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Condemned2.Cover.png")) {
                if (stream != null) {
                    var image = new BitmapImage(); image.BeginInit(); image.CacheOption = BitmapCacheOption.OnLoad;
                    image.StreamSource = stream; image.EndInit(); image.Freeze(); Get<Image>("CoverArt").Source = image;
                }
            }
            foreach (var pair in new[] { new[] { "menu-background", "MenuBackground" }, new[] { "menu-brush", "MenuBrush" }, new[] { "menu-spiral", "MenuBullseye" } }) {
                using (Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Condemned2." + pair[0] + ".png")) {
                    if (stream == null) throw new IOException("The native menu artwork is missing. Extract the complete package again.");
                    var image = new BitmapImage(); image.BeginInit(); image.CacheOption = BitmapCacheOption.OnLoad;
                    image.StreamSource = stream; image.EndInit(); image.Freeze(); window.Resources[pair[1]] = image;
                }
            }
            window.Resources["MenuRule"] = window.Resources["MenuBrush"];
            string fonts = System.IO.Path.Combine(root, "game", "fonts");
            if (!Directory.Exists(fonts)) fonts = System.IO.Path.Combine(root, "fonts");
            if (preview && !Directory.Exists(fonts)) fonts = System.IO.Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "fonts");
            if (File.Exists(System.IO.Path.Combine(fonts, "MiramontePro.ttf")))
                window.FontFamily = new FontFamily(new Uri(fonts + System.IO.Path.DirectorySeparatorChar), "./#Miramonte Pro");
            Get<Button>("PrimaryButton").Click += async delegate { await Run(ready ? "launch" : "prepare"); };
            Get<Button>("RefreshButton").Click += async delegate { await Run("status"); };
            Get<Button>("RussianButton").Click += delegate { RussianMenu().IsOpen = true; };
            Get<Button>("BrowseIsoButton").Click += async delegate { await Browse(true); };
            Get<Button>("BrowseGameFolderButton").Click += async delegate { await BrowseGameFolder(); };
            Get<Button>("BrowseUpdateButton").Click += async delegate { await Browse(false); };
            Get<Button>("CancelButton").Click += delegate { Cancel(); };
            Get<Button>("MinimizeButton").Click += delegate { window.WindowState = WindowState.Minimized; };
            Get<Button>("CloseButton").Click += delegate { window.Close(); };
            Get<Button>("FolderButton").Click += delegate { OpenLocation(data); };
            Get<Button>("LogButton").Click += delegate { OpenLocation(logFile != null && File.Exists(logFile) ? logFile : data); };
            if (Managed) Get<Button>("CheckUpdatesButton").Visibility = Visibility.Collapsed;
            Get<Button>("CheckUpdatesButton").Click += async delegate { await CheckUpdates(); };
            Get<Button>("InstallUpdateButton").Click += async delegate { if (updateVersion != null) await Run("install-update"); };
            Get<Button>("ReleaseButton").Click += delegate {
                if (releaseUrl == null) return;
                try { Process.Start(new ProcessStartInfo(releaseUrl) { UseShellExecute = true }); }
                catch (System.ComponentModel.Win32Exception) { Get<TextBlock>("UpdateStatus").Text = "Could not open your browser. Try again."; }
            };
            foreach (string name in menuButtons) {
                Button button = Get<Button>(name);
                button.MouseEnter += delegate { SelectMenu(button); };
                button.GotKeyboardFocus += delegate { SelectMenu(button); };
                button.MouseLeave += delegate {
                    Button focused = Keyboard.FocusedElement as Button;
                    SelectMenu(focused != null && Array.IndexOf(menuButtons, focused.Name) >= 0 ? focused : Get<Button>("PrimaryButton"));
                };
            }
            Get<Border>("TitleBar").MouseLeftButtonDown += delegate(object sender, MouseButtonEventArgs e) {
                if (e.OriginalSource is Button || e.OriginalSource is ContentPresenter) return;
                if (e.ClickCount == 2) window.WindowState = window.WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized;
                else try { window.DragMove(); } catch (InvalidOperationException) { }
            };
            window.Closing += delegate(object sender, System.ComponentModel.CancelEventArgs e) {
                if (!busy) return;
                e.Cancel = true;
                if (closing) return;
                if (MessageBox.Show(window, Localization.Text(operation == "install-update" ? "Cancel the update and close when it has stopped safely?" : "Cancel preparation and close when it has stopped safely?"), Product,
                        MessageBoxButton.YesNo, MessageBoxImage.Question, MessageBoxResult.No) == MessageBoxResult.Yes) {
                    closing = true; Cancel();
                }
            };
            Get<CheckBox>("ReduceMotion").IsChecked = !SystemParameters.ClientAreaAnimation || SystemParameters.HighContrast;
            if (!preview) LoadPreference();
            Get<CheckBox>("ReduceMotion").Checked += delegate { Animate(); SavePreference(); };
            Get<CheckBox>("ReduceMotion").Unchecked += delegate { Animate(); SavePreference(); };
            window.Activated += delegate { if(Localization.ReadLanguage(data)) Localization.Refresh(window); Animate(); };
            window.LayoutUpdated += delegate { Localization.Refresh(window); };
            window.Deactivated += delegate { Animate(); };
            window.StateChanged += delegate { Animate(); };
            Get<Grid>("Surface").SizeChanged += delegate {
                if (NativeTitle) AlignTitle();
                window.Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(delegate {
                    SelectMenu(selectedButton ?? Get<Button>("PrimaryButton"));
                }));
            };
            Get<Canvas>("Grain").SizeChanged += delegate { DrawGrain(); };
            Get<ScrollViewer>("DetailsScroll").ScrollChanged += delegate { SelectMenu(selectedButton ?? Get<Button>("PrimaryButton"), false); };
            if (!preview) WatchTitle();
            window.Loaded += async delegate {
                if (initialized || preview) return;
                initialized = true; Animate();
                string updateError = Managed ? null : await CleanupUpdate();
                await CheckStartup(completeUpdate);
                if (updateError != null) Get<TextBlock>("UpdateStatus").Text = updateError;
                Get<Button>("PrimaryButton").Focus();
            };
            RefreshControls();
        }

        static string Field(IDictionary<string, object> row, string key, string fallback = "")
        {
            object value; return row != null && row.TryGetValue(key, out value) && value is string ? (string)value : fallback;
        }
        static bool Flag(IDictionary<string, object> row, string key)
        {
            object value; return row != null && row.TryGetValue(key, out value) && value is bool && (bool)value;
        }
        static IDictionary<string, object> ObjectField(IDictionary<string, object> row, string key)
        {
            object value; return row != null && row.TryGetValue(key, out value) ? value as IDictionary<string, object> : null;
        }
        internal static bool ProgressValue(IDictionary<string, object> row, out double value)
        {
            object raw; value = 0;
            if (row == null || !row.TryGetValue("progress", out raw) || raw == null || raw is string || raw is bool) return false;
            try { value = Convert.ToDouble(raw, CultureInfo.InvariantCulture); }
            catch (Exception ex) { if (!(ex is FormatException || ex is InvalidCastException || ex is OverflowException)) throw; return false; }
            return !Double.IsNaN(value) && !Double.IsInfinity(value) && value >= 0 && value <= 1;
        }
        internal static string Quote(string value)
        {
            var result = new StringBuilder("\""); int slashes = 0;
            foreach (char c in value) {
                if (c == '\\') { ++slashes; continue; }
                result.Append('\\', c == '"' ? slashes * 2 + 1 : slashes); result.Append(c); slashes = 0;
            }
            return result.Append('\\', slashes * 2).Append('"').ToString();
        }
        static bool RussianAction(string action) { return action == "install-russian" || action == "remove-russian"; }
        internal static ProcessStartInfo Worker(string package, string action, string isoPath, string updatePath, string cancellation, bool diagnostics = false, string pack = null)
        {
            if (action != "status" && action != "check" && action != "prepare" && action != "launch" && !RussianAction(action)) throw new ArgumentException("Unknown launcher action.");
            if (pack != null && action != "install-russian") throw new ArgumentException("Unexpected language pack.");
            string support = Directory.Exists(System.IO.Path.Combine(package, "support")) ? System.IO.Path.Combine(package, "support") : package;
            string python = System.IO.Path.Combine(support, "payload", "python", "python.exe");
            string backend = System.IO.Path.Combine(support, "payload", "setup_backend.py");
            if (!File.Exists(python) || !File.Exists(backend)) throw new IOException("Some launcher files are missing. Extract the complete Bloodier Edition package, then try again.");
            string arguments = "-B " + Quote(backend) + " --root " + Quote(package) + " " + action;
            if (!RussianAction(action)) {
                if (!String.IsNullOrEmpty(isoPath)) arguments += (Directory.Exists(isoPath) ? " --game-folder " : " --iso ") + Quote(isoPath);
                if (!String.IsNullOrEmpty(updatePath)) arguments += " --tu " + Quote(updatePath);
            }
            if (pack != null) arguments += " " + Quote("--pack=" + pack);
            if (!String.IsNullOrEmpty(cancellation)) arguments += " --cancel-file " + Quote(cancellation);
            if (action == "launch" && diagnostics) arguments += " --diagnostics";
            var info = new ProcessStartInfo(python, arguments) {
                WorkingDirectory = package, UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardOutput = true, RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8
            };
            info.EnvironmentVariables["PYTHONIOENCODING"] = "utf-8";
            info.EnvironmentVariables["PYTHONDONTWRITEBYTECODE"] = "1";
            string data = DataDirectory(package);
            if (data != package) {
                info.EnvironmentVariables["RECOMPLAUNCHER"] = "1";
                info.EnvironmentVariables["RECOMPLAUNCHER_DATA"] = data;
            } else info.EnvironmentVariables.Remove("RECOMPLAUNCHER_DATA");
            return info;
        }

        internal static string DataDirectory(string package)
        {
            // Standalone and managed copies may coexist. Never merge their user files.
            if (File.Exists(UpdatePath(package, "launcher/active.json")) ||
                File.Exists(UpdatePath(package, ".launcher/active.json")) ||
                !File.Exists(UpdatePath(package, "recompdata/launcher/active.json"))) return package;
            string storage = System.IO.Path.Combine(package, "recompdata");
            UpdatePath(storage, "game/settings.toml");
            UpdatePath(storage, "settings.toml");
            UpdatePath(storage, "launcher/russian/active.json");
            return storage;
        }

        internal static string StateDirectory(string package)
        {
            string current = System.IO.Path.Combine(package, "launcher"), legacy = System.IO.Path.Combine(package, ".launcher");
            bool hasCurrent = StateExists(current), hasLegacy = StateExists(legacy);
            if (hasCurrent && hasLegacy)
                throw new IOException("Both launcher and .launcher folders exist. Keep one installation state folder before continuing.");
            string path = hasLegacy ? legacy : current;
            if ((hasCurrent || hasLegacy) && ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0 || !Directory.Exists(path)))
                throw new IOException("The launcher's working folder is redirected. Extract the package into a regular folder.");
            return path;
        }
        static bool StateExists(string path)
        {
            try { File.GetAttributes(path); return true; }
            catch (FileNotFoundException) { return false; }
            catch (DirectoryNotFoundException) { return false; }
        }
        string PrivateDirectory()
        {
            if (DataDirectory(root) != data) throw new IOException("Installation changed. Reopen the launcher.");
            string path = StateDirectory(data);
            Directory.CreateDirectory(path); return path;
        }
        void StartLog(bool quiet)
        {
            logBytes = 0;
            // Keep the last useful View log target through successful checks and normal Play.
            pendingLog = quiet ? new StringBuilder() : null;
            if (quiet) return;
            logFile = null;
            string folder = PrivateDirectory();
            string path = System.IO.Path.Combine(folder, "launcher-" + DateTime.UtcNow.ToString("yyyyMMdd-HHmmss-fffffff") + ".log");
            using (var stream = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.Read)) { }
            logFile = path;
        }
        void Log(string line)
        {
            if (preview || (pendingLog == null && logFile == null)) return;
            lock (logLock) {
                if (logBytes >= 4 * 1024 * 1024) return;
                string entry = line.Substring(0, Math.Min(line.Length, 65536)) + Environment.NewLine;
                try {
                    if (pendingLog != null) pendingLog.Append(entry);
                    else File.AppendAllText(logFile, entry, Encoding.UTF8);
                    logBytes += Encoding.UTF8.GetByteCount(entry);
                }
                catch (IOException) { } catch (UnauthorizedAccessException) { }
            }
        }
        void FinishLog()
        {
            var pending = pendingLog;
            pendingLog = null;
            if (pending == null || error == null) return;
            try {
                StartLog(false);
                File.AppendAllText(logFile, pending.ToString(), Encoding.UTF8);
            } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }
        void LoadPreference()
        {
            try {
                string folder = StateDirectory(data), path = System.IO.Path.Combine(folder, "ui.json");
                if (!Directory.Exists(folder) || (File.GetAttributes(folder) & FileAttributes.ReparsePoint) != 0 || !File.Exists(path) ||
                    (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0 || new FileInfo(path).Length > 4096) return;
                var row = json.Deserialize<Dictionary<string, object>>(File.ReadAllText(path));
                object value;
                if (row != null && row.TryGetValue("reduce_motion", out value) && value is bool)
                    Get<CheckBox>("ReduceMotion").IsChecked = (bool)value || !SystemParameters.ClientAreaAnimation || SystemParameters.HighContrast;
            } catch (IOException) { } catch (UnauthorizedAccessException) { } catch (ArgumentException) { } catch (InvalidOperationException) { }
        }
        void SavePreference()
        {
            if (preview) return;
            string temporary = null;
            try {
                string folder = PrivateDirectory(), path = System.IO.Path.Combine(folder, "ui.json");
                if (File.Exists(path) && (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0) return;
                temporary = System.IO.Path.Combine(folder, "ui-" + Guid.NewGuid().ToString("N") + ".tmp");
                File.WriteAllText(temporary, json.Serialize(new { reduce_motion = Get<CheckBox>("ReduceMotion").IsChecked == true }));
                if (File.Exists(path)) File.Replace(temporary, path, null); else File.Move(temporary, path);
            } catch (IOException) { } catch (UnauthorizedAccessException) { }
            finally { if (temporary != null) try { File.Delete(temporary); } catch (IOException) { } catch (UnauthorizedAccessException) { } }
        }

        async Task Browse(bool disc)
        {
            if (busy) return;
            var dialog = new OpenFileDialog {
                Title = Localization.Text(disc ? "Choose your Condemned 2 Xbox 360 ISO" : "Choose your Condemned 2 title update"),
                Filter = disc ? "Xbox 360 disc image (*.iso)|*.iso|All files (*.*)|*.*" : "Title update package|*.*",
                CheckFileExists = true, Multiselect = false
            };
            if (dialog.ShowDialog(window) != true) return;
            if (disc) titleSource = iso = dialog.FileName; else update = dialog.FileName;
            ready = false; await Run("status");
        }
        sealed class DialogOwner : System.Windows.Forms.IWin32Window
        {
            public IntPtr Handle { get; private set; }
            public DialogOwner(Window owner) { Handle = new System.Windows.Interop.WindowInteropHelper(owner).Handle; }
        }
        async Task BrowseGameFolder()
        {
            if (busy) return;
            using (var dialog = new System.Windows.Forms.FolderBrowserDialog {
                Description = Localization.Text("Choose the extracted folder containing default.xex."),
                ShowNewFolderButton = false,
                SelectedPath = Directory.Exists(iso) ? iso : data
            }) {
                if (dialog.ShowDialog(new DialogOwner(window)) != System.Windows.Forms.DialogResult.OK) return;
                titleSource = iso = dialog.SelectedPath;
            }
            ready = false; await Run("status");
        }
        internal ContextMenu RussianMenu()
        {
            var menu = new ContextMenu { PlacementTarget = Get<Button>("RussianButton"),
                Placement = System.Windows.Controls.Primitives.PlacementMode.Bottom };
            var download = new MenuItem { Header = Localization.Text("Download and install") };
            var local = new MenuItem { Header = Localization.Text("Install from local ZIP…") };
            var remove = new MenuItem { Header = Localization.Text("Remove") };
            download.Click += async delegate { await Run("install-russian"); };
            local.Click += async delegate {
                var dialog = new OpenFileDialog { Title = Localization.Text("Choose the Russian language ZIP"),
                    Filter = "ZIP (*.zip)|*.zip", CheckFileExists = true, Multiselect = false };
                if (dialog.ShowDialog(window) == true) await Run("install-russian", dialog.FileName);
            };
            remove.Click += async delegate { await Run("remove-russian"); };
            menu.Items.Add(download); menu.Items.Add(local); menu.Items.Add(remove);
            return menu;
        }
        void OpenLocation(string path)
        {
            try { Process.Start(new ProcessStartInfo(path) { UseShellExecute = true }); }
            catch (Exception ex) { if (!(ex is IOException || ex is UnauthorizedAccessException || ex is System.ComponentModel.Win32Exception)) throw; Fail("Could not open that location. " + ex.Message); }
        }
        internal static ProcessStartInfo UpdateWorker(string package)
        {
            var info = Worker(package, "status", null, null, null);
            string support = Directory.Exists(System.IO.Path.Combine(package, "support")) ? System.IO.Path.Combine(package, "support") : package;
            string script = System.IO.Path.Combine(support, "payload", "release_updates.py");
            if (!File.Exists(script)) throw new IOException("The update checker is missing. Extract the complete package again.");
            info.Arguments = "-I -S -B " + Quote(script);
            return info;
        }
        internal static ProcessStartInfo InstallWorker(string package, string version, string cancellation)
        {
            if (version == null || !System.Text.RegularExpressions.Regex.IsMatch(version, @"\A[0-9]{1,6}\.[0-9]{1,6}(\.[0-9]{1,6})?\z"))
                throw new IOException("Check for updates again before installing.");
            var info = Worker(package, "status", null, null, cancellation);
            string script = System.IO.Path.Combine(package, "support", "payload", "release_install.py");
            if (!File.Exists(script)) throw new IOException("The update installer is missing. Extract the complete package again.");
            info.Arguments = "-I -S -B " + Quote(script) + " --root " + Quote(package) + " prepare --version " + Quote(version) +
                " --launcher-pid " + Process.GetCurrentProcess().Id.ToString(CultureInfo.InvariantCulture) + " --cancel-file " + Quote(cancellation);
            return info;
        }
        internal static Dictionary<string, object> ReadUpdateResult(ProcessStartInfo start, int timeout = 15000)
        {
            using (var process = new Process { StartInfo = start }) {
                process.Start();
                string result = null; bool malformed = false;
                Task output = Task.Run(delegate { Lines(process.StandardOutput, delegate(string line) {
                    if (String.IsNullOrWhiteSpace(line)) return;
                    if (result != null) malformed = true; else result = line;
                }, delegate { malformed = true; }); });
                Task errors = Task.Run(delegate { Lines(process.StandardError, delegate(string line) {}, delegate {}); });
                if (!process.WaitForExit(timeout)) { process.Kill(); process.WaitForExit(); malformed = true; }
                Task.WaitAll(output, errors);
                if (malformed || process.ExitCode != 0 || result == null) throw new IOException("The update check did not finish. Try again.");
                return new JavaScriptSerializer { MaxJsonLength = 65536, RecursionLimit = 8 }.Deserialize<Dictionary<string, object>>(result);
            }
        }
        internal static string UpdatePath(string package, string relative)
        {
            string path = System.IO.Path.GetFullPath(package);
            foreach (string part in ("/" + relative).Split('/')) {
                if (part.Length != 0) path = System.IO.Path.Combine(path, part);
                try {
                    if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
                        throw new IOException("The update recovery folder is redirected. Restore the complete package before continuing.");
                } catch (FileNotFoundException) { } catch (DirectoryNotFoundException) { }
            }
            return path;
        }
        static Dictionary<string, object> UpdateJson(string path, int limit)
        {
            if (new FileInfo(path).Length > limit) throw new IOException("The update recovery record is too large.");
            return new JavaScriptSerializer { MaxJsonLength = limit, RecursionLimit = 16 }.Deserialize<Dictionary<string, object>>(File.ReadAllText(path));
        }
        internal static bool RecoverUpdate(string package)
        {
            string journal = UpdatePath(package, "launcher/update/transaction.json");
            if (!File.Exists(journal)) return false;
            string token = Field(UpdateJson(journal, 8 * 1024 * 1024), "token");
            if (String.IsNullOrEmpty(token)) throw new IOException("The update recovery record is invalid.");
            string python = UpdatePath(package, "launcher/update/runner/python/python.exe");
            string script = UpdatePath(package, "launcher/update/runner/release_install.py");
            if (!File.Exists(python) || !File.Exists(script)) throw new IOException("Update recovery files are missing. Restore the complete package before continuing.");
            string readyFile = UpdatePath(package, "launcher/update/worker-ready.json");
            var start = new ProcessStartInfo(python, "-I -S -B " + Quote(script) + " --root " + Quote(package) +
                " recover --launcher-pid " + Process.GetCurrentProcess().Id.ToString(CultureInfo.InvariantCulture) + " --restart") {
                WorkingDirectory = package, UseShellExecute = false, CreateNoWindow = true
            };
            using (var process = Process.Start(start)) {
                var watch = Stopwatch.StartNew();
                while (watch.Elapsed.TotalSeconds < 15 && !process.HasExited) {
                    if (File.Exists(readyFile)) {
                        var row = UpdateJson(readyFile, 4096); object pid;
                        if (row != null && row.TryGetValue("pid", out pid) && pid is int && (int)pid == process.Id && Field(row, "token") == token && !process.HasExited)
                            return true;
                    }
                    Thread.Sleep(50);
                }
            }
            throw new IOException("The update recovery helper could not start. Restart the launcher or restore the complete package.");
        }
        async Task<string> CleanupUpdate()
        {
            string message = null;
            checkingUpdates = true; RefreshControls();
            try {
                string errorFile = UpdatePath(root, "launcher/update/last-error.json");
                if (File.Exists(errorFile)) {
                    message = Field(UpdateJson(errorFile, 65536), "message", "The previous update did not finish.");
                    if (message.Length > 500) message = message.Substring(0, 500);
                }
                if (Directory.Exists(UpdatePath(root, "launcher/update"))) {
                    var start = Worker(root, "status", null, null, null);
                    start.Arguments = "-I -S -B " + Quote(UpdatePath(root, "support/payload/release_install.py")) + " --root " + Quote(root) + " cleanup";
                    var result = await Task.Run(delegate { return ReadUpdateResult(start, 120000); });
                    if (!Flag(result, "ok")) message = Field(result, "message", "Update cleanup will be retried next time.");
                }
            } catch (Exception ex) {
                if (!(ex is IOException || ex is UnauthorizedAccessException || ex is ArgumentException || ex is InvalidOperationException || ex is System.ComponentModel.Win32Exception)) throw;
                message = "Update cleanup needs attention. " + ex.Message;
            } finally { checkingUpdates = false; RefreshControls(); }
            return message;
        }
        internal void ApplyUpdateResult(IDictionary<string, object> row)
        {
            if (Managed) return;
            releaseUrl = null; updateVersion = null;
            string message = Field(row, "message", "Could not check for updates. Try again.");
            if (message.Length > 200) message = "Could not check for updates. Try again.";
            if (Flag(row, "ok") && Flag(row, "available")) {
                string url = Field(row, "url");
                string prefix = ReleasePage + "/tag/";
                if (url.StartsWith(prefix, StringComparison.Ordinal) && System.Text.RegularExpressions.Regex.IsMatch(url.Substring(prefix.Length), @"\Av?[0-9]{1,6}\.[0-9]{1,6}(\.[0-9]{1,6})?\z")) releaseUrl = url;
                else message = "Could not verify the release link. Try again.";
                string version = Field(row, "latest");
                if (releaseUrl != null && Flag(row, "installable") &&
                    (releaseUrl == prefix + version || releaseUrl == prefix + "v" + version)) updateVersion = version;
            }
            Get<TextBlock>("UpdateStatus").Text = message;
            Get<Button>("ReleaseButton").Visibility = releaseUrl == null ? Visibility.Collapsed : Visibility.Visible;
            Get<Button>("InstallUpdateButton").Visibility = updateVersion == null ? Visibility.Collapsed : Visibility.Visible;
            RefreshControls();
        }
        internal async Task CheckUpdates()
        {
            if (Managed || checkingUpdates || busy || preview) return;
            checkingUpdates = true; releaseUrl = null; updateVersion = null;
            RefreshControls();
            Get<Button>("ReleaseButton").Visibility = Visibility.Collapsed;
            Get<Button>("InstallUpdateButton").Visibility = Visibility.Collapsed;
            Get<TextBlock>("UpdateStatus").Text = "Version 0.5.1 — checking GitHub releases…";
            try { ApplyUpdateResult(await Task.Run(delegate { return ReadUpdateResult(UpdateWorker(root)); })); }
            catch (Exception ex) {
                if (!(ex is IOException || ex is UnauthorizedAccessException || ex is System.ComponentModel.Win32Exception || ex is InvalidOperationException || ex is ArgumentException)) throw;
                Get<TextBlock>("UpdateStatus").Text = "Could not check for updates. Check your connection and try again.";
            } finally { checkingUpdates = false; RefreshControls(); }
        }
        void Cancel()
        {
            if (!busy || cancelRequested || cancelFile == null) return;
            try {
                using (var stream = new FileStream(cancelFile, FileMode.CreateNew, FileAccess.Write, FileShare.Read)) { }
                cancelRequested = true;
                Get<TextBlock>("ProgressMessage").Text = "Cancelling safely. Please keep the launcher open…";
                Get<Button>("CancelButton").IsEnabled = false;
            } catch (IOException ex) { closing = false; Fail("Could not request cancellation. " + ex.Message); }
              catch (UnauthorizedAccessException ex) { closing = false; Fail("Could not request cancellation. " + ex.Message); }
        }
        // Drain both pipes even after a malformed line, so a child cannot become
        // stuck writing output while cancellation completes.
        internal static void Lines(TextReader reader, Action<string> receive, Action overflow)
        {
            var line = new StringBuilder(); var buffer = new char[2048]; bool tooLong = false; int count;
            while ((count = reader.Read(buffer, 0, buffer.Length)) != 0) {
                for (int i = 0; i < count; ++i) {
                    if (buffer[i] == '\n') {
                        if (tooLong) overflow(); else receive(line.ToString().TrimEnd('\r'));
                        line.Clear(); tooLong = false;
                    } else if (line.Length < 65536) line.Append(buffer[i]); else tooLong = true;
                }
            }
            if (tooLong) overflow(); else if (line.Length != 0) receive(line.ToString().TrimEnd('\r'));
        }
        internal async Task CheckStartup(bool completeUpdate)
        {
            await Run("status");
            if (completeUpdate && !Managed && !ready && error == null && !closing && !cancelRequested)
                await Run("prepare");
        }

        internal async Task Run(string action, string pack = null)
        {
            bool russian = RussianAction(action);
            if (busy || checkingUpdates || preview || (russian && !ready) || (Managed && action == "install-update")) return;
            bool previousReady = ready;
            busy = true; ready = false; cancelRequested = false; closing = false; operation = action; error = null;
            Get<Border>("ErrorPanel").Visibility = Visibility.Collapsed;
            Get<TextBlock>("Heading").Text = action == "install-update" ? "Updating your game." : action == "launch" ? "Returning to the scene." : action == "status" ? "Checking your case file." : "Preparing your game.";
            Get<TextBlock>("Description").Text = action == "install-update" ? "Downloading and verifying the update. The launcher will restart to finish installation." : action == "prepare" ? "Your disc image and update stay in assets. Preparation can be cancelled safely." : "Checking the files in this portable folder.";
            Get<TextBlock>("StageLabel").Text = "CHECKING FILES";
            Get<TextBlock>("ProgressMessage").Text = "Checking your files…";
            if (russian) {
                Get<TextBlock>("Heading").Text = action == "install-russian" ? "Installing Russian translation…" : "Removing Russian translation…";
                Get<TextBlock>("StageLabel").Text = Get<Button>("RussianButton").Content.ToString();
            }
            Get<TextBlock>("ProgressLabel").Text = ""; Get<ProgressBar>("Progress").IsIndeterminate = true;
            RefreshControls();
            Dictionary<string, object> result = null; string protocolError = null; int exitCode = -1;
            try {
                bool diagnostics = action == "launch" && Get<CheckBox>("DiagnosticRun").IsChecked == true;
                StartLog(action == "status" || action == "check" || (action == "launch" && !diagnostics));
                cancelFile = System.IO.Path.Combine(PrivateDirectory(), "cancel-" + Guid.NewGuid().ToString("N"));
                var start = action == "install-update" ? InstallWorker(root, updateVersion, cancelFile) : Worker(root, action, iso, update, cancelFile, diagnostics, pack);
                using (var process = new Process { StartInfo = start }) {
                    Log("Action: " + action + " / " + DateTime.UtcNow.ToString("O"));
                    process.Start();
                    if (diagnostics) Get<CheckBox>("DiagnosticRun").IsChecked = false;
                    Action malformed = delegate { if (protocolError == null) protocolError = "The preparation service returned an unreadable response. View the log, then try again."; };
                    Task output = Task.Run(delegate {
                        var parser = new JavaScriptSerializer { MaxJsonLength = 65536, RecursionLimit = 16 };
                        Lines(process.StandardOutput, delegate(string line) {
                            Log(line); if (String.IsNullOrWhiteSpace(line)) return;
                            Dictionary<string, object> row;
                            try { row = parser.Deserialize<Dictionary<string, object>>(line); }
                            catch (ArgumentException) { malformed(); return; }
                            catch (InvalidOperationException) { malformed(); return; }
                            if (row == null) { malformed(); return; }
                            string kind = Field(row, "event");
                            if (result != null) { malformed(); return; }
                            if (kind == "result") result = row;
                            else if (kind != "status" && kind != "progress" && kind != "log" && kind != "error") { malformed(); return; }
                            window.Dispatcher.Invoke(new Action(delegate { ApplyEvent(row); }));
                        }, malformed);
                    });
                    Task errors = Task.Run(delegate { Lines(process.StandardError, delegate(string line) { Log("stderr: " + line); }, delegate { Log("stderr line exceeded display limit"); }); });
                    await Task.Run(delegate { process.WaitForExit(); });
                    await Task.WhenAll(output, errors); exitCode = process.ExitCode;
                }
                Log("Exit code: " + exitCode.ToString(CultureInfo.InvariantCulture));
                Finish(action, exitCode, result, protocolError);
            } catch (Exception ex) {
                if (!(ex is IOException || ex is UnauthorizedAccessException || ex is System.ComponentModel.Win32Exception || ex is InvalidOperationException)) throw;
                Log(ex.ToString()); Fail("Could not finish this step. " + ex.Message);
            } finally {
                FinishLog();
                busy = false; operation = null;
                if (russian || (action == "install-update" && !closing)) ready = previousReady;
                if (russian && Localization.ReadLanguage(data)) Localization.Refresh(window);
                if (cancelFile != null) try { File.Delete(cancelFile); } catch (IOException) { } catch (UnauthorizedAccessException) { }
                cancelFile = null; RefreshControls();
                if (closing) window.Close();
                else if (action == "status" || action == "prepare") RequestTitle(true);
            }
        }

        internal void ApplyEvent(IDictionary<string, object> row)
        {
            string kind = Field(row, "event"), message = Field(row, "message");
            if (kind == "status") {
                Source(ObjectField(row, "iso"), true); Source(ObjectField(row, "tu"), false);
                if (!String.IsNullOrEmpty(message)) Get<TextBlock>("Description").Text = message;
            }
            if (kind == "progress") {
                string phase = Field(row, "phase");
                if (!RussianAction(operation)) Get<TextBlock>("StageLabel").Text = StageName(phase);
                double progress;
                bool measured = ProgressValue(row, out progress);
                Get<ProgressBar>("Progress").IsIndeterminate = !measured;
                Get<ProgressBar>("Progress").Value = measured ? progress * 100 : 0;
                Get<TextBlock>("ProgressLabel").Text = measured ? (progress * 100).ToString("0", CultureInfo.InvariantCulture) + "%" : "";
                if (!String.IsNullOrEmpty(message) && !cancelRequested) Get<TextBlock>("ProgressMessage").Text = message;
            }
            if (kind == "error" && !String.IsNullOrEmpty(message)) Fail(message);
        }
        void Source(IDictionary<string, object> row, bool disc)
        {
            if (row == null) return;
            string path = Field(row, "path"), message = Field(row, "message");
            if (!String.IsNullOrEmpty(path)) { if (disc) iso = path; else update = path; }
            var label = Get<TextBlock>(disc ? "IsoName" : "UpdateName");
            label.Text = String.IsNullOrEmpty(path) ? "Not found" : Field(row, "kind") == "folder" ? "Folder selected" : "File selected";
            Get<TextBlock>(disc ? "IsoDetail" : "UpdateDetail").Text = String.IsNullOrEmpty(message) ?
                (Flag(row, "valid") ? "Located" : "Choose a supported file") : message;
        }
        internal void Finish(string action, int exitCode, IDictionary<string, object> result, string protocolError)
        {
            bool cancelled = result != null && Flag(result, "cancelled");
            if (cancelled) {
                cancelRequested = true;
                ready = false; error = null; Get<Border>("ErrorPanel").Visibility = Visibility.Collapsed;
                Get<TextBlock>("Heading").Text = action == "install-update" ? "Update cancelled." : "Preparation cancelled.";
                Get<TextBlock>("Description").Text = Field(result, "message", "Choose Prepare to try again, or Refresh to check your current installation.");
                return;
            }
            if (protocolError != null || result == null || exitCode != 0 || !Flag(result, "ok")) {
                Fail(protocolError ?? Field(result, "message", error ?? "This step stopped before it finished. View the log, then try again.")); return;
            }
            if (action == "install-update") {
                if (!Flag(result, "handoff")) { Fail("The update could not start safely. Try installing again."); return; }
                Get<TextBlock>("Heading").Text = "Restarting to install the update.";
                closing = true; return;
            }
            ready = Flag(result, "ready"); error = null; Get<Border>("ErrorPanel").Visibility = Visibility.Collapsed;
            Get<TextBlock>("Heading").Text = ready ? "Ready to return." : "Prepare your case file.";
            Get<TextBlock>("Description").Text = Field(result, "message", ready ? "Your copy is prepared. The scene is waiting." : "Choose your disc image and title update to begin.");
            if (action == "launch" && !preview) window.WindowState = WindowState.Minimized;
        }
        void Fail(string message)
        {
            ready = false; error = message;
            Get<TextBlock>("ErrorMessage").Text = message;
            Get<Border>("ErrorPanel").Visibility = Visibility.Visible;
            Get<TextBlock>("Heading").Text = "A lead needs attention.";
            Get<TextBlock>("Description").Text = RussianAction(operation) ? "Russian translation could not be changed." : "Your source files are safe. Resolve the issue below, then try again.";
            Get<ScrollViewer>("DetailsScroll").ScrollToTop();
            if (!busy) RefreshControls();
        }
        internal static string StageName(string phase)
        {
            switch (phase) {
                case "check": case "checking": case "validate": case "validating": case "status": return "CHECKING FILES";
                case "import": case "importing": case "copy": return "COPYING YOUR FILES";
                case "extract": case "extracting": return "EXTRACTING GAME DATA";
                case "update": case "updating": case "patch": return "APPLYING TITLE UPDATE";
                case "shaders": case "prepare_code": case "graphics": return "PREPARING GRAPHICS";
                case "runtime": case "compiling": return "PREPARING GAME CODE";
                case "verify": case "verifying": return "VERIFYING PREPARED FILES";
                case "commit": case "activate": return "FINISHING PREPARATION";
                case "launch": return "STARTING GAME";
                case "download": case "downloading": return "DOWNLOADING UPDATE";
                case "unpack": case "staging": return "UNPACKING UPDATE";
                case "handoff": return "RESTARTING LAUNCHER";
                case "backup": return "BACKING UP PACKAGE FILES";
                case "install": return "INSTALLING UPDATE";
                default: return "PREPARING GAME";
            }
        }
        void RefreshControls()
        {
            foreach (string name in new[] { "PrimaryButton", "RefreshButton", "BrowseIsoButton", "BrowseGameFolderButton", "BrowseUpdateButton", "CheckUpdatesButton", "InstallUpdateButton" }) Get<Button>(name).IsEnabled = !busy && !checkingUpdates;
            Get<Button>("ReleaseButton").IsEnabled = !busy;
            Get<Button>("RussianButton").IsEnabled = ready && !busy && !checkingUpdates;
            Get<CheckBox>("DiagnosticRun").IsEnabled = !busy;
            Get<Button>("CancelButton").Visibility = busy ? Visibility.Visible : Visibility.Collapsed;
            Get<Button>("CancelButton").IsEnabled = busy && !cancelRequested;
            Get<Border>("ProgressPanel").Visibility = busy ? Visibility.Visible : Visibility.Collapsed;
            Get<Button>("PrimaryButton").Content = busy ? (operation == "install-update" ? "Updating…" : operation == "launch" ? "Starting game…" : "Preparing…") : ready ? "Play" : error == null ? "Prepare game" : "Try again";
            AutomationProperties.SetName(Get<Button>("PrimaryButton"), ready ? "Play Condemned 2" : "Prepare game");
            Get<TextBlock>("StatusLabel").Text = busy ? "IN PROGRESS" : error != null ? "ATTENTION" : ready ? "READY" : "NOT PREPARED";
            bool community = ready && !busy && File.Exists(System.IO.Path.Combine(root, "support", "payload", "multiplayer", "start.py"));
            const string communityHint = "Select Multiplayer in game, then press Home or F10 to sign in through the Guide. The relay sees your IP and gamertag.";
            Get<TextBlock>("ActionHint").Text = busy ? "Progress is reported by the current preparation stage." : community ? communityHint : ready ? "Launches your prepared copy." : "Prepared files stay in this portable folder.";
            AutomationProperties.SetHelpText(Get<Button>("PrimaryButton"), community ? communityHint : "");
            if (NativeTitle) TitleHints();
            Animate();
        }

        void DrawGrain()
        {
            var canvas = Get<Canvas>("Grain"); canvas.Children.Clear();
            double width = canvas.ActualWidth, height = canvas.ActualHeight;
            var random = new Random(202);
            for (double y = 2; y < height; y += 5) {
                var line = new Line { X1 = 0, X2 = width, Y1 = y, Y2 = y, Stroke = Brushes.Black, StrokeThickness = random.Next(1, 3), IsHitTestVisible = false };
                canvas.Children.Add(line);
            }
        }
        void Animate()
        {
            bool animate = !NativeTitle && MotionAllowed();
            Get<Rectangle>("CoverLight").BeginAnimation(UIElement.OpacityProperty, animate ? new DoubleAnimation(0.015, 0.075, TimeSpan.FromSeconds(12)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever } : null);
            Get<Canvas>("Grain").BeginAnimation(UIElement.OpacityProperty, animate ? new DoubleAnimation(0.09, 0.16, TimeSpan.FromSeconds(7)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever } : null);
            SelectMenu(selectedButton ?? Get<Button>("PrimaryButton"));
        }
        bool MotionAllowed()
        {
            return (preview ? previewMotion : window.IsActive) && window.WindowState != WindowState.Minimized &&
                Get<CheckBox>("ReduceMotion").IsChecked != true && SystemParameters.ClientAreaAnimation && !SystemParameters.HighContrast;
        }
        void SelectMenu(Button selected, bool animatePosition = true)
        {
            if (selected.Visibility != Visibility.Visible) selected = Get<Button>("PrimaryButton");
            bool changed = selectedButton != selected;
            selectedButton = selected; bool motion = MotionAllowed();
            foreach (string name in menuButtons) {
                var button = Get<Button>(name); button.ApplyTemplate();
                var brush = button.Template.FindName("Blood", button) as Image;
                if (brush == null) continue;
                if (NativeTitle && button.Template.FindName("Underline", button) != null)
                    TitleSelection(button, brush, button == selected, motion, changed);
                double before = brush.Opacity, target = button == selected ? 0.85 : 0;
                brush.BeginAnimation(UIElement.OpacityProperty, null); brush.Opacity = target;
                if (motion && Math.Abs(before-target)>0.001)
                    brush.BeginAnimation(UIElement.OpacityProperty, new DoubleAnimation(before, target, TimeSpan.FromSeconds(0.28)));
            }
            if (selected.ActualHeight <= 0 || selected.ActualWidth <= 0) return;
            var primary = Get<Button>("PrimaryButton");
            var markerRow = selected.Name == "FolderButton" || selected.Name == "LogButton" ? primary : selected;
            Point point = markerRow.TranslatePoint(new Point(0,0), Get<Grid>("Surface"));
            double x = primary.TranslatePoint(new Point(0,0), Get<Grid>("Surface")).X - 11;
            double y = point.Y + (markerRow.ActualHeight-Get<Image>("SelectionMarker").Height)/2;
            var scroll = Get<ScrollViewer>("DetailsScroll");
            var layer = Get<Grid>("SelectionLayer");
            // Clip the stationary layer so the animated target cannot cross the viewport.
            if (scroll.IsAncestorOf(markerRow)) {
                double top = scroll.TranslatePoint(new Point(0,0), Get<Grid>("Surface")).Y;
                layer.Clip = new RectangleGeometry(new Rect(0,top,Get<Grid>("Surface").ActualWidth,scroll.ActualHeight));
            } else layer.Clip = null;
            var position = (TranslateTransform)window.FindName("SelectionPosition");
            double fromY = position.Y;
            position.BeginAnimation(TranslateTransform.XProperty, null); position.BeginAnimation(TranslateTransform.YProperty, null);
            position.X = x; position.Y = y;
            if (motion && animatePosition) {
                position.BeginAnimation(TranslateTransform.YProperty, new DoubleAnimation(fromY,y,TimeSpan.FromSeconds(0.22)) { EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut } });
            }
        }
        internal void PreviewMotion(bool enabled)
        {
            if (!preview) throw new InvalidOperationException("Animation capture is a preview action.");
            previewMotion = enabled; Animate();
        }
        internal void PreviewSelection(string name)
        {
            if (!preview || Array.IndexOf(menuButtons,name)<0) throw new InvalidOperationException("Invalid preview selection.");
            SelectMenu(Get<Button>(name));
        }

        internal void PreviewState(string state)
        {
            if (!preview) throw new InvalidOperationException("Preview is not an installation action.");
            ApplyEvent(new Dictionary<string, object> { { "event", "status" },
                { "iso", new Dictionary<string, object> { {"path",@"assets\Condemned 2.iso"},{"valid",true},{"message","Disc image located"} } },
                { "tu", new Dictionary<string, object> { {"path",@"assets\TU_Condemned2"},{"valid",true},{"message","Title update located"} } } });
            busy = state == "preparing"; operation = busy ? "prepare" : null;
            if (busy) {
                Get<TextBlock>("Heading").Text = "Preparing your game.";
                Get<TextBlock>("Description").Text = "Your disc image and update stay in assets. Preparation can be cancelled safely.";
                ApplyEvent(new Dictionary<string, object> { {"event","progress"},{"phase","shaders"},{"progress",0.42},{"message","Preparing graphics — 420 of 1,000 files"} });
            } else if (state == "error") Finish("prepare", 1, new Dictionary<string, object> { {"ok",false},{"message","The title update does not match this disc image. Choose the matching update, then try again."} }, null);
            else Finish("status", 0, new Dictionary<string, object> { {"ok",true},{"ready",state=="ready"},{"message",state=="ready"?"Your copy is prepared. The scene is waiting.":"Your files were found in assets. Prepare them once to begin."} }, null);
            RefreshControls();
        }
        public void RenderSnapshot(string path, string state, int width = 1120, int height = 760)
        {
            PreviewState(state);
            RenderCurrentSnapshot(path, width, height);
        }
        internal void RenderCurrentSnapshot(string path, int width = 1120, int height = 760)
        {
            if (snapshotSurface == null) {
                snapshotSurface = (FrameworkElement)window.Content; window.Content = null;
                snapshotSurface.Resources = window.Resources;
                snapshotSurface.SetValue(System.Windows.Documents.TextElement.ForegroundProperty, window.Foreground);
                snapshotSurface.SetValue(System.Windows.Documents.TextElement.FontFamilyProperty, window.FontFamily);
            }
            var content = snapshotSurface;
            content.Measure(new Size(width, height)); content.Arrange(new Rect(0, 0, width, height)); content.UpdateLayout();
            if (!previewMotion) SelectMenu(selectedButton ?? Get<Button>("PrimaryButton"));
            var image = new RenderTargetBitmap(width, height, 96, 96, PixelFormats.Pbgra32); image.Render(content);
            var encoder = new PngBitmapEncoder(); encoder.Frames.Add(BitmapFrame.Create(image));
            using (var file = new FileStream(path, FileMode.Create, FileAccess.Write)) encoder.Save(file);
        }

        [STAThread]
        public static int Main(string[] args)
        {
            try {
                var app = new Application();
                int snapshot = Array.IndexOf(args, "--snapshot");
                if (snapshot >= 0) {
                    if (snapshot + 1 >= args.Length) return 2;
                    int state = Array.IndexOf(args, "--preview-state");
                    new Launcher(AppDomain.CurrentDomain.BaseDirectory, true).RenderSnapshot(args[snapshot + 1], state >= 0 && state + 1 < args.Length ? args[state + 1] : "fresh");
                    return 0;
                }
                string package = AppDomain.CurrentDomain.BaseDirectory;
                string identity;
                using (var hash = SHA256.Create()) identity = BitConverter.ToString(hash.ComputeHash(Encoding.UTF8.GetBytes(System.IO.Path.GetFullPath(package).ToUpperInvariant()))).Replace("-", "");
                using (var mutex = new Mutex(false, "Local\\Condemned2Launcher-" + identity)) {
                    bool held;
                    try { held = mutex.WaitOne(0); } catch (AbandonedMutexException) { held = true; }
                    if (!held) { MessageBox.Show("This launcher's folder is already open.", Product); return 0; }
                    try {
                        if (RecoverUpdate(package)) return 0;
                        return app.Run(new Launcher(package, false, Array.IndexOf(args, "--complete-update") >= 0).Window);
                    } finally { mutex.ReleaseMutex(); }
                }
            } catch (Exception ex) {
                if (Array.IndexOf(args, "--snapshot") >= 0) Console.Error.WriteLine(ex);
                else MessageBox.Show(ex.Message, Product, MessageBoxButton.OK, MessageBoxImage.Error);
                return 1;
            }
        }
    }
}
