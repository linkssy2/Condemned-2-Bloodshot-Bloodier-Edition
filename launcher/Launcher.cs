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
[assembly: AssemblyVersion("0.2.0.0")]

namespace Condemned2
{
    public sealed class Launcher
    {
        const string Product = "Condemned 2 Bloodshot: Bloodier Edition";
        internal const string ReleasePage = "https://github.com/linkssy2/Condemned-2-Bloodshot-Bloodier-Edition/releases";
        readonly Window window;
        readonly string root;
        readonly bool preview;
        readonly JavaScriptSerializer json = new JavaScriptSerializer { MaxJsonLength = 65536, RecursionLimit = 16 };
        readonly object logLock = new object();
        string iso, update, cancelFile, logFile, operation, error;
        bool ready, busy, cancelRequested, closing, initialized;
        bool checkingUpdates;
        string releaseUrl;
        long logBytes;
        bool previewMotion;
        Button selectedButton;
        FrameworkElement snapshotSurface;
        readonly string[] menuButtons = { "PrimaryButton", "BrowseIsoButton", "BrowseUpdateButton", "RefreshButton", "CancelButton", "CheckUpdatesButton", "ReleaseButton", "FolderButton", "LogButton" };

        public Window Window { get { return window; } }
        T Get<T>(string name) where T : FrameworkElement { return (T)window.FindName(name); }
        internal bool Ready { get { return ready; } }
        internal bool Busy { get { return busy; } }

