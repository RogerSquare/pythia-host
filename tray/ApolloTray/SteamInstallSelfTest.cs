using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace ApolloTray;

/// <summary>
/// Checks the parts of <see cref="SteamInstall"/> that only reckon: the record that makes Steam
/// fetch a game, a game's folder name, the choice of library folder, and the reading of how far
/// a download has got. Then says what this PC has (its library folders, the one a game would go
/// to, what is arriving now), which is read and never written. Asks nothing of Steam, starts and
/// stops nothing.
/// </summary>
public static class SteamInstallSelfTest
{
    /// <summary>Writes one line per check to <paramref name="file"/>. Returns how many failed.</summary>
    /// <summary>
    /// Once a second for <paramref name="seconds"/>: what the download meter makes of Steam on
    /// this PC, a line each time something has changed, added to <paramref name="file"/> as it
    /// goes. Reads only.
    /// </summary>
    public static async System.Threading.Tasks.Task WatchAsync(string file, int seconds, string? standInFolder = null, string? standInProcess = null)
    {
        var steam = standInFolder ?? SteamLibrary.SteamPath();
        File.WriteAllText(file, $"watching {(standInFolder == null ? "Steam" : "a stand-in for Steam")} at {steam ?? "(none)"} for {seconds} s, from {DateTime.Now:HH:mm:ss}\n");
        if (steam == null) return;
        var meter = standInProcess == null ? new SteamDownloadMeter() : new SteamDownloadMeter { ProcessName = standInProcess };
        var last = "";
        for (var second = 0; second < seconds; second++)
        {
            meter.ReadLog(steam);
            var written = meter.SteamWritten();
            var running = meter.Look(DateTime.Now, written);
            var records = SteamInstall.InProgress(steam);
            var said = (written is { } w ? $"Steam {w.Pid} has written {w.Bytes / 1_048_576.0:N1} MiB" : "no Steam")
                + (meter.Open is { } open ? $"; log: app {open.AppId} from {open.StageDone}/{open.StageTotal}" : "; log: none")
                + (running != null ? $"; reckoned {running.Share * 100:N1}% at {running.SharePerSecond * 100:N2}%/s" : "; reckoned: nothing")
                + "; records: " + (records.Count == 0 ? "none" : string.Join(", ", records.Values.Select(p => $"{p.AppId} {p.State} {p.Done}/{p.Total}")))
                + (running == null ? "" : $"; told: {Told(SteamInstall.With(records.TryGetValue(running.AppId, out var record) ? record : new InstallProgress(running.AppId, "starting", 0, 0), running))}");
            if (said != last) File.AppendAllText(file, $"{DateTime.Now:HH:mm:ss} {said}\n");
            last = said;
            await System.Threading.Tasks.Task.Delay(1000);
        }
        File.AppendAllText(file, $"done at {DateTime.Now:HH:mm:ss}\n");
    }

    static string Told(InstallProgress p) =>
        $"{p.State} {p.Done}/{p.Total}" + (p.Total > 0 ? $" = {100.0 * p.Done / p.Total:N1}%" : "") + (p.Rate > 0 ? $", {p.Rate * 8 / 1_000_000.0:N0} Mbit/s, {(p.Total - p.Done) / p.Rate} s left" : "");

    /// <summary>True when it ran without throwing.</summary>
    static bool Quiet(Action what)
    {
        try { what(); return true; } catch { return false; }
    }

