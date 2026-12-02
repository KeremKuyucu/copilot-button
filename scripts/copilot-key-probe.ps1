<#
.SYNOPSIS
    Read-only high-precision WH_KEYBOARD_LL timing probe for the hardware Copilot key.

.DESCRIPTION
    Installs a temporary, strictly read-only WH_KEYBOARD_LL keyboard hook (always calls
    CallNextHookEx; never swallows or injects keys) and timestamps each event using
    QueryPerformanceCounter (System.Diagnostics.Stopwatch).

    Logs WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP for Copilot-related keys:
      - VK_LWIN (0x5B), VK_RWIN (0x5C)
      - VK_LSHIFT (0xA0), VK_RSHIFT (0xA1)
      - VK_F23 (0x86), VK_LAUNCH_APP1 (0xB6)
      - Any key with (scanCode & 0xFF) == 0x6E (excluding VK_PACKET 0xE7)

    Groups key events separated by >150 ms into bursts and prints press order, release
    order, inter-key delays, and detected Copilot hardware sequence (Scenario A vs B).

.PARAMETER AllKeys
    Log all keyboard events instead of filtering to Copilot-related keys.

.PARAMETER BurstGapMs
    Minimum silence interval (in milliseconds) that separates bursts. Default: 150.

.PARAMETER CompileOnly
    Compile the inline C# probe type and exit without installing the keyboard hook.
    Useful for syntax/build verification.

.EXAMPLE
    .\scripts\copilot-key-probe.ps1

.EXAMPLE
    .\scripts\copilot-key-probe.ps1 -AllKeys
