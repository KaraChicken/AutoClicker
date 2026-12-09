using System.IO; using System.Text.Json;
namespace AutoClicker.Models;
public sealed class AppSettings {
 public bool OverlayMode {get;set;} public bool HoldMode {get;set;} public bool UseMouse {get;set;}=true;
 public int TargetVirtualKey {get;set;}=0x20; public int IntervalMs {get;set;}=100; public double OverlayOpacity {get;set;}=.94;
 public HotkeySetting OverlayHotkey {get;set;}=new(0x2D,0); public HotkeySetting ToggleHotkey {get;set;}=new(0x75,0); public HotkeySetting HoldHotkey {get;set;}=new(0x76,0);
 private static string PathName=>Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"AutoClicker","config.json");
 public static AppSettings Load(){try{return File.Exists(PathName)?JsonSerializer.Deserialize<AppSettings>(File.ReadAllText(PathName))??new():new();}catch{return new();}}
 public void Save(){try{Directory.CreateDirectory(Path.GetDirectoryName(PathName)!);File.WriteAllText(PathName,JsonSerializer.Serialize(this,new JsonSerializerOptions{WriteIndented=true}));}catch(Exception ex){System.Windows.MessageBox.Show("無法儲存設定："+ex.Message);}}
}
public sealed record HotkeySetting(int VirtualKey,uint Modifiers);