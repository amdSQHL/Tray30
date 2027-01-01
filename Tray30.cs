using System;
using System.Drawing;
using System.IO;
using System.Diagnostics;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Windows.Forms;
using Microsoft.Win32;

class Tray30
{
    const string Run = @"Software\Microsoft\Windows\CurrentVersion\Run", Id = "Clock30Lite";
    static string sid = WindowsIdentity.GetCurrent().User.Value, name = Id + "-" + sid;
    static string dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), Id),
                  exe = Path.Combine(dir, "TrayClock.exe");
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr FindWindow(string cls, string caption);
    [DllImport("user32.dll")]
    static extern bool PostMessage(IntPtr w, uint msg, IntPtr a, IntPtr b);
    static string Read(string sub, string key)
    {
        return Registry.GetValue(@"HKEY_CURRENT_USER\" + sub, key, null) as string;
    }
    static dynamic Folder(out dynamic service)
    {
        service = Activator.CreateInstance(Type.GetTypeFromProgID("Schedule.Service"));
        service.Connect();
        return service.GetFolder("\\");
    }
    static void Task(bool install)
    {
        dynamic s;
        dynamic f = Folder(out s);
        if (!install)
        {
            try
            {
                f.DeleteTask(name, 0);
            }
            catch (Exception e)
            {
                if (e.HResult != unchecked((int)0x80070002))
                    throw;
            }
            return;
        }
        dynamic d = s.NewTask(0);
        d.RegistrationInfo.Description = "30 小时制 · 午夜启动任务栏时钟，早上 6 点退出";
        d.Principal.UserId = sid;
        d.Principal.LogonType = 3;
        d.Principal.RunLevel = 0;
        d.Settings.StartWhenAvailable = true;
        d.Settings.DisallowStartIfOnBatteries = false;
        d.Settings.StopIfGoingOnBatteries = false;
        d.Settings.ExecutionTimeLimit = "PT0S";
        d.Settings.MultipleInstances = 2;
        dynamic t = d.Triggers.Create(2);
        t.StartBoundary = "2024-01-01T00:00:00";
        t.DaysInterval = (short)1;
        dynamic u = d.Triggers.Create(11);
        u.StateChange = 8;
        u.UserId = sid;
        dynamic a = d.Actions.Create(0);
        a.Path = exe;
        f.RegisterTaskDefinition(name, d, 6, sid, null, 3, null);
    }
    static void Stop()
    {
        IntPtr w = FindWindow("Clock30Lite.Panel.1", null);
        if (w == IntPtr.Zero)
            return;
        PostMessage(w, 16, IntPtr.Zero, IntPtr.Zero);
        for (int i = 0; i < 60; i++)
        {
            if (FindWindow("Clock30Lite.Panel.1", null) == IntPtr.Zero)
            {
                System.Threading.Thread.Sleep(300);
                return;
            }
            System.Threading.Thread.Sleep(50);
        }
        throw new Exception("时钟仍在退出，请稍后重试。");
    }
    static void Extract(string target)
    {
        Directory.CreateDirectory(dir);
        using (var input = Assembly.GetExecutingAssembly().GetManifestResourceStream("Worker")) using (
            var output = File.Create(target)) input.CopyTo(output);
    }
    static void Enable()
    {
        if (Read(@"Software\Clock30Win11", "Normal") != null || Read(Run, "Clock30Win11") != null)
            throw new Exception("旧版正在修改全局格式，请先用旧版恢复 24 小时制再启用。");
        Stop();
        Extract(exe);
        bool existing = Read(Run, Id) != null;
        try
        {
            Task(true);
            using (var k = Registry.CurrentUser.CreateSubKey(Run)) k.SetValue(Id, "\"" + exe + "\"");
            if (DateTime.Now.Hour < 6)
                Process.Start(exe);
        }
        catch
        {
            if (!existing)
                Disable();
            throw;
        }
    }
    static void Disable()
    {
        using (var k = Registry.CurrentUser.CreateSubKey(Run)) k.DeleteValue(Id, false);
        try
        {
            Task(false);
        }
        finally
        {
            Stop();
            if (Directory.Exists(dir))
            {
                File.Delete(exe);
                File.Delete(Path.Combine(dir, "Preview.exe"));
            }
        }
    }
    static Process Preview()
    {
        if (FindWindow("Clock30Lite.Panel.1", null) != IntPtr.Zero)
            throw new Exception("任务栏时钟正在运行。");
        string sample = Path.Combine(dir, "Preview.exe");
        Extract(sample);
        return Process.Start(sample, "/preview");
    }
    static void Line(Form f, string text, int top, int sz, Color col)
    {
        f.Controls.Add(new Label { Text = text, Location = new Point(24, top), Size = new Size(458, sz > 14 ? 40 : 30),
                                   Font = new Font("Microsoft YaHei UI", sz), ForeColor = col });
    }
    [STAThread]
    static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        try
        {
            if (args.Length == 1 && args[0] == "/restore")
            {
                Disable();
                return 0;
            }
            var f = new Form { Text = "30 小时制  ·  文字版",
                               ClientSize = new Size(506, 307),
                               StartPosition = FormStartPosition.CenterScreen,
                               FormBorderStyle = FormBorderStyle.FixedDialog,
                               MaximizeBox = false,
                               BackColor = Color.White,
                               AutoScaleMode = AutoScaleMode.Dpi };
            Color ink = Color.FromArgb(28, 43, 62), teal = Color.FromArgb(0, 105, 97);
            Line(f, "早上 6 点换日", 20, 18, ink);
            Line(f, "1 月 2 日  05:59    →    1 月 1 日  29:59", 67, 13, teal);
            Line(f, "凌晨仅转换主屏时钟的小时和日期，6 点自动退出。", 113, 10, ink);
            Line(f, "保留原生点击功能，不改系统日期、时间和区域格式。", 140, 10, ink);
            Label state = new Label { Location = new Point(24, 255), Size = new Size(464, 45),
                                      Font = new Font("Microsoft YaHei UI", 10), ForeColor = teal };
            state.Text = Read(Run, Id) == null ? "未启用，可先预览 12 秒。" : "已启用，白天显示 Windows 原生时钟。";
            f.Controls.Add(state);
            string[] labels = { "启用 30 小时制", "预览 12 秒", "恢复原生时钟" };
            for (int i = 0; i < 3; i++)
            {
                int index = i;
                var b = new Button { Text = labels[i],
                                     Location = new Point(24 + i * 155, 190),
                                     Size = new Size(148, 45),
                                     FlatStyle = FlatStyle.Flat,
                                     BackColor = i == 0 ? teal : Color.FromArgb(233, 241, 243),
                                     ForeColor = i == 0 ? Color.White : ink,
                                     Font = new Font("Microsoft YaHei UI", 10) };
                b.FlatAppearance.BorderSize = 0;
                b.Click += delegate
                {
                    try
                    {
                        if (index == 0)
                        {
                            Enable();
                            state.Text = "已启用，可以关闭窗口。午夜自动开始显示。";
                        }
                        else if (index == 1)
                        {
                            var test = Preview();
                            var check = new Timer { Interval = 400 };
                            string message = "预览 29 点，分钟沿用系统，12 秒后结束。";
                            check.Tick += delegate {
                                if (!test.HasExited) return;
                                check.Stop();
                                if (state.Text == message)
                                    state.Text = test.ExitCode == 0 ? "预览已结束。" : "无法识别时钟，请检查主屏是否使用双行 24 小时制。";
                                test.Dispose();
                                check.Dispose();
                            };
                            check.Start();
                            state.Text = message;
                        }
                        else
                        {
                            Disable();
                            state.Text = "已恢复原生时钟，启动项和计划任务已移除。";
                        }
                    }
                    catch (Exception e)
                    {
                        MessageBox.Show(e.Message, "操作未完成");
                    }
                };
                f.Controls.Add(b);
            }
            Application.Run(f);
            return 0;
        }
        catch (Exception e)
        {
            MessageBox.Show(e.Message, "操作未完成");
            return 1;
        }
    }
}
