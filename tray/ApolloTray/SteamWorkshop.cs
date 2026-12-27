using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading.Tasks;

namespace ApolloTray;

/// <summary>One SteamVR Home environment on Steam's Workshop.</summary>
/// <param name="Needs">Other Workshop items it is built on (an asset pack, mostly).</param>
public sealed record HomeItem(long Id, string Title, string About, string Picture, long Bytes, long Subscribers,
    long Favourites, long Created, long Updated, IReadOnlyList<string> Tags, IReadOnlyList<long> Needs);

/// <summary>
/// The environments people have made for SteamVR Home, from Steam's Workshop: the catalog the
/// host's web console browses, each one a place in waiting for a headset.
///
/// Steam lists the Workshop only to someone with a key of their own. It is the same key the
/// library uses (<see cref="SteamOwned"/>), under the same rules: sent to api.steampowered.com
/// and nowhere else, never logged, never handed to the host. The host gets the list.
///
/// What is asked for is public: titles, pictures, sizes, how many people have each. Nothing of
/// the owner's account is sent but the key, and nothing is changed on Steam: getting an
/// environment is the owner's own click on Subscribe in Steam.
/// </summary>
public static class SteamWorkshop
{
    /// <summary>SteamVR's number on Steam: its Workshop is where SteamVR Home's environments are.</summary>
    public const int SteamVr = 250820;
    /// <summary>The tag Steam gives an environment ("destination" was SteamVR Home's first name for one).</summary>
    public const string EnvironmentTag = "Destination";

    /// <summary>Where the last list is kept. Changed only by tests.</summary>
    public static string Dir = Log.Dir;
    static string ListFile => Path.Combine(Dir, "steamvr-home-catalog.json");
    static readonly HttpClient Http = new() { Timeout = TimeSpan.FromSeconds(30) };

    /// <summary>How long a fetched list is good for before Steam is asked again unprompted.</summary>
    public static readonly TimeSpan Fresh = TimeSpan.FromHours(24);
    /// <summary>The most environments kept: the most subscribed ones first.</summary>
    public const int Most = 6000;
    const int PerAsk = 100;

    /// <param name="Packs">The names of what environments are built on, where it is not an environment itself (asset packs), by number.</param>
    public sealed record Answer(IReadOnlyList<HomeItem> Items, int Total, IReadOnlyList<long> Trending, string? Error)
    {
        public IReadOnlyDictionary<long, string> Packs { get; init; } = new Dictionary<long, string>();
    }

    /// <summary>
    /// Asks Steam for the environments, the most subscribed first, and for the ones on the rise.
    /// The address carries the key, so nothing built from a request (the address, an exception's
    /// text) is ever returned or logged: only these fixed sentences.
    /// </summary>
    public static async Task<Answer> FetchAsync(string key, int most = Most, Action<int, int>? progress = null)
    {
        var items = new List<HomeItem>();
        var seen = new HashSet<long>();
        var total = 0;
        var cursor = "*";
        try
        {
            while (items.Count < most)
            {
                var (page, next, all, error) = await AskAsync(key, 9, cursor, PerAsk);     // 9: by how many have it
                if (error != null) return new(items, total, Array.Empty<long>(), items.Count > 0 ? null : error);
                total = Math.Max(total, all);
                foreach (var item in page) if (seen.Add(item.Id)) items.Add(item);
                progress?.Invoke(items.Count, total);
                if (page.Count == 0 || string.IsNullOrEmpty(next) || next == cursor) break;
                cursor = next;
            }
            // 3: by trend. One page is plenty for "what people are picking up now".
            var (rising, _, _, _) = await AskAsync(key, 3, "*", PerAsk);
            var packs = await NamesAsync(items.SelectMany(i => i.Needs).Where(n => !seen.Contains(n)).Distinct().Take(200).ToList());
            return new(items, total, rising.Select(i => i.Id).ToList(), null) { Packs = packs };
        }
        catch (HttpRequestException) { return new(items, total, Array.Empty<long>(), items.Count > 0 ? null : "Steam could not be reached"); }
        catch (TaskCanceledException) { return new(items, total, Array.Empty<long>(), items.Count > 0 ? null : "Steam took too long to answer"); }
        catch (JsonException) { return new(items, total, Array.Empty<long>(), items.Count > 0 ? null : "Steam's answer could not be read"); }
    }

