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
        }

        lines.Add(failed == 0 ? "all passed" : $"{failed} failed");
        File.WriteAllLines(file, lines);
        return failed;
    }
}
