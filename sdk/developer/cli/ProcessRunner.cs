using System.Diagnostics;

namespace YuanxiangOS.Developer;

internal static class ProcessRunner
{
    public static void Run(string executable, string workingDirectory, params string[] arguments)
    {
        if (!File.Exists(executable)) throw new FileNotFoundException("SDK tool missing", executable);
        var info = new ProcessStartInfo(executable)
        {
            UseShellExecute = false,
            WorkingDirectory = workingDirectory
        };
        foreach (var argument in arguments) info.ArgumentList.Add(argument);
        foreach (var variable in new[] { "CC", "CXX", "CFLAGS", "CXXFLAGS", "LDFLAGS", "CPATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH", "INCLUDE", "LIB", "CL", "_CL_", "CMAKE_TOOLCHAIN_FILE", "CMAKE_PREFIX_PATH", "CMAKE_GENERATOR" })
            info.Environment.Remove(variable);
        using var process = Process.Start(info) ?? throw new InvalidOperationException("Cannot start SDK tool");
        process.WaitForExit();
        if (process.ExitCode != 0) throw new InvalidOperationException($"{Path.GetFileName(executable)} failed with exit code {process.ExitCode}");
    }
}