    static async Task<(IReadOnlyList<HomeItem> Items, string? Next, int Total, string? Error)> AskAsync(string key, int order, string cursor, int count)
    {
        var none = Array.Empty<HomeItem>();
        var address = "https://api.steampowered.com/IPublishedFileService/QueryFiles/v1/"
            + $"?key={key}&appid={SteamVr}&query_type={order}&cursor={Uri.EscapeDataString(cursor)}&numperpage={count}"
            + $"&requiredtags%5B0%5D={EnvironmentTag}&return_tags=true&return_children=true&return_short_description=true"
            + "&strip_description_bbcode=true&days=30&format=json";
        using var response = await Http.GetAsync(address);
        if (response.StatusCode is HttpStatusCode.Unauthorized or HttpStatusCode.Forbidden) return (none, null, 0, "Steam did not accept the key");
        if (response.StatusCode == HttpStatusCode.TooManyRequests) return (none, null, 0, "Steam is refusing requests for now. Try again later");
        if (!response.IsSuccessStatusCode) return (none, null, 0, $"Steam answered with an error ({(int)response.StatusCode})");
        var (items, next, total) = Parse(await response.Content.ReadAsStringAsync());
        return (items, next, total, null);
    }

    /// <summary>
    /// The names of Workshop items by number, for what environments are built on. Steam tells
    /// anyone these, so the key is not sent. An item it does not name is left out.
    /// </summary>
    public static async Task<IReadOnlyDictionary<long, string>> NamesAsync(IReadOnlyList<long> ids)
    {
        var names = new Dictionary<long, string>();
        if (ids.Count == 0) return names;
        try
        {
            var form = new List<KeyValuePair<string, string>> { new("itemcount", ids.Count.ToString()) };
            for (var i = 0; i < ids.Count; i++) form.Add(new($"publishedfileids[{i}]", ids[i].ToString()));
            using var response = await Http.PostAsync("https://api.steampowered.com/ISteamRemoteStorage/GetPublishedFileDetails/v1/", new FormUrlEncodedContent(form));
            if (!response.IsSuccessStatusCode) return names;
            if (JsonNode.Parse(await response.Content.ReadAsStringAsync())?["response"]?["publishedfiledetails"] is not JsonArray list) return names;
            foreach (var item in list)
            {
                var id = Number(item?["publishedfileid"]);
                var title = Text(item?["title"]).Trim();
                if (id > 0 && title.Length > 0) names[id] = title;
            }
        }
        catch (Exception ex) when (ex is HttpRequestException or TaskCanceledException or JsonException) { }
        return names;
    }

