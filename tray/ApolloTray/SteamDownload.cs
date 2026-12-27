using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

namespace ApolloTray;

/// <summary>A download Steam's content log says has begun and not ended: which game, from where, and when.</summary>
/// <param name="At">Steam's own time for it: this PC's clock, to the second.</param>
public sealed record DownloadBegun(int AppId, long DownloadDone, long DownloadTotal, long StageDone, long StageTotal, DateTime At);

/// <summary>How far the download Steam is working on has got, as reckoned here.</summary>
/// <param name="Share">Of what there is to write, 0 to 1.</param>
/// <param name="SharePerSecond">How fast that grows at the moment; 0 while it stands still.</param>
public sealed record DownloadEstimate(int AppId, double Share, double SharePerSecond, long DownloadTotal);

/// <summary>
/// How far a Steam download has got while it is running.
///
/// Steam's record of a game ("appmanifest_620.acf") says how many bytes there are to fetch and
/// how many are here, but Steam writes the record when a download begins, pauses or ends, and
/// not as it goes. Read alone it said "0 of 27.9 GB" for seven minutes and then that the game was
/// installed (2026-12-27): a device showed 0% all the way.
///
/// What does move while Steam works is how much its process has written to disk, which Windows
/// counts for every process. A fresh download writes what Steam calls its bytes to stage, near
/// enough: the Steam that fetched Haste that day (6,635,276,252 bytes to stage, 6,328 MiB) had
/// written 6,381 MiB. Which game Steam is working on, the sizes, and where it began from are in
/// Steam's content log: "AppID 620 update started : download 0/N, ..., stage 0/M", and a line
/// when it ends or is put off.
///
/// So: what Steam has written since the download began, of what there is to stage. It is a
/// reckoning. It never says more than Steam has written, it stops short of all of it until
/// Steam's own record says the game is installed, and where Steam cannot be asked there is no
/// figure and the record's own stands.
/// </summary>
public sealed class SteamDownloadMeter
{
    // MARK: Steam's content log

    static readonly Regex Began = new(
        @"^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)\] AppID (\d+) update started : download (\d+)/(\d+),.*\bstage (\d+)/(\d+)",
        RegexOptions.Compiled | RegexOptions.CultureInvariant);
    static readonly Regex Ended = new(
        @"^\[[^\]]+\] AppID (\d+) (?:finished update|update canceled|scheduler finished)\b",
        RegexOptions.Compiled | RegexOptions.CultureInvariant);

    DownloadBegun? _open;
    string? _logPath;
    long _logAt = -1;
    string _logRest = "";

    /// <summary>The download Steam has begun and not ended, by what has been read of its log.</summary>
    public DownloadBegun? Open => _open;

