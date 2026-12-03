using System;
using System.Diagnostics;
using System.Runtime.InteropServices;

public static class PadMenuInput
{
    [StructLayout(LayoutKind.Sequential)]
    private struct State
    {
        public uint Packet;
        public ushort Buttons;
        public byte LeftTrigger, RightTrigger;
        public short LeftX, LeftY, RightX, RightY;
    }

    [DllImport("xinput1_4.dll")]
    private static extern uint XInputGetState(uint index, out State state);
    [DllImport("user32.dll")]
    private static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr window, out int pid);

    private static int lastPid;
    private static bool game;

    public static bool GameFocused()
    {
        int pid;
        GetWindowThreadProcessId(GetForegroundWindow(), out pid);
        if (pid != lastPid)
        {
            lastPid = pid;
            game = false;
            try
            {
                using (Process process = Process.GetProcessById(pid))
                {
                    string name = process.ProcessName.ToLowerInvariant();
                    game = name == "bfh" || name == "bfh_x86";
                }
            }
            catch (ArgumentException) { }
        }
        return game;
    }

    public static int Buttons(int index)
    {
        State state;
        return XInputGetState((uint)index, out state) == 0 ? (int)state.Buttons : -1;
    }

    public static int NavigationButtons(int index)
    {
        State state;
        if (XInputGetState((uint)index, out state) != 0) return -1;
        int buttons = state.Buttons;
        int x = state.LeftX, y = state.LeftY;
        if ((buttons & 15) == 0 && Math.Max(Math.Abs(x), Math.Abs(y)) > 17000)
            buttons |= Math.Abs(x) > Math.Abs(y) ? (x < 0 ? 4 : 8) : (y < 0 ? 2 : 1);
        return buttons;
    }
}
