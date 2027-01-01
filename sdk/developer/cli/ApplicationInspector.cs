using System.Buffers.Binary;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace YuanxiangOS.Developer;

internal static class ApplicationInspector
{
    private static void Require(bool condition, string message)
    {
        if (!condition) throw new InvalidDataException(message);
    }

    public static void Inspect(SdkEnvironment sdk, string path)
    {
        var file = new FileInfo(path);
        Require(file.Exists && file.Length >= 64 && file.Length <= 4 * 1024 * 1024, "Invalid ELF file size");
        byte[] data = File.ReadAllBytes(path);
        uint U32(int p) => BinaryPrimitives.ReadUInt32LittleEndian(data.AsSpan(p, 4));
        ushort U16(int p) => BinaryPrimitives.ReadUInt16LittleEndian(data.AsSpan(p, 2));
        ulong U64(int p) => BinaryPrimitives.ReadUInt64LittleEndian(data.AsSpan(p, 8));
        bool Range(ulong p, ulong n) => p <= (ulong)data.Length && n <= (ulong)data.Length - p;
        Require(data.AsSpan(0, 7).SequenceEqual(new byte[] { 127, 69, 76, 70, 2, 1, 1 }), "ELF64 little-endian required");
        Require(U16(16) == 2 && U16(18) == 62 && U32(20) == 1 && U32(48) == 0 && U16(52) == 64, "AMD64 static ET_EXEC required");
        ulong entry = U64(24), phoff = U64(32), shoff = U64(40);
        int phnum = U16(56), shnum = U16(60), shstr = U16(62);
        Require(U16(54) == 56 && phnum is > 0 and <= 32 && phoff >= 64 && Range(phoff, (ulong)phnum * 56), "Invalid program header table");
        var segments = new List<(ulong Start, ulong End)>();
        bool entryValid = false;
        ulong totalPages = 0;
        const int MaxUserSegments = 16;
        const ulong MaxUserImagePages = 252;
        for (int i = 0; i < phnum; i++)
        {
            int p = (int)phoff + 56 * i;
            uint type = U32(p), flags = U32(p + 4);
            if (type == 0) continue;
            if (type == 0x6474e551) { Require((flags & 1) == 0, "Executable stack"); continue; }
            Require(type == 1 && flags is 4 or 5 or 6, "Unsupported segment or segment permissions");
            ulong offset = U64(p + 8), address = U64(p + 16), fs = U64(p + 32), ms = U64(p + 40), align = U64(p + 48);
            Require(ms > 0 && fs <= ms && Range(offset, fs), "Invalid segment length");
            const ulong imageBegin = 0x0000008000000000UL;
            const ulong imageEnd = imageBegin + 0x80000000UL - 6UL * 4096UL;
            Require(address >= imageBegin && address < imageEnd && ms <= imageEnd - address, "Invalid user address range or stack guard overlap");
            Require(address % 4096 == offset % 4096, "Invalid page alignment");
            Require(align <= 1 || ((align & (align - 1)) == 0 && address % align == offset % align), "Invalid segment alignment");
            ulong start = address / 4096, end = (address + ms + 4095) / 4096;
            Require(segments.All(s => end <= s.Start || start >= s.End), "Overlapping load segments");
            Require(segments.Count < MaxUserSegments, "Too many user load segments");
            Require(end > start && end - start <= MaxUserImagePages - totalPages, "User image exceeds kernel page budget");
            totalPages += end - start;
            segments.Add((start, end));
            if ((flags & 1) != 0 && entry >= address && entry - address < fs) entryValid = true;
        }
        Require(entryValid && segments.Count > 0, "Invalid entry point");
        Require(U16(58) == 64 && shnum is > 0 and <= 256 && shstr > 0 && shstr < shnum && shoff >= 64 && Range(shoff, (ulong)shnum * 64), "Invalid section table");
        int names = (int)shoff + shstr * 64;
        ulong no = U64(names + 24), ns = U64(names + 32);
        Require(U32(names + 4) == 3 && ns > 0 && Range(no, ns), "Invalid section names");
        int manifest = -1;
        for (int i = 1; i < shnum; i++)
        {
            int s = (int)shoff + i * 64;
            uint index = U32(s);
            Require(index < ns, "Invalid section name index");
            int pos = (int)(no + index), limit = (int)(no + ns);
            int end = Array.IndexOf(data, (byte)0, pos, limit - pos);
            Require(end >= pos, "Unterminated section name");
            string sectionName = Encoding.ASCII.GetString(data, pos, end - pos);
            if (sectionName != ".yuanxiangos.manifest" && sectionName != ".graphos.manifest") continue;
            Require(manifest < 0 && U32(s + 4) == 1 && U64(s + 32) == 320 && Range(U64(s + 24), 320), "Invalid or duplicate manifest");
            manifest = (int)U64(s + 24);
        }
        Require(manifest >= 0, "Manifest missing");
        Require(U32(manifest) == 0x50504147 && U32(manifest + 4) == 2 && U32(manifest + 8) == 320 && U32(manifest + 12) == 262144, "Manifest ABI mismatch");
        ValidateManifest(data.AsSpan(manifest, 320));
        var info = new System.Diagnostics.ProcessStartInfo(Path.Combine(sdk.LlvmBin, "llvm-nm.exe")) { UseShellExecute = false, RedirectStandardOutput = true };
        info.ArgumentList.Add("--undefined-only");
        info.ArgumentList.Add(path);
        using var nm = System.Diagnostics.Process.Start(info) ?? throw new IOException("Cannot start llvm-nm");
        string undefined = nm.StandardOutput.ReadToEnd();
        nm.WaitForExit();
        Require(nm.ExitCode == 0 && string.IsNullOrWhiteSpace(undefined), "Unresolved symbols or symbol inspection failure");
        Console.WriteLine($"[PASS] {Path.GetFileName(path)}: AMD64 ELF64, {data.Length} bytes, {segments.Count} load segments, Manifest V2, ABI 0x00040000\nHost checks only; runtime authorization and loading remain subject to the kernel.");
    }

