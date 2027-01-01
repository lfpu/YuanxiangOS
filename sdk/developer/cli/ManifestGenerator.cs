using System.Text;

namespace YuanxiangOS.Developer;

internal static class ManifestGenerator
{
    public static void Generate(ProjectConfig config, string outputDirectory)
    {
        config.Validate();
        Directory.CreateDirectory(outputDirectory);
        bool gui = config.Type is "gui" or "dual-mode";
        var (type, mode, policy) = config.Type switch
        {
            "gui" => ("Gui", "U::GuiMode", "SingleInstance"),
            "cli" => ("Cli", "U::CliMode", "MultipleInstances"),
            "dual-mode" => ("DualMode", "U::GuiMode | U::CliMode", "SingleInstance"),
            "service" => ("Service", "U::ServiceMode", "SupervisorOnly"),
            _ => throw new InvalidDataException("Unsupported application type")
        };
        string flags = gui ? "U::ShowInLauncher | U::Minimizable" : "0";
        string dimensions = gui ? "360, 260, 280, 220" : "0, 0, 0, 0";
        string title = gui ? config.Name : "";
        var header = "#pragma once\n#include <yuanxiangos/user_manifest.h>\n" +
            $"namespace YuanxiangOSProject {{ inline constexpr uint32_t AppId = {config.Id}u; inline constexpr uint32_t MaxArguments = {config.MaxArguments}u; }}\n";
        var source = "#include <yuanxiangos/user_manifest.h>\nnamespace U = YuanxiangOS::UserABI;\n" +
            "YUANXIANGOS_USER_MANIFEST static const U::Manifest manifest = {\n" +
            "    U::ManifestMagic, U::ManifestVersion, sizeof(U::Manifest), U::Version,\n" +
            $"    {config.Id}u, {flags}, {dimensions}, \"{config.Name}\", \"{title}\",\n" +
            $"    U::ApplicationType::{type}, {mode}, U::LaunchPolicy::{policy},\n" +
            $"    {config.MaxArguments}u, 0, 0, \"{config.Command}\", {{}}\n}};\n";
        WriteIfChanged(Path.Combine(outputDirectory, "project_metadata.h"), header);
        WriteIfChanged(Path.Combine(outputDirectory, "manifest.cpp"), source);
    }

    private static void WriteIfChanged(string path, string content)
    {
        if (!File.Exists(path) || File.ReadAllText(path) != content)
            File.WriteAllText(path, content, new UTF8Encoding(false));
    }
}
