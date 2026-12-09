using System.IO;

namespace AutoClicker.Models;

/// <summary>
/// 所有由 AutoClicker 管理的持久資料與應用程式暫存路徑。
/// 資料目錄固定在執行檔旁，方便以 ZIP 解壓後直接攜帶使用。
/// </summary>
public static class AppPaths
{
    public static string DataDirectory => Path.Combine(AppContext.BaseDirectory, "AutoClickerData");
    public static string ConfigFile => Path.Combine(DataDirectory, "config.json");
    public static string LogsDirectory => Path.Combine(DataDirectory, "Logs");
    public static string CacheDirectory => Path.Combine(DataDirectory, "Cache");
    public static string TempDirectory => Path.Combine(DataDirectory, "Temp");
    public static string BackupDirectory => Path.Combine(DataDirectory, "Backup");

    private static string LegacyConfigFile => Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "AutoClicker", "config.json");

    public static void EnsureDirectories()
    {
        Directory.CreateDirectory(DataDirectory);
        Directory.CreateDirectory(LogsDirectory);
        Directory.CreateDirectory(CacheDirectory);
        Directory.CreateDirectory(TempDirectory);
        Directory.CreateDirectory(BackupDirectory);

        // 將舊版設定搬到 EXE 旁；成功複製後才移除舊檔。
        if (!File.Exists(ConfigFile) && File.Exists(LegacyConfigFile))
        {
            try
            {
                File.Copy(LegacyConfigFile, ConfigFile);
                File.Delete(LegacyConfigFile);
            }
            catch
            {
                // 若舊位置無法搬移，仍允許程式以預設設定啟動。
            }
        }
    }
}