#>
[CmdletBinding()]
param(
    [switch]$AllKeys,
    [double]$BurstGapMs = 150.0,
    [switch]$CompileOnly
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

try {
    [Console]::OutputEncoding = [System.Text.Encoding]::UTF8
} catch {
    # Non-interactive host fallback
}

$csharpSource = @'
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;

namespace CopilotKeyProbe
{
    public static class ProbeRunner
    {
        private const int WH_KEYBOARD_LL = 13;

        private const int WM_KEYDOWN    = 0x0100;
        private const int WM_KEYUP      = 0x0101;
        private const int WM_SYSKEYDOWN = 0x0104;
        private const int WM_SYSKEYUP   = 0x0105;
        private const uint WM_QUIT      = 0x0012;
        private const uint WM_TIMER     = 0x0113;
        private const uint WM_APP_EVENT = 0x8001;

        private const uint VK_ESCAPE      = 0x1B;
        private const uint VK_LWIN        = 0x5B;
        private const uint VK_RWIN        = 0x5C;
        private const uint VK_LSHIFT      = 0xA0;
        private const uint VK_RSHIFT      = 0xA1;
        private const uint VK_F23         = 0x86;
        private const uint VK_LAUNCH_APP1 = 0xB6;
        private const uint VK_PACKET      = 0xE7;
        private const uint SC_COPILOT     = 0x6E;

        private const uint LLKHF_EXTENDED          = 0x01;
        private const uint LLKHF_LOWER_IL_INJECTED = 0x02;
        private const uint LLKHF_INJECTED          = 0x10;
        private const uint LLKHF_ALTDOWN           = 0x20;
        private const uint LLKHF_UP                = 0x80;

        private const ulong COPILOT_BUTTON_MAGIC_TAG = 0x0C0F1107UL;

        [StructLayout(LayoutKind.Sequential)]
        private struct KBDLLHOOKSTRUCT
        {
            public uint vkCode;
            public uint scanCode;
            public uint flags;
            public uint time;
            public UIntPtr dwExtraInfo;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct POINT
        {
            public int x;
            public int y;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct MSG
        {
            public IntPtr hwnd;
            public uint message;
            public UIntPtr wParam;
            public IntPtr lParam;
            public uint time;
            public POINT pt;
        }

        private delegate IntPtr LowLevelKeyboardProc(int nCode, IntPtr wParam, IntPtr lParam);

        [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern IntPtr SetWindowsHookExW(int idHook, LowLevelKeyboardProc lpfn, IntPtr hMod, uint dwThreadId);

        [DllImport("user32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool UnhookWindowsHookEx(IntPtr hhk);

        [DllImport("user32.dll")]
        private static extern IntPtr CallNextHookEx(IntPtr hhk, int nCode, IntPtr wParam, IntPtr lParam);

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern IntPtr GetModuleHandleW(string lpModuleName);

        [DllImport("kernel32.dll")]
        private static extern uint GetCurrentThreadId();

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        private static extern int GetMessageW(out MSG lpMsg, IntPtr hWnd, uint wMsgFilterMin, uint wMsgFilterMax);

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool PeekMessageW(out MSG lpMsg, IntPtr hWnd, uint wMsgFilterMin, uint wMsgFilterMax, uint wRemoveMsg);

        private const uint PM_NOREMOVE = 0x0000;

        [DllImport("user32.dll")]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool TranslateMessage(ref MSG lpMsg);

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        private static extern IntPtr DispatchMessageW(ref MSG lpMsg);

        [DllImport("user32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool PostThreadMessageW(uint idThread, uint Msg, UIntPtr wParam, IntPtr lParam);

        [DllImport("user32.dll", SetLastError = true)]
        private static extern UIntPtr SetTimer(IntPtr hWnd, UIntPtr nIDEvent, uint uElapse, IntPtr lpTimerFunc);

        [DllImport("user32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool KillTimer(IntPtr hWnd, UIntPtr uIDEvent);

        private struct KeyEvent
        {
            public long TimestampTicks;
            public int Message;
            public uint VkCode;
            public uint ScanCode;
            public uint Flags;
            public uint EventTime;
            public ulong ExtraInfo;
        }

        private static ConcurrentQueue<KeyEvent> s_queue;
        private static bool s_allKeys;
        private static uint s_mainThreadId;
        private static volatile bool s_stopRequested;
        private static long s_startTicks;
        private static double s_ticksToMs;
        private static LowLevelKeyboardProc s_hookDelegate;

        private static bool IsTrackedKey(uint vkCode, uint scanCode)
        {
            if (s_allKeys)
            {
                return true;
            }

            if (vkCode == VK_LWIN ||
                vkCode == VK_RWIN ||
                vkCode == VK_LSHIFT ||
                vkCode == VK_RSHIFT ||
                vkCode == VK_F23 ||
                vkCode == VK_LAUNCH_APP1)
            {
                return true;
            }

            if (vkCode != VK_PACKET && (scanCode & 0xFF) == SC_COPILOT)
            {
                return true;
            }

            return false;
        }

        private static bool IsCopilotTrigger(uint vkCode, uint scanCode)
        {
            if (vkCode == VK_PACKET)
            {
                return false;
            }
            return vkCode == VK_F23 || vkCode == VK_LAUNCH_APP1 || (scanCode & 0xFF) == SC_COPILOT;
        }

        private static IntPtr HookCallback(int nCode, IntPtr wParam, IntPtr lParam)
        {
            if (nCode >= 0)
            {
                int msg = wParam.ToInt32();
                if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP)
                {
                    long ts = Stopwatch.GetTimestamp();
                    KBDLLHOOKSTRUCT kb = (KBDLLHOOKSTRUCT)Marshal.PtrToStructure(lParam, typeof(KBDLLHOOKSTRUCT));

                    if (kb.vkCode == VK_ESCAPE && (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN))
                    {
                        s_stopRequested = true;
                        PostThreadMessageW(s_mainThreadId, WM_QUIT, UIntPtr.Zero, IntPtr.Zero);
                        return CallNextHookEx(IntPtr.Zero, nCode, wParam, lParam);
                    }

                    if (IsTrackedKey(kb.vkCode, kb.scanCode))
                    {
                        KeyEvent ev = new KeyEvent();
                        ev.TimestampTicks = ts;
                        ev.Message = msg;
                        ev.VkCode = kb.vkCode;
                        ev.ScanCode = kb.scanCode;
                        ev.Flags = kb.flags;
                        ev.EventTime = kb.time;
                        ev.ExtraInfo = kb.dwExtraInfo.ToUInt64();

                        s_queue.Enqueue(ev);
                        PostThreadMessageW(s_mainThreadId, WM_APP_EVENT, UIntPtr.Zero, IntPtr.Zero);
                    }
                }
            }

            // Strictly read-only: NEVER swallow any key event.
            return CallNextHookEx(IntPtr.Zero, nCode, wParam, lParam);
        }

        private static string GetVkName(uint vk)
        {
            switch (vk)
            {
                case 0x08: return "VK_BACK";
                case 0x09: return "VK_TAB";
                case 0x0D: return "VK_RETURN";
                case 0x10: return "VK_SHIFT";
                case 0x11: return "VK_CONTROL";
                case 0x12: return "VK_MENU";
                case 0x13: return "VK_PAUSE";
                case 0x14: return "VK_CAPITAL";
                case 0x1B: return "VK_ESCAPE";
                case 0x20: return "VK_SPACE";
                case 0x25: return "VK_LEFT";
                case 0x26: return "VK_UP";
                case 0x27: return "VK_RIGHT";
                case 0x28: return "VK_DOWN";
                case 0x2C: return "VK_SNAPSHOT";
                case 0x2D: return "VK_INSERT";
                case 0x2E: return "VK_DELETE";
                case 0x5B: return "VK_LWIN";
                case 0x5C: return "VK_RWIN";
                case 0x5D: return "VK_APPS";
                case 0x86: return "VK_F23";
                case 0x87: return "VK_F24";
                case 0xA0: return "VK_LSHIFT";
                case 0xA1: return "VK_RSHIFT";
                case 0xA2: return "VK_LCONTROL";
                case 0xA3: return "VK_RCONTROL";
                case 0xA4: return "VK_LMENU";
                case 0xA5: return "VK_RMENU";
                case 0xB6: return "VK_LAUNCH_APP1";
                case 0xB7: return "VK_LAUNCH_APP2";
                case 0xE7: return "VK_PACKET";
            }

            if (vk >= 0x30 && vk <= 0x39)
            {
                return "VK_" + (char)vk;
            }
            if (vk >= 0x41 && vk <= 0x5A)
            {
                return "VK_" + (char)vk;
            }
            if (vk >= 0x70 && vk <= 0x85)
            {
                return string.Format("VK_F{0}", (vk - 0x70) + 1);
            }

            return string.Format("VK_0x{0:X2}", vk);
        }

        private static string GetShortKeyLabel(uint vk, uint scanCode)
        {
            switch (vk)
            {
                case VK_LWIN:        return "LWin";
                case VK_RWIN:        return "RWin";
                case VK_LSHIFT:      return "LShift";
                case VK_RSHIFT:      return "RShift";
                case VK_F23:         return "F23";
                case VK_LAUNCH_APP1: return "Launch_App1";
                default:
                    if (vk != VK_PACKET && (scanCode & 0xFF) == SC_COPILOT)
                    {
                        return string.Format("{0}(SC06E)", GetVkName(vk));
                    }
                    string name = GetVkName(vk);
                    return name.StartsWith("VK_") ? name.Substring(3) : name;
            }
        }

        private static string FormatFlags(uint flags)
        {
            List<string> parts = new List<string>(4);
            if ((flags & LLKHF_EXTENDED) != 0) parts.Add("EXTENDED");
            if ((flags & LLKHF_INJECTED) != 0) parts.Add("INJECTED");
            if ((flags & LLKHF_LOWER_IL_INJECTED) != 0) parts.Add("LOWER_IL_INJ");
            if ((flags & LLKHF_ALTDOWN) != 0) parts.Add("ALTDOWN");
            return parts.Count == 0 ? "-" : string.Join("|", parts.ToArray());
        }

        private static bool IsDownMessage(int msg)
        {
            return msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
        }

        private static string FormatEventType(int msg)
        {
            switch (msg)
            {
                case WM_KEYDOWN:    return "DOWN";
                case WM_KEYUP:      return "UP";
                case WM_SYSKEYDOWN: return "SYS-DOWN";
                case WM_SYSKEYUP:   return "SYS-UP";
                default:            return string.Format("0x{0:X4}", msg);
            }
        }

        private static void PrintEventRow(KeyEvent ev, double sinceStartMs, double? deltaPrevMs)
        {
            string deltaStr = deltaPrevMs.HasValue
                ? string.Format("\u0394{0,8:F3} ms", deltaPrevMs.Value)
                : " \u0394     --- ms";

            string vkDesc = string.Format("{0} (0x{1:X2})", GetVkName(ev.VkCode), ev.VkCode);
            string scDesc = string.Format("0x{0:X4}", ev.ScanCode);
            string flagsDesc = FormatFlags(ev.Flags);
            string extraDesc = string.Format("0x{0:X8}", ev.ExtraInfo);
            if (ev.ExtraInfo == COPILOT_BUTTON_MAGIC_TAG)
            {
                extraDesc += " [CopilotButton MAGIC_INJECTED_TAG]";
            }

            Console.WriteLine(
                "+{0,10:F3} ms  {1} | {2,-8} | {3,-22} | SC={4} | {5,-20} | Extra={6}",
                sinceStartMs,
                deltaStr,
                FormatEventType(ev.Message),
                vkDesc,
                scDesc,
                flagsDesc,
                extraDesc
            );
        }

        private sealed class OrderEntry
        {
            public uint VkCode;
            public uint ScanCode;
            public string Label;
            public double TimeMs;
            public int RepeatCount;
        }

        private static void PrintBurstSummary(int burstNumber, List<KeyEvent> burst)
        {
            if (burst == null || burst.Count == 0)
            {
                return;
            }

            List<OrderEntry> firstDowns = new List<OrderEntry>();
            Dictionary<string, OrderEntry> downLookup = new Dictionary<string, OrderEntry>();
            List<OrderEntry> ups = new List<OrderEntry>();
            bool anyInjected = false;
            bool anyMagicTag = false;
            bool hasCopilotTrigger = false;

            for (int i = 0; i < burst.Count; i++)
            {
                KeyEvent ev = burst[i];
                double ms = (ev.TimestampTicks - s_startTicks) * s_ticksToMs;
                string label = GetShortKeyLabel(ev.VkCode, ev.ScanCode);

                if ((ev.Flags & LLKHF_INJECTED) != 0) anyInjected = true;
                if (ev.ExtraInfo == COPILOT_BUTTON_MAGIC_TAG) anyMagicTag = true;
                if (IsCopilotTrigger(ev.VkCode, ev.ScanCode)) hasCopilotTrigger = true;

                if (IsDownMessage(ev.Message))
                {
                    OrderEntry existing;
                    if (downLookup.TryGetValue(label, out existing))
                    {
                        existing.RepeatCount++;
                    }
                    else
                    {
                        OrderEntry entry = new OrderEntry();
                        entry.VkCode = ev.VkCode;
                        entry.ScanCode = ev.ScanCode;
                        entry.Label = label;
                        entry.TimeMs = ms;
                        entry.RepeatCount = 1;
                        downLookup[label] = entry;
                        firstDowns.Add(entry);
                    }
                }
                else
                {
                    OrderEntry entry = new OrderEntry();
                    entry.VkCode = ev.VkCode;
                    entry.ScanCode = ev.ScanCode;
                    entry.Label = label;
                    entry.TimeMs = ms;
                    entry.RepeatCount = 1;
                    ups.Add(entry);
                }
            }

            double firstMs = (burst[0].TimestampTicks - s_startTicks) * s_ticksToMs;
            double lastMs = (burst[burst.Count - 1].TimestampTicks - s_startTicks) * s_ticksToMs;
            double spanMs = lastMs - firstMs;

            StringBuilder sb = new StringBuilder();
            sb.AppendFormat("  Summary [Burst #{0}] ({1} events, span {2:F3} ms)", burstNumber, burst.Count, spanMs);
            sb.AppendLine();

            if (firstDowns.Count > 0)
            {
                List<string> labels = new List<string>(firstDowns.Count);
                for (int i = 0; i < firstDowns.Count; i++)
                {
                    OrderEntry e = firstDowns[i];
                    labels.Add(e.RepeatCount > 1 ? string.Format("{0}(x{1})", e.Label, e.RepeatCount) : e.Label);
                }
                sb.AppendFormat("    Press order   : {0}", string.Join(" -> ", labels.ToArray()));
                sb.AppendLine();

                if (firstDowns.Count > 1)
                {
                    List<string> delays = new List<string>(firstDowns.Count - 1);
                    for (int i = 1; i < firstDowns.Count; i++)
                    {
                        double dt = firstDowns[i].TimeMs - firstDowns[i - 1].TimeMs;
                        delays.Add(string.Format("{0}->{1}: {2:F3} ms", firstDowns[i - 1].Label, firstDowns[i].Label, dt));
                    }
                    double totalPressSkew = firstDowns[firstDowns.Count - 1].TimeMs - firstDowns[0].TimeMs;
                    sb.AppendFormat("    Press delays  : {0}  (total first->last DOWN: {1:F3} ms)",
                        string.Join(" | ", delays.ToArray()), totalPressSkew);
                    sb.AppendLine();
                }
            }

            if (ups.Count > 0)
            {
                List<string> labels = new List<string>(ups.Count);
                for (int i = 0; i < ups.Count; i++)
                {
                    labels.Add(ups[i].Label);
                }
                sb.AppendFormat("    Release order : {0}", string.Join(" -> ", labels.ToArray()));
                sb.AppendLine();

                if (ups.Count > 1)
                {
                    List<string> delays = new List<string>(ups.Count - 1);
                    for (int i = 1; i < ups.Count; i++)
                    {
                        double dt = ups[i].TimeMs - ups[i - 1].TimeMs;
                        delays.Add(string.Format("{0}->{1}: {2:F3} ms", ups[i - 1].Label, ups[i].Label, dt));
                    }
                    double totalRelSpan = ups[ups.Count - 1].TimeMs - ups[0].TimeMs;
                    sb.AppendFormat("    Release delays: {0}  (total first->last UP: {1:F3} ms)",
                        string.Join(" | ", delays.ToArray()), totalRelSpan);
                    sb.AppendLine();
                }
            }

            if (hasCopilotTrigger)
            {
                string scenario = ClassifyCopilotPattern(firstDowns);
                sb.AppendFormat("    Detected seq  : {0}", scenario);
                sb.AppendLine();
            }

            if (anyMagicTag)
            {
                sb.AppendLine("    [!] Saw MAGIC_INJECTED_TAG (0xC0F1107): CopilotButton.exe is active and re-injecting keys.");
            }
            else if (anyInjected)
            {
                sb.AppendLine("    [!] Saw INJECTED events: another remapper/driver may be modifying input.");
            }

            Console.Write(sb.ToString());
        }

        private static string ClassifyCopilotPattern(List<OrderEntry> firstDowns)
        {
            int idxWin = -1;
            int idxShift = -1;
            int idxCop = -1;

            for (int i = 0; i < firstDowns.Count; i++)
            {
                OrderEntry e = firstDowns[i];
                if (idxWin < 0 && (e.VkCode == VK_LWIN || e.VkCode == VK_RWIN)) idxWin = i;
                if (idxShift < 0 && (e.VkCode == VK_LSHIFT || e.VkCode == VK_RSHIFT)) idxShift = i;
                if (idxCop < 0 && IsCopilotTrigger(e.VkCode, e.ScanCode)) idxCop = i;
            }

            if (idxWin >= 0 && idxShift >= 0 && idxCop >= 0)
            {
                if (idxWin < idxShift && idxShift < idxCop)
                {
                    return "Scenario A (LWin -> LShift -> F23/Copilot)";
                }
                if (idxShift < idxWin && idxWin < idxCop)
                {
                    return "Scenario B (LShift -> LWin -> F23/Copilot)";
                }
            }

            if (idxCop >= 0 && idxWin < 0 && idxShift < 0)
            {
                return "Direct Copilot trigger (no Win/Shift modifiers observed)";
            }

            List<string> labels = new List<string>(firstDowns.Count);
            for (int i = 0; i < firstDowns.Count; i++)
            {
                labels.Add(firstDowns[i].Label);
            }
            return "Other (" + string.Join(" -> ", labels.ToArray()) + ")";
        }

        public static int Run(bool allKeys, double burstGapMs)
        {
            s_queue = new ConcurrentQueue<KeyEvent>();
            s_allKeys = allKeys;
            s_stopRequested = false;
            s_mainThreadId = GetCurrentThreadId();
            s_startTicks = Stopwatch.GetTimestamp();
            s_ticksToMs = 1000.0 / (double)Stopwatch.Frequency;
            s_hookDelegate = new LowLevelKeyboardProc(HookCallback);

            ConsoleCancelEventHandler cancelHandler = delegate(object sender, ConsoleCancelEventArgs e)
            {
                e.Cancel = true;
                s_stopRequested = true;
                PostThreadMessageW(s_mainThreadId, WM_QUIT, UIntPtr.Zero, IntPtr.Zero);
            };
            Console.CancelKeyPress += cancelHandler;

            IntPtr hookHandle = IntPtr.Zero;
            UIntPtr timerId = UIntPtr.Zero;

            List<KeyEvent> currentBurst = new List<KeyEvent>();
            int burstCount = 0;
            bool hasPrevEvent = false;
            long prevEventTicks = 0;

            try
            {
                // Force creation of this thread's Win32 message queue before installing the hook
                // so PostThreadMessageW never fails on an immediate event or Ctrl+C.
                MSG initMsg;
                PeekMessageW(out initMsg, IntPtr.Zero, 0, 0, PM_NOREMOVE);

                IntPtr hMod = GetModuleHandleW(null);
                hookHandle = SetWindowsHookExW(WH_KEYBOARD_LL, s_hookDelegate, hMod, 0);
                if (hookHandle == IntPtr.Zero)
                {
                    int err = Marshal.GetLastWin32Error();
                    Console.Error.WriteLine("ERROR: SetWindowsHookExW(WH_KEYBOARD_LL) failed with Win32 error {0}.", err);
                    return 1;
                }

                // 50 ms thread timer to flush burst summaries automatically after silence > burstGapMs
                timerId = SetTimer(IntPtr.Zero, UIntPtr.Zero, 50, IntPtr.Zero);

                Console.WriteLine("Hook active (QPC HighRes={0}, Freq={1:N0} Hz). Press Copilot key (or ESC / Ctrl+C to exit)...",
                    Stopwatch.IsHighResolution, Stopwatch.Frequency);
                Console.WriteLine("----------------------------------------------------------------------------------------------------------------");
                Console.WriteLine("Timestamp        Delta         | Event    | Virtual Key            | ScanCode | Flags                | dwExtraInfo");
                Console.WriteLine("----------------------------------------------------------------------------------------------------------------");

                Action drainQueue = delegate()
                {
                    KeyEvent ev;
                    while (s_queue.TryDequeue(out ev))
                    {
                        double sinceStartMs = (ev.TimestampTicks - s_startTicks) * s_ticksToMs;
                        double? deltaMs = hasPrevEvent
                            ? (double?)((ev.TimestampTicks - prevEventTicks) * s_ticksToMs)
                            : null;

                        if (currentBurst.Count > 0 && deltaMs.HasValue && deltaMs.Value > burstGapMs)
                        {
                            PrintBurstSummary(burstCount, currentBurst);
                            currentBurst.Clear();
                            Console.WriteLine("----------------------------------------------------------------------------------------------------------------");
                        }

                        if (currentBurst.Count == 0)
                        {
                            burstCount++;
                            if (burstCount > 1 && (!deltaMs.HasValue || deltaMs.Value <= burstGapMs))
                            {
                                // Previous burst was already flushed by idle timer; separator already printed.
                            }
                            Console.WriteLine("[Burst #{0}]", burstCount);
                        }

                        PrintEventRow(ev, sinceStartMs, deltaMs);
                        currentBurst.Add(ev);

                        prevEventTicks = ev.TimestampTicks;
                        hasPrevEvent = true;
                    }
                };

                MSG msg;
                int gmRes;
                while (!s_stopRequested && (gmRes = GetMessageW(out msg, IntPtr.Zero, 0, 0)) > 0)
                {
                    if (msg.message == WM_APP_EVENT)
                    {
                        drainQueue();
                    }
                    else if (msg.message == WM_TIMER)
                    {
                        drainQueue();
                        if (currentBurst.Count > 0 && hasPrevEvent)
                        {
                            double idleMs = (Stopwatch.GetTimestamp() - prevEventTicks) * s_ticksToMs;
                            if (idleMs > burstGapMs)
                            {
                                PrintBurstSummary(burstCount, currentBurst);
                                currentBurst.Clear();
                                Console.WriteLine("----------------------------------------------------------------------------------------------------------------");
                            }
                        }
                    }

                    TranslateMessage(ref msg);
                    DispatchMessageW(ref msg);
                }

                // Final drain & flush
                drainQueue();
                if (currentBurst.Count > 0)
                {
                    PrintBurstSummary(burstCount, currentBurst);
                    currentBurst.Clear();
                }

                return 0;
            }
            finally
            {
                if (timerId != UIntPtr.Zero)
                {
                    KillTimer(IntPtr.Zero, timerId);
                }
                if (hookHandle != IntPtr.Zero)
                {
                    UnhookWindowsHookEx(hookHandle);
                    hookHandle = IntPtr.Zero;
                }
                Console.CancelKeyPress -= cancelHandler;
                GC.KeepAlive(s_hookDelegate);
                Console.WriteLine("Hook uninstalled cleanly. Exiting.");
            }
        }
    }
}
'@

if (-not ('CopilotKeyProbe.ProbeRunner' -as [type])) {
    Add-Type -TypeDefinition $csharpSource -Language CSharp
}

if ($CompileOnly) {
    Write-Host '[OK] CopilotKeyProbe.ProbeRunner compiled cleanly.' -ForegroundColor Green
    exit 0
}

# Check elevation and whether CopilotButton.exe is running
$isElevated = $false
try {
    $identity  = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($identity)
    $isElevated = $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
} catch {
    $isElevated = $false
}

$copilotProcs = @(Get-Process -Name 'CopilotButton' -ErrorAction SilentlyContinue)

Write-Host ''
Write-Host '================================================================================================================' -ForegroundColor Cyan
Write-Host '  Copilot Key Timing Probe (Read-Only WH_KEYBOARD_LL + QueryPerformanceCounter)' -ForegroundColor Cyan
Write-Host '================================================================================================================' -ForegroundColor Cyan
Write-Host ("  Mode      : {0}" -f ($(if ($AllKeys) { 'ALL KEYS (-AllKeys)' } else { 'Copilot-related keys (LWin/RWin, LShift/RShift, F23, Launch_App1, SC=0x6E)' })))
Write-Host ("  Burst gap : >{0:F0} ms" -f $BurstGapMs)
Write-Host ("  Elevated  : {0}" -f ($(if ($isElevated) { 'Yes (Administrator)' } else { 'No (Standard user)' })))
Write-Host '  Exit      : Press ESC or Ctrl+C'
Write-Host ''
Write-Host '  NOTES FOR CLEAN RAW HARDWARE READINGS:' -ForegroundColor Yellow
Write-Host '  - WH_KEYBOARD_LL hooks run in LIFO order (most recently installed hook sees events first).'
Write-Host '    If CopilotButton.exe is running, start this probe AFTER CopilotButton.exe (or temporarily'
Write-Host '    close CopilotButton.exe) to observe unmodified raw hardware keystrokes and latencies.'
Write-Host '  - Because CopilotButton.exe runs elevated (requireAdministrator), run this PowerShell window'
Write-Host '    as Administrator if CopilotButton.exe or another elevated window is active (UIPI).'

if ($copilotProcs.Count -gt 0) {
    Write-Host ''
    Write-Host ("  [WARNING] CopilotButton.exe is currently running (PID: {0})." -f (($copilotProcs | ForEach-Object { $_.Id }) -join ', ')) -ForegroundColor Red
    Write-Host '            You will see raw hardware events first (LIFO), plus any MAGIC_INJECTED_TAG' -ForegroundColor Red
    Write-Host '            events re-injected by CopilotButton.exe. Close it for completely noise-free captures.' -ForegroundColor Red
}

if (-not $isElevated) {
    Write-Host ''
    Write-Host '  [NOTE] Running non-elevated. If an elevated window has focus, Windows UIPI may withhold' -ForegroundColor DarkYellow
    Write-Host '         events from this hook. Re-run PowerShell as Administrator for full visibility.' -ForegroundColor DarkYellow
}

Write-Host '================================================================================================================' -ForegroundColor Cyan
Write-Host ''

$exitCode = [CopilotKeyProbe.ProbeRunner]::Run([bool]$AllKeys, [double]$BurstGapMs)
exit $exitCode
