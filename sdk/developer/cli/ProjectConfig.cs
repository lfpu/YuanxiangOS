using System.Globalization;
using System.Text.RegularExpressions;

namespace YuanxiangOS.Developer;

// Deliberately restricted TOML profile for SDK 1.0. Unsupported syntax fails closed.
internal sealed record ProjectConfig(string Name, uint Id, string Type, string Command, string Version, uint MaxArguments)
{
    private static readonly Regex NamePattern = new(@"^[A-Za-z][A-Za-z0-9_-]{0,30}$", RegexOptions.CultureInvariant);
    private static readonly Regex CommandPattern = new(@"^[a-z][a-z0-9_-]{0,30}$", RegexOptions.CultureInvariant);
    private static readonly Regex VersionPattern = new(@"^[0-9]+\.[0-9]+\.[0-9]+$", RegexOptions.CultureInvariant);
    private static readonly string[] Types = { "gui", "cli", "dual-mode", "service" };

    public static ProjectConfig Load(string projectRoot)
    {
        var values = new Dictionary<string, string>(StringComparer.Ordinal);
        var section = "";
        var allowed = new HashSet<string>(StringComparer.Ordinal)
        {
            "application.name", "application.id", "application.type", "application.command",
            "application.version", "application.max_arguments", "build.architecture", "build.language",
            "sdk.abi", "sdk.manifest"
        };
        var file = new FileInfo(Path.Combine(projectRoot, "yuanxiangos.toml"));
        if (!file.Exists || file.Length > 16384) throw new InvalidDataException("Missing or oversized yuanxiangos.toml");
        var sections = new HashSet<string>(StringComparer.Ordinal);
        foreach (var raw in File.ReadLines(file.FullName))
        {
            var line = raw.Trim();
            if (line.Length == 0 || line.StartsWith('#')) continue;
            if (line.StartsWith('[') && line.EndsWith(']'))
            {
                section = line[1..^1];
                if (section is not ("application" or "build" or "sdk") || !sections.Add(section))
                    throw new InvalidDataException("Unknown or duplicate section: " + section);
                continue;
            }
            var match = Regex.Match(line, "^([a-z_]+)\\s*=\\s*(\"[A-Za-z0-9_.-]*\"|[0-9]+)\\s*(?:#.*)?$");
            if (!match.Success) throw new InvalidDataException("Unsupported configuration syntax: " + line);
            var key = section + "." + match.Groups[1].Value;
            if (!allowed.Contains(key) || !values.TryAdd(key, match.Groups[2].Value))
                throw new InvalidDataException("Unknown or duplicate key: " + key);
        }
        string Str(string key)
        {
            if (!values.TryGetValue(key, out var value) || !value.StartsWith('"'))
                throw new InvalidDataException("Required string: " + key);
            return value[1..^1];
        }
        uint Number(string key)
        {
            if (!values.TryGetValue(key, out var value) || !uint.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out var n))
                throw new InvalidDataException("Required integer: " + key);
            return n;
        }
        if (Str("build.architecture") != "x86_64" || Str("build.language") != "cpp17" ||
            Str("sdk.abi") != "0x00040000" || Number("sdk.manifest") != 2)
            throw new InvalidDataException("Unsupported YuanxiangOS architecture, language or ABI");
        var result = new ProjectConfig(Str("application.name"), Number("application.id"), Str("application.type"),
            Str("application.command"), Str("application.version"), Number("application.max_arguments"));
        result.Validate();
        return result;
    }

    public void Validate()
    {
        if (!NamePattern.IsMatch(Name)) throw new InvalidDataException("Name must contain 1-31 ASCII letters, digits, underscores or hyphens and start with a letter");
        if (Id < 4 || Id > 0x7fffffff) throw new InvalidDataException("Application ID out of range");
        if (!Types.Contains(Type)) throw new InvalidDataException("Unsupported application type");
        if (!VersionPattern.IsMatch(Version)) throw new InvalidDataException("Expected major.minor.patch version");
        if (MaxArguments > 32) throw new InvalidDataException("At most 32 arguments are supported");
        if (Type == "service")
        {
            if (Command.Length != 0 || MaxArguments != 0) throw new InvalidDataException("Supervised service cannot declare a shell command or arguments");
        }
        else if (!CommandPattern.IsMatch(Command)) throw new InvalidDataException("Invalid canonical command");
        if (Type == "gui" && MaxArguments != 0) throw new InvalidDataException("GUI template does not support arguments");
    }

    public string ToToml()
    {
        Validate();
        return $"[application]\nname = \"{Name}\"\nid = {Id}\ntype = \"{Type}\"\ncommand = \"{Command}\"\nversion = \"{Version}\"\nmax_arguments = {MaxArguments}\n\n[build]\narchitecture = \"x86_64\"\nlanguage = \"cpp17\"\n\n[sdk]\nabi = \"0x00040000\"\nmanifest = 2\n";
    }
}
