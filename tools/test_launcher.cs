using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace Condemned2
{
    internal static class LauncherTests
    {
        static int checks;
        static string fixture;
        [DllImport("shell32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
        static extern IntPtr CommandLineToArgvW(string text, out int count);
        [DllImport("kernel32.dll")] static extern IntPtr LocalFree(IntPtr memory);
        static void Check(bool value, string message) { ++checks; if (!value) throw new Exception("FAIL " + checks + ": " + message); }
        static T Find<T>(Launcher ui, string name) where T : FrameworkElement { return (T)ui.Window.FindName(name); }
        static Dictionary<string, object> Row(params object[] values) {
            var row = new Dictionary<string, object>(); for (int i=0; i<values.Length; i+=2) row[(string)values[i]]=values[i+1]; return row;
        }
        static void Pump(Task task) {
            var frame = new DispatcherFrame(); var watch = System.Diagnostics.Stopwatch.StartNew();
            var timer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(10) };
            timer.Tick += delegate { if (task.IsCompleted || watch.Elapsed.TotalSeconds>20) frame.Continue=false; };
            timer.Start(); Dispatcher.PushFrame(frame); timer.Stop();
            Check(task.IsCompleted, "worker finished without deadlocking stdout or the dispatcher"); task.GetAwaiter().GetResult();
        }
        static void Mode(string name) { File.WriteAllText(Path.Combine(fixture,"fake-mode.txt"),name); }
        static string Png(int width, int height) {
            var image=BitmapSource.Create(width,height,96,96,PixelFormats.Bgra32,null,new byte[width*height*4],width*4);
            var encoder=new PngBitmapEncoder();
            encoder.Frames.Add(BitmapFrame.Create(image));
            using(var bytes=new MemoryStream()) {encoder.Save(bytes); return Convert.ToBase64String(bytes.ToArray());}
        }
        static int TitleWorker(string[] args, string root) {
            File.AppendAllText(Path.Combine(root,"title-calls.txt"), String.Join(" ",args)+"\n");
            if(File.Exists(Path.Combine(root,"malformed"))) { Console.Write("broken"); return 0; }
            string python=Environment.GetEnvironmentVariable("C2_TEST_TITLE_PYTHON");
            if(!String.IsNullOrEmpty(python)) {
                string project=Environment.GetEnvironmentVariable("C2_TEST_TITLE_PROJECT");
                var command="-B "+Launcher.Quote(Path.Combine(project,"launcher","title_art.py"));
                for(int i=2; i<args.Length; ++i) command+=" "+Launcher.Quote(args[i]);
                using(var child=System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(python,command) {
                    UseShellExecute=false, CreateNoWindow=true, RedirectStandardOutput=true
                })) {Console.Write(child.StandardOutput.ReadToEnd()); child.WaitForExit();return child.ExitCode;}
            }
            int s=Array.IndexOf(args,"--source"), t=Array.IndexOf(args,"--stamp");
            bool found=s>0 && Directory.Exists(args[s+1]) && !File.Exists(Path.Combine(args[s+1],"Layer01.Arch02"));
            // Missing and damaged inputs need distinct fixture stamps to exercise recovery.
            string stamp=new string(found ? 'a' : s>0 ? 'c' : 'b',64);
            if(t>0 && args[t+1]==stamp) return 0;
            var row=Row("stamp",stamp);
            if(found) {
                row["background"]=Png(1280,720);row["marker"]=Png(128,128);
                row["brush"]=Png(256,64);row["rule"]=Png(256,32);row["splatter"]=Png(256,128);
            }
            Console.WriteLine(new System.Web.Script.Serialization.JavaScriptSerializer().Serialize(row)); return 0;
        }
        static int FakeWorker(string[] args) {
            int r=Array.IndexOf(args,"--root"), c=Array.IndexOf(args,"--cancel-file");
            if(args.Length>1 && Path.GetFileName(args[1])=="title_art.py") return TitleWorker(args,args[r+1]);
            string root=args[r+1], mode=File.ReadAllText(Path.Combine(root,"fake-mode.txt"));
            Console.OutputEncoding=new UTF8Encoding(false);
            if (mode.StartsWith("startup-",StringComparison.Ordinal)) {
                string action=args[r+2];
                File.AppendAllText(Path.Combine(root,"startup.txt"),action+" ");
                if (action=="status" && mode=="startup-stale") {
                    Console.WriteLine("{\"event\":\"result\",\"ok\":true,\"ready\":false}"); return 0;
                }
                if (action=="status" && mode=="startup-cancel") {
                    Console.WriteLine("{\"event\":\"result\",\"ok\":false,\"cancelled\":true}"); return 2;
                }
                if (mode=="startup-error") return 3;
            }
            if ((mode=="diagnostic") != (Array.IndexOf(args,"--diagnostics")>=0)) return 11;
            if (mode=="managed") {
                string data=Path.Combine(root,"recompdata");
                if (Environment.GetEnvironmentVariable("RECOMPLAUNCHER")!="1" ||
                    Environment.GetEnvironmentVariable("RECOMPLAUNCHER_DATA")!=data ||
                    c<0 || Path.GetDirectoryName(args[c+1])!=Path.Combine(data,"launcher")) return 10;
            }
            if (mode=="cancel") {
                Console.WriteLine("{\"event\":\"progress\",\"phase\":\"extracting\",\"progress\":0.1,\"message\":\"Reading fixture\"}");
                for (int i=0;i<1000 && !File.Exists(args[c+1]);++i) Thread.Sleep(10);
                if (!File.Exists(args[c+1])) return 9;
                Console.WriteLine("{\"event\":\"result\",\"ok\":false,\"ready\":false,\"cancelled\":true,\"message\":\"Cancelled safely\"}"); return 2;
            }
            if (mode=="malformed") Console.WriteLine(new string('x',70000));
            if (mode=="failure") {
                Console.Error.WriteLine("Retained worker failure");
                Console.WriteLine("{\"event\":\"result\",\"ok\":false,\"ready\":false,\"message\":\"Fixture update mismatch\"}"); return 3;
            }
            Console.WriteLine("{\"event\":\"status\",\"ready\":true,\"message\":\"Fixture ready\"}");
            Console.WriteLine("{\"event\":\"result\",\"ok\":true,\"ready\":true,\"cancelled\":false,\"message\":\"Fixture ready\"}");
            if (mode=="duplicate") Console.WriteLine("{\"event\":\"result\",\"ok\":true,\"ready\":true}");
            return mode=="bad-exit" ? 5 : 0;
        }

        static void VerifyTitle(string extracted) {
            var title=new Launcher(fixture,true);
            string project=Environment.GetEnvironmentVariable("C2_TEST_TITLE_PROJECT");
            string source=String.IsNullOrEmpty(project) ? extracted : Path.Combine(project,"assets");
            string calls=Path.Combine(fixture,"title-calls.txt");
            Pump(title.RefreshTitle(null,true));
            Check(!title.NativeTitle && Find<Grid>(title,"CoverLayer").Visibility==Visibility.Visible,"empty source keeps embedded cover");
            string state=Path.Combine(fixture,"launcher"), active=Path.Combine(state,"active.json");
            Directory.CreateDirectory(state);
            File.WriteAllText(active,"{malformed");
            Pump(title.RefreshTitle(source,true));
            Check(title.NativeTitle && Find<Grid>(title,"CoverLayer").Visibility==Visibility.Collapsed,"valid selected source wins over malformed active metadata");
            Check(Find<Image>(title,"NativeWallpaper").Stretch==Stretch.UniformToFill,"native wallpaper fills without stretching");
            var original=Find<Image>(title,"NativeWallpaper").Source;
            Check(((BitmapSource)original).PixelWidth==1280 && Find<Grid>(title,"NativeHeader").Visibility==Visibility.Visible,"native header with full background");
            Pump(title.RefreshTitle(source,false));
            Check(File.ReadAllLines(calls).Length==2,"unchanged timer tick does not spawn Python");
            Pump(title.RefreshTitle(source,true));
            Check(File.ReadAllLines(calls)[2].Contains("--stamp ") && original==Find<Image>(title,"NativeWallpaper").Source,"refresh sends stamp and retains decoded textures");
            File.Delete(active);
            Directory.Delete(state);
            title.RenderSnapshot(Path.Combine(fixture,"native-ready.png"),"ready");
            title.PreviewSelection("RussianButton");
            title.RenderCurrentSnapshot(Path.Combine(fixture,"native-russian.png"),920,650);
            var menu=Find<Grid>(title,"Surface");
            var heading=Find<Grid>(title,"NativeHeader");
            var scroll=Find<ScrollViewer>(title,"DetailsScroll");
            var row=Find<Button>(title,"RussianButton");
            Check(Math.Abs(heading.TranslatePoint(new Point(),menu).X-row.TranslatePoint(new Point(),menu).X)<2,"native heading and labels align");
            Check(row.TranslatePoint(new Point(0,row.ActualHeight),scroll).Y<=scroll.ActualHeight,"native Russian action visible at minimum size");
            Find<CheckBox>(title,"ReduceMotion").IsChecked=false;
            title.PreviewMotion(true); title.PreviewSelection("BrowseIsoButton");
            var isoButton=Find<Button>(title,"BrowseIsoButton");
            var stain=(Image)isoButton.Template.FindName("Blood",isoButton);
            Check(((ScaleTransform)stain.RenderTransform).HasAnimatedProperties==SystemParameters.ClientAreaAnimation,"animated selection uses native splatter");
            Find<CheckBox>(title,"ReduceMotion").IsChecked=true;
            Check(!((ScaleTransform)stain.RenderTransform).HasAnimatedProperties,"reduced motion freezes native splatter");
            title.PreviewMotion(false);
            title.RenderSnapshot(Path.Combine(fixture,"native-preparing.png"),"preparing",920,650);
            title.RenderSnapshot(Path.Combine(fixture,"native-error.png"),"error",920,650);
            title.SetTitle(null,true);
            Check(!title.NativeTitle && Find<Grid>(title,"CoverLayer").Visibility==Visibility.Hidden,"contrast mode hides artwork");
            Pump(title.RefreshTitle(null,true));
            title.RenderSnapshot(Path.Combine(fixture,"native-removed.png"),"ready");
            Check(!title.NativeTitle && Find<Grid>(title,"CoverLayer").Visibility==Visibility.Visible,"source removal restores the cover");
            string damaged=Path.Combine(fixture,"damaged disc");
            Directory.CreateDirectory(damaged);
            File.WriteAllText(Path.Combine(damaged,"Layer01.Arch02"),"truncated");
            Pump(title.RefreshTitle(damaged,false));
            Check(!title.NativeTitle,"unreadable archive keeps the cover");
            Pump(title.RefreshTitle(source,false));
            Check(title.NativeTitle,"disc recovery works without a restart");
            File.WriteAllText(Path.Combine(fixture,"malformed"),"");
            Pump(title.RefreshTitle(source,true));
            Check(!title.NativeTitle && title.Ready,"malformed optional art cannot disable Play");
        }

        [STAThread]
        public static int Main(string[] args) {
            if (Array.IndexOf(args,"-B")>=0) return FakeWorker(args);
            if (args.Length==2 && args[0]=="--recover-update") return Launcher.RecoverUpdate(Path.GetFullPath(args[1])) ? 0 : 2;
            try {
                fixture=Path.GetFullPath(args[0]); Directory.CreateDirectory(fixture);
                new Application(); SynchronizationContext.SetSynchronizationContext(new DispatcherSynchronizationContext());
                foreach(string value in new[]{"", "plain", "two words", @"E:\folder with spaces\", "a\"b", "x\\\"y", "évidence Ω"}) {
                    int count; IntPtr memory=CommandLineToArgvW("worker " + Launcher.Quote(value),out count);
                    try { Check(count==2 && Marshal.PtrToStringUni(Marshal.ReadIntPtr(memory,IntPtr.Size))==value,"Windows argument round trip: "+value); }
                    finally { LocalFree(memory); }
                }
                double p;
                foreach(object value in new object[]{0,0.42,1,0.5m}) Check(Launcher.ProgressValue(Row("progress",value),out p),"finite measured stage accepted");
                foreach(object value in new object[]{-0.1,1.1,Double.NaN,Double.PositiveInfinity,"0.5",true,null}) Check(!Launcher.ProgressValue(Row("progress",value),out p),"invalid stage is indeterminate");
                Check(!Launcher.ProgressValue(Row(),out p),"absent progress is indeterminate");
                var lines=new List<string>(); int overflow=0;
                Launcher.Lines(new StringReader("one\r\ntwo\n"+new string('x',65537)+"\nlast"),lines.Add,delegate{++overflow;});
                Check(overflow==1 && String.Join("|",lines)=="one|two|last","oversized line bounded and later output drained");

                var ui=new Launcher(fixture,true);
                Check(Find<CheckBox>(ui,"DiagnosticRun").IsChecked==false,"diagnostic run is opt-in on each launcher start");
                Find<CheckBox>(ui,"DiagnosticRun").IsChecked=true;
                Check(Find<CheckBox>(new Launcher(fixture,true),"DiagnosticRun").IsChecked==false,"diagnostic selection is not persisted");
                ui.PreviewState("ready");
                var packMenu=ui.RussianMenu();
                Check(packMenu.Items.Count==3 && packMenu.PlacementTarget==Find<Button>(ui,"RussianButton"),"Russian menu has three actions at its button");
                ui.ApplyUpdateResult(Row("ok",true,"available",true,"message","Version 0.2 is available.","url",Launcher.ReleasePage+"/v0.2"));
                Check(ui.Ready && !ui.Busy,"update notification preserves prepared state");
                Check(Find<Button>(ui,"ReleaseButton").Visibility==Visibility.Visible,"verified newer release can be opened");
                Check(Find<Button>(ui,"InstallUpdateButton").Visibility==Visibility.Collapsed,"release without verified archive cannot be installed");
                ui.ApplyUpdateResult(Row("ok",true,"available",true,"installable",true,"latest","0.3","url",Launcher.ReleasePage+"/v0.3"));
                Check(Find<Button>(ui,"InstallUpdateButton").Visibility==Visibility.Visible,"verified platform archive exposes Install update");
                ui.ApplyUpdateResult(Row("ok",true,"available",true,"installable",true,"latest","0.4","url",Launcher.ReleasePage+"/v0.3"));
                Check(Find<Button>(ui,"InstallUpdateButton").Visibility==Visibility.Collapsed,"mismatched install version is rejected");
                ui.ApplyUpdateResult(Row("ok",true,"available",true,"installable",true,"latest","1.0","url",Launcher.GitHubPage+"/v1.0"));
                Check(Find<Button>(ui,"InstallUpdateButton").Visibility==Visibility.Visible,"verified GitHub archive exposes Install update");

                foreach(string url in new[]{"https://example.com/releases/v0.2",Launcher.ReleasePage+"/v0.2/evil",Launcher.ReleasePage+"/v0.2?redirect=1"}) {
                    ui.ApplyUpdateResult(Row("ok",true,"available",true,"message","New release", "url",url));
                    Check(Find<Button>(ui,"ReleaseButton").Visibility==Visibility.Collapsed,"untrusted release URL cannot be opened");
                }
                ui.ApplyUpdateResult(Row("ok",false,"available",false,"message","Check your connection and try again."));
                Check(ui.Ready && Find<Border>(ui,"ErrorPanel").Visibility==Visibility.Collapsed,"offline update check does not block Play");
                Check(Find<Button>(ui,"CheckUpdatesButton").Focusable,"update check is keyboard accessible");
                var updateFlow=new Launcher(fixture,true);
                updateFlow.Finish("install-update",0,Row("ok",true),null);
                Check(Find<Border>(updateFlow,"ErrorPanel").Visibility==Visibility.Visible,"installer success without helper acknowledgement is rejected");
                Check(!(bool)typeof(Launcher).GetField("closing",BindingFlags.Instance|BindingFlags.NonPublic).GetValue(updateFlow),"failed handoff keeps launcher open");
                updateFlow.Finish("install-update",0,Row("ok",true,"handoff",true),null);
                Check((bool)typeof(Launcher).GetField("closing",BindingFlags.Instance|BindingFlags.NonPublic).GetValue(updateFlow),"verified handoff closes launcher after its worker exits");
                updateFlow=new Launcher(fixture,true);
                updateFlow.Finish("install-update",2,Row("ok",false,"cancelled",true),null);
                Check(Find<TextBlock>(updateFlow,"Heading").Text=="Update cancelled.","cancelled update is distinct from game preparation");
                ui = new Launcher(fixture,true);
                bool privateFont=false;
                foreach(var face in ui.Window.FontFamily.GetTypefaces()) { GlyphTypeface glyph; if(face.TryGetGlyphTypeface(out glyph) && glyph.FontUri.LocalPath.IndexOf("Miramonte",StringComparison.OrdinalIgnoreCase)>=0) privateFont=true; }
                Check(privateFont,"native Miramonte font loaded privately");
                Check(Find<Image>(ui,"CoverArt").Source!=null,"clean cover embedded");
                Check(ui.Window.Title=="Condemned 2 Bloodshot: Bloodier Edition","full product name");
                ui.ApplyEvent(Row("event","status","iso",Row("path",@"E:\private\long-disc-name.iso","valid",true,"message","Supported source found."),
                    "tu",Row("path",@"E:\private\long-title-update-name","valid",false,"message","Unsupported title update SHA256.")));
                foreach(string name in new[]{"IsoName","UpdateName"})
                    Check(Find<TextBlock>(ui,name).Text=="File selected" && Find<TextBlock>(ui,name).ToolTip==null,"source filenames stay out of the menu and tooltips");
                Check(Find<TextBlock>(ui,"UpdateDetail").Text=="Unsupported title update SHA256.","short source labels preserve validation errors");
                ui.ApplyEvent(Row("event","status","iso",Row("path",@"E:\private\extracted game","kind","folder","valid",true,"message","Extracted game folder found.")));
                Check(Find<TextBlock>(ui,"IsoName").Text=="Folder selected" && Find<TextBlock>(ui,"IsoName").ToolTip==null,"extracted source has a distinct private label");
                ui.ApplyEvent(Row("event","status","iso",Row("path","","valid",false)));
                Check(Find<TextBlock>(ui,"IsoName").Text=="Not found","missing source remains distinguishable");
                ui.ApplyEvent(Row("event","status","ready",true)); Check(!ui.Ready,"status alone cannot authorize Play");
                ui.Finish("check",1,Row("ok",true,"ready",true),null); Check(!ui.Ready,"nonzero exit cannot authorize Play");
                ui.Finish("check",0,null,null); Check(!ui.Ready,"missing terminal result fails closed");
                ui.Finish("check",0,Row("ok",true,"ready",true),"bad protocol"); Check(!ui.Ready,"malformed stream fails closed");
                ui.Finish("check",0,Row("ok",true,"ready",true),null); Check(ui.Ready,"verified successful result enables Play");
                ui.ApplyEvent(Row("event","progress","phase","extracting","progress",0.25,"message","Extracting fixture"));
                Check(Find<ProgressBar>(ui,"Progress").Value==25 && !Find<ProgressBar>(ui,"Progress").IsIndeterminate,"actual stage fraction displayed");
                ui.ApplyEvent(Row("event","progress","phase","compiling","progress",null));
                Check(Find<ProgressBar>(ui,"Progress").IsIndeterminate && Find<TextBlock>(ui,"ProgressLabel").Text=="","unknown stage never invents a percentage");
                Check(Find<TextBlock>(ui,"StageLabel").Text=="PREPARING GAME CODE","real backend stage mapped");
                ui.Finish("prepare",2,Row("ok",false,"cancelled",true,"message","Cancelled"),null);
                Check(!ui.Ready && Find<Border>(ui,"ErrorPanel").Visibility==Visibility.Collapsed,"cancel remains recoverable, not ready");
                foreach(string state in new[]{"fresh","ready","preparing","error"}) {
                    var view=new Launcher(fixture,true); view.PreviewState(state);
                    Check(view.Busy==(state=="preparing"),state+" busy state");
                    Check(view.Ready==(state=="ready"),state+" ready state");
                    Check(Find<Button>(view,"RussianButton").IsEnabled==(state=="ready"),state+" language menu availability");
                    Check(Find<Button>(view,"PrimaryButton").IsEnabled==(state!="preparing"),state+" action availability");
                    Check(Find<Button>(view,"CancelButton").Visibility==(state=="preparing"?Visibility.Visible:Visibility.Collapsed),state+" cancel visibility");
                    Check(Find<Border>(view,"ErrorPanel").Visibility==(state=="error"?Visibility.Visible:Visibility.Collapsed),state+" error visibility");
                    foreach(string name in new[]{"PrimaryButton","BrowseIsoButton","BrowseGameFolderButton","BrowseUpdateButton","RefreshButton","CheckUpdatesButton","ReduceMotion","DiagnosticRun"})
                        Check(Find<Control>(view,name).Focusable,name+" keyboard accessible");
                    Check(Find<Button>(view,"BrowseGameFolderButton").IsEnabled==(state!="preparing"),state+" folder chooser availability");
                    Check(!String.IsNullOrEmpty(AutomationProperties.GetName(Find<Button>(view,"BrowseGameFolderButton"))),"folder chooser accessible name");
                    Check(!String.IsNullOrEmpty(AutomationProperties.GetName(Find<Button>(view,"PrimaryButton"))),"primary accessible name");
                    view.RenderSnapshot(Path.Combine(fixture,state+".png"),state);
                    Check(new FileInfo(Path.Combine(fixture,state+".png")).Length>10000,"real WPF snapshot "+state);
                }
                var small=new Launcher(fixture,true);
                small.RenderSnapshot(Path.Combine(fixture,"minimum-error.png"),"error",920,650);
                var scroll=Find<ScrollViewer>(small,"DetailsScroll"); var panel=Find<Border>(small,"ErrorPanel");
                Rect bounds=panel.TransformToAncestor(scroll).TransformBounds(new Rect(0,0,panel.ActualWidth,panel.ActualHeight));
                Check(bounds.Top>=0 && bounds.Bottom<=scroll.ActualHeight,"whole error message visible above fold at minimum size");
                Check(Find<Button>(small,"PrimaryButton").ActualHeight>=59,"primary target remains usable at minimum size");
                foreach(int width in new[]{920,1120}) {
                    var updates=new Launcher(fixture,true); updates.PreviewState("ready");
                    updates.ApplyUpdateResult(Row("ok",true,"available",true,"installable",true,"latest","0.3","message","Version 0.3 is available. Choose Install update.","url",Launcher.ReleasePage+"/v0.3"));
                    int height=width==920?650:760;
                    updates.RenderCurrentSnapshot(Path.Combine(fixture,"updates-"+width+".png"),width,height);
                    var surface=Find<Grid>(updates,"Surface");
                    var refresh=Find<Button>(updates,"RefreshButton");
                    var checkUpdates=Find<Button>(updates,"CheckUpdatesButton");
                    var detailScroll=Find<ScrollViewer>(updates,"DetailsScroll");
                    Check(detailScroll.IsAncestorOf(checkUpdates),"update action belongs to the scrolling menu");
                    Check(checkUpdates.TranslatePoint(new Point(),surface).Y>=refresh.TranslatePoint(new Point(0,refresh.ActualHeight),surface).Y,"update action is below Refresh files");
                    Check(Math.Abs(checkUpdates.TranslatePoint(new Point(),surface).X-refresh.TranslatePoint(new Point(),surface).X)<1,"update action aligns with Refresh files");
                    foreach(string name in new[]{"CheckUpdatesButton","ReleaseButton","InstallUpdateButton"}) {
                        var action=Find<Button>(updates,name); action.BringIntoView(); surface.UpdateLayout();
                        updates.PreviewSelection(name);
                        var position=(TranslateTransform)updates.Window.FindName("SelectionPosition");
                        Check(Math.Abs(position.X-41)<.01,"update target remains on the left rail");
                        Check(Math.Abs(position.Y+32-action.TranslatePoint(new Point(0,action.ActualHeight/2),surface).Y)<.01,"update target follows its action row");
                        Check(position.Y+64<Find<Button>(updates,"FolderButton").TranslatePoint(new Point(),surface).Y,"update target stays clear of footer utilities");
                    }
                    updates.RenderCurrentSnapshot(Path.Combine(fixture,"updates-selected-"+width+".png"),width,height);
                    updates.PreviewState("error"); updates.RenderCurrentSnapshot(Path.Combine(fixture,"updates-error-"+width+".png"),width,height);
                    updates.PreviewSelection("CheckUpdatesButton"); detailScroll.ScrollToEnd(); surface.UpdateLayout();
                    var scrolledPosition=(TranslateTransform)updates.Window.FindName("SelectionPosition");
                    Check(Math.Abs(scrolledPosition.Y+32-checkUpdates.TranslatePoint(new Point(0,checkUpdates.ActualHeight/2),surface).Y)<.01,"target follows scrolling update action");
                    Find<CheckBox>(updates,"ReduceMotion").IsChecked=false; updates.PreviewMotion(true);
                    detailScroll.ScrollToTop(); surface.UpdateLayout(); Pump(Task.Delay(25));
                    Check(Math.Abs(scrolledPosition.Y+32-checkUpdates.TranslatePoint(new Point(0,checkUpdates.ActualHeight/2),surface).Y)<.01,"animated mode snaps target to scrolled row");
                    detailScroll.ScrollToEnd(); surface.UpdateLayout(); Pump(Task.Delay(25));
                    Check(Math.Abs(scrolledPosition.Y+32-checkUpdates.TranslatePoint(new Point(0,checkUpdates.ActualHeight/2),surface).Y)<.01,"scrolling to end cannot leave animated target in footer");
                    var layer=Find<Grid>(updates,"SelectionLayer");
                    Rect clip=layer.Clip.Bounds;
                    Check(Math.Abs(clip.Top-detailScroll.TranslatePoint(new Point(),surface).Y)<.01 && Math.Abs(clip.Height-detailScroll.ActualHeight)<.01,"target clip stays in viewport coordinates");
                    updates.PreviewSelection("PrimaryButton"); Check(layer.Clip==null,"primary selection releases viewport clip");
                    updates.PreviewSelection("CheckUpdatesButton"); Pump(Task.Delay(25));
                    Check(layer.Clip.Bounds==clip,"target animation does not move viewport clip");
                }
                var motion=new Launcher(fixture,true);
                motion.RenderSnapshot(Path.Combine(fixture,"animation-initial.png"),"ready");
                Find<CheckBox>(motion,"ReduceMotion").IsChecked=false;
                motion.PreviewMotion(true);
                var hashes=new HashSet<string>(); var animation=new List<object>();
                for(int frame=0;frame<48;++frame) {
                    if(frame==0 || frame==36) motion.PreviewSelection("PrimaryButton");
                    if(frame==12) motion.PreviewSelection("BrowseIsoButton");
                    if(frame==24) motion.PreviewSelection("BrowseUpdateButton");
                    Pump(Task.Delay(50));
                    string path=Path.Combine(fixture,"animation-"+frame.ToString("D3")+".png");
                    motion.RenderCurrentSnapshot(path);
                    string hash; using(var sha=SHA256.Create()) hash=BitConverter.ToString(sha.ComputeHash(File.ReadAllBytes(path))).Replace("-","");
                    hashes.Add(hash);
                    var position=(TranslateTransform)motion.Window.FindName("SelectionPosition");
                    Check(Math.Abs(position.X-41)<0.01,"selection marker stays on the left rail throughout animation");
                    animation.Add(new { frame=frame, sha256=hash, marker_x=position.X, marker_y=position.Y });
                }
                Check(hashes.Count>8,"dispatcher-driven native brush/cursor animation changes rendered frames");
                Find<CheckBox>(motion,"ReduceMotion").IsChecked=true;
                motion.RenderCurrentSnapshot(Path.Combine(fixture,"reduced-motion-1.png"));
                Pump(Task.Delay(150)); motion.RenderCurrentSnapshot(Path.Combine(fixture,"reduced-motion-2.png"));
                Check(Convert.ToBase64String(File.ReadAllBytes(Path.Combine(fixture,"reduced-motion-1.png")))==Convert.ToBase64String(File.ReadAllBytes(Path.Combine(fixture,"reduced-motion-2.png"))),"reduced motion produces identical rendered frames over time");
                File.WriteAllText(Path.Combine(fixture,"animation-proof.json"),new System.Web.Script.Serialization.JavaScriptSerializer().Serialize(new { unique_frames=hashes.Count, frames=animation }));

                // Real worker-process/pipe/cancellation integration uses this test binary,
                // in a fresh fixture only. It cannot start or access the game.
                Directory.CreateDirectory(Path.Combine(fixture,"payload","python"));
                File.Copy(Assembly.GetExecutingAssembly().Location,Path.Combine(fixture,"payload","python","python.exe"));
                File.WriteAllText(Path.Combine(fixture,"payload","setup_backend.py"),"fixture only");
                var worker=Launcher.Worker(fixture,"status",@"E:\disc image.iso",null,null);
                Check(worker.Arguments.Contains(" --iso "+Launcher.Quote(@"E:\disc image.iso")) && !worker.Arguments.Contains("--game-folder"),"ISO selection keeps existing worker option");
                string extracted=Path.Combine(fixture,"extracted game folder"); Directory.CreateDirectory(extracted);
                var folderWorker=Launcher.Worker(fixture,"prepare",extracted,@"E:\title update",null);
                Check(folderWorker.Arguments.Contains(" --game-folder "+Launcher.Quote(extracted)) && !folderWorker.Arguments.Contains(" --iso "),"folder selection uses the quoted game-folder option");
                Check(folderWorker.Arguments.Contains(" --tu "+Launcher.Quote(@"E:\title update")),"folder preparation retains the title update");
                string pack=Path.Combine(fixture,"Russian pack.zip");
                var packWorker=Launcher.Worker(fixture,"install-russian",extracted,"old update",null,true,pack);
                Check(packWorker.Arguments.EndsWith(" install-russian "+Launcher.Quote("--pack="+pack)), "ZIP path stays one argument without disc or diagnostics");
                foreach (string action in new[]{"install-russian","remove-russian"})
                    Check(Launcher.Worker(fixture,action,"old iso","old update",null,true).Arguments.EndsWith(" "+action),"clean language action "+action);
                Check(!Launcher.Worker(fixture,"launch",null,null,null).Arguments.Contains("--diagnostics"),"ordinary Play has no diagnostic option");
                Check(Launcher.Worker(fixture,"launch",null,null,null,true).Arguments.EndsWith(" --diagnostics"),"checked diagnostic run reaches game launch");
                foreach(string action in new[]{"status","check","prepare"})
                    Check(!Launcher.Worker(fixture,action,null,null,null,true).Arguments.Contains("--diagnostics"),"diagnostic choice cannot affect "+action);
                Check(!worker.UseShellExecute && worker.CreateNoWindow && worker.RedirectStandardOutput && worker.RedirectStandardError,"quiet owned worker with both pipes drained");
                Check(worker.WorkingDirectory==fixture,"portable base working directory");
                Check(worker.FileName==Path.Combine(fixture,"payload","python","python.exe"),"legacy package worker remains supported");
                Directory.CreateDirectory(Path.Combine(fixture,"support"));
                Directory.Move(Path.Combine(fixture,"payload"),Path.Combine(fixture,"support","payload"));
                File.WriteAllText(Path.Combine(fixture,"support","payload","title_art.py"),"fixture only");
                VerifyTitle(extracted);
                var organized=Launcher.Worker(fixture,"status",null,null,null);
                File.WriteAllText(Path.Combine(fixture,"support","payload","release_install.py"),"fixture only");
                var install=Launcher.InstallWorker(fixture,"0.3",Path.Combine(fixture,"launcher","cancel-fixture"));
                Check(install.Arguments.Contains("prepare --version") && install.Arguments.Contains("--launcher-pid") && install.Arguments.Contains("--cancel-file"),"updater carries explicit version, parent and cancellation file");
                Check(!install.UseShellExecute && install.CreateNoWindow && install.RedirectStandardOutput && install.RedirectStandardError,"updater uses quiet bounded protocol worker");
                bool badVersion=false; try { Launcher.InstallWorker(fixture,"0.3 --bad",null); } catch(IOException) { badVersion=true; }
                Check(badVersion,"malformed update version cannot become command arguments");
                Check(!Launcher.RecoverUpdate(fixture),"ordinary package skips recovery");
                Check(organized.FileName==Path.Combine(fixture,"support","payload","python","python.exe"),"organized package uses support worker");
                Check(organized.Arguments.Contains("support") && organized.WorkingDirectory==fixture,"organized worker keeps portable root for assets");
                bool rejected=false; try { Launcher.Worker(fixture,"anything",null,null,null); } catch(ArgumentException) { rejected=true; }
                Check(rejected,"unknown worker action rejected");
                rejected=false; try { Launcher.Worker(fixture,"multiplayer",null,null,null); } catch(ArgumentException) { rejected=true; }
                Check(rejected,"the launcher exposes only the normal launch action");
                Check(Launcher.StateDirectory(fixture)==Path.Combine(fixture,"launcher"),"fresh state folder has visible launcher name");
                Directory.CreateDirectory(Path.Combine(fixture,".launcher"));
                Check(Launcher.StateDirectory(fixture)==Path.Combine(fixture,".launcher"),"existing legacy state stays supported");
                Directory.CreateDirectory(Path.Combine(fixture,"launcher"));
                rejected=false; try { Launcher.StateDirectory(fixture); } catch(IOException) { rejected=true; }
                Check(rejected,"ambiguous state folders are rejected before writing");
                Directory.Delete(Path.Combine(fixture,"launcher"));
                Directory.Move(Path.Combine(fixture,".launcher"),Path.Combine(fixture,"launcher"));
                Check(Launcher.StateDirectory(fixture)==Path.Combine(fixture,"launcher"),"renamed state is selected");
                Directory.Move(Path.Combine(fixture,"launcher"),Path.Combine(fixture,".launcher"));
                File.WriteAllText(Path.Combine(fixture,".launcher","ui.json"),"null");
                var live=new Launcher(fixture);
                Check(live.Window!=null,"null preference file cannot break startup");
                Find<CheckBox>(live,"ReduceMotion").IsChecked=true;
                Check(Find<CheckBox>(new Launcher(fixture),"ReduceMotion").IsChecked==true,"reduced motion persists locally");
                foreach(string mode in new[]{"ready","bad-exit","malformed","duplicate","failure","ready"}) {
                    Mode(mode); Pump(live.Run("status"));
                    Check(!live.Busy && live.Ready==(mode=="ready"),"worker result/recovery "+mode);
                    Check(Find<Button>(live,"BrowseIsoButton").IsEnabled && Find<Button>(live,"PrimaryButton").IsEnabled,"worker returns controls "+mode);
                }
                var failures=Directory.GetFiles(Path.Combine(fixture,".launcher"),"launcher-*.log");
                Check(failures.Length==4 && Array.Exists(failures,path=>File.ReadAllText(path).Contains("stderr: Retained worker failure")),"status logs only failures and preserves stderr");
                Mode("cancel"); Task cancellation=live.Run("prepare");
                Check(live.Busy && !Find<Button>(live,"PrimaryButton").IsEnabled,"prepare owns controls");
                Check(!Find<CheckBox>(live,"DiagnosticRun").IsEnabled,"diagnostic option cannot change during operation");
                Find<Button>(live,"CancelButton").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Check(!Find<Button>(live,"CancelButton").IsEnabled,"cancel sent only once"); Pump(cancellation);
                Check(!live.Busy && !live.Ready && Find<Button>(live,"PrimaryButton").IsEnabled,"cancel safely returns retry");
                Check(Directory.GetFiles(Path.Combine(fixture,".launcher"),"cancel-*").Length==0,"owned cancellation token cleaned");
                Check(Directory.GetFiles(Path.Combine(fixture,".launcher"),"launcher-*.log").Length==5,"cancelled preparation retains a recovery log");
                Directory.Move(Path.Combine(fixture,".launcher"),Path.Combine(fixture,"launcher"));
                var renamed=new Launcher(fixture);
                Check(Find<CheckBox>(renamed,"ReduceMotion").IsChecked==true,"renamed folder preserves preferences");
                Mode("ready"); Pump(renamed.Run("status"));
                Check(renamed.Ready && Directory.GetFiles(Path.Combine(fixture,"launcher"),"launcher-*.log").Length==5,"successful status leaves existing logs alone");
                Check(!Directory.Exists(Path.Combine(fixture,".launcher")),"renamed state never recreates dot folder");
                string startup=Path.Combine(fixture,"startup.txt");
                foreach(string mode in new[]{"error","cancel","ready","stale"}) {
                    File.WriteAllText(startup,""); Mode("startup-"+mode); Pump(renamed.CheckStartup(true));
                    Check(File.ReadAllText(startup)==(mode=="stale" ? "status prepare " : "status ") &&
                          renamed.Ready==(mode=="ready" || mode=="stale"),"update restart "+mode);
                }
                renamed.ApplyUpdateResult(Row("ok",true,"available",true,"installable",true,"latest","0.3","url",Launcher.ReleasePage+"/v0.3"));
                Mode("failure"); Pump(renamed.Run("install-update"));
                Check(renamed.Ready && Find<Button>(renamed,"PrimaryButton").Content.ToString()=="Play","failed update keeps prepared game playable");
                Mode("cancel"); var updateCancellation=renamed.Run("install-update");
                Check(!Find<Button>(renamed,"CheckUpdatesButton").IsEnabled && !Find<Button>(renamed,"InstallUpdateButton").IsEnabled,"update owns check and install controls");
                Find<Button>(renamed,"CancelButton").RaiseEvent(new RoutedEventArgs(Button.ClickEvent)); Pump(updateCancellation);
                Check(renamed.Ready && !renamed.Busy,"cancelled update preserves existing Play state");
                Mode("failure"); Pump(renamed.Run("install-russian"));
                Check(renamed.Ready && Find<Button>(renamed,"PrimaryButton").Content.ToString()=="Play","download failure preserves Play");
                Mode("ready"); Pump(renamed.Run("install-russian",pack));
                Check(renamed.Ready && Find<Button>(renamed,"RussianButton").IsEnabled,"retry with a ZIP keeps translation menu available");
                Mode("cancel"); var removal=renamed.Run("remove-russian");
                Check(!Find<Button>(renamed,"RussianButton").IsEnabled,"translation actions cannot overlap");
                Find<Button>(renamed,"CancelButton").RaiseEvent(new RoutedEventArgs(Button.ClickEvent)); Pump(removal);
                Check(renamed.Ready && !renamed.Busy,"cancelled removal preserves Play");
                var hint=Find<TextBlock>(renamed,"ActionHint");
                Check(hint.Text=="Launches your prepared copy.","regular packages retain the original Play hint");
                string mpFolder=Path.Combine(fixture,"support","payload","multiplayer");
                Directory.CreateDirectory(mpFolder);
                File.WriteAllText(Path.Combine(mpFolder,"start.py"),"fixture only");
                Mode("ready"); Pump(renamed.Run("status"));
                var play=Find<Button>(renamed,"PrimaryButton");
                Check(play.IsDefault && play.IsEnabled && play.Content.ToString()=="Play" && renamed.Window.FindName("MultiplayerButton")==null,"community package keeps one default Play button");
                string englishHint=hint.Text;
                Check(englishHint.Contains("Multiplayer") && englishHint.Contains("Home or F10") && englishHint.Contains("IP and gamertag"),"community help explains sign-in and relay disclosure");
                string stateFolder=Path.Combine(fixture,"launcher");
                int beforePlay=Directory.GetFiles(stateFolder,"launcher-*.log").Length;
                var diagnostic=Find<CheckBox>(renamed,"DiagnosticRun");
                diagnostic.IsChecked=true;
                Pump(renamed.Run("check"));
                Check(diagnostic.IsChecked==true && Directory.GetFiles(stateFolder,"launcher-*.log").Length==beforePlay,"check stays quiet without consuming diagnostic choice");
                Mode("diagnostic"); Pump(renamed.Run("launch"));
                Check(renamed.Ready && diagnostic.IsChecked==false && Directory.GetFiles(stateFolder,"launcher-*.log").Length==beforePlay+1,"diagnostic Play records one run and clears the checkbox");
                Mode("ready"); Pump(renamed.Run("launch"));
                Check(renamed.Ready && !renamed.Busy && renamed.Window.WindowState==WindowState.Minimized,"normal Play works with community support present");
                Check(Directory.GetFiles(stateFolder,"launcher-*.log").Length==beforePlay+1,"following normal Play stays quiet");
                Mode("failure"); Pump(renamed.Run("launch"));
                Check(!renamed.Ready && Directory.GetFiles(stateFolder,"launcher-*.log").Length==beforePlay+2,"failed normal Play retains a troubleshooting log");
                Mode("ready"); Pump(renamed.Run("status"));
                Directory.CreateDirectory(Path.Combine(fixture,"game"));
                foreach(var choice in new[]{new[]{"5","Jugar"},new[]{"4","Jouer"},new[]{"6","Gioca"},new[]{"1","Play"}}) {
                    File.WriteAllText(Path.Combine(fixture,"game","settings.toml"),"language = "+choice[0]+"\n[other]\nlanguage = 99\n");
                    Localization.ReadLanguage(fixture);
                    var button=Find<Button>(renamed,"PrimaryButton");Localization.Track(button);
                    Check(button.Content.ToString()==choice[1],"launcher follows root game language and can return to English");
                    Localization.Track(hint);
                    Check(hint.Text==Localization.Text(englishHint) && AutomationProperties.GetHelpText(button)==hint.Text,"community help and screen reader follow the game language");
                    var translated=new Launcher(fixture,true); translated.PreviewState("fresh");
                    Check(String.IsNullOrEmpty(AutomationProperties.GetHelpText(Find<Button>(translated,"PrimaryButton"))),"unprepared game has no community launch help");
                    translated.RenderSnapshot(Path.Combine(fixture,"single-play-"+choice[0]+".png"),"ready",920,650);
                    var help=Find<TextBlock>(translated,"ActionHint");
                    Check(help.Text==hint.Text && help.ActualHeight>0 && help.TranslatePoint(new Point(0,help.ActualHeight),Find<ScrollViewer>(translated,"DetailsScroll")).Y<=0,"localized community hint fits above menu at minimum width");
                    var folderButton=Find<Button>(renamed,"BrowseGameFolderButton");Localization.Track(folderButton);
                    Check(folderButton.Content.ToString()==Localization.Text("Choose game _folder"),"folder action follows the selected language");
                    Check(AutomationProperties.GetName(folderButton)==Localization.Text("Choose the extracted folder containing default.xex."),"folder action accessible name follows the selected language");
                    button.Content="Try again";Check(button.Content.ToString()==Localization.Text("Try again"),"status changes translate immediately");
                    button.Content="Play";
                    Check(Localization.Text("85% / user-profile-123") == "85% / user-profile-123","runtime values and identifiers stay intact");
                }
                var russianText = new Dictionary<string,string> {
                    {"Play", "Играть"}, {"Ready to return.", "Можно возвращаться."}, {"Play Condemned 2", "Играть в Condemned 2"},
                    {"Download and install", "Скачать и установить"}, {"Install from local ZIP…", "Установить из ZIP…"}, {"Remove", "Удалить"}
                };
                string source = Path.Combine(Environment.CurrentDirectory,"localization","ru","ui.json");
                string catalog = File.Exists(source) ? File.ReadAllText(source) :
                    new System.Web.Script.Serialization.JavaScriptSerializer().Serialize(russianText);
                string marker = Path.Combine(fixture,"launcher","russian","active.json");
                Directory.CreateDirectory(Path.GetDirectoryName(marker));
                foreach(bool enabled in new[]{true,false}) {
                    if (enabled) File.WriteAllText(marker,"{\"ui\":"+catalog+"}");
                    else File.Delete(marker);
                    Pump(renamed.Run(enabled ? "install-russian" : "remove-russian"));
                    Check(play.Content.ToString()==(enabled ? russianText["Play"] : "Play"),"Play tracks installed translation immediately");
                    Check(Find<TextBlock>(renamed,"Heading").Text==(enabled ? russianText["Ready to return."] : "Ready to return."),"heading tracks Russian catalog");
                    Check(AutomationProperties.GetName(play)==(enabled ? russianText["Play Condemned 2"] : "Play Condemned 2"),"accessible Play name follows language pack");
                    var menu = renamed.RussianMenu();
                    int index=0;
                    foreach(string key in new[]{"Download and install","Install from local ZIP…","Remove"})
                        Check(((MenuItem)menu.Items[index++]).Header.ToString()==(enabled ? russianText[key] : key),"translated menu action "+key);
                    if (enabled) new Launcher(fixture,true).RenderSnapshot(Path.Combine(fixture,"single-play-ru.png"),"ready",920,650);
                }
                string managedRoot=Path.Combine(fixture,"recompdata"), managedState=Path.Combine(managedRoot,"launcher");
                string inheritedData=Environment.GetEnvironmentVariable("RECOMPLAUNCHER_DATA");
                Directory.CreateDirectory(Path.Combine(managedState,"russian"));
                File.WriteAllText(Path.Combine(managedState,"active.json"),"{}");
                Directory.CreateDirectory(Path.Combine(managedRoot,"game"));
                File.WriteAllText(Path.Combine(managedRoot,"game","settings.toml"),"language = 5\n");
                var managed=new Launcher(fixture);
                File.WriteAllText(startup,""); Mode("startup-stale"); Pump(managed.CheckStartup(true));
                Check(!managed.Ready && File.ReadAllText(startup)=="status ","managed startup leaves preparation to RecompLauncher");
                Mode("managed"); Pump(managed.Run("status"));
                var managedPlay=Find<Button>(managed,"PrimaryButton");
                Check(managed.Ready && managedPlay.Content.ToString()=="Jugar","managed settings and backend share the same active game");
                Check(Find<Button>(managed,"CheckUpdatesButton").Visibility==Visibility.Collapsed,"managed games leave updates to RecompLauncher");
                Find<CheckBox>(managed,"ReduceMotion").IsChecked=true;
                Check(File.Exists(Path.Combine(managedState,"ui.json")),"managed UI preferences follow the selected game");
                File.WriteAllText(Path.Combine(managedRoot,"game","settings.toml"),"language = 1\n");
                string managedMarker=Path.Combine(managedState,"russian","active.json");
                File.WriteAllText(managedMarker,"{\"ui\":"+catalog+"}");
                Pump(managed.Run("install-russian",pack));
                Check(managedPlay.Content.ToString()=="Играть","managed Russian catalog is active");
                File.Delete(managedMarker);
                Pump(managed.Run("remove-russian"));
                Check(managedPlay.Content.ToString()=="Play","managed Russian removal restores English");
                Pump(managed.Run("launch"));
                Check(managed.Ready && Directory.GetFiles(managedState,"launcher-*.log").Length==2,"managed status and Play stay quiet while both language changes keep logs");
                Check(Environment.GetEnvironmentVariable("RECOMPLAUNCHER_DATA")==inheritedData,"managed worker environment remains private");
                foreach(string folder in new[]{"launcher",".launcher"}) {
                    Directory.CreateDirectory(Path.Combine(fixture,folder));
                    string standalone=Path.Combine(fixture,folder,"active.json");
                    File.WriteAllText(standalone,"{}");
                    Check(Launcher.DataDirectory(fixture)==fixture && Launcher.Worker(fixture,"status",null,null,null).EnvironmentVariables["RECOMPLAUNCHER_DATA"]==null,"standalone game takes precedence in "+folder);
                    File.Delete(standalone);
                    if(folder==".launcher") Directory.Delete(Path.Combine(fixture,folder));
                }
                Console.WriteLine("PASS "+checks+" launcher checks"); return 0;
            } catch(Exception ex) { Console.Error.WriteLine(ex); return 1; }
        }
    }
}
