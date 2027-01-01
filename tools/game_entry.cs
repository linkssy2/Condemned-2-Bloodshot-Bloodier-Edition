using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Windows.Forms;

namespace Condemned2
{
    static class PlayShortcut
    {
        // Skip argv[0] as wWinMain does, leaving the game's original quoting intact.
        static string GameArguments()
        {
            string command = Environment.CommandLine;
            bool quoted = false;
            int i = 0;
            for (; i < command.Length; ++i)
            {
                if (command[i] == '"') quoted = !quoted;
                else if (!quoted && command[i] <= ' ') break;
            }
            while (i < command.Length && command[i] <= ' ') ++i;
            return command.Substring(i);
        }

        [STAThread]
        static int Main()
        {
            try
            {
                string game = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "game");
                var start = new ProcessStartInfo(Path.Combine(game, "Condemned2.exe"), GameArguments()) {
                    WorkingDirectory = game, UseShellExecute = false, CreateNoWindow = true
                };
                using (var child = Process.Start(start))
                {
                    child.WaitForExit();
                    return child.ExitCode;
                }
            }
            catch (Exception error)
            {
                var windows = error as Win32Exception;
                string detail = windows == null ? error.Message :
                    "Windows error " + windows.NativeErrorCode + ": " + windows.Message;
                MessageBox.Show("Could not run Condemned 2.\n\nKeep this executable beside the game folder.\n\n" + detail,
                                "Condemned 2", MessageBoxButtons.OK, MessageBoxIcon.Error);
                return 1;
            }
        }
    }
}
