using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Threading.Tasks;

namespace ApolloTray;

/// <summary>
/// Checks <see cref="SteamWorkshop"/>: its reading of Steam's answers against made-up input, and
/// what it hands the host. Then says what this PC has (the Workshop items of SteamVR's that Steam
/// has fetched here) and, with a key stored, asks Steam for the first hundred environments and
/// says how many came and how many there are. It reads, writes that one file, and exits; the key
/// is used and never written anywhere.
/// </summary>
public static class SteamWorkshopSelfTest
{
    const string Sample = """
        {"response":{"total":4321,"next_cursor":"AoJ4abc==","publishedfiledetails":[
          {"result":1,"publishedfileid":"2006661698","title":"Half-Life: Alyx - Russell's Lab","short_description":"Russell's lab.","preview_url":"https://images.example/one.jpg",
           "file_size":"948769194","subscriptions":11,"lifetime_subscriptions":1424889,"favorited":3,"lifetime_favorited":4000,"time_created":1583000000,"time_updated":1584000000,
           "tags":[{"tag":"Tech","display_name":"Tech"},{"tag":"Destination","display_name":"Destination"},{"tag":"City"}],
           "children":[{"publishedfileid":"2006656803","sortorder":0,"file_type":0}]},
          {"result":1,"publishedfileid":123456789012,"title":"  A beach  ","file_description":"Long words about a beach.","file_size":1048576,"lifetime_subscriptions":"77"},
          {"result":9,"publishedfileid":"5","title":"Not shown by Steam"},
          {"result":1,"publishedfileid":"6","title":""},
          {"result":1,"publishedfileid":"7","title":"Banned","banned":true}
        ]}}
        """;

