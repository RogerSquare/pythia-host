using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using Microsoft.Win32;

namespace ApolloTray;

/// <summary>How far a game that is not installed yet has got, as Steam's own files say.</summary>
/// <param name="State">
/// "starting": asked for, Steam has not begun yet. "downloading": Steam is fetching it.
/// "asked": Steam's own install window is up on this PC, waiting for an answer there.
/// </param>
/// <param name="Rate">
/// How many of <paramref name="Total"/>'s bytes arrive in a second at the moment, where that is
/// known (a download reckoned as it runs, see <see cref="SteamDownloadMeter"/>); 0 where it is not.
/// </param>
public sealed record InstallProgress(int AppId, string State, long Total, long Done, long Rate = 0);

/// <summary>
/// Starts a Steam download without Steam's install window, and reads how far downloads have got.
///
/// Steam has no command for installing a game unasked: its own link ("steam://install/620")
/// always opens a window on this PC to choose a drive and confirm. What it does honour is a
/// game's record in a library folder ("appmanifest_620.acf") that says the game needs fetching.
/// It reads those records when it starts. So: write the record, restart Steam quietly, and see
/// that Steam takes the record up. Where it does not (a game the account does not own after
/// all, a Steam that reads the record differently one day), the record is taken away again
/// and Steam's own window is opened, as before.
///
/// This is how other launchers do it; Valve documents none of it. Nothing is written for a
/// game that already has a record, and Steam is never restarted under a running game.
/// </summary>
public static class SteamInstall
{
    /// <summary>Steam's flags for "needs an update, and one has been started": what makes it fetch.</summary>
    const string NeedsFetching = "1026";