    private static void ValidateManifest(ReadOnlySpan<byte> m)
    {
        uint id = BinaryPrimitives.ReadUInt32LittleEndian(m[16..]);
        uint flags = BinaryPrimitives.ReadUInt32LittleEndian(m[20..]);
        uint type = BinaryPrimitives.ReadUInt32LittleEndian(m[136..]);
        uint modes = BinaryPrimitives.ReadUInt32LittleEndian(m[140..]);
        uint policy = BinaryPrimitives.ReadUInt32LittleEndian(m[144..]);
        uint args = BinaryPrimitives.ReadUInt32LittleEndian(m[148..]);
        uint aliases = BinaryPrimitives.ReadUInt32LittleEndian(m[152..]);
        Require(id is >= 4 and <= 0x7fffffff && (flags & ~31u) == 0 && args <= 32 && aliases <= 4 && BinaryPrimitives.ReadUInt32LittleEndian(m[156..]) == 0, "Invalid manifest fields");
        _ = ReadString(m.Slice(40, 32), false);
        bool gui = type is 1 or 4;
        bool supervised = type is 3 or 5 or 6;
        Require(type is >= 1 and <= 6 && modes == (type == 4 ? 3u : 1u << ((int)type - (type > 4 ? 2 : 1))), "Unsupported application type or execution mode");
        if (supervised)
            Require(policy == 3 && aliases == 0 && args == 0 && IsZero(m.Slice(160, 32)), "Invalid supervised manifest");
        else
            Require(policy is 1 or 2, "Invalid launch policy");
        if (gui)
        {
            uint w = BinaryPrimitives.ReadUInt32LittleEndian(m[24..]), h = BinaryPrimitives.ReadUInt32LittleEndian(m[28..]);
            uint cw = BinaryPrimitives.ReadUInt32LittleEndian(m[32..]), ch = BinaryPrimitives.ReadUInt32LittleEndian(m[36..]);
            Require(policy == 1 && (flags & 3) != 0 && w is >= 152 and <= 1920 && h is >= 112 and <= 1080 && cw is >= 152 && cw <= w && ch is >= 112 && ch <= h, "Invalid GUI manifest");
            _ = ReadString(m.Slice(72, 64), false);
        }
        else Require(flags == 0 && IsZero(m.Slice(24, 16)) && IsZero(m.Slice(72, 64)), "Non-GUI application contains window metadata");
        var commands = new HashSet<string>(StringComparer.Ordinal);
        if (!supervised) commands.Add(ReadString(m.Slice(160, 32), true));
        for (int i = 0; i < 4; i++)
        {
            var alias = m.Slice(192 + 32 * i, 32);
            if (i < aliases) Require(commands.Add(ReadString(alias, true)), "Duplicate command or alias");
            else Require(IsZero(alias), "Unused alias contains data");
        }
    }

    private static bool IsZero(ReadOnlySpan<byte> bytes)
    {
        foreach (byte b in bytes) if (b != 0) return false;
        return true;
    }

    private static string ReadString(ReadOnlySpan<byte> bytes, bool command)
    {
        int end = bytes.IndexOf((byte)0);
        Require(end > 0, "Invalid manifest string");
        foreach (byte b in bytes[..end]) Require(b is >= 32 and <= 126, "Non-ASCII manifest string");
        string result = Encoding.ASCII.GetString(bytes[..end]);
        if (command) Require(System.Text.RegularExpressions.Regex.IsMatch(result, "^[a-z][a-z0-9_-]*$") && IsZero(bytes[end..]), "Invalid command string");
        return result;
    }

    public static void Pack(SdkEnvironment sdk, string application, string output)
    {
        Inspect(sdk, application);
        Require(output.EndsWith(".zip", StringComparison.OrdinalIgnoreCase), "Package output must use .zip");
        byte[] data = File.ReadAllBytes(application);
        using var stream = new FileStream(output, FileMode.CreateNew, FileAccess.Write);
        using var zip = new ZipArchive(stream, ZipArchiveMode.Create);
        using (var entry = zip.CreateEntry(Path.GetFileName(application)).Open()) entry.Write(data);
        using (var entry = zip.CreateEntry("package.json").Open())
            JsonSerializer.Serialize(entry, new { format = 1, sdkVersion = sdk.Version, architecture = "x86_64", abi = "0x00040000", file = Path.GetFileName(application), sha256 = Convert.ToHexString(SHA256.HashData(data)).ToLowerInvariant() });
        Console.WriteLine("Created distribution ZIP (not an installed application): " + output);
    }
}