    /// <summary>Takes in lines of Steam's content log, in the order Steam wrote them.</summary>
    public void Read(IEnumerable<string> lines)
    {
        foreach (var line in lines)
        {
            var began = Began.Match(line);
            if (began.Success)
            {
                // Steam works on one game at a time: one that begins takes the place of the last.
                _open = DateTime.TryParseExact(began.Groups[1].Value, "yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture, DateTimeStyles.AssumeLocal, out var at)
                    && int.TryParse(began.Groups[2].Value, out var id)
                    && long.TryParse(began.Groups[3].Value, out var downloaded) && long.TryParse(began.Groups[4].Value, out var toDownload)
                    && long.TryParse(began.Groups[5].Value, out var staged) && long.TryParse(began.Groups[6].Value, out var toStage)
                    ? new DownloadBegun(id, downloaded, toDownload, staged, toStage, at)
                    : null;
                continue;
            }
            var ended = Ended.Match(line);
            if (ended.Success && _open != null && int.TryParse(ended.Groups[1].Value, out var which) && which == _open.AppId) _open = null;
        }
    }

    /// <summary>
    /// Reads what Steam has added to its content log since the last look (the first time, the
    /// last quarter megabyte of it). A log that cannot be read leaves things as they were.
    /// </summary>
    public void ReadLog(string steamPath)
    {
        var path = Path.Combine(steamPath, "logs", "content_log.txt");
        try
        {
            // Steam has it open for adding to: read beside it.
            using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            var fresh = path != _logPath || _logAt < 0 || file.Length < _logAt;     // another file, or Steam began it anew
            if (fresh)
            {
                _logPath = path;
                _logAt = Math.Max(0, file.Length - 256 * 1024);
                _logRest = "";
                _open = null;
            }
            if (file.Length == _logAt) return;
            file.Seek(_logAt, SeekOrigin.Begin);
            var bytes = new byte[file.Length - _logAt];
            var got = 0;
            while (got < bytes.Length)
            {
                var read = file.Read(bytes, got, bytes.Length - got);
                if (read <= 0) break;
                got += read;
            }
            var startedMidway = fresh && _logAt > 0;
            _logAt += got;
            var text = _logRest + Encoding.UTF8.GetString(bytes, 0, got);
            var lines = text.Split('\n');
            // The last piece is a line Steam has not finished writing: kept for the next look.
            _logRest = lines[^1];
            Read(lines.Take(lines.Length - 1).Skip(startedMidway ? 1 : 0).Select(l => l.TrimEnd('\r')));
        }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }

    // MARK: What Steam has written

    /// <summary>What a Steam process has written to disk since it started, and which process.</summary>
    public readonly record struct Written(int Pid, long Bytes);

    [StructLayout(LayoutKind.Sequential)]
    struct IoCounters
    {
        public ulong ReadOperations, WriteOperations, OtherOperations, ReadBytes, WriteBytes, OtherBytes;
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr OpenProcess(uint access, bool inherit, int pid);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool GetProcessIoCounters(IntPtr process, out IoCounters counters);

    [DllImport("kernel32.dll")]
    static extern bool CloseHandle(IntPtr handle);

    const uint QueryLimitedInformation = 0x1000;

    static long? WrittenBy(int pid)
    {
        var handle = OpenProcess(QueryLimitedInformation, false, pid);
        if (handle == IntPtr.Zero) return null;
        try { return GetProcessIoCounters(handle, out var counters) ? (long)counters.WriteBytes : null; }
        finally { CloseHandle(handle); }
    }

    /// <summary>The name of Steam's process. Another only where a check stands something in for Steam.</summary>
    public string ProcessName { get; init; } = "steam";

    int _steamPid;
    DateTime _steamSought = DateTime.MinValue;

    /// <summary>
    /// What the running Steam has written. Null when Steam is not running, or will not be asked.
    /// Asking is a look at a count Windows keeps; nothing of Steam's is touched. While no Steam
    /// is found it is looked for among this PC's processes every ten seconds only, unless
    /// <paramref name="eager"/>: a download asked for restarts Steam, and what the new one has
    /// written must be known before its download begins.
    /// </summary>
    public Written? SteamWritten(bool eager = true)
    {
        // The Steam asked last time, while it is still there and still Steam.
        if (_steamPid != 0)
        {
            try
            {
                using var known = Process.GetProcessById(_steamPid);
                if (string.Equals(known.ProcessName, ProcessName, StringComparison.OrdinalIgnoreCase) && WrittenBy(_steamPid) is long bytes)
                    return new Written(_steamPid, bytes);
            }
            catch (ArgumentException) { }
            catch (InvalidOperationException) { }
            _steamPid = 0;
        }
        if (!eager && (DateTime.UtcNow - _steamSought).TotalSeconds < 10) return null;
        _steamSought = DateTime.UtcNow;
        var found = Process.GetProcessesByName(ProcessName);
        try
        {
            foreach (var process in found)
            {
                if (WrittenBy(process.Id) is not long bytes) continue;
                _steamPid = process.Id;
                return new Written(process.Id, bytes);
            }
        }
        finally
        {
            foreach (var process in found) process.Dispose();
        }
        return null;
    }

    // MARK: The reckoning

    /// <summary>No figure reaches all of it: that the game is here is for Steam's own record to say.</summary>
    public const double Most = 0.995;

    readonly List<(DateTime At, long Bytes)> _looks = new();
    int _lookedPid;
    DownloadBegun? _reckoned;
    long _writtenAtStart;
    DateTime _lookedAtStart;
    double _shown;

    /// <summary>
    /// One look, with what Steam had written at that moment (this PC's clock, as Steam's log
    /// uses). Returns how far the download Steam is working on has got, or null when its log
    /// names none or Steam cannot be asked. Call it at every look, download or none: what Steam
    /// had written when a download began is then known when it begins.
    /// </summary>
    public DownloadEstimate? Look(DateTime now, Written? written)
    {
        if (written is not { } steam)
        {
            _looks.Clear();
            _lookedPid = 0;
            _reckoned = null;
            return null;
        }
        if (steam.Pid != _lookedPid)
        {
            // Another Steam counts from nothing again.
            _looks.Clear();
            _lookedPid = steam.Pid;
            _reckoned = null;
        }
        _looks.Add((now, steam.Bytes));
        while (_looks.Count > 2 && (now - _looks[0].At).TotalSeconds > 120) _looks.RemoveAt(0);

        var open = _open;
        if (open == null || open.StageTotal <= 0)
        {
            _reckoned = null;
            return null;
        }
        if (_reckoned != open)
        {
            // From what Steam had written when it began: the last look before that moment. A
            // watch that began later has only its first look to go by, and what was written
            // before that is then missing from the figure, never added to it.
            var before = _looks.Where(look => look.At <= open.At).ToList();
            (_lookedAtStart, _writtenAtStart) = before.Count > 0 ? before[^1] : _looks[0];
            _reckoned = open;
            _shown = Math.Min(Most, (double)open.StageDone / open.StageTotal);
        }
        var staged = open.StageDone + Math.Max(0, steam.Bytes - _writtenAtStart);
        _shown = Math.Max(_shown, Math.Min(Most, (double)staged / open.StageTotal));

        // How fast, over the last looks: eight seconds' worth, or what there is of it since the
        // download began. (The time before it began is no part of its speed: counted in, the
        // first seconds of a download said it would take ten times as long as it did.)
        double perSecond = 0;
        var then = _looks.FirstOrDefault(look => look.At >= _lookedAtStart && (now - look.At).TotalSeconds <= 8);
        var span = then.At == default ? 0 : (now - then.At).TotalSeconds;
        if (span >= 1.5 && _shown < Most) perSecond = Math.Max(0, steam.Bytes - then.Bytes) / span / open.StageTotal;
        return new DownloadEstimate(open.AppId, _shown, perSecond, open.DownloadTotal);
    }
}
