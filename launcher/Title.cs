using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace Condemned2
{
    public sealed partial class Launcher
    {
        string titleSource, titleFiles, titleStamp;
        bool readingTitle, titleClosed, pendingTitle;
        internal bool NativeTitle { get; private set; }

        void WatchTitle()
        {
            var timer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(3) };
            timer.Tick += delegate { RequestTitle(false); };
            window.Activated += delegate { RequestTitle(true); };
            window.Loaded += delegate {
                SystemParameters.StaticPropertyChanged += TitleSettings;
                timer.Start();
            };
            window.Closed += delegate {
                titleClosed = true;
                timer.Stop();
                SystemParameters.StaticPropertyChanged -= TitleSettings;
            };
        }

        void TitleSettings(object sender, PropertyChangedEventArgs args)
        {
            if (args.PropertyName == "HighContrast") {
                SetTitle(null, SystemParameters.HighContrast);
                titleStamp = titleFiles = null;
                RequestTitle(true);
            } else if (args.PropertyName == "ClientAreaAnimation") Animate();
        }

        async void RequestTitle(bool force)
        {
            if (preview || !initialized || (!force && !window.IsActive) || window.WindowState == WindowState.Minimized ||
                busy || checkingUpdates || closing || titleClosed || SystemParameters.HighContrast) return;
            await RefreshTitle(titleSource, force);
        }

        // Poll metadata only. Validation and artwork extraction stay in the shared helper.
        string TitleFiles(string selection)
        {
            var key = new StringBuilder();
            Action<string> record = path => {
                var file = new FileInfo(path);
                if (file.Exists) key.AppendLine(file.FullName).Append(file.Length).Append(':').AppendLine(file.LastWriteTimeUtc.Ticks.ToString());
            };
            foreach (string state in new[] { "launcher", ".launcher" }) try {
                string active = UpdatePath(data, state + "/active.json");
                if (!File.Exists(active)) continue;
                record(active);
                string game = Field(UpdateJson(active, 65536), "game");
                if (Regex.IsMatch(game, @"\Aassets/\.installed/[a-f0-9]{32}\z"))
                    record(UpdatePath(data, game + "/Layer01.Arch02"));
            } catch (Exception) {
                // An invalid installation record must not hide a usable ISO or disc folder.
            }
            if (selection != null)
                record(Directory.Exists(selection) ? Path.Combine(selection, "Layer01.Arch02") : selection);
            else {
                string assets = UpdatePath(data, "assets");
                if (Directory.Exists(assets)) {
                    record(Path.Combine(assets, "Layer01.Arch02"));
                    foreach (var entry in new DirectoryInfo(assets).EnumerateFileSystemInfos()) {
                        if (entry.Name.StartsWith(".") || (entry.Attributes & FileAttributes.ReparsePoint) != 0) continue;
                        if (entry is DirectoryInfo) record(Path.Combine(entry.FullName, "Layer01.Arch02"));
                        else if (entry.Extension.Equals(".iso", StringComparison.OrdinalIgnoreCase)) record(entry.FullName);
                    }
                }
            }
            return key.ToString();
        }

        static BitmapSource DecodeTitle(Dictionary<string,object> row, string key, int width, int height)
        {
            using (var bytes = new MemoryStream(Convert.FromBase64String(Field(row, key)))) {
                var image = BitmapFrame.Create(bytes, BitmapCreateOptions.IgnoreColorProfile, BitmapCacheOption.OnLoad);
                if (image.PixelWidth != width || image.PixelHeight != height) throw new InvalidDataException("Wrong menu texture size.");
                image.Freeze();
                return image;
            }
        }

        // A single optional, bounded response. Never share its larger limit with setup events.
        BitmapSource[] ReadTitle(string source, ref string stamp)
        {
            var start = Worker(root, "status", null, null, null);
            string script = UpdatePath(Path.GetDirectoryName(Path.GetDirectoryName(start.FileName)), "title_art.py");
            if (!File.Exists(script)) throw new FileNotFoundException();
            start.Arguments = "-B " + Quote(script) + " --root " + Quote(data);
            if (source != null) start.Arguments += " --source " + Quote(source);
            if (stamp != null) start.Arguments += " --stamp " + stamp;
            using (var process = Process.Start(start)) {
                var output = process.StandardOutput.ReadToEndAsync();
                var errors = process.StandardError.BaseStream.CopyToAsync(Stream.Null);
                if (!process.WaitForExit(12000)) {
                    process.Kill();
                    throw new TimeoutException();
                }
                Task.WaitAll(output, errors);
                if (process.ExitCode != 0) throw new InvalidDataException();
                if (output.Result.Length == 0) return null;
                var parser = new JavaScriptSerializer { MaxJsonLength = 8 * 1024 * 1024, RecursionLimit = 4 };
                var row = parser.Deserialize<Dictionary<string,object>>(output.Result);
                stamp = Field(row, "stamp");
                if (!Regex.IsMatch(stamp, @"\A[0-9a-f]{64}\z")) throw new InvalidDataException();
                if (row.Count == 1) return new BitmapSource[0];
                return new[] { DecodeTitle(row, "background", 1280, 720), DecodeTitle(row, "marker", 128, 128),
                    DecodeTitle(row, "brush", 256, 64), DecodeTitle(row, "rule", 256, 32), DecodeTitle(row, "splatter", 256, 128) };
            }
        }

        internal async Task RefreshTitle(string selection, bool force)
        {
            if (readingTitle) { pendingTitle |= force; return; }
            readingTitle = true;
            string files = null, stamp = titleStamp;
            BitmapSource[] art = null;
            try {
                art = await Task.Run(delegate {
                    files = TitleFiles(selection);
                    if (!force && files == titleFiles) return null;
                    var result = ReadTitle(selection, ref stamp);
                    return files == TitleFiles(selection) ? result : null;
                });
            } catch (Exception) {
                // Missing or damaged artwork must never prevent setup or repair.
                stamp = null; art = new BitmapSource[0];
            } finally { readingTitle = false; }
            if (titleClosed || closing || SystemParameters.HighContrast) return;
            if (pendingTitle) {
                pendingTitle = false;
                RequestTitle(true);
                return;
            }
            if (art == null || (!preview && (selection != titleSource || busy))) return;
            titleFiles = files;
            titleStamp = stamp;
            SetTitle(art.Length == 0 ? null : art, false);
        }

        void AlignTitle()
        {
            double edge = Math.Max(76, Math.Round(Get<Grid>("Surface").ActualWidth * .097));
            Get<Grid>("MenuArea").Margin = new Thickness(edge - 58, 0, 0, 14);
            Get<Grid>("NativeHeader").Margin = new Thickness(edge, 0, edge, 0);
        }

        void TitleHints()
        {
            Grid.SetRow(Get<Grid>("HintRow"), NativeTitle && !busy ? 3 : 1);
            var details = NativeTitle && ready && error == null ? Visibility.Collapsed : Visibility.Visible;
            foreach (string name in new[] { "IsoName", "IsoDetail", "UpdateName", "UpdateDetail", "ScanHint" })
                Get<TextBlock>(name).Visibility = details;
        }

        internal void SetTitle(BitmapSource[] layers, bool contrast)
        {
            NativeTitle = layers != null && !contrast;
            Visibility native = NativeTitle ? Visibility.Visible : Visibility.Collapsed;
            Visibility fallback = NativeTitle ? Visibility.Collapsed : Visibility.Visible;
            Get<Grid>("NativeLayer").Visibility = Get<Grid>("NativeHeader").Visibility = native;
            Get<Grid>("CoverLayer").Visibility = contrast ? Visibility.Hidden : fallback;
            Get<Image>("NativeWallpaper").Source = NativeTitle ? layers[0] : null;
            Get<TextBlock>("BarCaption").Visibility = Get<Image>("SourceDivider").Visibility = fallback;
            Get<Grid>("Layout").RowDefinitions[1].Height = new GridLength(NativeTitle ? 60 : 118);
            var area = Get<Grid>("MenuArea");
            area.ColumnDefinitions[0].Width = new GridLength(NativeTitle ? .54 : .42, GridUnitType.Star);
            area.ColumnDefinitions[1].Width = new GridLength(NativeTitle ? .46 : .58, GridUnitType.Star);
            if (NativeTitle) AlignTitle(); else area.Margin = new Thickness(52,0,0,14);
            Get<StackPanel>("DiscGroup").Margin = NativeTitle ? new Thickness() : new Thickness(0,4,0,13);
            Get<StackPanel>("TitleUpdateGroup").Margin = NativeTitle ? new Thickness() : new Thickness(0,13,0,10);
            Get<StackPanel>("ExtrasGroup").Margin = NativeTitle ? new Thickness() : new Thickness(0,6,0,0);
            Get<ScrollViewer>("DetailsScroll").Padding = new Thickness(NativeTitle ? 38 : 58,0,12,0);
            Get<StackPanel>("DetailsItems").Margin = NativeTitle ? new Thickness(20,0,0,0) : new Thickness();
            var marker = Get<Image>("SelectionMarker");
            marker.Source = NativeTitle ? layers[1] : (ImageSource)window.Resources["MenuBullseye"];
            marker.Width = marker.Height = NativeTitle ? 82 : 64;
            window.Resources["MenuRule"] = NativeTitle ? new CroppedBitmap(layers[2], new Int32Rect(64,0,128,64)) : window.Resources["MenuBrush"];
            window.Resources["NativeBrush"] = NativeTitle ? layers[3] : null;
            window.Resources["NativeSplatter"] = NativeTitle ? layers[4] : null;
            var primary = Get<Button>("PrimaryButton");
            foreach (string name in menuButtons) {
                if (name == "CancelButton" || name == "FolderButton" || name == "LogButton") continue;
                var button = Get<Button>(name);
                button.ClearValue(Control.ForegroundProperty);
                button.Style = (Style)window.Resources[button == primary ? (NativeTitle ? "NativePrimary" : "PrimaryMenu") :
                    (NativeTitle ? "NativeMenu" : "SecondaryMenu")];
            }
            TitleHints();
            Animate();
        }

        static void TitleSelection(Button button, Image stain, bool selected, bool motion, bool changed)
        {
            if (selected) button.Foreground = Brushes.White;
            else button.ClearValue(Control.ForegroundProperty);
            var line = (Image)button.Template.FindName("Underline", button);
            line.Opacity = selected ? 1 : .22;
            if (motion && !changed) return;
            var scale = (ScaleTransform)stain.RenderTransform;
            if (scale.IsFrozen) stain.RenderTransform = scale = scale.Clone();
            var burst = motion && selected ? new DoubleAnimation(.68, 1, TimeSpan.FromMilliseconds(215)) {
                EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut }
            } : null;
            scale.BeginAnimation(ScaleTransform.ScaleXProperty, burst);
            scale.BeginAnimation(ScaleTransform.ScaleYProperty, burst);
        }
    }
}
