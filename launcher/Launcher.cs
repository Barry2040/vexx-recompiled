// VEXX Launcher: downloads the build tools, builds the game from the player's disc image, starts it.
// C# 5, so that the compiler that ships with Windows (.NET Framework 4) can build it: launcher/build.sh
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;

[assembly: AssemblyTitle("VEXX Launcher")]

class Download
{
    public string Url, Sha256, Dir;
    public long Size;
}

class SetupFailed : Exception
{
    public SetupFailed(string code) : base(code) { }
}

class Launcher
{
    static readonly string Root = AppDomain.CurrentDomain.BaseDirectory;
    static readonly Download[] Downloads = {
        new Download { Dir = "toolchain/llvm-mingw", Size = 190743735,
            Url = "https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-x86_64.zip",
            Sha256 = "3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797" },
        new Download { Dir = "toolchain/py", Size = 43911938,
            Url = "https://files.pythonhosted.org/packages/fc/a1/d8c4cfbf1a484915cdc4019597754e69d2a7a7d0d2397a9f1543f279decc/cmake-4.5.1-py3-none-win_amd64.whl",
            Sha256 = "0ed06e4d5cee956328663a33ad6b76f0ec36a8df611dba8b212c282776263fdb" },
        new Download { Dir = "toolchain/py", Size = 1273459,
            Url = "https://files.pythonhosted.org/packages/50/e6/6f06fdb6a9ed32b2f7cd9c036b92d5324112c3ef7080f2c71efc367d40dd/capstone-5.0.9-py3-none-win_amd64.whl",
            Sha256 = "732cedbbb56d42e723f14d7af6387f1454194a820b4b96b56d1e53f865ef85d0" },
        new Download { Dir = "toolchain/py", Size = 311798,
            Url = "https://files.pythonhosted.org/packages/3f/dd/3766b5f4d32e8a9b97d195496b0b01fbbe2e1a41669dab0cd6492a6ce199/ninja-1.13.2-py3-none-win_amd64.whl",
            Sha256 = "1293f4078278b70d0ee4b6cc8f3a9e030656c9b2f59909970343c4fe76070118" },
    };
    // Parts of the compiler package for other processors.
    static readonly string[] Unneeded = { "aarch64-w64-mingw32/", "armv7-w64-mingw32/", "i686-w64-mingw32/" };
    static readonly string[] StepKeys = { "tools", "extract", "translate", "compile" };
    // XC_LANGUAGE_* of the console; the game's own languages.
    static readonly string[][] GameLanguages = {
        new[] { "1", "English", "en" }, new[] { "3", "Deutsch", "de" }, new[] { "4", "Français", "fr" },
        new[] { "5", "Español", "es" }, new[] { "6", "Italiano", "it" }, new[] { "9", "Português", "pt" } };

    static readonly bool German = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "de";
    static string T(string de, string en) { return German ? de : en; }

    readonly Window w;
    readonly Dictionary<string, TextBlock> steps = new Dictionary<string, TextBlock>();
    readonly Stopwatch clock = new Stopwatch();
    CancellationTokenSource cancel;
    Process setup, game;
    static readonly string[][] Resolutions = {
        new[] { "480", "480p" }, new[] { "720", "720p" }, new[] { "1080", "1080p" }, new[] { "1440", "1440p" }, new[] { "2160", "4K" } };
    string language, screen = "window", lines = "1080";

    T0 Get<T0>(string name) { return (T0)w.FindName(name); }
    TextBlock Text(string name) { return Get<TextBlock>(name); }
    Button Btn(string name) { return Get<Button>(name); }

    [STAThread]
    static void Main()
    {
        bool first;
        using (new Mutex(true, "VEXX Launcher " + Root.ToLowerInvariant().GetHashCode(), out first))
        {
            if (!first)
            {
                MessageBox.Show(T("Der Launcher läuft schon.", "The launcher is already running."), "VEXX Launcher");
                return;
            }
            ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
            new Application().Run(new Launcher().w);
        }
    }

