using System;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace ApolloTray;

/// <summary>What a headset shows: the pixels of one eye, and how many pictures a second.</summary>
public sealed record VrView(int Width, int Height, int Fps)
{
    /// <summary>For a headset that does not say. Built-in graphics can nearly keep up with it (scripts/fork/vr-open).</summary>
    public static readonly VrView Usual = new(2560, 2400, 90);

    /// <summary>
    /// From the numbers a headset gave, 0 being "not said". The driver only takes sides that divide
    /// by 32, and asks for a new start of SteamVR over any others.
    /// </summary>
    public static VrView From(int width, int height, int fps) =>
        width <= 0 || height <= 0 ? Usual with { Fps = fps > 0 ? fps : Usual.Fps }
        : new VrView((width + 31) / 32 * 32, (height + 31) / 32 * 32, fps > 0 ? fps : Usual.Fps);
}

/// <summary>How a headset asked for its session. The open route is the one that works with any graphics card.</summary>
public sealed record VrWanted(bool Open, VrView View)
{
    public static readonly VrWanted CloudXr = new(false, VrView.Usual);
}

/// <summary>
/// The SteamVR driver of the open route: ALVR's, with a few changes of ours (scripts/fork/vr-open/
/// patch_host.py). It squeezes the edges of the picture and encodes it on whatever card the PC has,
/// so it needs no program beside it: SteamVR loads it, it connects to the headset, and that is all.
///
/// It is spoken to through one file in its folder, session.json. We write what we want before
/// SteamVR starts; it fills in the rest, and keeps writing there how the connection is doing.
/// </summary>
public sealed class VrOpenDriver
{
    /// <summary>The headset listens here; the PC connects. So the PC needs no opening in its firewall.</summary>
    public const int HeadsetPort = 9944;
    /// <summary>The tracking universe of this driver: the name SteamVR keeps its room under.</summary>
    public const string Universe = "2";
    /// <summary>The name of the one headset the driver knows. Its address is what counts.</summary>
    const string Headset = "pythia.headset";

    readonly string _file;

    public VrOpenDriver(string folder) { _file = Path.Combine(folder, "session.json"); }

    /// <summary>Whether the driver can reach this address: it knows only the older kind (IPv4).</summary>
    public static bool Reaches(string? address) =>
        IPAddress.TryParse(address, out var ip) && ip.AddressFamily == AddressFamily.InterNetwork && !ip.Equals(IPAddress.Any);