    /// <summary>Writes one line per check to <paramref name="file"/>. Returns how many failed.</summary>
    public static async Task<int> RunAsync(string file)
    {
        var lines = new List<string>();
        var failed = 0;
        void Check(string what, bool ok)
        {
            if (!ok) failed++;
            lines.Add($"{(ok ? "ok  " : "FAIL")} {what}");
        }

        var (items, next, total) = SteamWorkshop.Parse(Sample);
        Check("answer: two environments read, three left out (one Steam will not show, one with no title, one banned)", items.Count == 2);
        Check("answer: how many there are, and where the next ones begin", total == 4321 && next == "AoJ4abc==");
        var lab = items.FirstOrDefault(i => i.Id == 2006661698);
        Check("answer: a number written as text is read", lab is { Bytes: 948769194, Subscribers: 1424889, Favourites: 4000, Created: 1583000000, Updated: 1584000000 });
        Check("answer: its tags without the one every environment has", lab != null && lab.Tags.SequenceEqual(new[] { "Tech", "City" }));
        Check("answer: what it is built on", lab != null && lab.Needs.SequenceEqual(new[] { 2006656803L }));
        var beach = items.FirstOrDefault(i => i.Id == 123456789012);
        Check("answer: a number written as a number, a title trimmed, the long words where there are no short ones",
            beach is { Title: "A beach", About: "Long words about a beach.", Bytes: 1048576, Subscribers: 77 } && beach.Tags.Count == 0 && beach.Needs.Count == 0);
        Check("answer: nothing from something that is not an answer", SteamWorkshop.Parse("{}").Items.Count == 0 && SteamWorkshop.Parse("{\"response\":{}}").Items.Count == 0);

        var handed = JsonNode.Parse(SteamWorkshop.ForHost(new SteamWorkshop.Answer(items, total, new long[] { 123456789012 }, null) { Packs = new Dictionary<long, string> { [2006656803] = "Asset Pack" } },
            new long[] { 2006661698 }, DateTimeOffset.FromUnixTimeSeconds(1800000000), true));
        Check("for the host: numbers of items as text, which a web page reads whole",
            handed?["items"]?[0]?["id"]?.GetValue<string>() == "2006661698" && handed["here"]?[0]?.GetValue<string>() == "2006661698"
            && handed["trending"]?[0]?.GetValue<string>() == "123456789012" && handed["items"]?[0]?["needs"]?[0]?.GetValue<string>() == "2006656803");
        Check("for the host: the name of what one is built on", handed?["packs"]?["2006656803"]?.GetValue<string>() == "Asset Pack");
        Check("for the host: when it was fetched, how many there are, and no key", handed?["fetched"]?.GetValue<long>() == 1800000000
            && handed["total"]?.GetValue<int>() == 4321 && handed.ToJsonString().IndexOf("key=", StringComparison.Ordinal) < 0);

        // Kept and read back, in a folder of its own.
        var before = SteamWorkshop.Dir;
        var scratch = Path.Combine(Path.GetTempPath(), "pythia-workshop-selftest-" + Guid.NewGuid().ToString("N")[..8]);
        try
        {
            SteamWorkshop.Dir = scratch;
            Check("kept: nothing before anything was kept", SteamWorkshop.Kept() == null);
            SteamWorkshop.Keep(new SteamWorkshop.Answer(items, total, new long[] { 123456789012 }, null) { Packs = new Dictionary<long, string> { [2006656803] = "Asset Pack" } }, DateTimeOffset.FromUnixTimeSeconds(1800000000));
            var kept = SteamWorkshop.Kept();
            Check("kept: the list comes back as it went", kept is { } k && k.Answer.Items.Count == 2 && k.Answer.Items[0] == items[0] with { Tags = k.Answer.Items[0].Tags, Needs = k.Answer.Items[0].Needs }
                && k.Answer.Items[0].Tags.SequenceEqual(items[0].Tags) && k.Answer.Items[0].Needs.SequenceEqual(items[0].Needs)
                && k.Answer.Total == 4321 && k.Fetched.ToUnixTimeSeconds() == 1800000000 && k.Answer.Trending.SequenceEqual(new long[] { 123456789012 })
                && k.Answer.Packs.Count == 1 && k.Answer.Packs[2006656803] == "Asset Pack");

            // On this PC: folders that hold something count, empty ones and other names do not.
            var library = Path.Combine(scratch, "lib");
            var content = Path.Combine(library, "steamapps", "workshop", "content", SteamWorkshop.SteamVr.ToString());
            Directory.CreateDirectory(Path.Combine(content, "111"));
            File.WriteAllText(Path.Combine(content, "111", "111.vpk"), "x");
            Directory.CreateDirectory(Path.Combine(content, "222"));
            Directory.CreateDirectory(Path.Combine(content, "notes"));
            Check("on this PC: an item with files counts; an empty folder and another name do not",
                SteamWorkshop.Here(new[] { library, Path.Combine(scratch, "no such library") }).SequenceEqual(new long[] { 111 }));
        }
        finally
        {
            SteamWorkshop.Dir = before;
            try { Directory.Delete(scratch, true); } catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        }

        lines.Add("");
        lines.Add("This PC:");
        if (SteamLibrary.SteamPath() is string steam)
        {
            var here = SteamWorkshop.Here(SteamLibrary.LibraryFolders(steam));
            lines.Add($"  Workshop items of SteamVR's that Steam has here: {here.Count}" + (here.Count > 0 ? " (" + string.Join(", ", here.Take(12)) + (here.Count > 12 ? ", ..." : "") + ")" : ""));
        }
        else lines.Add("  Steam is not installed");

        var key = SteamOwned.KeyForSteam();
        if (key == null) lines.Add("  No Steam key is stored: Steam was not asked");
        else
        {
            var answer = await SteamWorkshop.FetchAsync(key, 100);
            if (answer.Error != null) lines.Add($"  Steam, asked for the first hundred environments: {answer.Error}");
            else
            {
                lines.Add($"  Steam, asked for the first hundred environments: {answer.Items.Count} came, of {answer.Total} in all; {answer.Trending.Count} on the rise; {answer.Packs.Count} named that they are built on ({string.Join(", ", answer.Packs.Values.Take(4))})");
                foreach (var item in answer.Items.Take(6))
                    lines.Add($"    {item.Id}  {item.Title}  ({item.Bytes / 1048576} MB, {item.Subscribers} subscribers, tags {string.Join("/", item.Tags)}, needs {item.Needs.Count}, picture {(item.Picture.StartsWith("https://") ? "yes" : "no")})");
                // What the host would be handed, beside the report: for trying the web console's page on.
                var onThisPc = SteamLibrary.SteamPath() is string path ? SteamWorkshop.Here(SteamLibrary.LibraryFolders(path)) : Array.Empty<long>();
                File.WriteAllText(file + ".catalog.json", SteamWorkshop.ForHost(answer, onThisPc, DateTimeOffset.UtcNow, true));
                Check("Steam: a hundred came, each with a title and a picture", answer.Items.Count == 100 && answer.Items.All(i => i.Title.Length > 0 && i.Picture.StartsWith("https://")));
                Check("Steam: in order of how many have each", answer.Items.Zip(answer.Items.Skip(1)).Count(p => p.First.Subscribers < p.Second.Subscribers) <= 10);
            }
        }

        lines.Insert(0, failed == 0 ? "All checks hold." : $"{failed} check(s) FAILED.");
        File.WriteAllLines(file, lines);
        return failed;
    }
}