    Launcher()
    {
        using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("Window.xaml"))
            w = (Window)XamlReader.Load(s);
        Get<Image>("Scene").Source = BitmapFrame.Create(Assembly.GetExecutingAssembly().GetManifestResourceStream("scene.jpg"),
                                                        BitmapCreateOptions.None, BitmapCacheOption.OnLoad);
        LoadSettings();

        Text("Tagline").Text = T("Das Xbox-Spiel, nativ auf deinem PC", "The Xbox game, running natively on your PC");
        Btn("Saves").Content = T("Spielstände öffnen", "Open saved games");
        Btn("Log").Content = T("Protokolle öffnen", "Open logs");
        Btn("Reinstall").Content = T("Aus ISO neu einrichten", "Set up again from ISO");
        Text("InstallTitle").Text = T("Wähle deine Disc-Kopie", "Choose your disc image");
        Text("InstallText").Text = T(
            "Du brauchst die ISO deiner europäischen VEXX-Disc. Der Launcher lädt einmalig etwa 240 MB Werkzeuge, baut aus der ISO das Spiel und braucht dafür rund 4 GB Platz. Deine ISO bleibt unverändert und wird nirgendwohin gesendet.",
            "You need the ISO of your European VEXX disc. The launcher downloads about 240 MB of tools once, builds the game from your ISO and needs about 4 GB of space. Your ISO is not changed and is not sent anywhere.");
        Text("DropHint").Text = T("oder die Datei in dieses Fenster ziehen", "or drop the file on this window");
        Text("WorkTitle").Text = T("VEXX wird eingerichtet", "Setting up VEXX");
        Btn("Cancel").Content = T("Abbrechen", "Cancel");
        Text("LanguageLabel").Text = T("Sprache im Spiel", "Game language");
        Text("ScreenLabel").Text = T("Anzeige", "Display");
        Text("LinesLabel").Text = T("Auflösung", "Resolution");

        // The keys as they come, vexx_keys_reset in src/vexx_input.c.
        foreach (var k in new[] {
            new[] { T("Laufen", "Move"), "W A S D" }, new[] { T("Kamera", "Camera"), T("Maus", "Mouse") },
            new[] { "A, B, X, Y", "Z X C V" }, new[] { T("Schultertasten", "Triggers"), "1 3" },
            new[] { T("Weiß, Schwarz", "White, Black"), "Q E" }, new[] { "Start, Back", T("Enter Rücktaste", "Enter Backspace") },
            new[] { T("Menü, Vollbild", "Menu, full screen"), "F1 F11" },
            new[] { T("Sichern, Laden", "Save, load"), "F5 F9" } })
        {
            var row = new DockPanel { Margin = new Thickness(0, 0, 0, 4) };
            row.Children.Add(new TextBlock { Text = k[0], Width = 120, FontSize = 13, Foreground = Look("Quiet"), VerticalAlignment = VerticalAlignment.Center });
            foreach (var key in k[1].Split(' '))
                row.Children.Add(new Border { Style = (Style)w.FindResource("Cap"), HorizontalAlignment = HorizontalAlignment.Left,
                    Child = new TextBlock { Text = key, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center } });
            row.LastChildFill = false;
            Get<StackPanel>("Keys").Children.Add(row);
        }
        Get<StackPanel>("Keys").Children.Add(new TextBlock {
            Text = T("Ändern im Spiel mit F1. Controller geht auch", "Change them in the game with F1. Pads work too"),
            FontSize = 13, Foreground = Look("Muted"), Margin = new Thickness(0, 8, 0, 0) });

        var names = new[] { T("Werkzeuge laden", "Download tools"), T("ISO entpacken", "Unpack ISO"),
                            T("Spielcode übersetzen", "Translate game code"), T("Programm bauen", "Build program") };
        for (int i = 0; i < StepKeys.Length; i++)
        {
            steps[StepKeys[i]] = new TextBlock { Text = names[i], LineHeight = 20, Margin = new Thickness(0, 0, 0, 8) };
            Get<StackPanel>("Steps").Children.Add(steps[StepKeys[i]]);
        }
        ShowSettings();

