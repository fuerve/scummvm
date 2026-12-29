// SPDX-License-Identifier: GPL-3.0-or-later
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text;
using System.Windows.Forms;
using Microsoft.Win32;

class Launcher {
    const string Title = "TLJ Enhanced";
    static string root = AppDomain.CurrentDomain.BaseDirectory;
    static string profile = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), Title);

    static bool IsGame(string path) {
        return !String.IsNullOrWhiteSpace(path) && File.Exists(Path.Combine(path, "x.xarc"))
            && File.Exists(Path.Combine(path, "chapters.ini"));
    }

    static IEnumerable<string> Candidates() {
        string known = Path.Combine(profile, "game.txt");
        if (File.Exists(known)) yield return File.ReadAllText(known);
        foreach (string hive in new [] { @"HKEY_LOCAL_MACHINE\SOFTWARE\", @"HKEY_LOCAL_MACHINE\SOFTWARE\WOW6432Node\" }) {
            yield return Registry.GetValue(hive + @"GOG.com\Games\1207658794", "path", null) as string;
            yield return Registry.GetValue(hive + @"Microsoft\Windows\CurrentVersion\Uninstall\Steam App 6310", "InstallLocation", null) as string;
        }
        foreach (DriveInfo drive in DriveInfo.GetDrives()) {
            if (drive.DriveType != DriveType.Fixed) continue;
            foreach (string folder in new [] { @"Games\GOG", "GOG Games", @"Program Files (x86)\GOG Galaxy\Games",
                    @"Program Files (x86)\Steam\steamapps\common", @"SteamLibrary\steamapps\common" })
                yield return Path.Combine(drive.Name, folder, "The Longest Journey");
        }
    }

    static string FindGame() {
        if ((Control.ModifierKeys & Keys.Shift) == 0)
            foreach (string p in Candidates()) if (IsGame(p)) return p;
        using (var picker = new FolderBrowserDialog()) {
            picker.ShowNewFolderButton = false;
            picker.Description = "Select The Longest Journey folder containing chapters.ini and x.xarc.";
            while (picker.ShowDialog() == DialogResult.OK) {
                if (IsGame(picker.SelectedPath)) return picker.SelectedPath;
                MessageBox.Show("Select the game folder containing both chapters.ini and x.xarc.", Title);
            }
        }
        return null;
    }

    static void OfferShortcut() {
        string link = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), Title + ".lnk");
        if (File.Exists(link) || MessageBox.Show("Create a desktop shortcut for TLJ Enhanced?", Title,
            MessageBoxButtons.YesNo) != DialogResult.Yes) return;
        try {
            dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
            dynamic shortcut = shell.CreateShortcut(link);
            shortcut.TargetPath = Application.ExecutablePath;
            shortcut.WorkingDirectory = root;
            shortcut.Save();
        } catch (Exception e) { MessageBox.Show("Could not create the shortcut. " + e.Message, Title); }
    }

    [STAThread]
    static int Main(string[] args) {
        bool test = args.Length == 2 && args[0] == "--check";
        try {
            Application.EnableVisualStyles();
            string exe = Path.Combine(root, "scummvm.exe");
            if (!File.Exists(exe)) throw new IOException("Extract the entire ZIP before starting Play TLJ.exe.");
            string game = test ? args[1] : FindGame();
            if (test) return IsGame(game) ? 0 : 2;
            if (game == null) return 0;
            string saves = Path.Combine(profile, "Saves");
            Directory.CreateDirectory(saves);
            string ini = Path.Combine(profile, "scummvm.ini");
            string known = Path.Combine(profile, "game.txt");
            bool first = !File.Exists(ini);
            if (first) File.WriteAllText(ini, "[scummvm]\r\nfullscreen=false\r\n\r\n[tlj-win]\r\nengineid=stark\r\ngameid=tlj\r\nplatform=windows\r\nsubtitles=true\r\naspect_ratio=true\r\nenable_assets_mod=true\r\npath=" + game + "\r\n", new UTF8Encoding(false));
            if (first || !File.Exists(known) || File.ReadAllText(known) != game) OfferShortcut();
            File.WriteAllText(known, game);
            string options = "--no-console --config=\"" + ini + "\" --savepath=\"" + saves + "\" --path=\"" +
                game.TrimEnd('\\') + "\" --extrapath=\"" + root.TrimEnd('\\') + "\" tlj-win";
            Process.Start(new ProcessStartInfo(exe, options) { WorkingDirectory = root, UseShellExecute = false });
            return 0;
        } catch (Exception e) {
            if (!test) MessageBox.Show(e.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}
