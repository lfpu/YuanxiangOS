using System.Text;

namespace YuanxiangOS.Developer;

internal static class ProjectOperations
{
    public static void Create(SdkEnvironment sdk, string parent, string name, string type, uint id)
    {
        var config = new ProjectConfig(name, id, type, type == "service" ? "" : name.ToLowerInvariant(), "1.0.0", type is "cli" or "dual-mode" ? 32u : 0u);
        config.Validate();
        string destination = Path.Combine(parent, name);
        if (Directory.Exists(destination) || File.Exists(destination)) throw new IOException("Project destination already exists");
        string template = Path.Combine(sdk.Root, "templates", type);
        if (!Directory.Exists(template)) throw new DirectoryNotFoundException(template);
        string stage = Path.Combine(parent, ".yuanxiangos-new-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(stage);
        try
        {
            foreach (string source in new[] { Path.Combine(sdk.Root, "templates", "common"), template })
            {
                foreach (string file in Directory.EnumerateFiles(source, "*", SearchOption.AllDirectories))
                {
                    string target = Path.Combine(stage, Path.GetRelativePath(source, file));
                    Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                    File.Copy(file, target);
                }
            }
            File.WriteAllText(Path.Combine(stage, "yuanxiangos.toml"), config.ToToml(), new UTF8Encoding(false));
            Directory.Move(stage, destination);
        }
        finally
        {
            if (Directory.Exists(stage)) Directory.Delete(stage, true);
        }
        Console.WriteLine("Created " + destination);
    }

    private static void RejectReparsePoint(string path)
    {
        if ((Directory.Exists(path) || File.Exists(path)) && (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Refusing linked build path: " + path);
    }

    private static string BuildRoot(string project)
    {
        string path = Path.Combine(project, ".yuanxiangos-build");
        RejectReparsePoint(path);
        return path;
    }

    public static void Build(SdkEnvironment sdk, string project, string configuration)
    {
        var config = ProjectConfig.Load(project);
        string root = BuildRoot(project);
        string output = Path.Combine(root, configuration);
        RejectReparsePoint(output);
        Directory.CreateDirectory(output);
        string generated = Path.Combine(output, "generated");
        RejectReparsePoint(generated);
        ManifestGenerator.Generate(config, generated);
        string cmake = Path.Combine(project, "CMakeLists.txt");
        if (!File.Exists(cmake)) throw new FileNotFoundException("Project CMakeLists.txt missing", cmake);
        string applications = Path.Combine(output, "applications");
        RejectReparsePoint(applications);
        string artifact = Path.Combine(applications, config.Name + ".xap");
        RejectReparsePoint(artifact);
        if (File.Exists(artifact)) File.Delete(artifact);
        try
        {
            ProcessRunner.Run(sdk.CMake, project, "-S", project, "-B", output, "-G", "Ninja",
                "-DCMAKE_MAKE_PROGRAM=" + sdk.Ninja,
                "-DCMAKE_TOOLCHAIN_FILE=" + sdk.Toolchain,
                "-DYUANXIANGOS_LLVM_BIN=" + sdk.LlvmBin,
                "-DCMAKE_BUILD_TYPE=" + configuration,
                "-DYUANXIANGOS_APP_NAME=" + config.Name,
                "-DYUANXIANGOS_GENERATED_DIR=" + generated);
            ProcessRunner.Run(sdk.CMake, project, "--build", output);
            ApplicationInspector.Inspect(sdk, artifact);
            Console.WriteLine("[PASS] Built " + artifact);
        }
        catch
        {
            if (File.Exists(artifact)) File.Delete(artifact);
            throw;
        }
    }

    public static void Clean(string project)
    {
        _ = ProjectConfig.Load(project);
        string root = BuildRoot(project);
        if (Directory.Exists(root)) Directory.Delete(root, true);
        Console.WriteLine("[PASS] Project build cache removed");
    }
}
