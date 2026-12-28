// VEXX Launcher: unpacks the build tools, builds the game from the player's disc image, starts it.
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
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Interop;
using Microsoft.Win32;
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

    // The launcher speaks the language chosen for the game; English until one is chosen.
    static string ui = "en";
    static readonly string[] Others = { "fr", "es", "it", "pt" };
    static string T(string de, string en)
    {
        string[] o;
        if (ui == "de") return de;
        return ui != "en" && Texts.TryGetValue(en, out o) ? o[Array.IndexOf(Others, ui)] : en;
    }
    // English text in French, Spanish, Italian and Portuguese, the order of Others.
    static readonly Dictionary<string, string[]> Texts = new Dictionary<string, string[]> {
        { "The launcher is already running.", new[] { "Le launcher est déjà ouvert.", "El launcher ya está abierto.", "Il launcher è già aperto.", "O launcher já está aberto." } },
        { "The Xbox game, running natively on your PC", new[] { "Le jeu Xbox, en natif sur ton PC", "El juego de Xbox, nativo en tu PC", "Il gioco Xbox, nativo sul tuo PC", "O jogo da Xbox, nativo no teu PC" } },
        { "Saved games", new[] { "Sauvegardes", "Partidas", "Salvataggi", "Jogos guardados" } },
        { "Logs", new[] { "Journaux", "Registros", "Log", "Registos" } },
        { "Report a bug", new[] { "Signaler un bug", "Informar de un error", "Segnala un bug", "Reportar um erro" } },
        { "The report could not be made: ", new[] { "Le rapport n'a pas pu être créé : ", "No se pudo crear el informe: ", "Impossibile creare il rapporto: ", "Não foi possível criar o relatório: " } },
        { "Add to Steam", new[] { "Ajouter à Steam", "Añadir a Steam", "Aggiungi a Steam", "Adicionar à Steam" } },
        { "Starting from Steam opens", new[] { "Le lancement depuis Steam ouvre", "Al iniciar desde Steam se abre", "L'avvio da Steam apre", "Iniciar pela Steam abre" } },
        { "Launcher first", new[] { "D'abord le launcher", "Primero el launcher", "Prima il launcher", "Primeiro o launcher" } },
        { "Game directly", new[] { "Directement le jeu", "Directamente el juego", "Subito il gioco", "Diretamente o jogo" } },
        { "Steam has to restart to show VEXX. That ends running Steam games and pauses downloads. Restart Steam now?", new[] { "Steam doit redémarrer pour afficher VEXX. Cela ferme les jeux Steam en cours et met les téléchargements en pause. Redémarrer Steam maintenant ?", "Steam tiene que reiniciarse para mostrar VEXX. Eso cierra los juegos de Steam abiertos y pausa las descargas. ¿Reiniciar Steam ahora?", "Steam deve riavviarsi per mostrare VEXX. Questo chiude i giochi Steam aperti e mette in pausa i download. Riavviare Steam ora?", "A Steam tem de reiniciar para mostrar o VEXX. Isso fecha os jogos da Steam abertos e pausa as transferências. Reiniciar a Steam agora?" } },
        { "VEXX is in your Steam library.", new[] { "VEXX est dans ta bibliothèque Steam.", "VEXX está en tu biblioteca de Steam.", "VEXX è nella tua libreria di Steam.", "O VEXX está na tua biblioteca da Steam." } },
        { "VEXX could not be added to Steam: ", new[] { "Impossible d'ajouter VEXX à Steam : ", "No se pudo añadir VEXX a Steam: ", "Impossibile aggiungere VEXX a Steam: ", "Não foi possível adicionar o VEXX à Steam: " } },
        { "Steam did not close.", new[] { "Steam ne s'est pas fermé.", "Steam no se cerró.", "Steam non si è chiuso.", "A Steam não fechou." } },
        { "Sign in to Steam once first.", new[] { "Connecte-toi d'abord une fois à Steam.", "Primero inicia sesión una vez en Steam.", "Prima accedi una volta a Steam.", "Primeiro inicia sessão uma vez na Steam." } },
        { "Version {0} is out", new[] { "La version {0} est sortie", "Ya está la versión {0}", "È uscita la versione {0}", "Já saiu a versão {0}" } },
        { "Set up again", new[] { "Réinstaller", "Reinstalar", "Reinstalla", "Reinstalar" } },
        { "Choose your disc image", new[] { "Choisis ton image disque", "Elige tu imagen de disco", "Scegli l'immagine del disco", "Escolhe a tua imagem de disco" } },
        { "You need the ISO of your VEXX disc from Europe or the USA. The launcher builds the game from your ISO and needs about 4 GB of space. Your ISO is not changed and is not sent anywhere.", new[] { "Il te faut l'ISO de ton disque VEXX d'Europe ou des États-Unis. Le launcher construit le jeu à partir de ton ISO et a besoin d'environ 4 Go d'espace. Ton ISO n'est pas modifiée et n'est envoyée nulle part.", "Necesitas la ISO de tu disco de VEXX de Europa o de EE. UU. El launcher crea el juego a partir de tu ISO y necesita unos 4 GB de espacio. Tu ISO no se modifica ni se envía a ningún sitio.", "Ti serve la ISO del tuo disco di VEXX europeo o americano. Il launcher crea il gioco dalla tua ISO e richiede circa 4 GB di spazio. La tua ISO non viene modificata né inviata da nessuna parte.", "Precisas da ISO do teu disco de VEXX da Europa ou dos EUA. O launcher cria o jogo a partir da tua ISO e precisa de cerca de 4 GB de espaço. A tua ISO não é alterada nem enviada para lado nenhum." } },
        { "or drop the file on this window", new[] { "ou glisse le fichier dans cette fenêtre", "o arrastra el archivo a esta ventana", "oppure trascina il file in questa finestra", "ou arrasta o ficheiro para esta janela" } },
        { "Setting up VEXX", new[] { "Installation de VEXX", "Instalando VEXX", "Installazione di VEXX", "A instalar o VEXX" } },
        { "Cancel", new[] { "Annuler", "Cancelar", "Annulla", "Cancelar" } },
        { "Game", new[] { "Jeu", "Juego", "Gioco", "Jogo" } },
        { "Controls", new[] { "Commandes", "Controles", "Comandi", "Controlos" } },
        { "Display", new[] { "Affichage", "Pantalla", "Schermo", "Ecrã" } },
        { "Resolution", new[] { "Résolution", "Resolución", "Risoluzione", "Resolução" } },
        { "Move", new[] { "Se déplacer", "Moverse", "Muoversi", "Mover" } },
        { "Camera", new[] { "Caméra", "Cámara", "Telecamera", "Câmara" } },
        { "Mouse", new[] { "Souris", "Ratón", "Mouse", "Rato" } },
        { "Triggers", new[] { "Gâchettes", "Gatillos", "Grilletti", "Gatilhos" } },
        { "White, Black", new[] { "Blanc, Noir", "Blanco, Negro", "Bianco, Nero", "Branco, Preto" } },
        { "Enter Backspace", new[] { "Entrée Retour", "Intro Retroceso", "Invio Backspace", "Enter Retrocesso" } },
        { "Menu, full screen", new[] { "Menu, plein écran", "Menú, pantalla completa", "Menu, schermo intero", "Menu, ecrã inteiro" } },
        { "Save, load", new[] { "Sauver, charger", "Guardar, cargar", "Salva, carica", "Guardar, carregar" } },
        { "Change them in the game with F1. Pads work too", new[] { "À changer dans le jeu avec F1. Les manettes marchent aussi", "Se cambian en el juego con F1. También funciona con mando", "Si cambiano nel gioco con F1. Funziona anche il controller", "Mudam-se no jogo com F1. Também funciona com comando" } },
        { "Unpack tools", new[] { "Extraire les outils", "Extraer herramientas", "Estrarre gli strumenti", "Extrair ferramentas" } },
        { "Unpack ISO", new[] { "Extraire l'ISO", "Extraer la ISO", "Estrarre la ISO", "Extrair a ISO" } },
        { "Translate game code", new[] { "Traduire le code du jeu", "Traducir el código del juego", "Tradurre il codice del gioco", "Traduzir o código do jogo" } },
        { "Build program", new[] { "Construire le programme", "Compilar el programa", "Compilare il programma", "Compilar o programa" } },
        { "Window", new[] { "Fenêtre", "Ventana", "Finestra", "Janela" } },
        { "Full screen", new[] { "Plein écran", "Pantalla completa", "Schermo intero", "Ecrã inteiro" } },
        { "Game language: ", new[] { "Langue du jeu : ", "Idioma del juego: ", "Lingua del gioco: ", "Idioma do jogo: " } },
        { "Build the program again", new[] { "Reconstruire le programme", "Volver a compilar el programa", "Ricompilare il programma", "Compilar o programa de novo" } },
        { "The game data is already here. Only the program is built again; your saved games are kept.", new[] { "Les données du jeu sont déjà là. Seul le programme est reconstruit, tes sauvegardes sont conservées.", "Los datos del juego ya están aquí. Solo se vuelve a compilar el programa; tus partidas se conservan.", "I dati del gioco ci sono già. Viene ricompilato solo il programma, i tuoi salvataggi restano.", "Os dados do jogo já cá estão. Só o programa é compilado de novo; os teus jogos guardados mantêm-se." } },
        { "Build now", new[] { "Construire", "Compilar ahora", "Compila ora", "Compilar agora" } },
        { "Choose ISO", new[] { "Choisir l'ISO", "Elegir ISO", "Scegli la ISO", "Escolher ISO" } },
        { "Play", new[] { "Jouer", "Jugar", "Gioca", "Jogar" } },
        { "VEXX is running", new[] { "VEXX est lancé", "VEXX está en marcha", "VEXX è in esecuzione", "O VEXX está a correr" } },
        { "Setting not saved: ", new[] { "Réglage non enregistré : ", "Ajuste no guardado: ", "Impostazione non salvata: ", "Definição não guardada: " } },
        { "Choose the VEXX ISO", new[] { "Choisir l'ISO de VEXX", "Elegir la ISO de VEXX", "Scegli la ISO di VEXX", "Escolher a ISO do VEXX" } },
        { "Disc image", new[] { "Image disque", "Imagen de disco", "Immagine del disco", "Imagem de disco" } },
        { "All files", new[] { "Tous les fichiers", "Todos los archivos", "Tutti i file", "Todos os ficheiros" } },
        { "The launcher does not know this release of VEXX. It supports the disc from Europe and the one from the USA.", new[] { "Le launcher ne connaît pas cette version de VEXX. Il prend en charge le disque européen et le disque américain.", "El launcher no conoce esta versión de VEXX. Es compatible con el disco europeo y con el estadounidense.", "Il launcher non conosce questa versione di VEXX. Supporta il disco europeo e quello americano.", "O launcher não conhece esta versão do VEXX. Suporta o disco europeu e o americano." } },
        { "This file is not a readable Xbox disc image, or it is incomplete.", new[] { "Ce fichier n'est pas une image disque Xbox lisible, ou il est incomplet.", "Este archivo no es una imagen de disco de Xbox legible, o está incompleto.", "Questo file non è un'immagine di disco Xbox leggibile, oppure è incompleto.", "Este ficheiro não é uma imagem de disco Xbox legível, ou está incompleto." } },
        { "There is not enough disk space. Free about 4 GB and try again.", new[] { "Il n'y a pas assez d'espace disque. Libère environ 4 Go et réessaie.", "No hay espacio suficiente en el disco. Libera unos 4 GB e inténtalo de nuevo.", "Lo spazio su disco non basta. Libera circa 4 GB e riprova.", "Não há espaço suficiente no disco. Liberta cerca de 4 GB e tenta de novo." } },
        { "A download arrived damaged. Try again.", new[] { "Un téléchargement est arrivé endommagé. Réessaie.", "Una descarga llegó dañada. Inténtalo de nuevo.", "Un download è arrivato danneggiato. Riprova.", "Uma transferência chegou danificada. Tenta de novo." } },
        { "The tools could not be downloaded. Check your internet connection and try again.", new[] { "Impossible de télécharger les outils. Vérifie ta connexion Internet et réessaie.", "No se pudieron descargar las herramientas. Comprueba tu conexión a Internet e inténtalo de nuevo.", "Non è stato possibile scaricare gli strumenti. Controlla la connessione a Internet e riprova.", "Não foi possível descarregar as ferramentas. Verifica a tua ligação à Internet e tenta de novo." } },
        { "The launcher may not write to this folder. Move it to your Documents folder, for example.", new[] { "Le launcher n'a pas le droit d'écrire dans ce dossier. Déplace-le par exemple dans « Documents ».", "El launcher no puede escribir en esta carpeta. Muévelo, por ejemplo, a «Documentos».", "Il launcher non può scrivere in questa cartella. Spostalo per esempio in «Documenti».", "O launcher não pode escrever nesta pasta. Move-o, por exemplo, para «Documentos»." } },
        { "Setup failed. The logs have the details. ", new[] { "L'installation a échoué. Les détails sont dans les journaux. ", "La instalación ha fallado. Los detalles están en los registros. ", "L'installazione non è riuscita. I dettagli sono nei log. ", "A instalação falhou. Os detalhes estão nos registos. " } },
        { "The US disc has the game in English only", new[] { "Le disque américain ne contient le jeu qu'en anglais", "El disco estadounidense solo trae el juego en inglés", "Il disco americano contiene il gioco solo in inglese", "O disco americano só tem o jogo em inglês" } },
        { "unpacking", new[] { "extraction", "extrayendo", "estrazione", "a extrair" } },
        { "VEXX is still being set up. Cancel and quit?", new[] { "VEXX est encore en cours d'installation. Annuler et quitter ?", "VEXX aún se está instalando. ¿Cancelar y salir?", "VEXX è ancora in installazione. Annullare e uscire?", "O VEXX ainda está a ser instalado. Cancelar e sair?" } },
        { "VEXX ended unexpectedly. The log vexx.log shows what happened.", new[] { "VEXX s'est fermé de façon inattendue. Le journal vexx.log montre ce qui s'est passé.", "VEXX se cerró de forma inesperada. El registro vexx.log muestra lo que pasó.", "VEXX si è chiuso inaspettatamente. Il log vexx.log mostra cosa è successo.", "O VEXX fechou inesperadamente. O registo vexx.log mostra o que aconteceu." } },
        { "VEXX could not be started: ", new[] { "Impossible de lancer VEXX : ", "No se pudo iniciar VEXX: ", "Impossibile avviare VEXX: ", "Não foi possível iniciar o VEXX: " } },
    };

    readonly Window w;
    readonly Dictionary<string, TextBlock> steps = new Dictionary<string, TextBlock>();
    readonly Stopwatch clock = new Stopwatch();
    CancellationTokenSource cancel;
    static Process setup;
    Process game;
    static Action<double, string, string> Progress;     // percent, step, detail
    string newer, newerUrl;     // a later release on GitHub, if there is one
    static readonly string[][] Resolutions = {
        new[] { "480", "480p" }, new[] { "720", "720p" }, new[] { "1080", "1080p" }, new[] { "1440", "1440p" }, new[] { "2160", "4K" } };
    static string language, screen = "window", lines = "1080", steamStart = "launcher";

    T0 Get<T0>(string name) { return (T0)w.FindName(name); }
    TextBlock Text(string name) { return Get<TextBlock>(name); }
    Button Btn(string name) { return Get<Button>(name); }

    [STAThread]
    static int Main(string[] args)
    {
        LoadSettings();
        // For other launchers, see recomplauncher.json: --start is the game without this window, --prepare the setup without it.
        if (args.Contains("--start") && Installed()) return PlayOnly(true);
        if (args.Contains("--play") && steamStart == "game" && Installed()) return PlayOnly(false);     // --play: started from Steam
        bool first, prepare = args.Contains("--prepare");
        using (new Mutex(true, "VEXX Launcher " + Root.ToLowerInvariant().GetHashCode(), out first))
        {
            ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
            if (prepare) return Prepare(first, args.Where(a => a.StartsWith("--game=")).Select(a => a.Substring(7)).FirstOrDefault());
            if (!first)
            {
                MessageBox.Show(T("Der Launcher läuft schon.", "The launcher is already running."), "VEXX Launcher");
                return 0;
            }
            return new Application().Run(new Launcher().w);
        }
    }

    Launcher()
    {
        using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("Window.xaml"))
            w = (Window)XamlReader.Load(s);
        Get<Image>("Scene").Source = BitmapFrame.Create(Assembly.GetExecutingAssembly().GetManifestResourceStream("scene.jpg"),
                                                        BitmapCreateOptions.None, BitmapCacheOption.OnLoad);

        Progress = ShowProgress;
        var version = ReadLine("version.txt");
        if (version != null) Text("Version").Text = "Version " + version;
        for (int i = 0; i < StepKeys.Length; i++)
        {
            steps[StepKeys[i]] = new TextBlock { LineHeight = 20, Margin = new Thickness(0, 0, 0, 8) };
            Get<StackPanel>("Steps").Children.Add(steps[StepKeys[i]]);
        }
        Words();
        ShowSettings();

        Btn("Pick").Click += delegate { if (NeedsUpdate()) Install(null); else Pick(); };
        Btn("Reinstall").Click += delegate { Pick(); };
        Btn("Cancel").Click += delegate { Stop(); };
        Btn("Play").Click += delegate { Play(); };
        Btn("Saves").Click += delegate { Open("saves"); };
        Btn("Log").Click += delegate { Open("logs"); };
        Btn("Report").Click += delegate { Report(); };
        var menu = Get<Popup>("SteamMenu");
        Btn("Steam").Click += delegate { menu.IsOpen = true; };
        menu.Opened += delegate { Btn("SteamAdd").Focus(); };
        menu.Child.PreviewKeyDown += delegate(object s, KeyEventArgs e) { if (e.Key == Key.Escape) { menu.IsOpen = false; Btn("Steam").Focus(); } };
        Btn("SteamAdd").Click += delegate { menu.IsOpen = false; AddToSteam(); };
        Btn("Update").Click += delegate { Process.Start(newerUrl); };
        CheckForUpdate();
        foreach (var tab in new[] { "GameTab", "KeysTab" })
            Get<RadioButton>(tab).Checked += delegate { if (w.IsLoaded) Show(Text("PlayNote").Text); };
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

    // Every text that does not depend on the state; Show does the rest.
    void Words()
    {
        Text("Tagline").Text = T("Das Xbox-Spiel, nativ auf deinem PC", "The Xbox game, running natively on your PC");
        Btn("Saves").Content = T("Spielstände", "Saved games");
        Btn("Log").Content = T("Protokolle", "Logs");
        Btn("Reinstall").Content = T("Neu einrichten", "Set up again");
        Text("SteamLabel").Text = T("Start aus Steam öffnet", "Starting from Steam opens");
        Btn("SteamAdd").Content = T("Zu Steam hinzufügen", "Add to Steam");
        Btn("Report").Content = T("Fehler melden", "Report a bug");
        Btn("Update").Content = string.Format(T("Version {0} ist da", "Version {0} is out"), newer);
        Text("DropHint").Text = T("oder die Datei in dieses Fenster ziehen", "or drop the file on this window");
        Text("WorkTitle").Text = T("VEXX wird eingerichtet", "Setting up VEXX");
        Btn("Cancel").Content = T("Abbrechen", "Cancel");
        Get<RadioButton>("GameTab").Content = T("Spiel", "Game");
        Get<RadioButton>("KeysTab").Content = T("Steuerung", "Controls");
        Text("ScreenLabel").Text = T("Anzeige", "Display");
        Text("LinesLabel").Text = T("Auflösung", "Resolution");

        Get<StackPanel>("Keys").Children.Clear();
        // The keys as they come, vexx_keys_reset in src/vexx_input.c.
        foreach (var k in new[] {
            new[] { T("Laufen", "Move"), "W A S D" }, new[] { T("Kamera", "Camera"), T("Maus", "Mouse") },
            new[] { "A, B, X, Y", "Z X C V" }, new[] { T("Schultertasten", "Triggers"), "1 3" },
            new[] { T("Weiß, Schwarz", "White, Black"), "Q E" }, new[] { "Start, Back", T("Enter Rücktaste", "Enter Backspace") },
            new[] { T("Menü, Vollbild", "Menu, full screen"), "F1 F11" },
            new[] { T("Sichern, Laden", "Save, load"), "F5 F9" } })
        {
            var row = new DockPanel { Margin = new Thickness(0, 0, 0, 8) };
            row.Children.Add(new TextBlock { Text = k[0], Width = 176, Foreground = Look("Quiet"), VerticalAlignment = VerticalAlignment.Center });
            foreach (var key in k[1].Split(' '))
                row.Children.Add(new Border { Style = (Style)w.FindResource("Cap"), HorizontalAlignment = HorizontalAlignment.Left,
                    Child = new TextBlock { Text = key, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center } });
            row.LastChildFill = false;
            Get<StackPanel>("Keys").Children.Add(row);
        }
        Get<StackPanel>("Keys").Children.Add(new TextBlock {
            Text = T("Ändern im Spiel mit F1. Controller geht auch", "Change them in the game with F1. Pads work too"),
            Foreground = Look("Muted"), Margin = new Thickness(0, 12, 0, 0), TextWrapping = TextWrapping.Wrap });

        var names = new[] { T("Werkzeuge entpacken", "Unpack tools"), T("ISO entpacken", "Unpack ISO"),
                            T("Spielcode übersetzen", "Translate game code"), T("Programm bauen", "Build program") };
        for (int i = 0; i < StepKeys.Length; i++) steps[StepKeys[i]].Text = names[i];
    }

    [DllImport("dwmapi.dll")]
    static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int size);

    Brush Look(string name) { return (Brush)w.FindResource(name); }

    void ShowSettings()
    {
        foreach (var panel in new[] { "Languages", "Screens", "Lines", "SteamStart" })
            Get<WrapPanel>(panel).Children.Clear();
        // Short codes keep all six on one line; the full name stands in the label above them.
        foreach (var l in GameLanguages)
            Option("Languages", l[2].ToUpperInvariant(), l[0] == language, delegate { language = l[0]; SaveSettings(); Relabel(); }).ToolTip = l[1];
        ShowLanguage();
        Option("Screens", T("Fenster", "Window"), screen == "window", delegate { screen = "window"; SaveSettings(); });
        Option("Screens", T("Vollbild", "Full screen"), screen == "full", delegate { screen = "full"; SaveSettings(); });
        foreach (var l in Resolutions)
            Option("Lines", l[1], l[0] == lines, delegate { lines = l[0]; SaveSettings(); });
        Option("SteamStart", T("Erst den Launcher", "Launcher first"), steamStart == "launcher", delegate { steamStart = "launcher"; SaveSettings(); });
        Option("SteamStart", T("Direkt das Spiel", "Game directly"), steamStart == "game", delegate { steamStart = "game"; SaveSettings(); });
    }

    // After the player picks a language: the whole launcher in it. Later, as the click is still being handled.
    void Relabel()
    {
        ui = GameLanguages.First(l => l[0] == language)[2];
        w.Dispatcher.BeginInvoke((Action)delegate {
            Words();
            ShowSettings();
            Show(Text("PlayNote").Text);
            var chosen = Get<WrapPanel>("Languages").Children.OfType<RadioButton>().FirstOrDefault(r => r.IsChecked == true);
            if (chosen != null) chosen.Focus(); });
    }

    void ShowLanguage()
    {
        Text("LanguageLabel").Text = T("Sprache im Spiel: ", "Game language: ") + GameLanguages.First(l => l[0] == language)[1];
        // tools/setup.py builds from copies there for the American disc, which has only English.
        Text("LanguageHint").Text = T("Die US-Disc enthält das Spiel nur auf Englisch", "The US disc has the game in English only");
        Text("LanguageHint").Visibility = Visible(Directory.Exists(Root + "src/recomp/region"));
    }

    RadioButton Option(string panel, string label, bool on, RoutedEventHandler changed)
    {
        var r = new RadioButton { Content = label, GroupName = panel, IsChecked = on };
        r.Checked += changed;
        Get<WrapPanel>(panel).Children.Add(r);
        return r;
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
        bool keys = !work && Get<RadioButton>("KeysTab").IsChecked == true;
        Get<StackPanel>("Tabs").Visibility = Visible(!work);
        Get<StackPanel>("Keys").Visibility = Visible(keys);
        Get<StackPanel>("WorkPage").Visibility = Visible(work);
        Get<StackPanel>("PlayPage").Visibility = Visible(play && !keys);
        Get<StackPanel>("InstallPage").Visibility = Visible(!work && !play && !keys);
        Text("InstallTitle").Text = update ? T("Programm neu bauen", "Build the program again") : T("Wähle deine Disc-Kopie", "Choose your disc image");
        Text("InstallText").Text = update
            ? T("Die Spieldaten sind schon da. Nur das Programm wird neu gebaut, deine Spielstände bleiben erhalten.",
                "The game data is already here. Only the program is built again; your saved games are kept.")
            : T("Du brauchst die ISO deiner VEXX-Disc aus Europa oder den USA. Der Launcher baut aus der ISO das Spiel und braucht dafür rund 4 GB Platz. Deine ISO bleibt unverändert und wird nirgendwohin gesendet.",
                "You need the ISO of your VEXX disc from Europe or the USA. The launcher builds the game from your ISO and needs about 4 GB of space. Your ISO is not changed and is not sent anywhere.");
        Btn("Pick").Content = update ? T("Jetzt bauen", "Build now") : T("ISO auswählen", "Choose ISO");
        Text("DropHint").Visibility = Visible(!update);
        Text("Error").Text = Text("PlayNote").Text = message;
        Btn("Saves").Visibility = Visible(Directory.Exists(Root + "saves"));
        Btn("Log").Visibility = Visible(Directory.Exists(Root + "logs"));
        Btn("Reinstall").Visibility = Visible(!work && (play || update));
        Btn("Steam").Visibility = Visible(play && SteamPath() != null);
        Btn("Play").IsEnabled = Btn("Reinstall").IsEnabled = game == null;
        Btn("Play").Content = game == null ? T("Spielen", "Play") : T("VEXX läuft", "VEXX is running");
        ShowLanguage();     // after setting up, the disc may be another one
    }

    static Visibility Visible(bool on) { return on ? Visibility.Visible : Visibility.Collapsed; }

    // Asks GitHub once per start for the latest release; quiet when offline or when it fails.
    // GitHub sees the IP address, as with the downloads; nothing else is sent.
    void CheckForUpdate()
    {
        if (Environment.GetEnvironmentVariable("RECOMPLAUNCHER") == "1") return;    // it brings the updates itself
        var mine = ReadLine("version.txt");
        if (mine == null || !Regex.IsMatch(mine, @"^\d+(\.\d+)*$")) return;      // a copy from git says nothing here
        Task.Run(() => {
            try
            {
                var request = (HttpWebRequest)WebRequest.Create("https://api.github.com/repos/Barry2040/vexx-recompiled/releases/latest");
                request.UserAgent = "VEXX-Launcher";
                request.Timeout = request.ReadWriteTimeout = 8000;
                string json;
                using (var response = request.GetResponse())
                using (var reader = new StreamReader(response.GetResponseStream())) json = reader.ReadToEnd();
                var tag = Regex.Match(json, "\"tag_name\"\\s*:\\s*\"v?([0-9.]+)\"");
                var url = Regex.Match(json, "\"html_url\"\\s*:\\s*\"(https://github\\.com/Barry2040/vexx-recompiled/releases/[^\"]+)\"");
                if (!tag.Success || !url.Success || Compare(tag.Groups[1].Value, mine) <= 0) return;
                w.Dispatcher.BeginInvoke(new Action(() => {
                    newer = tag.Groups[1].Value; newerUrl = url.Groups[1].Value;
                    Words();
                    Btn("Update").Visibility = Visibility.Visible; }));
            }
            catch (Exception) { }
        });
    }

    // Compares versions like 0.10.2 and 0.9 part by part; missing parts count as 0.
    static int Compare(string a, string b)
    {
        var x = a.Split('.').Select(int.Parse).ToArray();
        var y = b.Split('.').Select(int.Parse).ToArray();
        for (int i = 0; i < Math.Max(x.Length, y.Length); i++)
        {
            int d = (i < x.Length ? x[i] : 0) - (i < y.Length ? y[i] : 0);
            if (d != 0) return Math.Sign(d);
        }
        return 0;
    }

    // Packs logs and system facts into vexx-report.zip and opens the bug form on GitHub.
    // No saves and no game data; the user's folders, name and PC name become placeholders.
    void Report()
    {
        string zip = Root + "vexx-report.zip", version = ReadLine("version.txt") ?? "";
        try
        {
            var hide = new List<string[]> {
                new[] { Path.GetFullPath(Root).TrimEnd('\\'), "<VEXX>" },
                new[] { Path.GetFullPath(Root).TrimEnd('\\').Replace('\\', '/'), "<VEXX>" },
                new[] { Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "%USERPROFILE%" } };
            foreach (var name in new[] { Environment.UserName, Environment.MachineName })
                if (name.Length >= 3) hide.Add(new[] { name, "<name>" });
            Func<string, string> clean = s => {
                foreach (var h in hide) s = Regex.Replace(s, Regex.Escape(h[0]), h[1], RegexOptions.IgnoreCase);
                return s; };

            var system = new StringBuilder();
            system.AppendLine("Version: " + version);
            system.AppendLine("Disc: " + (Directory.Exists(Root + "src/recomp/region") ? "USA" : File.Exists(Root + "game/default.xbe") ? "Europe" : "not set up"));
            const string nt = @"HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion";
            string build = Registry.GetValue(nt, "CurrentBuild", "0") + "", product = Registry.GetValue(nt, "ProductName", "") + "";
            int number;
            if (int.TryParse(build, out number) && number >= 22000) product = product.Replace("Windows 10", "Windows 11");   // Windows 11 still names itself 10 there
            system.AppendLine("Windows: " + product + " " + Registry.GetValue(nt, "DisplayVersion", "") + ", build " + build);
            system.AppendLine("CPU: " + Registry.GetValue(@"HKEY_LOCAL_MACHINE\HARDWARE\DESCRIPTION\System\CentralProcessor\0", "ProcessorNameString", "").ToString().Trim()
                + ", " + Environment.ProcessorCount + " threads");
            using (var gpus = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}"))
                if (gpus != null)
                    foreach (var id in gpus.GetSubKeyNames().Where(k => k.All(char.IsDigit)))
                        try { using (var gpu = gpus.OpenSubKey(id)) system.AppendLine("GPU: " + gpu.GetValue("DriverDesc") + ", driver " + gpu.GetValue("DriverVersion")); }
                        catch (System.Security.SecurityException) { }
            system.AppendLine("Screen: " + SystemParameters.PrimaryScreenWidth + " x " + SystemParameters.PrimaryScreenHeight);

            if (File.Exists(zip)) File.Delete(zip);
            using (var archive = ZipFile.Open(zip, ZipArchiveMode.Create))
            {
                Action<string, string> add = (name, text) => {
                    using (var writer = new StreamWriter(archive.CreateEntry(name).Open(), new UTF8Encoding(false))) writer.Write(clean(text)); };
                add("system.txt", system.ToString());
                foreach (var file in new[] { "logs/vexx.log", "logs/setup.log", "logs/build.log", "launcher.ini", "build/installed.txt" })
                {
                    if (!File.Exists(Root + file)) continue;
                    string text;    // the game may still be writing its log
                    using (var reader = new StreamReader(new FileStream(Root + file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)))
                        text = reader.ReadToEnd();
                    if (file == "logs/build.log") text = string.Join("\n", text.Split('\n').Reverse().Take(300).Reverse());
                    add(Path.GetFileName(file), text);
                }
            }
            Process.Start("explorer.exe", "/select,\"" + Path.GetFullPath(zip) + "\"");
            Process.Start("https://github.com/Barry2040/vexx-recompiled/issues/new?template=bug.yml&version=" + Uri.EscapeDataString(version));
        }
        catch (Exception e)
        {
            MessageBox.Show(w, T("Der Bericht ließ sich nicht erstellen: ", "The report could not be made: ") + e.Message, "VEXX Launcher");
        }
    }

    static void Open(string folder) { Process.Start("explorer.exe", "\"" + Path.GetFullPath(Root + folder) + "\""); }

    static void LoadSettings()
    {
        language = GameLanguages[0][0];
        var settings = File.Exists(Root + "launcher.ini") ? File.ReadAllLines(Root + "launcher.ini") : new string[0];
        foreach (var line in settings)
        {
            var kv = line.Split('=');
            if (kv.Length != 2) continue;
            if (kv[0] == "language" && GameLanguages.Any(l => l[0] == kv[1])) language = kv[1];
            if (kv[0] == "screen" && (kv[1] == "window" || kv[1] == "full")) screen = kv[1];
            if (kv[0] == "lines" && Resolutions.Any(l => l[0] == kv[1])) lines = kv[1];
            if (kv[0] == "steam" && (kv[1] == "launcher" || kv[1] == "game")) steamStart = kv[1];
        }
        ui = GameLanguages.First(l => l[0] == language)[2];
    }

    void SaveSettings()
    {
        var mine = new[] { "language=" + language, "screen=" + screen, "lines=" + lines, "steam=" + steamStart };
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
            await Task.Run(delegate { GetTools(token); RunSetup(iso == null ? "update" : "install", iso, token); });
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
            case "not-vexx": return T("Diese Fassung von VEXX kennt der Launcher nicht. Er unterstützt die Disc aus Europa und die aus den USA.",
                                      "The launcher does not know this release of VEXX. It supports the disc from Europe and the one from the USA.");
            case "bad-iso": return T("Diese Datei ist keine lesbare Xbox-Disc-Kopie oder sie ist unvollständig.",
                                     "This file is not a readable Xbox disc image, or it is incomplete.");
            case "no-game": return T("Wähle deine Disc-Kopie", "Choose your disc image");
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

    void ShowProgress(double percent, string step, string detail)
    {
        w.Dispatcher.BeginInvoke((Action)delegate {
            int at = Array.IndexOf(StepKeys, step);
            for (int i = 0; i < StepKeys.Length; i++)
                steps[StepKeys[i]].Foreground = Look(i == at ? "Text" : i < at ? "Moon" : "Muted");
            Get<ProgressBar>("Bar").Value = percent;
            Text("Detail").Text = string.Format("{0:0} %   {1:m\\:ss}   {2}", percent, clock.Elapsed, detail);
        });
    }

    // The setup without a window, for launchers that read "progress 0.4 Text" and "wrong-input ID REASON".
    static int Prepare(bool first, string copy)
    {
        var to = TextWriter.Synchronized(new StreamWriter(Console.OpenStandardOutput(), new UTF8Encoding(false)) { AutoFlush = true });
        var names = new Dictionary<string, string> { { "tools", "Unpacking the build tools" }, { "extract", "Unpacking your copy of the game" },
            { "translate", "Translating the game's code" }, { "compile", "Building the game" }, { "current", "Already built" } };
        Progress = (percent, step, detail) => to.WriteLine(string.Format(CultureInfo.InvariantCulture, "progress {0:0.###} {1} {2}", percent / 100, names[step], detail).TrimEnd());
        if (!first)
        {
            to.WriteLine(T("Der Launcher läuft schon.", "The launcher is already running."));
            return 1;
        }
        if (copy == null && Installed())
        {
            Progress(100, "current", "");
            return 0;
        }
        try
        {
            GetTools(CancellationToken.None);
            RunSetup("prepare", copy, CancellationToken.None);
            return 0;
        }
        catch (Exception e)
        {
            bool wrong = copy != null && e is SetupFailed && (e.Message == "not-vexx" || e.Message == "bad-iso");
            if (!wrong && e is SetupFailed && e.Message != "checksum")
                foreach (var line in File.ReadLines(Root + "logs/setup.log").Reverse().Take(8).Reverse()) to.WriteLine(line);
            to.WriteLine((wrong ? "wrong-input game " : "") + Explain(e));
            return 1;
        }
    }

    // The first quarter of the bar.
    static void GetTools(CancellationToken token)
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

    // From toolchain/downloads, which the release brings along; a copy from git has to download.
    static void Fetch(Download d, string file, long done, long total, CancellationToken token)
    {
        string local = Root + "toolchain/downloads/" + Path.GetFileName(d.Url);
        var request = File.Exists(local) ? WebRequest.Create(new Uri(Path.GetFullPath(local))) : WebRequest.Create(d.Url);
        var http = request as HttpWebRequest;
        if (http != null)
        {
            http.UserAgent = "setup";
            http.Timeout = http.ReadWriteTimeout = 30000;
        }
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

    static void Unzip(string file, string dir, long done, long total, CancellationToken token)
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
    static void RunSetup(string verb, string copy, CancellationToken token)
    {
        if (copy != null && copy.EndsWith("\\")) copy += ".";      // "D:\" would take the closing quote with it
        string error = null;
        var start = new ProcessStartInfo(Root + "toolchain/llvm-mingw/python/bin/python.exe",
            "-u tools/setup.py " + verb + (copy == null ? "" : " \"" + copy + "\"")) {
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

    // ---- Steam ----------------------------------------------------------

    static string SteamPath()
    {
        var path = Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam", "SteamPath", null) as string;
        return path != null && File.Exists(path + "/steam.exe") ? path : null;
    }

    // Steam keeps games of other origin in one file per account and may write over it while it runs.
    async void AddToSteam()
    {
        string steam = SteamPath(), title = "VEXX Launcher";
        if (steam == null) return;
        Btn("Steam").IsEnabled = false;
        try
        {
            string file = ShortcutsFile(steam), exe = Assembly.GetExecutingAssembly().Location;
            byte[] old = File.Exists(file) ? File.ReadAllBytes(file) : null;
            if (WithShortcut(old, exe) != old)
            {
                bool running = SteamRuns();
                if (running)
                {
                    if (MessageBox.Show(w, T("Steam muss neu starten, damit VEXX dort erscheint. Das beendet laufende Steam-Spiele und unterbricht Downloads. Steam jetzt neu starten?",
                            "Steam has to restart to show VEXX. That ends running Steam games and pauses downloads. Restart Steam now?"),
                            title, MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes) return;
                    Process.Start(steam + "/steam.exe", "-shutdown");
                    await Task.Run(delegate { for (int i = 0; i < 60 && SteamRuns(); i++) Thread.Sleep(500); });
                    if (SteamRuns()) throw new IOException(T("Steam hat sich nicht beendet.", "Steam did not close."));
                }
                try
                {
                    old = File.Exists(file) ? File.ReadAllBytes(file) : null;      // Steam may have written it while closing
                    File.WriteAllBytes(file + ".vexx-new", WithShortcut(old, exe));
                    if (old == null) File.Move(file + ".vexx-new", file);
                    else File.Replace(file + ".vexx-new", file, file + ".vexx-backup");
                }
                finally { if (running) Process.Start(steam + "/steam.exe"); }
            }
            MessageBox.Show(w, T("VEXX ist in deiner Steam-Bibliothek.", "VEXX is in your Steam library."), title);
        }
        catch (Exception e)
        {
            MessageBox.Show(w, T("VEXX ließ sich nicht zu Steam hinzufügen: ", "VEXX could not be added to Steam: ") + e.Message, title);
        }
        finally { Btn("Steam").IsEnabled = true; }
    }

    static bool SteamRuns() { return Process.GetProcessesByName("steam").Length > 0; }

    // Of the account that is signed in, else of the one that was last.
    static string ShortcutsFile(string steam)
    {
        long id = Convert.ToInt64(Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam\ActiveProcess", "ActiveUser", 0) ?? 0) & 0xFFFFFFFF;
        string users = steam + "/config/loginusers.vdf";
        if (id == 0 && File.Exists(users))
        {
            var last = Regex.Match(File.ReadAllText(users), "\"(\\d{17})\"\\s*\\{[^}]*\"MostRecent\"\\s*\"1\"", RegexOptions.IgnoreCase);
            if (last.Success) id = long.Parse(last.Groups[1].Value) & 0xFFFFFFFF;
        }
        string dir = steam + "/userdata/" + id + "/config";
        if (id == 0 || !Directory.Exists(dir)) throw new IOException(T("Melde dich zuerst einmal in Steam an.", "Sign in to Steam once first."));
        return dir + "/shortcuts.vdf";
    }

    // shortcuts.vdf with an entry for exe; the same array if it has one. Throws when the file is not as expected.
    internal static byte[] WithShortcut(byte[] old, string exe)
    {
        if (old == null || old.Length == 0) old = new byte[] { 0 }.Concat(Encoding.UTF8.GetBytes("shortcuts\0")).Concat(new byte[] { 8, 8 }).ToArray();
        int at = 1, last = -1, n;
        if (old[0] != 0 || ReadText(old, ref at).ToLowerInvariant() != "shortcuts") throw new InvalidDataException("shortcuts.vdf");
        bool there = false;
        SkipMap(old, ref at, 0, (depth, key, value) => {
            if (depth == 0 && int.TryParse(key, out n)) last = Math.Max(last, n);
            if (depth == 1 && key.ToLowerInvariant() == "exe" && string.Equals(value.Trim('"'), exe, StringComparison.OrdinalIgnoreCase)) there = true; });
        if (at != old.Length - 1 || old[at] != 8) throw new InvalidDataException("shortcuts.vdf");
        if (there) return old;

        var entry = new MemoryStream();
        var to = new BinaryWriter(entry);
        Action<byte, string> name = (type, s) => { to.Write(type); to.Write(Encoding.UTF8.GetBytes(s + "\0")); };
        Action<string, string> text = (key, s) => { name(1, key); to.Write(Encoding.UTF8.GetBytes(s + "\0")); };
        Action<string, uint> number = (key, v) => { name(2, key); to.Write(v); };
        name(0, (last + 1).ToString());
        using (var sha = SHA256.Create())       // any number of its own with the top bit set
            number("appid", BitConverter.ToUInt32(sha.ComputeHash(Encoding.UTF8.GetBytes(exe.ToLowerInvariant())), 0) | 0x80000000);
        text("AppName", "VEXX");
        text("Exe", "\"" + exe + "\"");
        text("StartDir", Path.GetDirectoryName(exe) + "\\");
        text("icon", exe);
        text("ShortcutPath", "");
        text("LaunchOptions", "--play");
        number("IsHidden", 0);
        number("AllowDesktopConfig", 1);
        number("AllowOverlay", 1);
        number("OpenVR", 0);
        number("LastPlayTime", 0);
        name(0, "tags");
        to.Write(new byte[] { 8, 8 });
        return old.Take(at - 1).Concat(entry.ToArray()).Concat(old.Skip(at - 1)).ToArray();
    }

    static string ReadText(byte[] b, ref int at)
    {
        int end = Array.IndexOf(b, (byte)0, at);
        if (end < 0) throw new InvalidDataException("shortcuts.vdf");
        string s = Encoding.UTF8.GetString(b, at, end - at);
        at = end + 1;
        return s;
    }

    // Steam's binary format: a type byte, a name, a value; 0 opens a map, 1 is text, 2 a 32-bit number, 8 closes the map.
    static void SkipMap(byte[] b, ref int at, int depth, Action<int, string, string> seen)
    {
        while (at < b.Length)
        {
            byte type = b[at++];
            if (type == 8) return;
            if (type > 2) break;
            string key = ReadText(b, ref at), value = "";
            if (type == 1) value = ReadText(b, ref at);
            seen(depth, key, value);
            if (type == 2) at += 4;
            if (type == 0) SkipMap(b, ref at, depth + 1, seen);
        }
        throw new InvalidDataException("shortcuts.vdf");
    }

    // ---- play -----------------------------------------------------------

    static ProcessStartInfo GameStart()
    {
        Directory.CreateDirectory(Root + "logs");
        var start = new ProcessStartInfo(Root + "build/vexx.exe") { WorkingDirectory = Root, UseShellExecute = false };
        start.EnvironmentVariables["RECOMP_LANGUAGE"] = language;
        start.EnvironmentVariables["RECOMP_FULLSCREEN"] = screen == "full" ? "1" : "0";
        start.EnvironmentVariables["VEXX_HEIGHT"] = lines;
        start.EnvironmentVariables["VEXX_LOG"] = "logs/vexx.log";
        return start;
    }

    static string Crashed()
    {
        return T("VEXX ist unerwartet beendet worden. Das Protokoll vexx.log zeigt, was passiert ist.",
                 "VEXX ended unexpectedly. The log vexx.log shows what happened.");
    }

    // For Steam: the game without the launcher's window. Stays until the game ends, so that Steam sees it running.
    // quiet: the caller reports a crash itself, from the exit code.
    static int PlayOnly(bool quiet)
    {
        string message;
        int code = 1;
        try
        {
            using (var p = Process.Start(GameStart()))
            {
                p.WaitForExit();
                code = p.ExitCode;
                message = code == 0 || quiet ? null : Crashed();
            }
        }
        catch (Win32Exception e) { message = T("VEXX ließ sich nicht starten: ", "VEXX could not be started: ") + e.Message; }
        if (message != null) MessageBox.Show(message, "VEXX Launcher");
        return code;
    }

    void Play()
    {
        string message = "";
        try
        {
            var p = new Process { StartInfo = GameStart(), EnableRaisingEvents = true };
            p.Exited += delegate {
                w.Dispatcher.BeginInvoke((Action)delegate {
                    game = null;
                    LoadSettings();     // may have been changed in the game's menu
                    ShowSettings();
                    Show(p.ExitCode == 0 ? "" : Crashed());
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