    /// <summary>Reads one answer of Steam's: the environments in it, where the next ones begin, and how many there are in all.</summary>
    public static (IReadOnlyList<HomeItem> Items, string? Next, int Total) Parse(string json)
    {
        var items = new List<HomeItem>();
        var answer = JsonNode.Parse(json)?["response"];
        if (answer == null) return (items, null, 0);
        var total = (int)Math.Min(int.MaxValue, Number(answer["total"]));
        var next = answer["next_cursor"]?.GetValue<string>();
        if (answer["publishedfiledetails"] is not JsonArray list) return (items, next, total);
        foreach (var item in list)
        {
            if (item == null) continue;
            var id = Number(item["publishedfileid"]);
            var title = Text(item["title"]).Trim();
            // (result 1 is Steam's "fine"; anything else is an item it will not show)
            if (id <= 0 || title.Length == 0 || (item["result"] != null && Number(item["result"]) != 1)) continue;
            if (Number(item["banned"]) != 0 || (item["banned"] is JsonValue b && b.TryGetValue<bool>(out var banned) && banned)) continue;
            var about = Text(item["short_description"]);
            if (about.Length == 0) about = Text(item["file_description"]);
            if (about.Length > 600) about = about[..600].TrimEnd() + "...";
            var tags = (item["tags"] as JsonArray)?.Select(t => Text(t?["display_name"]) is { Length: > 0 } shown ? shown : Text(t?["tag"]))
                .Where(t => t.Length > 0 && !t.Equals(EnvironmentTag, StringComparison.OrdinalIgnoreCase)).Distinct().ToList() ?? new List<string>();
            var needs = (item["children"] as JsonArray)?.Select(c => Number(c?["publishedfileid"])).Where(n => n > 0).Distinct().ToList() ?? new List<long>();
            items.Add(new HomeItem(id, title, about, Text(item["preview_url"]), Number(item["file_size"]),
                Math.Max(Number(item["lifetime_subscriptions"]), Number(item["subscriptions"])),
                Math.Max(Number(item["lifetime_favorited"]), Number(item["favorited"])),
                Number(item["time_created"]), Number(item["time_updated"]), tags, needs));
        }
        return (items, next, total);
    }

    // Steam writes some numbers as numbers and some as text.
    static long Number(JsonNode? node)
    {
        if (node is not JsonValue value) return 0;
        if (value.TryGetValue<long>(out var number)) return number;
        if (value.TryGetValue<double>(out var real)) return (long)real;
        return value.TryGetValue<string>(out var text) && long.TryParse(text, out var parsed) ? parsed : 0;
    }

    static string Text(JsonNode? node) => node is JsonValue value && value.TryGetValue<string>(out var text) ? text : "";