    /// <summary>The record that tells Steam to fetch a game. Tabs between the parts, as Steam writes its own.</summary>
    public static string ManifestText(int appId, string installDir) =>
        "\"AppState\"\n{\n" +
        $"\t\"appid\"\t\t\"{appId}\"\n" +
        "\t\"Universe\"\t\t\"1\"\n" +
        $"\t\"installdir\"\t\t\"{installDir.Replace("\\", "\\\\").Replace("\"", "\\\"")}\"\n" +
        $"\t\"StateFlags\"\t\t\"{NeedsFetching}\"\n" +
        "}\n";

    /// <summary>
    /// A folder name for a game, from its name: what Windows will not have in a file name is
    /// left out. (Steam keeps the folder a record names; most games' own folder is their name.)
    /// </summary>
    public static string InstallDirFor(string name, int appId)
    {
        var kept = new string(name.Where(c => !Path.GetInvalidFileNameChars().Contains(c) && c >= ' ').ToArray());
        kept = Regex.Replace(kept, @"\s+", " ").Trim().TrimEnd('.', ' ');
        return kept.Length > 0 ? kept : $"App {appId}";
    }

    /// <summary>
    /// The library folder a new game goes to: the one with the most room (room is why a second
    /// library is made), and between equals the one that holds the most games. Only folders
    /// that are there count: Steam goes on listing a library whose drive has gone. Null when
    /// none is there.
    /// </summary>
    public static string? ChooseLibrary(IEnumerable<(string Folder, int Games, long Free)> libraries) =>
        libraries.OrderByDescending(l => l.Free).ThenByDescending(l => l.Games).Select(l => l.Folder).FirstOrDefault();

    /// <summary>Each library folder that is present, with how many games it holds and how much room it has.</summary>
    public static IReadOnlyList<(string Folder, int Games, long Free)> Libraries(string steamPath)
    {
        var found = new List<(string, int, long)>();
        foreach (var library in SteamLibrary.LibraryFolders(steamPath))
        {
            var apps = Path.Combine(library, "steamapps");
            if (!Directory.Exists(apps)) continue;
            long free = 0;
            try { free = new DriveInfo(Path.GetPathRoot(Path.GetFullPath(library))!).AvailableFreeSpace; } catch { }
            int games = 0;
            try { games = Directory.EnumerateFiles(apps, "appmanifest_*.acf").Count(); } catch { }
            found.Add((library, games, free));
        }
        return found;
    }

    /// <summary>Where a game's record is, in any library folder. Null when it has none.</summary>
    public static string? ManifestPath(string steamPath, int appId) =>
        SteamLibrary.LibraryFolders(steamPath)
            .Select(l => Path.Combine(l, "steamapps", $"appmanifest_{appId}.acf"))
            .FirstOrDefault(File.Exists);

    /// <summary>
    /// What a record says of a game that is not fully installed: how much there is to fetch and
    /// how much is here. Null for a record of a game that is installed, or one that cannot be read.
    /// </summary>
    public static InstallProgress? ParseProgress(string text)
    {
        var keys = SteamLibrary.TopLevelKeys(text);
        if (!keys.TryGetValue("appid", out var idText) || !int.TryParse(idText, out var id)) return null;
        if (!keys.TryGetValue("StateFlags", out var flagsText) || !int.TryParse(flagsText, out var flags)) return null;
        if ((flags & 4) != 0) return null;      // fully installed
        long total = keys.TryGetValue("BytesToDownload", out var t) && long.TryParse(t, out var tv) ? tv : 0;
        long done = keys.TryGetValue("BytesDownloaded", out var d) && long.TryParse(d, out var dv) ? dv : 0;
        // Before Steam has taken the record up it has no sizes: asked for, not begun.
        return new InstallProgress(id, total > 0 ? "downloading" : "starting", total, Math.Min(done, total));
    }

    /// <summary>
    /// A game's progress with what is reckoned of the download Steam is working on, where that
    /// is this game: the larger of the two figures (the record's is Steam's own, and stands
    /// still between the moments Steam writes it), with how fast it goes. A game Steam's record
    /// has no sizes for yet takes them from the download.
    /// </summary>
    public static InstallProgress With(InstallProgress progress, DownloadEstimate? running)
    {
        if (running == null || running.AppId != progress.AppId || progress.State == "asked") return progress;
        var total = progress.Total > 0 ? progress.Total : running.DownloadTotal;
        if (total <= 0) return progress;
        var done = Math.Min(total, Math.Max(progress.Done, (long)(running.Share * total)));
        return new InstallProgress(progress.AppId, "downloading", total, done, (long)(running.SharePerSecond * total));
    }

    /// <summary>Every game with a record that is not fully installed, by Steam's number for it.</summary>
    public static IReadOnlyDictionary<int, InstallProgress> InProgress(string steamPath)
    {
        var found = new Dictionary<int, InstallProgress>();
        foreach (var library in SteamLibrary.LibraryFolders(steamPath))
        {
            var apps = Path.Combine(library, "steamapps");
            if (!Directory.Exists(apps)) continue;
            foreach (var file in Directory.EnumerateFiles(apps, "appmanifest_*.acf"))
            {
                try
                {
                    if (ParseProgress(File.ReadAllText(file)) is { } progress) found.TryAdd(progress.AppId, progress);
                }
                catch (IOException) { /* Steam is rewriting it; the next look has it */ }
                catch (UnauthorizedAccessException) { }
            }
        }
        return found;
    }

    /// <summary>Somebody is signed in to the Steam that is running.</summary>
    public static bool SignedIn()
    {
        using var k = Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam\ActiveProcess");
        return k?.GetValue("ActiveUser") is int user && user != 0;
    }

    static bool SteamIsRunning() => Process.GetProcessesByName("steam").Length > 0;

    /// <summary>
    /// Has Steam taken a record up: rewritten it, or made the game's folder of what is arriving.
    /// </summary>
    static bool TakenUp(string manifest, string written, string library, int appId)
    {
        try
        {
            if (Directory.Exists(Path.Combine(library, "steamapps", "downloading", appId.ToString()))) return true;
            return File.Exists(manifest) && File.ReadAllText(manifest) != written;
        }
        catch (IOException) { return true; }    // held open by Steam: it is at work on it
        catch (UnauthorizedAccessException) { return false; }
    }

    /// <summary>
    /// Starts the downloads of these games without Steam's window. Returns, for each game, whether
    /// Steam took it up. One that it did not has had its record taken away again, and is the
    /// caller's to hand to Steam's own window.
    ///
    /// Steam is closed and started again, hidden. The caller sees to it that nothing is being
    /// played on this PC or streamed from it.
    /// </summary>
    public static async Task<IReadOnlyDictionary<int, bool>> StartQuietlyAsync(string steamPath, IReadOnlyList<(int AppId, string Name)> games, Action<string> say)
    {
        var outcome = games.ToDictionary(g => g.AppId, _ => false);
        var library = ChooseLibrary(Libraries(steamPath));
        var exe = Path.Combine(steamPath, "steam.exe");
        if (library == null || !File.Exists(exe)) return outcome;

        // The records, for the games that have none.
        var written = new Dictionary<int, (string Path, string Text)>();
        foreach (var (appId, name) in games)
        {
            if (ManifestPath(steamPath, appId) != null)
            {
                say($"\"{name}\" ({appId}) has a record already: Steam knows of it");
                outcome[appId] = true;
                continue;
            }
            var path = Path.Combine(library, "steamapps", $"appmanifest_{appId}.acf");
            var text = ManifestText(appId, InstallDirFor(name, appId));
            try
            {
                File.WriteAllText(path, text);
                written[appId] = (path, text);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                say($"\"{name}\" ({appId}): its record could not be written in {library}. {ex.Message}");
            }
        }
        if (written.Count == 0) return outcome;

        // Steam reads the records when it starts.
        say($"restarting Steam, hidden, to begin {written.Count} download(s) into {library}");
        var wasRunning = SteamIsRunning();
        if (wasRunning)
        {
            try { Process.Start(new ProcessStartInfo(exe, "-shutdown") { UseShellExecute = false }); } catch { }
            for (var waited = 0; waited < 60 && SteamIsRunning(); waited++) await Task.Delay(1000);
        }
        if (SteamIsRunning())
        {
            say("Steam did not close: the records are taken away again");
            TakeAway(written);
            return outcome;
        }
        try { Process.Start(new ProcessStartInfo(exe, "-silent") { UseShellExecute = false }); }
        catch (Exception ex)
        {
            say($"Steam could not be started: {ex.Message}");
            TakeAway(written);
            return outcome;
        }

        // Up to two minutes for Steam to come up, sign in and take each record up.
        var waiting = new HashSet<int>(written.Keys);
        for (var waited = 0; waited < 120 && waiting.Count > 0; waited++)
        {
            await Task.Delay(1000);
            foreach (var appId in waiting.ToList())
            {
                if (!TakenUp(written[appId].Path, written[appId].Text, library, appId)) continue;
                waiting.Remove(appId);
                outcome[appId] = true;
                say($"Steam has taken up app {appId} after {waited + 1} s");
            }
        }
        // What Steam left alone goes back as it was, for Steam's own window.
        TakeAway(waiting.ToDictionary(id => id, id => written[id]));
        foreach (var appId in waiting) say($"Steam did not take up app {appId}: its record is taken away again");
        return outcome;
    }

    /// <summary>Removes records written here, but only ones still as they were written.</summary>
    static void TakeAway(IReadOnlyDictionary<int, (string Path, string Text)> records)
    {
        foreach (var (path, text) in records.Values)
        {
            try
            {
                if (File.Exists(path) && File.ReadAllText(path) == text) File.Delete(path);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        }
    }
}
