using System.Text.Json;

namespace YuanxiangOS.Developer;

internal static class Program
{
    private static int Main(string[] args)
    {
        try
        {
            if (args.Length == 0 || args[0] is "help" or "--help")
            {
                Console.WriteLine("YuanxiangOS Developer SDK\nCommands: doctor | sdk version | new NAME --type TYPE --id ID | build [--debug|--release] | clean | inspect FILE | pack FILE OUTPUT");
                return 0;
            }
            var sdk = new SdkEnvironment();
            string project = Directory.GetCurrentDirectory();
            switch (args[0])
            {
                case "doctor" when args.Length == 1:
                    sdk.Doctor();
                    break;
                case "sdk" when args.Length == 2 && args[1] == "version":
                    Console.WriteLine(sdk.Version);
                    break;
                case "new" when args.Length == 6 && args[2] == "--type" && args[4] == "--id":
                    if (!uint.TryParse(args[5], out uint id)) throw new ArgumentException("Invalid application ID");
                    ProjectOperations.Create(sdk, project, args[1], args[3], id);
                    break;
                case "build" when args.Length == 1 || (args.Length == 2 && args[1] is "--debug" or "--release"):
                    ProjectOperations.Build(sdk, project, args.Length == 2 && args[1] == "--debug" ? "Debug" : "Release");
                    break;
                case "clean" when args.Length == 1:
                    ProjectOperations.Clean(project);
                    break;
                case "inspect" when args.Length == 2:
                    ApplicationInspector.Inspect(sdk, Path.GetFullPath(args[1]));
                    break;
                case "pack" when args.Length == 3:
                    ApplicationInspector.Pack(sdk, Path.GetFullPath(args[1]), Path.GetFullPath(args[2]));
                    break;
                default:
                    throw new ArgumentException("Invalid command or arguments. Use yuanxiangos help.");
            }
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("yuanxiangos: " + ex.Message);
            return 1;
        }
    }
}

internal sealed class SdkEnvironment
{
    public string Root { get; }
    public string Version { get; }
    public string LlvmBin => Path.Combine(Root, "toolchain", "bin");
    public string CMake => Path.Combine(Root, "tools", "cmake", "bin", "cmake.exe");
    public string Ninja => Path.Combine(Root, "tools", "ninja", "ninja.exe");
    public string Toolchain => Path.Combine(Root, "cmake", "YuanxiangOSToolchain.cmake");

    public SdkEnvironment()
    {
        Root = Path.GetFullPath(Environment.GetEnvironmentVariable("YUANXIANGOS_SDK_ROOT") ?? Path.Combine(AppContext.BaseDirectory, ".."));
        using var metadata = JsonDocument.Parse(File.ReadAllText(Path.Combine(Root, "sdk.json")));
        var value = metadata.RootElement;
        Version = value.GetProperty("version").GetString() ?? throw new InvalidDataException("SDK version missing");
        if (value.GetProperty("architecture").GetString() != "x86_64" || value.GetProperty("abiVersion").GetInt32() != 262144 || value.GetProperty("manifestVersion").GetInt32() != 2 || value.GetProperty("manifestSize").GetInt32() != 320)
            throw new InvalidDataException("Incompatible SDK metadata");
    }

    public void Doctor()
    {
        Console.WriteLine($"YuanxiangOS SDK {Version}\nRoot: {Root}\nTarget: AMD64 ELF64 / ABI 0x00040000");
        string[] files = { CMake, Ninja, Toolchain, Path.Combine(Root, "linker", "user_x86_64.ld"), Path.Combine(Root, "sysroot", "include", "yuanxiangos", "syscall.h"), Path.Combine(LlvmBin, "clang++.exe"), Path.Combine(LlvmBin, "ld.lld.exe"), Path.Combine(LlvmBin, "llvm-ar.exe"), Path.Combine(LlvmBin, "llvm-nm.exe"), Path.Combine(LlvmBin, "llvm-objdump.exe"), Path.Combine(LlvmBin, "clangd.exe") };
        foreach (string file in files)
            if (!File.Exists(file)) throw new FileNotFoundException("SDK component missing: " + file);
        ProcessRunner.Run(Path.Combine(LlvmBin, "clang++.exe"), Root, "--version");
        ProcessRunner.Run(Path.Combine(LlvmBin, "ld.lld.exe"), Root, "--version");
        ProcessRunner.Run(CMake, Root, "--version");
        ProcessRunner.Run(Ninja, Root, "--version");
        Console.WriteLine("[PASS] SDK tool discovery");
    }
}
