using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.CompilerServices;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Automation;
using System.Windows.Media;

namespace Condemned2 {
    internal static class Localization {
        static readonly Dictionary<string,string[]> captions = Load();
        static int language = 1;
        static Dictionary<string, string> russian;
        sealed class RussianCatalog {
            public Dictionary<string, string> ui { get; set; }
        }
        static Dictionary<string,string[]> Load() {
            var result = new Dictionary<string,string[]>(StringComparer.Ordinal);
            using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("Condemned2.UiText"))
            using (var reader = new StreamReader(stream)) {
                string line; var json = new JavaScriptSerializer();
                while ((line = reader.ReadLine()) != null) {
                    line = line.Trim(); if (!line.StartsWith("{")) continue;
                    var row = json.Deserialize<string[]>("[" + line.Substring(1, line.LastIndexOf('}') - 1) + "]");
                    result.Add(row[0], row);
                }
            }
            return result;
        }
        internal static string Text(string text) {
            if (text == null) return null;
            string translated;
            if (language == 12 && russian != null && russian.TryGetValue(text, out translated)) return translated;
            string[] row;
            if (captions.TryGetValue(text, out row)) return row[language == 5 ? 1 : language == 4 ? 2 : language == 6 ? 3 : 0];
            if(language != 1) foreach(var pair in captions) {
                int split=pair.Key.IndexOf("{}",StringComparison.Ordinal);if(split<0)continue;
                string prefix=pair.Key.Substring(0,split),suffix=pair.Key.Substring(split+2);
                if(text.Length<prefix.Length+suffix.Length || !text.StartsWith(prefix,StringComparison.Ordinal) || !text.EndsWith(suffix,StringComparison.Ordinal))continue;
                return Text(pair.Key).Replace("{}",text.Substring(prefix.Length,text.Length-prefix.Length-suffix.Length));
            }
            // Stage names are uppercase in the Windows layout.
            if (text.Length > 2 && text == text.ToUpperInvariant()) {
                foreach (var pair in captions) if (pair.Key.ToUpperInvariant() == text)
                    return Text(pair.Key).ToUpperInvariant();
            }
            return text;
        }
        sealed class Caption {
            internal DependencyProperty Property;
            internal object Source;
            internal bool Writing;
            internal void Apply(DependencyObject node) {
                if(!(Source is string)) return;
                string value=Text((string)Source);
                if(Object.Equals(node.GetValue(Property),value)) return;
                Writing=true;
                try { node.SetCurrentValue(Property,value); } finally { Writing=false; }
            }
        }
        static readonly ConditionalWeakTable<DependencyObject,List<Caption>> tracked = new ConditionalWeakTable<DependencyObject,List<Caption>>();
        internal static void Track(DependencyObject node) {
            List<Caption> existing;
            if(tracked.TryGetValue(node,out existing)) { foreach(var c in existing)c.Apply(node); return; }
            var list=new List<Caption>(); tracked.Add(node,list);
            var properties=new List<DependencyProperty>();
            if(node is TextBlock) properties.Add(TextBlock.TextProperty);
            if(node is ContentControl) properties.Add(ContentControl.ContentProperty);
            if(node is Button) properties.Add(AutomationProperties.HelpTextProperty);
            if(node is FrameworkElement) { properties.Add(FrameworkElement.ToolTipProperty); properties.Add(AutomationProperties.NameProperty); }
            foreach(var property in properties) {
                var caption=new Caption{Property=property,Source=node.GetValue(property)};list.Add(caption);
                DependencyPropertyDescriptor.FromProperty(property,node.GetType()).AddValueChanged(node,delegate {
                    if(caption.Writing)return;
                    caption.Source=node.GetValue(caption.Property);caption.Apply(node);
                });
                caption.Apply(node);
            }
        }
        internal static bool ReadLanguage(string root) {
            int next = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "es" ? 5 :
                CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "fr" ? 4 :
                CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "it" ? 6 : 1;
            string pack = Path.Combine(root, "launcher", "russian", "active.json");
            russian = null;
            try {
                if (File.Exists(pack) && new FileInfo(pack).Length <= 1048576) {
                    var data = new JavaScriptSerializer().Deserialize<RussianCatalog>(File.ReadAllText(pack));
                    if (data != null) russian = data.ui;
                    if (russian != null) next = 12;
                }
            } catch (IOException) {} catch (UnauthorizedAccessException) {} catch (ArgumentException) {} catch (InvalidOperationException) {}
            try {
                string file = Path.Combine(root,"game","settings.toml");
                if (!File.Exists(file)) file = Path.Combine(root,"settings.toml");
                if (File.Exists(file) && new FileInfo(file).Length <= 1048576) {
                    // Language is a root TOML property. Never read a same-named title table key.
                    foreach (string line in File.ReadLines(file)) {
                        if (line.TrimStart().StartsWith("[")) break;
                        var match = Regex.Match(line,@"^\s*language\s*=\s*(\d+)\s*(?:#.*)?$");
                        int value;
                        if (match.Success && Int32.TryParse(match.Groups[1].Value,out value) && value != 0)
                            next = value == 4 || value == 5 || value == 6 ? value : russian != null ? 12 : 1;
                    }
                }
            } catch (IOException) { return false; } catch (UnauthorizedAccessException) { return false; }
            bool changed = next != language; language = next; return changed;
        }
        internal static void Refresh(DependencyObject node) {
            Refresh(node,new HashSet<DependencyObject>());
        }
        static void Refresh(DependencyObject node,HashSet<DependencyObject> visited) {
            if(!visited.Add(node))return;
            Track(node);
            foreach(object child in LogicalTreeHelper.GetChildren(node)) {
                var dependency=child as DependencyObject;if(dependency!=null)Refresh(dependency,visited);
            }
            if(node is Visual)for(int i=0;i<VisualTreeHelper.GetChildrenCount(node);++i) Refresh(VisualTreeHelper.GetChild(node,i),visited);
        }
    }
}
