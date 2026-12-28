using System;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Media;

namespace ApolloTray;

/// <summary>
/// The web console's colours for the tray's own windows, so that setup and the console look like
/// one program. These are the tokens of src_assets/common/assets/web/fluent.css under the same
/// names and values: change them there and here together. Light or dark follows Windows' app
/// theme, and the accent is the one chosen in Windows' settings, mixed as the console mixes it.
/// </summary>
sealed record ConsoleColours(bool Dark, Color Accent)
{
    /// <summary>What this PC is set to now.</summary>
    public static ConsoleColours OfThisPc() => new(Native.AppsUseDarkTheme(), SystemColors.AccentColor);

    public IReadOnlyDictionary<string, Color> Tokens()
    {
        Color accent = Dark ? Mix(Accent, 45, Colors.White) : Mix(Accent, 80, Colors.Black);
        Color fill = Dark ? Mix(Accent, 50, Colors.White) : Mix(Accent, 90, Colors.Black);
        Color bg = Dark ? Rgb(0x202020) : Rgb(0xF3F3F3);
        return new Dictionary<string, Color>
        {
            ["Accent"] = accent,
            ["AccentFill"] = fill,
            ["AccentFillOver"] = Mix(fill, 90, bg),
            ["AccentFillDown"] = Mix(fill, 80, bg),
            ["OnAccent"] = Dark ? Colors.Black : ReadableOn(fill),
            ["Bg"] = bg,
            ["CardBg"] = Dark ? Rgb(0x2B2B2B) : Rgb(0xFBFBFB),
            ["Card2"] = Dark ? Rgb(0x323232) : Rgb(0xFFFFFF),
            ["Ctl"] = Dark ? Rgb(0x3A3A3A) : Rgb(0xFFFFFF),
            ["CtlOver"] = Dark ? Rgb(0x424242) : Rgb(0xF6F6F6),
            ["Stroke"] = Dark ? Color.FromArgb(18, 255, 255, 255) : Color.FromArgb(20, 0, 0, 0),
            ["StrokeStrong"] = Dark ? Rgb(0x9A9A9A) : Rgb(0x8A8A8A),
            ["Text"] = Dark ? Rgb(0xFFFFFF) : Rgb(0x1B1B1B),
            ["Text2"] = Dark ? Rgb(0xC8C8C8) : Rgb(0x4D4D4D),
            ["Success"] = Dark ? Rgb(0x6CCB5F) : Rgb(0x0F7B0F),
            ["Danger"] = Dark ? Rgb(0xFF99A4) : Rgb(0xC42B1C),
            ["DangerBg"] = Dark ? Rgb(0x442726) : Rgb(0xFDE7E9),
            // The console has no colour of its own for a caution mark; this is Windows'.
            ["Caution"] = Dark ? Rgb(0xFCE100) : Rgb(0x9D5D00),
            // The tick or the cross on a coloured mark.
            ["OnMark"] = Dark ? Colors.Black : Colors.White,
        };
    }

    /// <summary>Puts the colours where a window's DynamicResource references find them.</summary>
    public void Apply(ResourceDictionary resources)
    {
        foreach (var (name, colour) in Tokens())
        {
            var brush = new SolidColorBrush(colour);
            brush.Freeze();
            resources[name] = brush;
        }
    }

    /// <summary>The style sheet's color-mix(in srgb, colour percent%, other).</summary>
    internal static Color Mix(Color colour, int percent, Color other)
    {
        byte Part(byte a, byte b) => (byte)Math.Round((a * percent + b * (100 - percent)) / 100.0, MidpointRounding.AwayFromZero);
        return Color.FromRgb(Part(colour.R, other.R), Part(colour.G, other.G), Part(colour.B, other.B));
    }

    /// <summary>How far apart two colours are in lightness, as the web's guidelines reckon it: 1 to 21.</summary>
    internal static double Contrast(Color a, Color b)
    {
        static double Light(Color c)
        {
            static double Part(byte v) { var s = v / 255.0; return s <= 0.04045 ? s / 12.92 : Math.Pow((s + 0.055) / 1.055, 2.4); }
            return 0.2126 * Part(c.R) + 0.7152 * Part(c.G) + 0.0722 * Part(c.B);
        }
        double x = Light(a), y = Light(b);
        return (Math.Max(x, y) + 0.05) / (Math.Min(x, y) + 0.05);
    }

    /// <summary>White on an accent wherever it can be read, as Windows has it; black on a pale one.</summary>
    static Color ReadableOn(Color back) => Contrast(Colors.White, back) >= 4.5 || Contrast(Colors.White, back) >= Contrast(Colors.Black, back) ? Colors.White : Colors.Black;

    static Color Rgb(int value) => Color.FromRgb((byte)(value >> 16), (byte)(value >> 8), (byte)value);
}