    public static int Run(string file)
    {
        var lines = new List<string>();
        var failed = 0;
        void Check(string what, bool ok)
        {
            if (!ok) failed++;
            lines.Add($"{(ok ? "ok  " : "FAIL")} {what}");
        }

        // The record
        var text = SteamInstall.ManifestText(620, "Portal 2");
        var keys = SteamLibrary.TopLevelKeys(text);
        Check("record: Steam's own reader finds its four parts",
            keys.Count == 4 && keys["appid"] == "620" && keys["Universe"] == "1" && keys["installdir"] == "Portal 2" && keys["StateFlags"] == "1026");
        Check("record: it is not a game that is installed", SteamLibrary.ParseManifest(text, @"X:\Lib") == null);
        Check("record: it reads as asked for, not begun", SteamInstall.ParseProgress(text) is { AppId: 620, State: "starting", Total: 0, Done: 0 });
        Check("record: a quote in a folder name is kept as one", SteamLibrary.TopLevelKeys(SteamInstall.ManifestText(1, "A \"B\" C"))["installdir"] == "A \"B\" C");

        // A folder name from a game's name
        Check("folder: a plain name is itself", SteamInstall.InstallDirFor("ELDEN RING", 1245620) == "ELDEN RING");
        Check("folder: what Windows will not have is left out", SteamInstall.InstallDirFor("Half-Life: Alyx", 546560) == "Half-Life Alyx");
        Check("folder: no dot or space at its end", SteamInstall.InstallDirFor("Game Inc. ", 1) == "Game Inc");
        Check("folder: a name of nothing usable", SteamInstall.InstallDirFor("???", 42) == "App 42");
        Check("folder: runs of spaces become one", SteamInstall.InstallDirFor("A  /  B", 1) == "A B");

        // Which library folder
        Check("library: the one with the most room", SteamInstall.ChooseLibrary(new[] { (@"C:\Steam", 40, 100L), (@"D:\Lib", 0, 900L) }) == @"D:\Lib");
        Check("library: between equals, the one with the most games", SteamInstall.ChooseLibrary(new[] { (@"C:\Steam", 5, 500L), (@"D:\Lib", 9, 500L) }) == @"D:\Lib");
        Check("library: none", SteamInstall.ChooseLibrary(Array.Empty<(string, int, long)>()) == null);

        // How far a download has got
        var arriving = "\"AppState\"\n{\n\t\"appid\"\t\t\"1091500\"\n\t\"StateFlags\"\t\t\"1026\"\n\t\"BytesToDownload\"\t\t\"64000000000\"\n\t\"BytesDownloaded\"\t\t\"16000000000\"\n\t\"InstalledDepots\"\n\t{\n\t\t\"BytesToDownload\"\t\t\"1\"\n\t}\n}\n";
        Check("progress: a quarter of it here", SteamInstall.ParseProgress(arriving) is { AppId: 1091500, State: "downloading", Total: 64000000000, Done: 16000000000 });
        Check("progress: an installed game has none", SteamInstall.ParseProgress(arriving.Replace("\"1026\"", "\"4\"")) == null);
        Check("progress: never more than there is", SteamInstall.ParseProgress(arriving.Replace("\"16000000000\"", "\"99000000000\"")) is { Done: 64000000000 });
        Check("progress: not a record", SteamInstall.ParseProgress("half a fi") == null);

        // A download as it runs: Steam's log says which game and from where, what Steam has
        // written says how far. (The lines are Steam's own of 2026-12-27, the sizes Haste's.)
        var meter = new SteamDownloadMeter();
        var began = new DateTime(2026, 12, 27, 15, 14, 40, DateTimeKind.Local);
        const long toStage = 6_635_276_252, toFetch = 2_159_408_640;
        Check("meter: no download before Steam's log names one", meter.Look(began, new(57064, 1_000_000)) == null);
        meter.Look(began.AddSeconds(2), new(57064, 3_000_000));
        meter.Look(began.AddSeconds(4), new(57064, 5_000_000));
        meter.Read(new[]
        {
            "[2026-12-27 15:14:43] AppID 1796470 state changed : Update Required,Update Queued,Update Started,",
            "[2026-12-27 15:14:45] AppID 1796470 update canceled : Priority (Suspended)",
            "[2026-12-27 15:14:45] AppID 1796470 scheduler finished : staying in schedule (result Suspended, state 0x40a) ",
            "[2026-12-27 15:14:46] AppID 1796470 preallocated 168 files (6314 MB) ",
            "[2026-12-27 15:14:46] AppID 1796470 update started : download 0/2159408640, store 0/0, reuse 0/0, delta 0/0, stage 0/6635276252 ",
            "[2026-12-27 15:14:46] AppID 1796470 App update changed : Running Update,Downloading,Staging,",
            "[2026-12-27 15:14:46] Downloading 5865 chunks for depot 1796471 (468454796295784990)",
        });
        Check("meter: the log names the game, its sizes and when", meter.Open is { AppId: 1796470, DownloadDone: 0, DownloadTotal: toFetch, StageDone: 0, StageTotal: toStage } && meter.Open.At == began.AddSeconds(6));
        // Counted from what Steam had written at the last look before it began (5,000,000 at :44).
        var tenth = meter.Look(began.AddSeconds(8), new(57064, 5_000_000 + toStage / 10));
        Check("meter: a tenth of it written is a tenth", tenth is { AppId: 1796470, DownloadTotal: toFetch } && Math.Abs(tenth.Share - 0.1) < 0.0005);
        // (Four seconds since the look it is counted from, not the eight since Steam started.)
        Check("meter: its speed is reckoned from when it began", tenth != null && Math.Abs(tenth.SharePerSecond - 0.025) < 0.0005);
        DownloadEstimate? steady = tenth;
        for (var second = 10; second <= 20; second += 2)
            steady = meter.Look(began.AddSeconds(second), new(57064, 5_000_000 + toStage / 10 + toStage / 100 * (second - 8)));
        Check("meter: twelve seconds on at a hundredth a second", steady != null && Math.Abs(steady.Share - 0.22) < 0.0005 && Math.Abs(steady.SharePerSecond - 0.01) < 0.0005);
        var still = meter.Look(began.AddSeconds(40), new(57064, 5_000_000 + toStage / 10 + toStage / 100 * 12));
        Check("meter: standing still it has no speed, and does not go back", still != null && Math.Abs(still.Share - 0.22) < 0.0005 && still.SharePerSecond == 0);
        var over = meter.Look(began.AddSeconds(42), new(57064, 5_000_000 + toStage * 2));
        Check("meter: never all of it, whatever Steam has written", over != null && over.Share == SteamDownloadMeter.Most && over.SharePerSecond == 0);
        meter.Read(new[] { "[2026-12-27 15:15:19] AppID 1796470 App update changed : Running Update,Committing,", "[2026-12-27 15:15:20] AppID 1796470 finished update, 1 mounted depots (BuildID 23870627) : 1796471 (468454796295784990)," });
        Check("meter: over when Steam's log says so", meter.Open == null && meter.Look(began.AddSeconds(44), new(57064, 5_000_000 + toStage * 2)) == null);
        meter.Read(new[] { "[2026-12-27 15:20:00] AppID 620 update started : download 1000/4000, store 0/0, reuse 0/0, delta 0/0, stage 3000/12000 " });
        var resumed = meter.Look(began.AddSeconds(330), new(57064, 5_000_000 + toStage * 2 + 3000));
        Check("meter: one taken up again goes on from where Steam says it was", resumed is { AppId: 620, DownloadTotal: 4000 } && Math.Abs(resumed.Share - 0.5) < 0.0005);
        meter.Read(new[] { "[2026-12-27 15:20:30] AppID 730 update canceled : Priority (Suspended)" });
        Check("meter: another game's end is not this one's", meter.Open is { AppId: 620 });
        Check("meter: Steam closed, no figure", meter.Look(began.AddSeconds(340), null) == null);
        var again = meter.Look(began.AddSeconds(350), new(60000, 40_000));
        Check("meter: another Steam counts from nothing", again is { AppId: 620 } && Math.Abs(again.Share - 0.25) < 0.0005);

        var late = new SteamDownloadMeter();
        late.Read(new[] { "[2026-12-27 15:14:46] AppID 1796470 update started : download 0/2159408640, store 0/0, reuse 0/0, delta 0/0, stage 0/6635276252 " });
        var missed = late.Look(began.AddSeconds(30), new(57064, 3_000_000_000));
        var caught = late.Look(began.AddSeconds(32), new(57064, 3_000_000_000 + toStage / 10));
        Check("meter: a watch begun late counts from its first look, and says no more than it saw", missed is { Share: 0 } && caught != null && Math.Abs(caught.Share - 0.1) < 0.0005);

        // What a device is told: the record's figures with the running download's
        var record = new InstallProgress(1796470, "downloading", toFetch, 0);
        var half = new DownloadEstimate(1796470, 0.5, 0.01, toFetch);
        Check("told: the running download's figure where the record stands still", SteamInstall.With(record, half) is { State: "downloading", Total: toFetch, Done: toFetch / 2, Rate: toFetch / 100 });
        Check("told: the record's own figure where it is the larger", SteamInstall.With(record with { Done = toFetch / 4 * 3 }, half) is { Done: toFetch / 4 * 3 });
        Check("told: a record without sizes takes the download's", SteamInstall.With(new InstallProgress(1796470, "starting", 0, 0), half) is { State: "downloading", Total: toFetch, Done: toFetch / 2 });
        Check("told: another game's download changes nothing", SteamInstall.With(new InstallProgress(620, "downloading", 100, 10), half) is { Done: 10, Rate: 0 });
        Check("told: nothing running changes nothing", SteamInstall.With(record, null) == record);
        Check("told: one waiting on Steam's window stays so", SteamInstall.With(new InstallProgress(1796470, "asked", 0, 0), half) is { State: "asked" });

        // Steam's log as a file: read from where the last look ended, a line at a time
        var logFolder = Path.Combine(Path.GetTempPath(), "pythia-install-selftest-" + Guid.NewGuid().ToString("N"));
        try
        {
            Directory.CreateDirectory(Path.Combine(logFolder, "logs"));
            var logFile = Path.Combine(logFolder, "logs", "content_log.txt");
            File.WriteAllText(logFile, "[2026-12-27 15:14:40] Client version: 1\n[2026-12-27 15:14:46] AppID 1796470 update started : download 0/2159408640, store 0/0, reuse 0/0, delta 0/0, stage 0/6635276252 \r\n[2026-12-27 15:15:19] AppID 1796470 fini");
            var reader = new SteamDownloadMeter();
            reader.ReadLog(logFolder);
            Check("log file: a download begun, and a line half written left for later", reader.Open is { AppId: 1796470 });
            File.AppendAllText(logFile, "shed update, 1 mounted depots (BuildID 1) : 1796471 (1),\n");
            reader.ReadLog(logFolder);
            Check("log file: the rest of the line ends it", reader.Open == null);
            File.AppendAllText(logFile, "[2026-12-27 15:20:00] AppID 620 update started : download 0/10, store 0/0, reuse 0/0, delta 0/0, stage 0/30 \n");
            reader.ReadLog(logFolder);
            Check("log file: only what was added is read", reader.Open is { AppId: 620, StageTotal: 30 });
            File.WriteAllText(logFile, "[2026-12-28 09:00:00] Client version: 2\n");
            reader.ReadLog(logFolder);
            Check("log file: begun anew by Steam, nothing is running", reader.Open == null);
            Check("log file: none there", new SteamDownloadMeter().Open == null && Quiet(() => new SteamDownloadMeter().ReadLog(Path.Combine(logFolder, "nowhere"))));
        }
        finally
        {
            try { Directory.Delete(logFolder, true); } catch { }
        }

        // Steam's own collections: Favorites and Hidden, from the one file
        var collections = """
            [["user-collections.favorite",{"key":"user-collections.favorite","timestamp":1,"value":"{\"id\":\"favorite\",\"name\":\"Favorites\",\"added\":[620,1245620],\"removed\":[]}","version":"7"}],
             ["user-collections.hidden",{"key":"user-collections.hidden","timestamp":2,"value":"{\"id\":\"hidden\",\"name\":\"Hidden\",\"added\":[400,4000,3340853043],\"removed\":[10]}","version":"9"}],
             ["user-collections.uc-abc",{"key":"user-collections.uc-abc","timestamp":3,"is_deleted":true,"version":"3"}]]
            """;
        Check("collections: the hidden games, a shortcut's long number among them", SteamLibrary.ParseCollection(collections, SteamLibrary.HiddenCollection).SetEquals(new long[] { 400, 4000, 3340853043 }));
        Check("collections: the favorites are still their own", SteamLibrary.ParseFavorites(collections).SetEquals(new long[] { 620, 1245620 }));
        Check("collections: a file without a hidden collection", SteamLibrary.ParseCollection("[]", SteamLibrary.HiddenCollection).Count == 0);

        // This PC, read only
        lines.Add("");
        var steam = SteamLibrary.SteamPath();
        lines.Add($"this PC: Steam at {steam ?? "(none)"}; somebody signed in to a running Steam: {SteamInstall.SignedIn()}; a Steam game running: {SteamLibrary.RunningAppId() != 0}");
        if (steam != null)
        {
            var libraries = SteamInstall.Libraries(steam);
            foreach (var (folder, games, free) in libraries)
                lines.Add($"this PC: library {folder}: {games} record(s), {free / 1_000_000_000} GB free");
            lines.Add($"this PC: a new game would go to {SteamInstall.ChooseLibrary(libraries) ?? "(nowhere)"}");
            var arrivingNow = SteamInstall.InProgress(steam);
            lines.Add($"this PC: Steam's own collections: {SteamLibrary.Favorites(steam).Count} favorite(s), {SteamLibrary.Hidden(steam).Count} hidden");
            lines.Add(arrivingNow.Count == 0 ? "this PC: no record of a game that is not fully installed"
                : "this PC: not fully installed: " + string.Join(", ", arrivingNow.Values.Select(p => $"{p.AppId} {p.State} {p.Done}/{p.Total}")));
            // And what the download meter would go by, read only: Windows' count of what Steam has written, and the end of Steam's log.
            var here = new SteamDownloadMeter();
            here.ReadLog(steam);
            lines.Add(here.SteamWritten() is { } written
                ? $"this PC: the running Steam (process {written.Pid}) has written {written.Bytes / 1_048_576:N0} MiB since it started"
                : "this PC: no running Steam to ask what it has written");
            lines.Add(here.Open is { } open
                ? $"this PC: Steam's log says a download is running: app {open.AppId}, {open.StageDone}/{open.StageTotal} bytes to stage, begun {open.At:HH:mm:ss}"
                : "this PC: Steam's log names no download running");
        }

        lines.Add(failed == 0 ? "all passed" : $"{failed} failed");
        File.WriteAllLines(file, lines);
        return failed;
    }
}