    /// <summary>
    /// Writes the settings for a session, in place of whatever was there: the one address a
    /// picture may go to, which is where a paired device asked from, and the headset's numbers.
    /// </summary>
    public void Write(string headset, VrView view)
    {
        if (!Reaches(headset)) throw new InvalidOperationException("The headset has no address SteamVR's driver could reach.");
        JsonObject Side() => new()
        {
            ["variant"] = "Absolute",
            ["Absolute"] = new JsonObject { ["width"] = view.Width, ["height"] = new JsonObject { ["set"] = true, ["content"] = view.Height } },
        };
        JsonObject Offset(double x, double y, double z) => new() { ["content"] = new JsonArray(x, y, z) };
        var settings = new JsonObject
        {
            ["client_connections"] = new JsonObject
            {
                [Headset] = new JsonObject
                {
                    ["display_name"] = "Pythia",
                    ["current_ip"] = null,
                    ["manual_ips"] = new JsonArray(headset),
                    ["trusted"] = true,
                    ["connection_state"] = "Disconnected",
                },
            },
            ["steamvr_hmd_init_config"] = new JsonObject
            {
                ["eye_resolution_width"] = view.Width,
                ["eye_resolution_height"] = view.Height,
                ["target_eye_resolution_width"] = view.Width,
                ["target_eye_resolution_height"] = view.Height,
                ["refresh_rate"] = view.Fps,
            },
            ["session_settings"] = new JsonObject
            {
                ["connection"] = new JsonObject
                {
                    // Nobody else is looked for, or let in when found.
                    ["client_discovery"] = new JsonObject { ["enabled"] = false },
                    // A picture that cannot be whole is left out. Without this the first ones from a Radeon are not.
                    ["avoid_video_glitching"] = true,
                },
                ["video"] = new JsonObject
                {
                    // The card SteamVR draws on, always the first: the one the PC's main screen is on.
                    // SteamVR lets a driver of this kind have no say in it, and one on another card gets no picture.
                    ["adapter_index"] = 0,
                    ["preferred_fps"] = (double)view.Fps,
                    ["transcoding_view_resolution"] = Side(),
                    ["emulated_headset_view_resolution"] = Side(),
                    ["preferred_codec"] = new JsonObject { ["variant"] = "Hevc" },
                    ["bitrate"] = new JsonObject { ["mode"] = new JsonObject { ["variant"] = "ConstantMbps", ["ConstantMbps"] = 100 } },
                    ["foveated_encoding"] = new JsonObject { ["enabled"] = true },
                },
                // What the PC plays, as it plays it: the speakers are left as they are. (ALVR would mute them
                // for the session and unmute them after it, also when they had been mute before.)
                ["audio"] = new JsonObject
                {
                    ["game_audio"] = new JsonObject { ["enabled"] = true, ["content"] = new JsonObject { ["mute_when_streaming"] = false } },
                    ["microphone"] = new JsonObject { ["enabled"] = false },
                },
                ["headset"] = new JsonObject
                {
                    ["controllers"] = new JsonObject
                    {
                        ["enabled"] = true,
                        ["content"] = new JsonObject
                        {
                            ["tracked"] = true,
                            // Whatever the wearer holds, or nothing: the kind nearly every game knows. (ALVR has a
                            // PlayStation VR2 Sense too, but names its buttons in a way SteamVR's own profile does not.)
                            ["emulation_mode"] = new JsonObject { ["variant"] = "Quest2Touch" },
                            // The fingers belong to the controller. (2.0 would be hands beside it, which few games know.)
                            ["hand_skeleton"] = new JsonObject { ["enabled"] = true, ["content"] = new JsonObject { ["steamvr_input_2_0"] = false } },
                            // Pythia sends where the fist is, turned as SteamVR's own Touch controllers are; their
                            // origin is this far from the middle of their grip (SteamVR's oculus_touch profile).
                            ["left_controller_position_offset"] = Offset(0, -0.003, -0.097),
                            ["left_controller_rotation_offset"] = Offset(0, 0, 0),
                            ["left_hand_tracking_position_offset"] = Offset(0, -0.003, -0.097),
                            ["left_hand_tracking_rotation_offset"] = Offset(0, 0, 0),
                            // What a pinch presses is worked out in the headset.
                            ["hand_tracking_interaction"] = new JsonObject { ["enabled"] = false },
                        },
                    },
                },
                ["extra"] = new JsonObject
                {
                    ["open_setup_wizard"] = false,
                    ["steamvr_launcher"] = new JsonObject { ["open_close_steamvr_with_dashboard"] = false },
                },
            },
        };
        File.WriteAllText(_file, settings.ToJsonString(new JsonSerializerOptions { WriteIndented = true }));
    }

    /// <summary>
    /// How the driver is doing: whether the headset gets a picture, and the view it is set up for.
    /// That view is another than the one written when a headset turned out to show something else:
    /// SteamVR then has to be started again. Null while the file cannot be read (it is being written).
    /// </summary>
    public (bool Streaming, VrView View)? Read()
    {
        try
        {
            using var stream = new FileStream(_file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            using var document = JsonDocument.Parse(stream);
            var root = document.RootElement;
            var streaming = root.GetProperty("client_connections").TryGetProperty(Headset, out var headset)
                && headset.GetProperty("connection_state").GetString() == "Streaming";
            var view = root.GetProperty("steamvr_hmd_init_config");
            return (streaming, new VrView(view.GetProperty("eye_resolution_width").GetInt32(), view.GetProperty("eye_resolution_height").GetInt32(),
                view.GetProperty("refresh_rate").GetInt32()));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or System.Collections.Generic.KeyNotFoundException or InvalidOperationException or FormatException)
        {
            return null;
        }
    }
}
