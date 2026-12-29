using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;

// This probe reads symbols and queries the list view of the isolated child it launches.
public static class DiskStartupProbe
{
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct Symbol
    {
        public uint Size, Type;
        public ulong ReservedOne, ReservedTwo;
        public uint Index, ValueSize;
        public ulong Module;
        public uint Flags;
        public ulong Value, Address;
        public uint Register, Scope, Tag, NameLength, MaxNameLength;
        public char Name;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct Rect { public int Left, Top, Right, Bottom; }

    [StructLayout(LayoutKind.Sequential)]
    struct Io { public ulong ReadOperations, WriteOperations, OtherOperations, ReadBytes, WriteBytes, OtherBytes; }

    [DllImport("kernel32.dll")] static extern IntPtr GetCurrentProcess();
    [DllImport("kernel32.dll")] static extern IntPtr LocalFree(IntPtr memory);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool ReadProcessMemory(IntPtr process, IntPtr address, byte[] buffer, IntPtr length, out IntPtr read);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool WriteProcessMemory(IntPtr process, IntPtr address, byte[] buffer, IntPtr length, out IntPtr written);
    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr VirtualAllocEx(IntPtr process, IntPtr address, IntPtr length, uint type, uint protection);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool VirtualFreeEx(IntPtr process, IntPtr address, IntPtr length, uint type);
    [DllImport("kernel32.dll")] static extern bool GetProcessIoCounters(IntPtr process, out Io io);
    [DllImport("dbghelp.dll", CharSet = CharSet.Unicode, SetLastError = true, EntryPoint = "SymInitializeW")] static extern bool SymInitialize(IntPtr process, string search, bool invade);
    [DllImport("dbghelp.dll")] static extern bool SymCleanup(IntPtr process);
    [DllImport("dbghelp.dll")] static extern uint SymSetOptions(uint options);
    [DllImport("dbghelp.dll", CharSet = CharSet.Unicode, SetLastError = true, EntryPoint = "SymLoadModuleExW")] static extern ulong SymLoadModule(IntPtr process, IntPtr file, string image, string name, ulong address, uint size, IntPtr data, uint flags);
    [DllImport("dbghelp.dll", CharSet = CharSet.Unicode, SetLastError = true, EntryPoint = "SymFromNameW")] static extern bool SymFromName(IntPtr process, string name, IntPtr symbol);
    [DllImport("dbghelp.dll", SetLastError = true)] static extern bool SymGetTypeInfo(IntPtr process, ulong module, uint index, int query, IntPtr output);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string cls, string title);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint pid);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr window, uint message, IntPtr wp, IntPtr lp, uint flags, uint milliseconds, out IntPtr result);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr window, uint message, IntPtr wp, IntPtr lp);

    public sealed class Offsets
    {
        public long App, Ready, Indexing;
    }

    public sealed class Sample
    {
        public int Pid, Visible;
        public bool ClosedNormally;
        public double WindowMs, FirstVisibleMs, ViewportCompleteMs, IndexReadyMs, CpuMs;
        public long PeakWorkingSet, PeakPrivateSample;
        public ulong ReadOperations, ReadBytes;
    }

    static void Check(bool condition, string operation)
    {
        if (!condition) throw new Win32Exception(Marshal.GetLastWin32Error(), operation);
    }

    static uint TypeField(IntPtr process, ulong module, uint type, string field, out int offset)
    {
        IntPtr number = Marshal.AllocHGlobal(8);
        try
        {
            Check(SymGetTypeInfo(process, module, type, 13, number), "type children: " + field);
            int count = Marshal.ReadInt32(number);
            IntPtr children = Marshal.AllocHGlobal(8 + 4 * count);
            try
            {
                Marshal.WriteInt32(children, count);
                Marshal.WriteInt32(children, 4, 0);
                Check(SymGetTypeInfo(process, module, type, 7, children), "list type children");
                for (int i = 0; i < count; i++)
                {
                    uint child = unchecked((uint)Marshal.ReadInt32(children, 8 + 4 * i));
                    if (!SymGetTypeInfo(process, module, child, 1, number)) continue;
                    IntPtr name = Marshal.ReadIntPtr(number);
                    bool match = Marshal.PtrToStringUni(name) == field;
                    LocalFree(name);
                    if (!match) continue;
                    Check(SymGetTypeInfo(process, module, child, 10, number), "field offset: " + field);
                    offset = Marshal.ReadInt32(number);
                    Check(SymGetTypeInfo(process, module, child, 4, number), "field type: " + field);
                    return unchecked((uint)Marshal.ReadInt32(number));
                }
                throw new InvalidOperationException("Field not found in PDB: " + field);
            }
            finally { Marshal.FreeHGlobal(children); }
        }
        finally { Marshal.FreeHGlobal(number); }
    }

    public static Offsets GetOffsets(string executable)
    {
        IntPtr process = GetCurrentProcess();
        SymSetOptions(0x80000000 | 0x200 | 0x4);
        Check(SymInitialize(process, Path.GetDirectoryName(executable), false), "initialize local PDB reader");
        try
        {
            const ulong baseAddress = 0x10000000;
            ulong module = SymLoadModule(process, IntPtr.Zero, executable, null, baseAddress, 0, IntPtr.Zero, 0);
            Check(module != 0, "load executable PDB");
            IntPtr storage = Marshal.AllocHGlobal(4096);
            try
            {
                Marshal.StructureToPtr(new Symbol { Size = (uint)Marshal.SizeOf(typeof(Symbol)), MaxNameLength = 1024 }, storage, false);
                Check(SymFromName(process, "app", storage), "locate app state in PDB");
                var symbol = (Symbol)Marshal.PtrToStructure(storage, typeof(Symbol));
                int disk, status, ready, indexing;
                uint diskType = TypeField(process, module, symbol.Type, "disk", out disk);
                uint statusType = TypeField(process, module, diskType, "status", out status);
                TypeField(process, module, statusType, "inventoryReady", out ready);
                TypeField(process, module, statusType, "indexing", out indexing);
                return new Offsets { App = (long)(symbol.Address - module), Ready = disk + status + ready, Indexing = disk + status + indexing };
            }
            finally { Marshal.FreeHGlobal(storage); }
        }
        finally { SymCleanup(process); }
    }

    static IntPtr OwnWindow(string version, int pid)
    {
        IntPtr after = IntPtr.Zero;
        while ((after = FindWindowEx(IntPtr.Zero, after, "KuniVRCPhotEditor", "KuniVRCPhotEditor v" + version)) != IntPtr.Zero)
        {
            uint owner;
            GetWindowThreadProcessId(after, out owner);
            if (owner == pid && IsWindowVisible(after)) return after;
        }
        return IntPtr.Zero;
    }

    public static void CloseWindow(string version, int pid)
    {
        IntPtr window = OwnWindow(version, pid);
        if (window != IntPtr.Zero) PostMessage(window, 0x0010, IntPtr.Zero, IntPtr.Zero);
    }

    static bool Message(IntPtr list, uint message, int index, IntPtr data, out IntPtr value)
    {
        return SendMessageTimeout(list, message, new IntPtr(index), data, 2, 12, out value) != IntPtr.Zero;
    }

    static List<int> VisibleItems(IntPtr list, IntPtr process, IntPtr request, int expected)
    {
        IntPtr count;
        Rect viewport;
        if (!Message(list, 0x1004, 0, IntPtr.Zero, out count) || count.ToInt64() != expected ||
            !GetClientRect(list, out viewport)) return null;
        var buffer = new byte[16];
        var result = new List<int>();
        for (int i = 0; i < expected; i++)
        {
            Array.Clear(buffer, 0, buffer.Length);
            IntPtr value, transferred;
            if (!WriteProcessMemory(process, request, buffer, (IntPtr)buffer.Length, out transferred) ||
                !Message(list, 0x100e, i, request, out value) || value == IntPtr.Zero ||
                !ReadProcessMemory(process, request, buffer, (IntPtr)buffer.Length, out transferred)) return null;
            int top = BitConverter.ToInt32(buffer, 4);
            if (top >= viewport.Bottom) break;
            if (BitConverter.ToInt32(buffer, 12) > 0 && BitConverter.ToInt32(buffer, 0) < viewport.Right &&
                BitConverter.ToInt32(buffer, 8) > 0) result.Add(i);
        }
        return result.Count > 0 ? result : null;
    }

    static bool ImageRegistered(IntPtr list, IntPtr process, IntPtr request, byte[] buffer, int index)
    {
        Array.Clear(buffer, 0, buffer.Length);
        buffer[0] = 2; // LVIF_IMAGE
        Array.Copy(BitConverter.GetBytes(index), 0, buffer, 4, 4);
        IntPtr value, transferred;
        if (!WriteProcessMemory(process, request, buffer, (IntPtr)buffer.Length, out transferred) ||
            !Message(list, 0x104b, 0, request, out value) || value == IntPtr.Zero ||
            !ReadProcessMemory(process, request, buffer, (IntPtr)buffer.Length, out transferred)) return false;
        return BitConverter.ToInt32(buffer, 36) > 0;
    }

    public static Sample Run(string executable, string version, Offsets offsets, int expected)
    {
        var sample = new Sample { WindowMs = -1, FirstVisibleMs = -1, ViewportCompleteMs = -1, IndexReadyMs = -1 };
        var clock = Stopwatch.StartNew();
        using (var process = Process.Start(new ProcessStartInfo(executable) { UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(executable) }))
        {
            sample.Pid = process.Id;
            IntPtr window = IntPtr.Zero, list = IntPtr.Zero, request = IntPtr.Zero;
            List<int> items = null;
            var buffer = new byte[96];
            var status = new byte[1];
            long module = 0;
            double nextPrivate = 0;
            try
            {
                request = VirtualAllocEx(process.Handle, IntPtr.Zero, (IntPtr)4096, 0x3000, 4);
                Check(request != IntPtr.Zero, "allocate ListView request buffer in the isolated child");
                while (clock.ElapsedMilliseconds < 20000 && !process.HasExited)
                {
                    if (module == 0)
                        try
                        {
                            var mainModule = process.MainModule;
                            if (mainModule != null) module = mainModule.BaseAddress.ToInt64();
                        }
                        catch (Win32Exception) { }
                    if (module != 0 && sample.IndexReadyMs < 0)
                    {
                        IntPtr read;
                        long app = module + offsets.App;
                        if (ReadProcessMemory(process.Handle, (IntPtr)(app + offsets.Ready), status, (IntPtr)1, out read) && status[0] == 1 &&
                            ReadProcessMemory(process.Handle, (IntPtr)(app + offsets.Indexing), status, (IntPtr)1, out read) && status[0] == 0)
                            sample.IndexReadyMs = clock.Elapsed.TotalMilliseconds;
                    }
                    if (window == IntPtr.Zero)
                    {
                        window = OwnWindow(version, sample.Pid);
                        if (window != IntPtr.Zero) sample.WindowMs = clock.Elapsed.TotalMilliseconds;
                    }
                    if (window != IntPtr.Zero && sample.ViewportCompleteMs < 0)
                    {
                        if (list == IntPtr.Zero) list = FindWindowEx(window, IntPtr.Zero, "SysListView32", null);
                        if (list != IntPtr.Zero && items == null)
                        {
                            items = VisibleItems(list, process.Handle, request, expected);
                            if (items != null) sample.Visible = items.Count;
                        }
                        if (items != null)
                        {
                            for (int i = items.Count - 1; i >= 0; i--)
                                if (ImageRegistered(list, process.Handle, request, buffer, items[i]))
                                {
                                    if (sample.FirstVisibleMs < 0) sample.FirstVisibleMs = clock.Elapsed.TotalMilliseconds;
                                    items.RemoveAt(i);
                                }
                            if (items.Count == 0) sample.ViewportCompleteMs = clock.Elapsed.TotalMilliseconds;
                        }
                    }
                    if (clock.Elapsed.TotalMilliseconds >= nextPrivate)
                    {
                        process.Refresh();
                        sample.PeakPrivateSample = Math.Max(sample.PeakPrivateSample, process.PrivateMemorySize64);
                        nextPrivate = clock.Elapsed.TotalMilliseconds + 25;
                    }
                    if (sample.ViewportCompleteMs >= 0 && sample.IndexReadyMs >= 0) break;
                    Thread.Sleep(5);
                }
                process.Refresh();
                if (process.HasExited || sample.IndexReadyMs < 0 || sample.ViewportCompleteMs < 0)
                    throw new InvalidOperationException("Startup probe incomplete: visible=" + sample.Visible + ", list=" + list + ", window=" + sample.WindowMs + ", index=" + sample.IndexReadyMs);
                sample.PeakWorkingSet = process.PeakWorkingSet64;
                sample.PeakPrivateSample = Math.Max(sample.PeakPrivateSample, process.PrivateMemorySize64);
                sample.CpuMs = process.TotalProcessorTime.TotalMilliseconds;
                Io io;
                if (GetProcessIoCounters(process.Handle, out io))
                {
                    sample.ReadOperations = io.ReadOperations;
                    sample.ReadBytes = io.ReadBytes;
                }
                return sample;
            }
            finally
            {
                if (request != IntPtr.Zero && !process.HasExited) VirtualFreeEx(process.Handle, request, IntPtr.Zero, 0x8000);
                if (!process.HasExited)
                {
                    if (window == IntPtr.Zero) window = OwnWindow(version, sample.Pid);
                    if (window != IntPtr.Zero) PostMessage(window, 0x0010, IntPtr.Zero, IntPtr.Zero);
                    if (process.WaitForExit(8000))
                        sample.ClosedNormally = process.ExitCode == 0;
                    else
                    {
                        process.Kill();
                        process.WaitForExit(5000);
                    }
                }
            }
        }
    }
}