    /// <summary>
    /// The Workshop items of SteamVR's that Steam has on this PC, by number: the folders under
    /// steamapps\workshop\content\250820 in each of Steam's library folders. Read only.
    /// </summary>
    public static IReadOnlyList<long> Here(IEnumerable<string> libraryFolders)
    {
        var here = new SortedSet<long>();
        foreach (var library in libraryFolders)
        {
            var folder = Path.Combine(library, "steamapps", "workshop", "content", SteamVr.ToString());
            try
            {
                if (!Directory.Exists(folder)) continue;
                foreach (var item in Directory.EnumerateDirectories(folder))
                    if (long.TryParse(Path.GetFileName(item), out var id) && id > 0 && Directory.EnumerateFileSystemEntries(item).Any()) here.Add(id);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        }
        return here.ToList();
    }

    /// <summary>
    /// The catalog as the host is given it: the list, what is on this PC, and when it was
    /// fetched. Numbers of Workshop items go as text, which a web page reads without rounding.
    /// </summary>
    public static string ForHost(Answer answer, IReadOnlyList<long> here, DateTimeOffset fetched, bool hasKey)
    {
        var tree = new JsonObject
        {
            ["fetched"] = fetched.ToUnixTimeSeconds(),
            ["total"] = answer.Total,
            ["key"] = hasKey,
            ["error"] = answer.Error,
            ["here"] = new JsonArray(here.Select(id => (JsonNode)id.ToString()).ToArray()),
            ["trending"] = new JsonArray(answer.Trending.Select(id => (JsonNode)id.ToString()).ToArray()),
            ["packs"] = new JsonObject(answer.Packs.Select(p => new KeyValuePair<string, JsonNode?>(p.Key.ToString(), p.Value))),
            ["items"] = new JsonArray(answer.Items.Select(i => (JsonNode)new JsonObject
            {
                ["id"] = i.Id.ToString(), ["title"] = i.Title, ["about"] = i.About, ["picture"] = i.Picture,
                ["bytes"] = i.Bytes, ["subs"] = i.Subscribers, ["favs"] = i.Favourites, ["created"] = i.Created, ["updated"] = i.Updated,
                ["tags"] = new JsonArray(i.Tags.Select(t => (JsonNode)t).ToArray()),
                ["needs"] = new JsonArray(i.Needs.Select(n => (JsonNode)n.ToString()).ToArray()),
            }).ToArray()),
        };
        return tree.ToJsonString();
    }

    /// <summary>Keeps a fetched list for next time.</summary>
    public static void Keep(Answer answer, DateTimeOffset fetched)
    {
        try
        {
            Directory.CreateDirectory(Dir);
            File.WriteAllText(ListFile, ForHost(answer, Array.Empty<long>(), fetched, true));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }

    /// <summary>The list kept from last time, and when it was fetched. Null when there is none that can be read.</summary>
    public static (Answer Answer, DateTimeOffset Fetched)? Kept()
    {
        try
        {
            if (!File.Exists(ListFile) || JsonNode.Parse(File.ReadAllText(ListFile)) is not JsonObject tree) return null;
            var items = (tree["items"] as JsonArray ?? new JsonArray()).Select(i => new HomeItem(
                Number(i?["id"]), Text(i?["title"]), Text(i?["about"]), Text(i?["picture"]), Number(i?["bytes"]), Number(i?["subs"]),
                Number(i?["favs"]), Number(i?["created"]), Number(i?["updated"]),
                (i?["tags"] as JsonArray)?.Select(Text).Where(t => t.Length > 0).ToList() ?? new List<string>(),
                (i?["needs"] as JsonArray)?.Select(Number).Where(n => n > 0).ToList() ?? new List<long>())).Where(i => i.Id > 0).ToList();
            var trending = (tree["trending"] as JsonArray)?.Select(Number).Where(n => n > 0).ToList() ?? new List<long>();
            var packs = (tree["packs"] as JsonObject)?.Where(p => long.TryParse(p.Key, out _) && Text(p.Value).Length > 0)
                .ToDictionary(p => long.Parse(p.Key), p => Text(p.Value)) ?? new Dictionary<long, string>();
            return (new Answer(items, (int)Number(tree["total"]), trending, null) { Packs = packs }, DateTimeOffset.FromUnixTimeSeconds(Number(tree["fetched"])));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or ArgumentOutOfRangeException)
        {
            return null;
        }
    }

    /// <summary>
    /// The catalog for the host: the kept list while it is fresh, else Steam's answer (kept for
    /// next time). <paramref name="fresh"/> asks Steam whatever is kept. Without a key, or when
    /// Steam cannot be asked, the kept list with a sentence saying why it is not newer.
    /// </summary>
    public static async Task<string> ForHostAsync(string steamPath, bool fresh)
    {
        var here = Here(SteamLibrary.LibraryFolders(steamPath));
        var kept = Kept();
        var key = SteamOwned.KeyForSteam();
        if (kept != null && !fresh && DateTimeOffset.UtcNow - kept.Value.Fetched < Fresh)
            return ForHost(kept.Value.Answer, here, kept.Value.Fetched, key != null);
        if (key == null)
            return ForHost((kept?.Answer ?? new Answer(Array.Empty<HomeItem>(), 0, Array.Empty<long>(), null)) with { Error = "No Steam key is stored on this PC" },
                here, kept?.Fetched ?? DateTimeOffset.FromUnixTimeSeconds(0), false);
        var answer = await FetchAsync(key);
        if (answer.Error == null && answer.Items.Count > 0)
        {
            var now = DateTimeOffset.UtcNow;
            Keep(answer, now);
            return ForHost(answer, here, now, true);
        }
        // Steam could not be asked: what was kept, with the reason.
        return ForHost((kept?.Answer ?? answer) with { Error = answer.Error ?? "Steam listed no environments" }, here,
            kept?.Fetched ?? DateTimeOffset.FromUnixTimeSeconds(0), true);
    }
}