        public Launcher(string package, bool isPreview = false)
        {
            root = System.IO.Path.GetFullPath(package);
            preview = isPreview;
            using (Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Condemned2.MainWindow.xaml")) {
                if (stream == null) throw new IOException("The launcher interface is missing. Extract the complete package again.");
                window = (Window)XamlReader.Load(stream);
            }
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
            Get<Button>("BrowseIsoButton").Click += async delegate { await Browse(true); };
            Get<Button>("BrowseUpdateButton").Click += async delegate { await Browse(false); };
            Get<Button>("CancelButton").Click += delegate { Cancel(); };
            Get<Button>("MinimizeButton").Click += delegate { window.WindowState = WindowState.Minimized; };
            Get<Button>("CloseButton").Click += delegate { window.Close(); };
            Get<Button>("FolderButton").Click += delegate { OpenLocation(root); };
            Get<Button>("LogButton").Click += delegate { OpenLocation(logFile != null && File.Exists(logFile) ? logFile : root); };
            Get<Button>("CheckUpdatesButton").Click += async delegate { await CheckUpdates(); };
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
                if (MessageBox.Show(window, "Cancel preparation and close when it has stopped safely?", Product,
                        MessageBoxButton.YesNo, MessageBoxImage.Question, MessageBoxResult.No) == MessageBoxResult.Yes) {
                    closing = true; Cancel();
                }
            };
            Get<CheckBox>("ReduceMotion").IsChecked = !SystemParameters.ClientAreaAnimation || SystemParameters.HighContrast;
            if (!preview) LoadPreference();
            Get<CheckBox>("ReduceMotion").Checked += delegate { Animate(); SavePreference(); };
            Get<CheckBox>("ReduceMotion").Unchecked += delegate { Animate(); SavePreference(); };
            window.Activated += delegate { Animate(); };
            window.Deactivated += delegate { Animate(); };
            window.StateChanged += delegate { Animate(); };
            Get<Grid>("Surface").SizeChanged += delegate {
                window.Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(delegate {
                    SelectMenu(selectedButton ?? Get<Button>("PrimaryButton"));
                }));
            };
            Get<Canvas>("Grain").SizeChanged += delegate { DrawGrain(); };
            Get<ScrollViewer>("DetailsScroll").ScrollChanged += delegate { SelectMenu(selectedButton ?? Get<Button>("PrimaryButton"), false); };
            window.Loaded += async delegate {
                if (initialized || preview) return;
                initialized = true; Animate(); await Run("status"); Get<Button>("PrimaryButton").Focus();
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
        internal static ProcessStartInfo Worker(string package, string action, string isoPath, string updatePath, string cancellation, bool diagnostics = false)
        {
            if (action != "status" && action != "check" && action != "prepare" && action != "launch") throw new ArgumentException("Unknown launcher action.");
            string support = Directory.Exists(System.IO.Path.Combine(package, "support")) ? System.IO.Path.Combine(package, "support") : package;
            string python = System.IO.Path.Combine(support, "payload", "python", "python.exe");
            string backend = System.IO.Path.Combine(support, "payload", "setup_backend.py");
            if (!File.Exists(python) || !File.Exists(backend)) throw new IOException("Some launcher files are missing. Extract the complete Bloodier Edition package, then try again.");
            string arguments = "-B " + Quote(backend) + " --root " + Quote(package) + " " + action;
            if (!String.IsNullOrEmpty(isoPath)) arguments += " --iso " + Quote(isoPath);
            if (!String.IsNullOrEmpty(updatePath)) arguments += " --tu " + Quote(updatePath);
            if (!String.IsNullOrEmpty(cancellation)) arguments += " --cancel-file " + Quote(cancellation);
            if (action == "launch" && diagnostics) arguments += " --diagnostics";
            var info = new ProcessStartInfo(python, arguments) {
                WorkingDirectory = package, UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardOutput = true, RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8
            };
            info.EnvironmentVariables["PYTHONIOENCODING"] = "utf-8";
            info.EnvironmentVariables["PYTHONDONTWRITEBYTECODE"] = "1";
            return info;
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
            string path = StateDirectory(root);
            Directory.CreateDirectory(path); return path;
        }
        void StartLog()
        {
            string folder = PrivateDirectory();
            logFile = System.IO.Path.Combine(folder, "launcher-" + DateTime.UtcNow.ToString("yyyyMMdd-HHmmss-fffffff") + ".log");
            using (var stream = new FileStream(logFile, FileMode.CreateNew, FileAccess.Write, FileShare.Read)) { }
            logBytes = 0;
        }
        void Log(string line)
        {
            if (preview || logFile == null) return;
            lock (logLock) {
                if (logBytes >= 4 * 1024 * 1024) return;
                string entry = line.Substring(0, Math.Min(line.Length, 65536)) + Environment.NewLine;
                try { File.AppendAllText(logFile, entry, Encoding.UTF8); logBytes += Encoding.UTF8.GetByteCount(entry); }
                catch (IOException) { } catch (UnauthorizedAccessException) { }
            }
        }
        void LoadPreference()
        {
            try {
                string folder = StateDirectory(root), path = System.IO.Path.Combine(folder, "ui.json");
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
                Title = disc ? "Choose your Condemned 2 Xbox 360 ISO" : "Choose your Condemned 2 title update",
                Filter = disc ? "Xbox 360 disc image (*.iso)|*.iso|All files (*.*)|*.*" : "Title update package|*.*",
                CheckFileExists = true, Multiselect = false
            };
            if (dialog.ShowDialog(window) != true) return;
            if (disc) iso = dialog.FileName; else update = dialog.FileName;
            ready = false; await Run("status");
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
        internal static Dictionary<string, object> ReadUpdateResult(ProcessStartInfo start)
        {
            using (var process = new Process { StartInfo = start }) {
                process.Start();
                string result = null; bool malformed = false;
                Task output = Task.Run(delegate { Lines(process.StandardOutput, delegate(string line) {
                    if (String.IsNullOrWhiteSpace(line)) return;
                    if (result != null) malformed = true; else result = line;
                }, delegate { malformed = true; }); });
                Task errors = Task.Run(delegate { Lines(process.StandardError, delegate(string line) {}, delegate {}); });
                if (!process.WaitForExit(15000)) { process.Kill(); process.WaitForExit(); malformed = true; }
                Task.WaitAll(output, errors);
                if (malformed || process.ExitCode != 0 || result == null) throw new IOException("The update check did not finish. Try again.");
                return new JavaScriptSerializer { MaxJsonLength = 65536, RecursionLimit = 8 }.Deserialize<Dictionary<string, object>>(result);
            }
        }
        internal void ApplyUpdateResult(IDictionary<string, object> row)
        {
            releaseUrl = null;
            string message = Field(row, "message", "Could not check for updates. Try again.");
            if (message.Length > 200) message = "Could not check for updates. Try again.";
            if (Flag(row, "ok") && Flag(row, "available")) {
                string url = Field(row, "url");
                string prefix = ReleasePage + "/tag/";
                if (url.StartsWith(prefix, StringComparison.Ordinal) && System.Text.RegularExpressions.Regex.IsMatch(url.Substring(prefix.Length), @"\Av?[0-9]{1,6}\.[0-9]{1,6}(\.[0-9]{1,6})?\z")) releaseUrl = url;
                else message = "Could not verify the release link. Try again.";
            }
            Get<TextBlock>("UpdateStatus").Text = message;
            Get<Button>("ReleaseButton").Visibility = releaseUrl == null ? Visibility.Collapsed : Visibility.Visible;
        }
        internal async Task CheckUpdates()
        {
            if (checkingUpdates || preview) return;
            checkingUpdates = true; releaseUrl = null;
            Get<Button>("CheckUpdatesButton").IsEnabled = false;
            Get<Button>("ReleaseButton").Visibility = Visibility.Collapsed;
            Get<TextBlock>("UpdateStatus").Text = "Version 0.2 — checking GitHub releases…";
            try { ApplyUpdateResult(await Task.Run(delegate { return ReadUpdateResult(UpdateWorker(root)); })); }
            catch (Exception ex) {
                if (!(ex is IOException || ex is UnauthorizedAccessException || ex is System.ComponentModel.Win32Exception || ex is InvalidOperationException || ex is ArgumentException)) throw;
                Get<TextBlock>("UpdateStatus").Text = "Could not check for updates. Check your connection and try again.";
            } finally { checkingUpdates = false; Get<Button>("CheckUpdatesButton").IsEnabled = true; }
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
        internal async Task Run(string action)
        {
            if (busy || preview) return;
            busy = true; ready = false; cancelRequested = false; closing = false; operation = action; error = null;
            Get<Border>("ErrorPanel").Visibility = Visibility.Collapsed;
            Get<TextBlock>("Heading").Text = action == "launch" ? "Returning to the scene." : action == "status" ? "Checking your case file." : "Preparing your game.";
            Get<TextBlock>("Description").Text = action == "prepare" ? "Your disc image and update stay in assets. Preparation can be cancelled safely." : "Checking the files in this portable folder.";
            Get<TextBlock>("StageLabel").Text = "CHECKING FILES";
            Get<TextBlock>("ProgressMessage").Text = "Checking your files…";
            Get<TextBlock>("ProgressLabel").Text = ""; Get<ProgressBar>("Progress").IsIndeterminate = true;
            RefreshControls();
            Dictionary<string, object> result = null; string protocolError = null; int exitCode = -1;
            try {
                StartLog();
                cancelFile = System.IO.Path.Combine(PrivateDirectory(), "cancel-" + Guid.NewGuid().ToString("N"));
                using (var process = new Process { StartInfo = Worker(root, action, iso, update, cancelFile, Get<CheckBox>("DiagnosticRun").IsChecked == true) }) {
                    Log("Action: " + action + " / " + DateTime.UtcNow.ToString("O"));
                    process.Start();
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
                busy = false; operation = null;
                if (cancelFile != null) try { File.Delete(cancelFile); } catch (IOException) { } catch (UnauthorizedAccessException) { }
                cancelFile = null; RefreshControls();
                if (closing) window.Close();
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
                Get<TextBlock>("StageLabel").Text = StageName(phase);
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
            label.Text = String.IsNullOrEmpty(path) ? "Not found" : "File selected";
            Get<TextBlock>(disc ? "IsoDetail" : "UpdateDetail").Text = String.IsNullOrEmpty(message) ?
                (Flag(row, "valid") ? "Located" : "Choose a supported file") : message;
        }
        internal void Finish(string action, int exitCode, IDictionary<string, object> result, string protocolError)
        {
            bool cancelled = result != null && Flag(result, "cancelled");
            if (cancelled) {
                ready = false; error = null; Get<Border>("ErrorPanel").Visibility = Visibility.Collapsed;
                Get<TextBlock>("Heading").Text = "Preparation cancelled.";
                Get<TextBlock>("Description").Text = Field(result, "message", "Choose Prepare to try again, or Refresh to check your current installation.");
                return;
            }
            if (protocolError != null || result == null || exitCode != 0 || !Flag(result, "ok")) {
                Fail(protocolError ?? Field(result, "message", error ?? "This step stopped before it finished. View the log, then try again.")); return;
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
            Get<TextBlock>("Description").Text = "Your source files are safe. Resolve the issue below, then try again.";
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
                default: return "PREPARING GAME";
            }
        }
        void RefreshControls()
        {
            foreach (string name in new[] { "PrimaryButton", "RefreshButton", "BrowseIsoButton", "BrowseUpdateButton" }) Get<Button>(name).IsEnabled = !busy;
            Get<CheckBox>("DiagnosticRun").IsEnabled = !busy;
            Get<Button>("CancelButton").Visibility = busy ? Visibility.Visible : Visibility.Collapsed;
            Get<Button>("CancelButton").IsEnabled = busy && !cancelRequested;
            Get<Border>("ProgressPanel").Visibility = busy ? Visibility.Visible : Visibility.Collapsed;
            Get<Button>("PrimaryButton").Content = busy ? (operation == "launch" ? "Starting game…" : "Preparing…") : ready ? "Play" : error == null ? "Prepare game" : "Try again";
            AutomationProperties.SetName(Get<Button>("PrimaryButton"), ready ? "Play Condemned 2" : "Prepare game");
            Get<TextBlock>("StatusLabel").Text = busy ? "IN PROGRESS" : error != null ? "ATTENTION" : ready ? "READY" : "NOT PREPARED";
            Get<TextBlock>("ActionHint").Text = busy ? "Progress is reported by the current preparation stage." : ready ? "Launches your prepared copy." : "Prepared files stay in this portable folder.";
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
            bool animate = MotionAllowed();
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
            selectedButton = selected; bool motion = MotionAllowed();
            foreach (string name in menuButtons) {
                var button = Get<Button>(name); button.ApplyTemplate();
                var brush = button.Template.FindName("Blood", button) as Image;
                if (brush == null) continue;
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
            double y = point.Y + (markerRow.ActualHeight-64)/2;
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
                    try { return app.Run(new Launcher(package).Window); } finally { mutex.ReleaseMutex(); }
                }
            } catch (Exception ex) {
                if (Array.IndexOf(args, "--snapshot") >= 0) Console.Error.WriteLine(ex);
                else MessageBox.Show(ex.Message, Product, MessageBoxButton.OK, MessageBoxImage.Error);
                return 1;
            }
        }
    }
}
