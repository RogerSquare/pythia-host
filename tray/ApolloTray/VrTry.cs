using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;

namespace ApolloTray;

/// <summary>
/// One VR session of the open route from the command line, with no host asking for it: for trying
/// the driver with the stand-in headset of scripts/fork/vr-open, or with a real one.
/// </summary>
public static class VrTry
{
    public static async Task RunAsync(string file, string kit, int game, string headset, int seconds, int fps)
    {
        var began = DateTime.UtcNow;
        var lines = new List<string>();
        void Say(string what)
        {
            lock (lines) lines.Add($"{(DateTime.UtcNow - began).TotalSeconds,6:0.0} {what}");
            File.WriteAllLines(file, lines.ToList());
        }
        using var session = new VrSession();
        session.Changed += () =>
        {
            var now = session.Status;
            Say($"{now.Stage}, headset {(now.Headset ? "there" : "not there")}, game {(now.Game ? "there" : "not there")}{(now.Message == null ? "" : ": " + now.Message)}");
        };
        await session.StartAsync(game, new VrKit(kit), null, headset, new VrWanted(true, VrView.From(0, 0, fps)));
        // The time counts from when the game is there; two minutes for that, or for it to fail.
        DateTime? playing = null;
        while (session.Running && (playing == null ? DateTime.UtcNow - began < TimeSpan.FromMinutes(2) : DateTime.UtcNow - playing < TimeSpan.FromSeconds(seconds)))
        {
            if (playing == null && session.Status.Game) playing = DateTime.UtcNow;
            await Task.Delay(1000);
            if (session.Stats.Count > 0) Say(string.Join(", ", session.Stats.Select(n => $"{n.Key} {n.Value:0.#}")));
        }
        await session.EndAsync();
        Say(new VrSteamFiles().HasCopy ? "SteamVR's files are NOT all back" : "SteamVR's files are back");
    }
}