        Btn("Pick").Click += delegate { if (NeedsUpdate()) Install(null); else Pick(); };
        Btn("Reinstall").Click += delegate { Pick(); };
        Btn("Cancel").Click += delegate { Stop(); };
        Btn("Play").Click += delegate { Play(); };
        Btn("Saves").Click += delegate { Open("saves"); };
        Btn("Log").Click += delegate { Open("logs"); };
        w.DragOver += delegate(object s, DragEventArgs e) {
            e.Effects = cancel == null && game == null && e.Data.GetDataPresent(DataFormats.FileDrop) ? DragDropEffects.Copy : DragDropEffects.None;
            e.Handled = true; };
        w.Drop += delegate(object s, DragEventArgs e) {
            var files = e.Data.GetData(DataFormats.FileDrop) as string[];
            if (files != null && files.Length == 1 && cancel == null && game == null) Install(files[0]); };
        w.Closing += Closing;
        w.SourceInitialized += delegate {
            int dark = 1;       // dark title bar; older Windows versions ignore it
            DwmSetWindowAttribute(new WindowInteropHelper(w).Handle, 20, ref dark, 4); };
        Show("");
    }

    [DllImport("dwmapi.dll")]
    static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int size);

    Brush Look(string name) { return (Brush)w.FindResource(name); }

    void ShowSettings()
    {
        foreach (var panel in new[] { "Languages", "Screens", "Lines" })
            Get<WrapPanel>(panel).Children.Clear();
        foreach (var l in GameLanguages)
            Option("Languages", l[1], l[0] == language, delegate { language = l[0]; SaveSettings(); });
        Option("Screens", T("Fenster", "Window"), screen == "window", delegate { screen = "window"; SaveSettings(); });
        Option("Screens", T("Vollbild", "Full screen"), screen == "full", delegate { screen = "full"; SaveSettings(); });
        foreach (var l in Resolutions)
            Option("Lines", l[1], l[0] == lines, delegate { lines = l[0]; SaveSettings(); });
    }

    void Option(string panel, string label, bool on, RoutedEventHandler changed)
    {
        var r = new RadioButton { Content = label, GroupName = panel, IsChecked = on };
        r.Checked += changed;
        Get<WrapPanel>(panel).Children.Add(r);
    }

    // ---- state ----------------------------------------------------------

    static string ReadLine(string file)
    {
        return File.Exists(Root + file) ? File.ReadAllText(Root + file).Trim() : null;
    }

    static bool Installed()
    {
        return File.Exists(Root + "build/vexx.exe") && ReadLine("build/installed.txt") == (ReadLine("version.txt") ?? "dev");
    }

    // The game files are there, only the program is missing or of another version.
    static bool NeedsUpdate() { return !Installed() && File.Exists(Root + "game/.complete"); }

    // The page for the current state, with a message for the player ("" for none).
    void Show(string message)
    {
        bool work = cancel != null, play = !work && Installed(), update = NeedsUpdate();
        Get<StackPanel>("WorkPage").Visibility = Visible(work);
        Get<StackPanel>("PlayPage").Visibility = Visible(play);
        Get<StackPanel>("InstallPage").Visibility = Visible(!work && !play);
        if (update)
        {
            Text("InstallTitle").Text = T("Programm neu bauen", "Build the program again");
            Text("InstallText").Text = T("Die Spieldaten sind schon da. Nur das Programm wird neu gebaut, deine Spielstände bleiben erhalten.",
                                         "The game data is already here. Only the program is built again; your saved games are kept.");
        }
        Btn("Pick").Content = update ? T("Jetzt bauen", "Build now") : T("ISO auswählen", "Choose ISO");
        Text("DropHint").Visibility = Visible(!update);
        Text("Error").Text = Text("PlayNote").Text = message;
        Btn("Saves").Visibility = Visible(Directory.Exists(Root + "saves"));
        Btn("Log").Visibility = Visible(Directory.Exists(Root + "logs"));
        Btn("Reinstall").Visibility = Visible(!work && (play || update));
        Btn("Play").IsEnabled = Btn("Reinstall").IsEnabled = game == null;
        Btn("Play").Content = game == null ? T("Spielen", "Play") : T("VEXX läuft", "VEXX is running");
    }

    static Visibility Visible(bool on) { return on ? Visibility.Visible : Visibility.Collapsed; }

    static void Open(string folder) { Process.Start("explorer.exe", "\"" + Path.GetFullPath(Root + folder) + "\""); }

    void LoadSettings()
    {
        language = (GameLanguages.FirstOrDefault(l => l[2] == CultureInfo.CurrentUICulture.TwoLetterISOLanguageName) ?? GameLanguages[0])[0];
        if (!File.Exists(Root + "launcher.ini")) return;
        foreach (var line in File.ReadAllLines(Root + "launcher.ini"))
        {
            var kv = line.Split('=');
            if (kv.Length != 2) continue;
            if (kv[0] == "language" && GameLanguages.Any(l => l[0] == kv[1])) language = kv[1];
            if (kv[0] == "screen" && (kv[1] == "window" || kv[1] == "full")) screen = kv[1];
            if (kv[0] == "lines" && Resolutions.Any(l => l[0] == kv[1])) lines = kv[1];
        }
    }

    void SaveSettings()
    {
        var mine = new[] { "language=" + language, "screen=" + screen, "lines=" + lines };
        try
        {
            // The menu in the game keeps its own settings in the same file.
            var others = File.Exists(Root + "launcher.ini") ? File.ReadAllLines(Root + "launcher.ini") : new string[0];
            File.WriteAllLines(Root + "launcher.ini",
                mine.Concat(others.Where(o => !mine.Any(m => m.Split('=')[0] == o.Split('=')[0]))).ToArray());
        }
        catch (Exception e) { Text("PlayNote").Text = T("Einstellung nicht gespeichert: ", "Setting not saved: ") + e.Message; }
    }

    // ---- setup ----------------------------------------------------------

    void Pick()
    {
        var d = new Microsoft.Win32.OpenFileDialog {
            Title = T("VEXX-ISO auswählen", "Choose the VEXX ISO"),
            Filter = T("Disc-Kopie", "Disc image") + " (*.iso)|*.iso|" + T("Alle Dateien", "All files") + "|*.*" };
        if (d.ShowDialog(w) == true) Install(d.FileName);
    }

    // iso == null: build with the game files already unpacked
    async void Install(string iso)
    {
        if (cancel != null) return;     // two at once would delete each other's files
        cancel = new CancellationTokenSource();
        var token = cancel.Token;
        clock.Restart();
        Progress(0, "tools", "");
        Show("");
        string error = "";
        try
        {
            await Task.Run(delegate { GetTools(token); RunSetup(iso, token); });
        }
        catch (Exception e)
        {
            if (!token.IsCancellationRequested) error = Explain(e);
        }
        cancel = null;
        Show(error);
        if (error != "" || !Installed()) return;
        w.Activate();
        Btn("Play").Focus();
    }

    static string Explain(Exception e)
    {
        while (e is AggregateException && e.InnerException != null) e = e.InnerException;
        switch (e is SetupFailed ? e.Message : "")
        {
            case "not-vexx": return T("Das ist nicht die europäische Fassung von VEXX. Andere Fassungen werden noch nicht unterstützt.",
                                      "This is not the European release of VEXX. Other releases are not supported yet.");
            case "bad-iso": return T("Diese Datei ist keine lesbare Xbox-Disc-Kopie oder sie ist unvollständig.",
                                     "This file is not a readable Xbox disc image, or it is incomplete.");
            case "disk-full": return T("Der Speicherplatz reicht nicht. Mach etwa 4 GB frei und versuch es noch einmal.",
                                       "There is not enough disk space. Free about 4 GB and try again.");
            case "checksum": return T("Ein Download ist beschädigt angekommen. Versuch es noch einmal.",
                                      "A download arrived damaged. Try again.");
        }
        if (e is WebException)
            return T("Die Werkzeuge ließen sich nicht laden. Prüf deine Internetverbindung und versuch es noch einmal.",
                     "The tools could not be downloaded. Check your internet connection and try again.");
        if (e is UnauthorizedAccessException)
            return T("In diesen Ordner darf der Launcher nicht schreiben. Verschieb ihn zum Beispiel nach „Dokumente“.",
                     "The launcher may not write to this folder. Move it to your Documents folder, for example.");
        return T("Das Einrichten ist fehlgeschlagen. Einzelheiten stehen in den Protokollen. ",
                 "Setup failed. The logs have the details. ") + "(" + e.Message + ")";
    }

    void Progress(double percent, string step, string detail)
    {
        w.Dispatcher.BeginInvoke((Action)delegate {
            int at = Array.IndexOf(StepKeys, step);
            for (int i = 0; i < StepKeys.Length; i++)
                steps[StepKeys[i]].Foreground = Look(i == at ? "Text" : i < at ? "Moon" : "Muted");
            Get<ProgressBar>("Bar").Value = percent;
            Text("Detail").Text = string.Format("{0:0} %   {1:m\\:ss}   {2}", percent, clock.Elapsed, detail);
        });
    }

    // The first quarter of the bar.
    void GetTools(CancellationToken token)
    {
        Directory.CreateDirectory(Root + "logs");
        long total = Downloads.Sum(d => d.Size), done = 0;
        foreach (var dir in Downloads.GroupBy(d => d.Dir))
        {
            string target = Path.GetFullPath(Root + dir.Key), temp = target + ".new";
            if (File.Exists(target + "/.complete"))
            {
                done += dir.Sum(d => d.Size);
                continue;
            }
            if (Directory.Exists(temp)) Directory.Delete(temp, true);
            Directory.CreateDirectory(temp);
            foreach (var d in dir)
            {
                string file = temp + ".zip";
                Fetch(d, file, done, total, token);
                done += d.Size;
                Unzip(file, temp, done, total, token);
                File.Delete(file);
            }
            File.WriteAllText(temp + "/.complete", "");
            if (Directory.Exists(target)) Directory.Delete(target, true);
            Directory.Move(temp, target);
        }
    }

    void Fetch(Download d, string file, long done, long total, CancellationToken token)
    {
        var request = (HttpWebRequest)WebRequest.Create(d.Url);
        request.UserAgent = "setup";
        request.Timeout = request.ReadWriteTimeout = 30000;
        using (var sha = SHA256.Create())
        {
            using (var response = request.GetResponse())
            using (var from = response.GetResponseStream())
            using (var to = File.Create(file))
            {
                var buffer = new byte[1 << 17];
                long got = 0, shown = 0;
                int n;
                while ((n = from.Read(buffer, 0, buffer.Length)) > 0)
                {
                    token.ThrowIfCancellationRequested();
                    to.Write(buffer, 0, n);
                    sha.TransformBlock(buffer, 0, n, null, 0);
                    got += n;
                    if (got - shown < 1000000) continue;
                    shown = got;
                    Progress(25.0 * (done + got) / total, "tools", (done + got) / 1000000 + " / " + total / 1000000 + " MB");
                }
                sha.TransformFinalBlock(buffer, 0, 0);
            }
            if (BitConverter.ToString(sha.Hash).Replace("-", "").ToLowerInvariant() != d.Sha256)
                throw new SetupFailed("checksum");
        }
    }

    void Unzip(string file, string dir, long done, long total, CancellationToken token)
    {
        Progress(25.0 * done / total, "tools", T("entpacken", "unpacking"));
        using (var zip = ZipFile.OpenRead(file))
        {
            // The compiler package has everything in one top folder, the wheels do not.
            string top = zip.Entries[0].FullName.Split('/')[0] + "/";
            if (!zip.Entries.All(e => e.FullName.StartsWith(top))) top = "";
            foreach (var e in zip.Entries)
            {
                token.ThrowIfCancellationRequested();
                string name = e.FullName.Substring(top.Length);
                if (name == "" || name.EndsWith("/") || Unneeded.Any(u => name.StartsWith(u))) continue;
                string path = Path.Combine(dir, name);
                Directory.CreateDirectory(Path.GetDirectoryName(path));
                e.ExtractToFile(path, true);
            }
        }
    }

    // The rest of the bar; tools/setup.py reports "@@ PERCENT STEP" or "@@ error CODE".
    void RunSetup(string iso, CancellationToken token)
    {
        string error = null;
        var start = new ProcessStartInfo(Root + "toolchain/llvm-mingw/python/bin/python.exe",
            "-u tools/setup.py " + (iso == null ? "update" : "install \"" + iso + "\"")) {
            WorkingDirectory = Root, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8 };
        start.EnvironmentVariables["PYTHONUTF8"] = "1";
        using (var log = TextWriter.Synchronized(new StreamWriter(Root + "logs/setup.log")))
        using (var p = new Process { StartInfo = start })
        {
            DataReceivedEventHandler read = delegate(object s, DataReceivedEventArgs e) {
                if (e.Data == null) return;
                log.WriteLine(e.Data);
                var f = e.Data.Split(' ');
                double percent;
                if (f.Length < 3 || f[0] != "@@") return;
                if (f[1] == "error") error = f[2];
                else if (double.TryParse(f[1], NumberStyles.Float, CultureInfo.InvariantCulture, out percent))
                    Progress(25 + 0.75 * percent, f[2] == "done" ? "compile" : f[2], ""); };
            p.OutputDataReceived += read;
            p.ErrorDataReceived += read;
            token.ThrowIfCancellationRequested();
            p.Start();
            setup = p;
            p.BeginOutputReadLine();
            p.BeginErrorReadLine();
            if (token.IsCancellationRequested) Kill(p);
            p.WaitForExit();
            setup = null;
            token.ThrowIfCancellationRequested();
            if (p.ExitCode != 0) throw new SetupFailed(error ?? "setup " + p.ExitCode);
        }
    }

    // With its children: python starts ninja, ninja starts the compilers.
    static void Kill(Process p)
    {
        Process.Start(new ProcessStartInfo("taskkill", "/T /F /PID " + p.Id) { CreateNoWindow = true, UseShellExecute = false }).WaitForExit();
    }

    void Stop()
    {
        if (cancel != null) cancel.Cancel();
        var p = setup;
        if (p != null) Kill(p);
    }

    void Closing(object sender, CancelEventArgs e)
    {
        if (cancel == null) return;
        if (MessageBox.Show(w, T("VEXX wird noch eingerichtet. Abbrechen und beenden?", "VEXX is still being set up. Cancel and quit?"),
                "VEXX Launcher", MessageBoxButton.YesNo, MessageBoxImage.Question) == MessageBoxResult.Yes) Stop();
        else e.Cancel = true;
    }

    // ---- play -----------------------------------------------------------

    void Play()
    {
        Directory.CreateDirectory(Root + "logs");
        var start = new ProcessStartInfo(Root + "build/vexx.exe") { WorkingDirectory = Root, UseShellExecute = false };
        start.EnvironmentVariables["RECOMP_LANGUAGE"] = language;
        start.EnvironmentVariables["RECOMP_FULLSCREEN"] = screen == "full" ? "1" : "0";
        start.EnvironmentVariables["VEXX_HEIGHT"] = lines;
        start.EnvironmentVariables["VEXX_LOG"] = "logs/vexx.log";
        string message = "";
        try
        {
            var p = new Process { StartInfo = start, EnableRaisingEvents = true };
            p.Exited += delegate {
                w.Dispatcher.BeginInvoke((Action)delegate {
                    game = null;
                    LoadSettings();     // may have been changed in the game's menu
                    ShowSettings();
                    Show(p.ExitCode == 0 ? "" : T("VEXX ist unerwartet beendet worden. Das Protokoll vexx.log zeigt, was passiert ist.",
                                                  "VEXX ended unexpectedly. The log vexx.log shows what happened."));
                    w.WindowState = WindowState.Normal;
                    w.Activate(); }); };
            p.Start();
            game = p;
            w.WindowState = WindowState.Minimized;
        }
        catch (Win32Exception e)
        {
            message = T("VEXX ließ sich nicht starten: ", "VEXX could not be started: ") + e.Message;
        }
        Show(message);
    }
}
