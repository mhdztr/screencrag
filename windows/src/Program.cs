using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

namespace ScreenCrag
{
    public enum DamageMode
    {
        Subtle = 0,        // Right ~27%: green hairlines + mild dim
        Natural = 1,       // Right ~41%: half-dead ghosted LCD + green line + small COF pinch (Default)
        Purple = 2,        // Right ~44%: OLED/T-CON green-channel failure with magenta lines & purple bleed
        Severe = 3,        // Right ~50%: opaque powered-on dead half-blackout + bright seam lines
        CrushedCorner = 4, // Lower-right impact ink pool (black/purple) + vertical/horizontal fault lines
        Wrecked = 5        // Right ~52% opaque dead half + failing horizontal bottom gate-driver strip
    }

    internal static class NativeMethods
    {
        public const int WS_EX_LAYERED = 0x00080000;
        public const int WS_EX_TRANSPARENT = 0x00000020;
        public const int WS_EX_TOPMOST = 0x00000008;
        public const int WS_EX_TOOLWINDOW = 0x00000080;
        public const int WS_EX_NOACTIVATE = 0x08000000;

        public const int WM_HOTKEY = 0x0312;
        public const int WM_DISPLAYCHANGE = 0x007E;
        public const int WM_DPICHANGED = 0x02E0;
        public const int WM_NCHITTEST = 0x0084;
        public const int HTTRANSPARENT = -1;

        public const uint MOD_ALT = 0x0001;
        public const uint MOD_CONTROL = 0x0002;
        public const uint MOD_SHIFT = 0x0004;
        public const uint MOD_NOREPEAT = 0x4000;

        public static readonly IntPtr HWND_TOPMOST = new IntPtr(-1);
        public const uint SWP_NOSIZE = 0x0001;
        public const uint SWP_NOMOVE = 0x0002;
        public const uint SWP_NOACTIVATE = 0x0010;
        public const uint SWP_SHOWWINDOW = 0x0040;
        public const uint SWP_HIDEWINDOW = 0x0080;

        public const byte AC_SRC_OVER = 0x00;
        public const byte AC_SRC_ALPHA = 0x01;
        public const int ULW_ALPHA = 0x02;

        public const uint BI_RGB = 0;
        public const uint DIB_RGB_COLORS = 0;
        public const uint DI_NORMAL = 0x0003;
        public const int CURSOR_SHOWING = 0x00000001;

        public const uint QDC_ONLY_ACTIVE_PATHS = 0x00000002;
        public const uint DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME = 1;
        public const uint DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS = 6;
        public const uint DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED = 11;
        public const uint DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL = 0x80000000;

        public static readonly IntPtr DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = new IntPtr(-4);

        [StructLayout(LayoutKind.Sequential)]
        public struct POINT
        {
            public int x;
            public int y;
            public POINT(int x, int y) { this.x = x; this.y = y; }
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct SIZE
        {
            public int cx;
            public int cy;
            public SIZE(int cx, int cy) { this.cx = cx; this.cy = cy; }
        }

        [StructLayout(LayoutKind.Sequential, Pack = 1)]
        public struct BLENDFUNCTION
        {
            public byte BlendOp;
            public byte BlendFlags;
            public byte SourceConstantAlpha;
            public byte AlphaFormat;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct RECT
        {
            public int Left, Top, Right, Bottom;
            public int Width { get { return Right - Left; } }
            public int Height { get { return Bottom - Top; } }
            public RECT(int l, int t, int r, int b) { Left = l; Top = t; Right = r; Bottom = b; }
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct UPDATELAYEREDWINDOWINFO
        {
            public int cbSize;
            public IntPtr hdcDst;
            public IntPtr pptDst;
            public IntPtr psize;
            public IntPtr hdcSrc;
            public IntPtr pptSrc;
            public int crKey;
            public IntPtr pblend;
            public int dwFlags;
            public IntPtr prcDirty;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct BITMAPINFOHEADER
        {
            public uint biSize;
            public int biWidth;
            public int biHeight;
            public ushort biPlanes;
            public ushort biBitCount;
            public uint biCompression;
            public uint biSizeImage;
            public int biXPelsPerMeter;
            public int biYPelsPerMeter;
            public uint biClrUsed;
            public uint biClrImportant;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct BITMAPINFO
        {
            public BITMAPINFOHEADER bmiHeader;
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 1)]
            public uint[] bmiColors;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct BITMAP
        {
            public int bmType;
            public int bmWidth;
            public int bmHeight;
            public int bmWidthBytes;
            public ushort bmPlanes;
            public ushort bmBitsPixel;
            public IntPtr bmBits;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct CURSORINFO
        {
            public int cbSize;
            public int flags;
            public IntPtr hCursor;
            public POINT ptScreenPos;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct ICONINFO
        {
            [MarshalAs(UnmanagedType.Bool)]
            public bool fIcon;
            public int xHotspot;
            public int yHotspot;
            public IntPtr hbmMask;
            public IntPtr hbmColor;
        }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Auto)]
        public struct MONITORINFOEX
        {
            public int cbSize;
            public RECT rcMonitor;
            public RECT rcWork;
            public uint dwFlags;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]
            public string szDevice;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct LUID
        {
            public uint LowPart;
            public int HighPart;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct DISPLAYCONFIG_RATIONAL
        {
            public uint Numerator;
            public uint Denominator;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct DISPLAYCONFIG_PATH_SOURCE_INFO
        {
            public LUID adapterId;
            public uint id;
            public uint modeInfoIdx;
            public uint statusFlags;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct DISPLAYCONFIG_PATH_TARGET_INFO
        {
            public LUID adapterId;
            public uint id;
            public uint modeInfoIdx;
            public uint outputTechnology;
            public uint rotation;
            public uint scaling;
            public DISPLAYCONFIG_RATIONAL refreshRate;
            public uint scanLineOrdering;
            [MarshalAs(UnmanagedType.Bool)]
            public bool targetAvailable;
            public uint statusFlags;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct DISPLAYCONFIG_PATH_INFO
        {
            public DISPLAYCONFIG_PATH_SOURCE_INFO sourceInfo;
            public DISPLAYCONFIG_PATH_TARGET_INFO targetInfo;
            public uint flags;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct DISPLAYCONFIG_MODE_INFO
        {
            public uint infoType;
            public uint id;
            public LUID adapterId;
            [MarshalAs(UnmanagedType.ByValArray, SizeConst = 48)]
            public byte[] data;
        }

        [StructLayout(LayoutKind.Sequential)]
        public struct DISPLAYCONFIG_DEVICE_INFO_HEADER
        {
            public uint type;
            public uint size;
            public LUID adapterId;
            public uint id;
        }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        public struct DISPLAYCONFIG_SOURCE_DEVICE_NAME
        {
            public DISPLAYCONFIG_DEVICE_INFO_HEADER header;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]
            public string viewGdiDeviceName;
        }

        public delegate bool MonitorEnumProc(IntPtr hMonitor, IntPtr hdcMonitor, ref RECT lprcMonitor, IntPtr dwData);

        [DllImport("user32.dll")]
        public static extern bool SetProcessDpiAwarenessContext(IntPtr value);

        [DllImport("user32.dll")]
        public static extern bool SetProcessDPIAware();

        [DllImport("user32.dll", SetLastError = true)]
        public static extern bool RegisterHotKey(IntPtr hWnd, int id, uint fsModifiers, uint vk);

        [DllImport("user32.dll", SetLastError = true)]
        public static extern bool UnregisterHotKey(IntPtr hWnd, int id);

        [DllImport("user32.dll", SetLastError = true)]
        public static extern bool SetWindowPos(IntPtr hWnd, IntPtr hWndInsertAfter, int X, int Y, int cx, int cy, uint uFlags);

        [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)]
        public static extern bool UpdateLayeredWindow(IntPtr hwnd, IntPtr hdcDst, ref POINT pptDst, ref SIZE psize, IntPtr hdcSrc, ref POINT pptSrc, int crKey, ref BLENDFUNCTION pblend, int dwFlags);

        [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)]
        public static extern bool UpdateLayeredWindowIndirect(IntPtr hwnd, ref UPDATELAYEREDWINDOWINFO pULWInfo);

        [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)]
        public static extern IntPtr GetDC(IntPtr hWnd);

        [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)]
        public static extern int ReleaseDC(IntPtr hWnd, IntPtr hDC);

        [DllImport("gdi32.dll", ExactSpelling = true, SetLastError = true)]
        public static extern IntPtr CreateCompatibleDC(IntPtr hDC);

        [DllImport("gdi32.dll", ExactSpelling = true, SetLastError = true)]
        public static extern bool DeleteDC(IntPtr hdc);

        [DllImport("gdi32.dll", ExactSpelling = true, SetLastError = true)]
        public static extern IntPtr SelectObject(IntPtr hDC, IntPtr hObject);

        [DllImport("gdi32.dll", ExactSpelling = true, SetLastError = true)]
        public static extern bool DeleteObject(IntPtr hObject);

        [DllImport("gdi32.dll", SetLastError = true)]
        public static extern IntPtr CreateDIBSection(IntPtr hdc, ref BITMAPINFO pbmi, uint iUsage, out IntPtr ppvBits, IntPtr hSection, uint dwOffset);

        [DllImport("gdi32.dll", CharSet = CharSet.Auto)]
        public static extern int GetObject(IntPtr hObject, int nCount, out BITMAP lpObject);

        [DllImport("user32.dll", SetLastError = true)]
        public static extern bool GetCursorInfo(ref CURSORINFO pci);

        [DllImport("user32.dll", SetLastError = true)]
        public static extern bool GetIconInfo(IntPtr hIcon, out ICONINFO piconinfo);

        [DllImport("user32.dll", SetLastError = true)]
        public static extern bool DrawIconEx(IntPtr hdc, int xLeft, int yTop, IntPtr hIcon, int cxWidth, int cyWidth, uint istepIfAniCur, IntPtr hbrFlickerFreeDraw, uint diFlags);

        [DllImport("Magnification.dll", SetLastError = true)]
        public static extern bool MagInitialize();

        [DllImport("Magnification.dll", SetLastError = true)]
        public static extern bool MagUninitialize();

        [DllImport("Magnification.dll", SetLastError = true)]
        public static extern bool MagShowSystemCursor([MarshalAs(UnmanagedType.Bool)] bool fShowCursor);

        [DllImport("user32.dll")]
        public static extern bool EnumDisplayMonitors(IntPtr hdc, IntPtr lprcClip, MonitorEnumProc lpfnEnum, IntPtr dwData);

        [DllImport("user32.dll", CharSet = CharSet.Auto)]
        public static extern bool GetMonitorInfo(IntPtr hMonitor, ref MONITORINFOEX lpmi);

        [DllImport("user32.dll")]
        public static extern int GetDisplayConfigBufferSizes(uint flags, out uint numPathArrayElements, out uint numModeInfoArrayElements);

        [DllImport("user32.dll")]
        public static extern int QueryDisplayConfig(uint flags, ref uint numPathArrayElements, [Out] DISPLAYCONFIG_PATH_INFO[] pathArray, ref uint numModeInfoArrayElements, [Out] DISPLAYCONFIG_MODE_INFO[] modeInfoArray, IntPtr currentTopologyId);

        [DllImport("user32.dll")]
        public static extern int DisplayConfigGetDeviceInfo(ref DISPLAYCONFIG_SOURCE_DEVICE_NAME requestPacket);

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        public static extern uint RegisterWindowMessage(string lpString);

        [DllImport("user32.dll")]
        public static extern bool PostMessage(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);

        public static readonly IntPtr HWND_BROADCAST = new IntPtr(0xFFFF);

        [DllImport("user32.dll")]
        public static extern bool DestroyIcon(IntPtr handle);
    }

    internal static class SettingsStore
    {
        public class AppSettings
        {
            public DamageMode Mode = DamageMode.Natural;
            public bool FlickerEnabled = true;
            public bool CursorUnderEnabled = true;
        }

        private static string GetSettingsPath()
        {
            string dir = Path.GetDirectoryName(Application.ExecutablePath);
            return Path.Combine(dir ?? ".", "settings.ini");
        }

        public static AppSettings Load()
        {
            var s = new AppSettings();
            try
            {
                string path = GetSettingsPath();
                if (!File.Exists(path)) return s;
                foreach (string raw in File.ReadAllLines(path))
                {
                    string line = raw.Trim();
                    if (line.Length == 0 || line.StartsWith("#")) continue;
                    int eq = line.IndexOf('=');
                    if (eq <= 0) continue;
                    string key = line.Substring(0, eq).Trim();
                    string val = line.Substring(eq + 1).Trim();
                    if (string.Equals(key, "Mode", StringComparison.OrdinalIgnoreCase))
                    {
                        DamageMode parsed;
                        if (Enum.TryParse(val, true, out parsed)) s.Mode = parsed;
                    }
                    else if (string.Equals(key, "Flicker", StringComparison.OrdinalIgnoreCase))
                    {
                        bool b;
                        if (bool.TryParse(val, out b)) s.FlickerEnabled = b;
                    }
                    else if (string.Equals(key, "CursorUnder", StringComparison.OrdinalIgnoreCase))
                    {
                        bool b;
                        if (bool.TryParse(val, out b)) s.CursorUnderEnabled = b;
                    }
                }
            }
            catch { }
            return s;
        }

        public static void Save(DamageMode mode, bool flicker, bool cursorUnder)
        {
            try
            {
                string path = GetSettingsPath();
                string content =
                    "# ScreenCrag user preferences\r\n" +
                    "Mode=" + mode + "\r\n" +
                    "Flicker=" + flicker + "\r\n" +
                    "CursorUnder=" + cursorUnder + "\r\n";
                File.WriteAllText(path, content);
            }
            catch { }
        }
    }

    internal static class DisplayDetector
    {
        public struct LaptopDisplay
        {
            public bool Found;
            public string DeviceName;
            public Rectangle Bounds;
        }

        public static LaptopDisplay FindInternalLaptopDisplay()
        {
            var result = new LaptopDisplay { Found = false };
            var internalDevices = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

            try
            {
                uint pathCount, modeCount;
                int err = NativeMethods.GetDisplayConfigBufferSizes(NativeMethods.QDC_ONLY_ACTIVE_PATHS, out pathCount, out modeCount);
                if (err == 0 && pathCount > 0)
                {
                    var paths = new NativeMethods.DISPLAYCONFIG_PATH_INFO[pathCount];
                    var modes = new NativeMethods.DISPLAYCONFIG_MODE_INFO[modeCount];
                    err = NativeMethods.QueryDisplayConfig(NativeMethods.QDC_ONLY_ACTIVE_PATHS, ref pathCount, paths, ref modeCount, modes, IntPtr.Zero);
                    if (err == 0)
                    {
                        for (int i = 0; i < pathCount; i++)
                        {
                            uint tech = paths[i].targetInfo.outputTechnology;
                            bool isInternal =
                                tech == NativeMethods.DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL ||
                                tech == NativeMethods.DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED ||
                                tech == NativeMethods.DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS;

                            if (!isInternal) continue;

                            var srcName = new NativeMethods.DISPLAYCONFIG_SOURCE_DEVICE_NAME();
                            srcName.header.type = NativeMethods.DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
                            srcName.header.size = (uint)Marshal.SizeOf(typeof(NativeMethods.DISPLAYCONFIG_SOURCE_DEVICE_NAME));
                            srcName.header.adapterId = paths[i].sourceInfo.adapterId;
                            srcName.header.id = paths[i].sourceInfo.id;

                            if (NativeMethods.DisplayConfigGetDeviceInfo(ref srcName) == 0 && !string.IsNullOrEmpty(srcName.viewGdiDeviceName))
                            {
                                internalDevices.Add(srcName.viewGdiDeviceName);
                            }
                        }
                    }
                }
            }
            catch { }

            if (internalDevices.Count == 0) return result;

            NativeMethods.EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, (IntPtr hMon, IntPtr hdc, ref NativeMethods.RECT r, IntPtr data) =>
            {
                var mi = new NativeMethods.MONITORINFOEX();
                mi.cbSize = Marshal.SizeOf(typeof(NativeMethods.MONITORINFOEX));
                if (NativeMethods.GetMonitorInfo(hMon, ref mi))
                {
                    if (internalDevices.Contains(mi.szDevice))
                    {
                        result.Found = true;
                        result.DeviceName = mi.szDevice;
                        result.Bounds = new Rectangle(mi.rcMonitor.Left, mi.rcMonitor.Top, mi.rcMonitor.Width, mi.rcMonitor.Height);
                        return false;
                    }
                }
                return true;
            }, IntPtr.Zero);

            return result;
        }
    }

    internal sealed class CursorSprite
    {
        public IntPtr Handle;
        public int Width;
        public int Height;
        public int HotX;
        public int HotY;
        public byte[] PremulBgra;
    }

    internal sealed class CursorSpriteExtractor : IDisposable
    {
        private readonly Dictionary<IntPtr, CursorSprite> _cache = new Dictionary<IntPtr, CursorSprite>();
        private IntPtr _hdcBlack, _hbmBlack, _oldBlack, _bitsBlack;
        private IntPtr _hdcWhite, _hbmWhite, _oldWhite, _bitsWhite;
        private int _scratchSize = 0;

        private void EnsureScratch(int size)
        {
            if (size <= _scratchSize && _hdcBlack != IntPtr.Zero) return;
            DisposeScratch();
            _scratchSize = Math.Max(64, size);

            IntPtr screenDc = NativeMethods.GetDC(IntPtr.Zero);
            try
            {
                CreateTopDownDib(screenDc, _scratchSize, _scratchSize, out _hdcBlack, out _hbmBlack, out _oldBlack, out _bitsBlack);
                CreateTopDownDib(screenDc, _scratchSize, _scratchSize, out _hdcWhite, out _hbmWhite, out _oldWhite, out _bitsWhite);
            }
            finally
            {
                NativeMethods.ReleaseDC(IntPtr.Zero, screenDc);
            }
        }

        private static void CreateTopDownDib(IntPtr screenDc, int w, int h, out IntPtr memDc, out IntPtr hBmp, out IntPtr oldBmp, out IntPtr pBits)
        {
            memDc = NativeMethods.CreateCompatibleDC(screenDc);
            var bmi = new NativeMethods.BITMAPINFO();
            bmi.bmiHeader.biSize = (uint)Marshal.SizeOf(typeof(NativeMethods.BITMAPINFOHEADER));
            bmi.bmiHeader.biWidth = w;
            bmi.bmiHeader.biHeight = -h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = NativeMethods.BI_RGB;
            bmi.bmiColors = new uint[1];

            hBmp = NativeMethods.CreateDIBSection(memDc, ref bmi, NativeMethods.DIB_RGB_COLORS, out pBits, IntPtr.Zero, 0);
            oldBmp = NativeMethods.SelectObject(memDc, hBmp);
        }

        public CursorSprite GetSprite(IntPtr hCursor)
        {
            if (hCursor == IntPtr.Zero) return null;

            CursorSprite cached;
            if (_cache.TryGetValue(hCursor, out cached)) return cached;
            if (_cache.Count > 32) _cache.Clear();

            int w = 32, h = 32, hotX = 0, hotY = 0;
            NativeMethods.ICONINFO ii;
            if (NativeMethods.GetIconInfo(hCursor, out ii))
            {
                hotX = ii.xHotspot;
                hotY = ii.yHotspot;
                try
                {
                    NativeMethods.BITMAP bm;
                    if (ii.hbmColor != IntPtr.Zero && NativeMethods.GetObject(ii.hbmColor, Marshal.SizeOf(typeof(NativeMethods.BITMAP)), out bm) > 0)
                    {
                        w = bm.bmWidth;
                        h = Math.Abs(bm.bmHeight);
                    }
                    else if (ii.hbmMask != IntPtr.Zero && NativeMethods.GetObject(ii.hbmMask, Marshal.SizeOf(typeof(NativeMethods.BITMAP)), out bm) > 0)
                    {
                        w = bm.bmWidth;
                        h = Math.Abs(bm.bmHeight) / 2;
                    }
                }
                finally
                {
                    if (ii.hbmColor != IntPtr.Zero) NativeMethods.DeleteObject(ii.hbmColor);
                    if (ii.hbmMask != IntPtr.Zero) NativeMethods.DeleteObject(ii.hbmMask);
                }
            }

            if (w <= 0 || w > 128) w = 32;
            if (h <= 0 || h > 128) h = 32;

            EnsureScratch(Math.Max(w, h));

            int scratchBytes = _scratchSize * _scratchSize * 4;
            byte[] blackInit = new byte[scratchBytes];
            byte[] whiteInit = new byte[scratchBytes];
            for (int i = 0; i < scratchBytes; i++) whiteInit[i] = 255;

            Marshal.Copy(blackInit, 0, _bitsBlack, scratchBytes);
            Marshal.Copy(whiteInit, 0, _bitsWhite, scratchBytes);

            NativeMethods.DrawIconEx(_hdcBlack, 0, 0, hCursor, w, h, 0, IntPtr.Zero, NativeMethods.DI_NORMAL);
            NativeMethods.DrawIconEx(_hdcWhite, 0, 0, hCursor, w, h, 0, IntPtr.Zero, NativeMethods.DI_NORMAL);

            byte[] bBuf = new byte[scratchBytes];
            byte[] wBuf = new byte[scratchBytes];
            Marshal.Copy(_bitsBlack, bBuf, 0, scratchBytes);
            Marshal.Copy(_bitsWhite, wBuf, 0, scratchBytes);

            byte[] outBgra = new byte[w * h * 4];
            for (int y = 0; y < h; y++)
            {
                int srcRow = y * _scratchSize * 4;
                int dstRow = y * w * 4;
                for (int x = 0; x < w; x++)
                {
                    int si = srcRow + x * 4;
                    int di = dstRow + x * 4;

                    int bB = bBuf[si + 0], bG = bBuf[si + 1], bR = bBuf[si + 2];
                    int wB = wBuf[si + 0], wG = wBuf[si + 1], wR = wBuf[si + 2];

                    if (bB == 0 && bG == 0 && bR == 0 && wB == 255 && wG == 255 && wR == 255) continue;

                    if (bB > 220 && bG > 220 && bR > 220 && wB < 35 && wG < 35 && wR < 35)
                    {
                        outBgra[di + 0] = 225;
                        outBgra[di + 1] = 225;
                        outBgra[di + 2] = 225;
                        outBgra[di + 3] = 240;
                        continue;
                    }

                    int avgDiff = ((wB - bB) + (wG - bG) + (wR - bR)) / 3;
                    int a = 255 - avgDiff;
                    if (a < 0) a = 0;
                    if (a > 255) a = 255;

                    outBgra[di + 0] = (byte)Math.Min(a, bB);
                    outBgra[di + 1] = (byte)Math.Min(a, bG);
                    outBgra[di + 2] = (byte)Math.Min(a, bR);
                    outBgra[di + 3] = (byte)a;
                }
            }

            var sprite = new CursorSprite
            {
                Handle = hCursor,
                Width = w,
                Height = h,
                HotX = hotX,
                HotY = hotY,
                PremulBgra = outBgra
            };
            _cache[hCursor] = sprite;
            return sprite;
        }

        private void DisposeScratch()
        {
            if (_oldBlack != IntPtr.Zero && _hdcBlack != IntPtr.Zero) NativeMethods.SelectObject(_hdcBlack, _oldBlack);
            if (_hbmBlack != IntPtr.Zero) NativeMethods.DeleteObject(_hbmBlack);
            if (_hdcBlack != IntPtr.Zero) NativeMethods.DeleteDC(_hdcBlack);

            if (_oldWhite != IntPtr.Zero && _hdcWhite != IntPtr.Zero) NativeMethods.SelectObject(_hdcWhite, _oldWhite);
            if (_hbmWhite != IntPtr.Zero) NativeMethods.DeleteObject(_hbmWhite);
            if (_hdcWhite != IntPtr.Zero) NativeMethods.DeleteDC(_hdcWhite);

            _hdcBlack = _hbmBlack = _oldBlack = _bitsBlack = IntPtr.Zero;
            _hdcWhite = _hbmWhite = _oldWhite = _bitsWhite = IntPtr.Zero;
            _scratchSize = 0;
        }

        public void Dispose()
        {
            DisposeScratch();
            _cache.Clear();
        }
    }

    internal static class DamageRenderer
    {
        private struct VLine
        {
            public int X;
            public int YStart; // 0 = top
            public int YEnd;   // -1 = height
            public byte R, G, B, A;
            public float TopFade;
            public float BottomFade;
            public bool Shimmer;
        }

        private struct HLine
        {
            public int Y;
            public int XStart;
            public int XEnd; // -1 = width
            public byte R, G, B, A;
            public float LeftFade;
            public float RightFade;
            public bool Shimmer;
        }

        private struct PanelZoneStyle
        {
            public int SplitX;
            public int TransitionMarginW; // Semi-translucent dying margin just left of SplitX (for opaque modes)
            public double BaseAlpha;
            public double MinAlpha;
            public double MaxAlpha;
            public double BottomExtraAlpha;
            public double ScanlineStrength;
            public double BaseR, BaseG, BaseB;
            public double VarR, VarG, VarB;
            public double SeamTintR, SeamTintG, SeamTintB;
            public double SecondCofStepA;
            public double MuraAmp;
            public bool OpaqueBacklight;
        }

        private static byte ClampByte(double v)
        {
            if (v < 0) return 0;
            if (v > 255) return 255;
            return (byte)v;
        }

        private static float Hash2D(int x, int y, int seed)
        {
            unchecked
            {
                int n = x * 374761393 + y * 668265263 + seed * 1442695041;
                n = (n ^ (n >> 13)) * 1274126177;
                n = n ^ (n >> 16);
                return (n & 0x7FFFFFFF) / (float)0x7FFFFFFF;
            }
        }

        private static float SmoothNoise(float x, float y, int seed)
        {
            int ix = (int)Math.Floor(x);
            int iy = (int)Math.Floor(y);
            float fx = x - ix;
            float fy = y - iy;
            float ux = fx * fx * (3f - 2f * fx);
            float uy = fy * fy * (3f - 2f * fy);

            float a = Hash2D(ix, iy, seed);
            float b = Hash2D(ix + 1, iy, seed);
            float c = Hash2D(ix, iy + 1, seed);
            float d = Hash2D(ix + 1, iy + 1, seed);

            return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
        }

        private static float Fbm(float x, float y, int seed)
        {
            float val = 0f;
            float amp = 0.55f;
            float freq = 1f;
            for (int i = 0; i < 4; i++)
            {
                val += amp * SmoothNoise(x * freq, y * freq, seed + i * 31);
                freq *= 2.05f;
                amp *= 0.5f;
            }
            return val;
        }

        private static void SrcOverPixel(byte[] buf, int idx, double r, double g, double b, double srcA)
        {
            if (srcA <= 0.002) return;
            if (srcA > 1.0) srcA = 1.0;

            double dstB = buf[idx + 0];
            double dstG = buf[idx + 1];
            double dstR = buf[idx + 2];
            double dstA = buf[idx + 3] / 255.0;

            double invSrcA = 1.0 - srcA;
            double outA = srcA + dstA * invSrcA;
            buf[idx + 0] = ClampByte(b * srcA + dstB * invSrcA);
            buf[idx + 1] = ClampByte(g * srcA + dstG * invSrcA);
            buf[idx + 2] = ClampByte(r * srcA + dstR * invSrcA);
            buf[idx + 3] = ClampByte(outA * 255.0);
        }

        public static string GetModeDisplayName(DamageMode mode)
        {
            switch (mode)
            {
                case DamageMode.Subtle: return "Subtle — Edge Fault";
                case DamageMode.Natural: return "Natural — Half-Dead LCD";
                case DamageMode.Purple: return "Purple — OLED / T-CON Bleed";
                case DamageMode.Severe: return "Severe — Opaque Half-Blackout";
                case DamageMode.CrushedCorner: return "Crushed Corner — Ink Bleed";
                case DamageMode.Wrecked: return "Wrecked — Opaque Half + Bottom Strip";
                default: return mode.ToString();
            }
        }

        public static byte[] RenderPanelDamageBytes(int width, int height, DamageMode mode, int flickerVariant = 0, int flickerSeed = 0)
        {
            byte[] buf = new byte[width * height * 4];
            var rng = new Random(42079 + (int)mode * 1337);
            var fRng = new Random(flickerSeed * 9973 + 17 + (int)mode * 97);

            switch (mode)
            {
                case DamageMode.Subtle:
                    BuildSubtleOrNatural(buf, width, height, mode, rng, fRng, flickerVariant, flickerSeed);
                    break;
                case DamageMode.Natural:
                    BuildSubtleOrNatural(buf, width, height, mode, rng, fRng, flickerVariant, flickerSeed);
                    break;
                case DamageMode.Purple:
                    BuildPurpleMode(buf, width, height, rng, fRng, flickerVariant, flickerSeed);
                    break;
                case DamageMode.Severe:
                    BuildSevereOpaqueMode(buf, width, height, rng, fRng, flickerVariant, flickerSeed);
                    break;
                case DamageMode.CrushedCorner:
                    BuildCrushedCornerMode(buf, width, height, rng, fRng, flickerVariant, flickerSeed);
                    break;
                case DamageMode.Wrecked:
                    BuildWreckedMode(buf, width, height, rng, fRng, flickerVariant, flickerSeed);
                    break;
            }

            return buf;
        }

        private static void RenderDeadPanelBase(byte[] buf, int width, int height, PanelZoneStyle st, Random rng, Random fRng, int flickerVariant, bool purpleFlicker)
        {
            int stride = width * 4;
            int splitX = st.SplitX;
            int secondCofX = splitX + (int)((width - splitX) * 0.48);

            double[] colAlphaOffset = new double[width];
            double[] colTintR = new double[width];
            double[] colTintG = new double[width];
            double[] colTintB = new double[width];

            int curX = splitX;
            while (curX < width)
            {
                int distFromSplit = curX - splitX;
                int distFromSecond = Math.Abs(curX - secondCofX);
                bool nearSeam = distFromSplit < 40 || distFromSecond < 14;
                int bandW = nearSeam ? rng.Next(1, 5) : rng.Next(6, 42);

                double aOff = nearSeam
                    ? (rng.NextDouble() - 0.35) * (st.OpaqueBacklight ? 12.0 : 36.0)
                    : (rng.NextDouble() - 0.5) * (st.OpaqueBacklight ? 5.0 : 14.0);

                if (nearSeam && rng.NextDouble() < 0.24) aOff += (st.OpaqueBacklight ? 8.0 : 26.0);
                else if (!nearSeam && rng.NextDouble() < 0.06) aOff += (st.OpaqueBacklight ? 4.0 : 16.0);

                double rBase = st.BaseR + rng.NextDouble() * st.VarR;
                double gBase = st.BaseG + rng.NextDouble() * st.VarG;
                double bBase = st.BaseB + rng.NextDouble() * st.VarB;
                if (nearSeam && rng.NextDouble() < 0.22)
                {
                    rBase += st.SeamTintR;
                    gBase += st.SeamTintG;
                    bBase += st.SeamTintB;
                }

                for (int x = curX; x < Math.Min(width, curX + bandW); x++)
                {
                    double slowDrift = (SmoothNoise(x * 0.012f, 3.1f, 77) - 0.5) * (st.OpaqueBacklight ? 6.0 : 18.0);
                    double micro = (Hash2D(x, 11, 77) - 0.5) * (st.OpaqueBacklight ? 2.5 : 4.5);
                    colAlphaOffset[x] = aOff + slowDrift + micro;
                    colTintR[x] = rBase;
                    colTintG[x] = gBase;
                    colTintB[x] = bBase;
                }
                curX += bandW;
            }

            for (int x = secondCofX; x < width; x++)
            {
                colAlphaOffset[x] += st.SecondCofStepA;
                if (st.OpaqueBacklight)
                {
                    // Subtle luminance step between adjacent dead COF driver ICs on powered-on IPS backlight
                    colTintR[x] += 1.8;
                    colTintG[x] += 2.0;
                    colTintB[x] += 1.8;
                }
            }

            int[] rowDeltaA = new int[height];
            int[] rowDeltaLum = new int[height];
            int numHFaults = st.OpaqueBacklight ? 5 : 8;
            for (int i = 0; i < numHFaults; i++)
            {
                int hy = rng.Next(0, height);
                int hh = rng.Next(1, 3);
                int da = rng.Next(-6, 12);
                int dl = rng.Next(-3, 8);
                for (int y = hy; y < Math.Min(height, hy + hh); y++)
                {
                    rowDeltaA[y] += da;
                    rowDeltaLum[y] += dl;
                }
            }

            int glitchBandY = -1;
            int glitchBandH = 0;
            double globalFlickerDeltaA = 0.0;
            double globalFlickerBoost = 0.0;
            if (flickerVariant == 1)
            {
                glitchBandY = fRng.Next((int)(height * 0.08), (int)(height * 0.85));
                glitchBandH = fRng.Next(16, 90);
            }
            else if (flickerVariant == 2)
            {
                globalFlickerDeltaA = fRng.NextDouble() < 0.5 ? -18.0 : 14.0;
                globalFlickerBoost = fRng.NextDouble() < 0.5 ? 9.0 : -5.0;
            }
            else if (flickerVariant == 3)
            {
                glitchBandY = fRng.Next((int)(height * 0.14), (int)(height * 0.78));
                glitchBandH = fRng.Next(12, 42);
            }

            double invH = 1.0 / Math.Max(1, height - 1);
            double invDamagedW = 1.0 / Math.Max(1, width - splitX);

            // Optional dying semi-translucent transition margin just left of splitX (for opaque dead halves)
            int marginStart = Math.Max(0, splitX - st.TransitionMarginW);

            for (int y = 0; y < height; y++)
            {
                double yNorm = y * invH;
                double bottomCurve = Math.Pow(yNorm, 2.0) * st.BottomExtraAlpha;
                bool oddRow = (y & 1) == 1;
                double scanA = oddRow ? st.ScanlineStrength : -st.ScanlineStrength * 0.45;
                double scanLum = oddRow ? -2.8 : 4.2;

                bool inGlitchBand = (glitchBandY >= 0 && y >= glitchBandY && y < glitchBandY + glitchBandH);
                double glitchBandScan = inGlitchBand ? ((y % 2 == 0) ? 20.0 : -20.0) : 0.0;
                double glitchBandLum = inGlitchBand ? ((y % 3 == 0) ? 22.0 : -5.0) : 0.0;

                int rowOffset = y * stride;

                // Dying transition margin left of splitX
                if (st.TransitionMarginW > 0)
                {
                    for (int x = marginStart; x < splitX; x++)
                    {
                        double t = (x - marginStart) / (double)st.TransitionMarginW; // 0 -> 1 approaching splitX
                        double jagged = (SmoothNoise(x * 0.08f, y * 0.025f, 211) - 0.5) * 0.25;
                        double mt = Math.Max(0.0, Math.Min(1.0, t * t + jagged * t));
                        double ma = mt * 175.0 + (oddRow ? mt * 18.0 : 0.0);
                        if (ma > 2.0)
                        {
                            double af = Math.Min(230.0, ma) / 255.0;
                            int idx = rowOffset + x * 4;
                            buf[idx + 0] = ClampByte((st.BaseB + 2) * af);
                            buf[idx + 1] = ClampByte((st.BaseG + 4) * af);
                            buf[idx + 2] = ClampByte((st.BaseR + 2) * af);
                            buf[idx + 3] = ClampByte(af * 255.0);
                        }
                    }
                }

                for (int x = splitX; x < width; x++)
                {
                    double xNorm = (x - splitX) * invDamagedW;
                    double mura = (SmoothNoise(x * 0.0032f, y * 0.0032f, 101) - 0.5) * st.MuraAmp;
                    double seamDark = (xNorm < 0.035) ? (1.0 - xNorm / 0.035) * 26.0 : 0.0;
                    double cornerBias = xNorm * yNorm * 14.0;
                    double grain = (Hash2D(x, y, 503) - 0.5) * (st.OpaqueBacklight ? 4.2 : 6.5);

                    double a = st.BaseAlpha
                        + bottomCurve
                        + colAlphaOffset[x]
                        + mura
                        + seamDark
                        + cornerBias
                        + scanA
                        + rowDeltaA[y]
                        + grain
                        + (st.OpaqueBacklight ? globalFlickerDeltaA * 0.15 : globalFlickerDeltaA)
                        + (st.OpaqueBacklight ? glitchBandScan * 0.25 : glitchBandScan);

                    if (a < st.MinAlpha) a = st.MinAlpha;
                    if (a > st.MaxAlpha) a = st.MaxAlpha;

                    // Realistic subtle IPS backlight edge glow for opaque dead panels so it looks powered-on, not flat #000
                    double backlightGlow = 0.0;
                    if (st.OpaqueBacklight)
                    {
                        double edgeR = Math.Pow(Math.Max(0.0, xNorm - 0.55) / 0.45, 2.0) * 6.5;
                        double edgeB = Math.Pow(Math.Max(0.0, yNorm - 0.65) / 0.35, 2.0) * 5.0;
                        double cloud = (SmoothNoise(x * 0.0025f, y * 0.0025f, 419) - 0.45) * 9.0;
                        backlightGlow = edgeR + edgeB + cloud;
                    }

                    double r = colTintR[x] + backlightGlow + scanLum + rowDeltaLum[y] * 0.4 + grain * 0.3 + (purpleFlicker ? (globalFlickerBoost + glitchBandLum * 1.1) : glitchBandLum * 0.5);
                    double g = colTintG[x] + backlightGlow + scanLum + rowDeltaLum[y] * 0.55 + grain * 0.35 + (purpleFlicker ? glitchBandLum * 0.25 : (globalFlickerBoost + glitchBandLum));
                    double b = colTintB[x] + backlightGlow + scanLum + rowDeltaLum[y] * 0.4 + grain * 0.3 + (purpleFlicker ? (globalFlickerBoost * 1.2 + glitchBandLum * 1.2) : glitchBandLum * 0.45);

                    byte ba = ClampByte(a);
                    double af = ba / 255.0;
                    int idx = rowOffset + x * 4;
                    buf[idx + 0] = ClampByte(b * af);
                    buf[idx + 1] = ClampByte(g * af);
                    buf[idx + 2] = ClampByte(r * af);
                    buf[idx + 3] = ba;
                }
            }
        }

        private static void DrawVerticalLines(byte[] buf, int width, int height, List<VLine> lines, int flickerVariant, int flickerSeed)
        {
            int stride = width * 4;
            double invH = 1.0 / Math.Max(1, height - 1);

            foreach (var ln in lines)
            {
                if (ln.X < 0 || ln.X >= width) continue;
                int y0 = Math.Max(0, ln.YStart);
                int y1 = ln.YEnd < 0 ? height : Math.Min(height, ln.YEnd);
                double span = Math.Max(1.0, y1 - y0);

                for (int y = y0; y < y1; y++)
                {
                    float t = (float)((y - y0) / span);
                    float fade = ln.TopFade + (ln.BottomFade - ln.TopFade) * t;
                    float mod = 0.91f + 0.09f * SmoothNoise(ln.X * 0.3f, y * 0.035f, 907);
                    if (ln.Shimmer && flickerVariant != 0)
                    {
                        mod *= (0.84f + 0.16f * Hash2D(ln.X, y / 6, flickerSeed + 19));
                    }

                    double srcA = Math.Min(1.0, (ln.A / 255.0) * fade * mod);
                    SrcOverPixel(buf, y * stride + ln.X * 4, ln.R, ln.G, ln.B, srcA);
                }
            }
        }

        private static void DrawHorizontalLines(byte[] buf, int width, int height, List<HLine> lines, int flickerVariant, int flickerSeed)
        {
            int stride = width * 4;
            foreach (var ln in lines)
            {
                if (ln.Y < 0 || ln.Y >= height) continue;
                int x0 = Math.Max(0, ln.XStart);
                int x1 = ln.XEnd < 0 ? width : Math.Min(width, ln.XEnd);
                double span = Math.Max(1.0, x1 - x0);
                int rowOff = ln.Y * stride;

                for (int x = x0; x < x1; x++)
                {
                    float t = (float)((x - x0) / span);
                    float fade = ln.LeftFade + (ln.RightFade - ln.LeftFade) * t;
                    float mod = 0.90f + 0.10f * SmoothNoise(x * 0.03f, ln.Y * 0.3f, 823);
                    if (ln.Shimmer && flickerVariant != 0)
                    {
                        mod *= (0.82f + 0.18f * Hash2D(x / 8, ln.Y, flickerSeed + 41));
                    }
                    double srcA = Math.Min(1.0, (ln.A / 255.0) * fade * mod);
                    SrcOverPixel(buf, rowOff + x * 4, ln.R, ln.G, ln.B, srcA);
                }
            }
        }

        private static void RenderOrganicInkBleed(
            byte[] buf, int width, int height,
            double cx, double cy, double rx, double ry,
            double coreR, double coreG, double coreB,
            double haloR, double haloG, double haloB,
            double haloMaxAlpha, double coreRadius, double maxRadius,
            int noiseSeed, float noiseScale, double leanRightFactor)
        {
            int stride = width * 4;
            int minX = Math.Max(0, (int)(cx - rx * (maxRadius + 0.85)));
            int maxX = Math.Min(width - 1, (int)(cx + rx * (maxRadius + 1.05)));
            int minY = Math.Max(0, (int)(cy - ry * (maxRadius + 0.95)));
            int maxY = Math.Min(height - 1, (int)(cy + ry * (maxRadius + 0.95)));

            for (int y = minY; y <= maxY; y++)
            {
                int rowOff = y * stride;
                for (int x = minX; x <= maxX; x++)
                {
                    double dx = (x - cx) / rx;
                    double dy = (y - cy) / ry;
                    if (dx > 0) dx *= leanRightFactor;
                    double dist = Math.Sqrt(dx * dx + dy * dy);

                    float n1 = Fbm(x * noiseScale, y * noiseScale, noiseSeed);
                    float n2 = SmoothNoise(x * (noiseScale * 3.4f), y * (noiseScale * 3.4f), noiseSeed + 286);
                    double organicDist = dist + (n1 - 0.5) * 0.78 + (n2 - 0.5) * 0.16;

                    if (organicDist < maxRadius)
                    {
                        double coreStrength = 0.0;
                        double haloStrength = 0.0;

                        if (organicDist < coreRadius)
                        {
                            coreStrength = Math.Min(1.0, (coreRadius - organicDist) / 0.18);
                        }
                        haloStrength = Math.Max(0.0, 1.0 - (organicDist / maxRadius));
                        haloStrength = haloStrength * haloStrength * haloMaxAlpha;

                        double srcA = Math.Min(0.995, coreStrength * 0.995 + haloStrength * (1.0 - coreStrength));
                        if (srcA > 0.005)
                        {
                            double cr = coreR * coreStrength + haloR * (1.0 - coreStrength);
                            double cg = coreG * coreStrength + haloG * (1.0 - coreStrength);
                            double cb = coreB * coreStrength + haloB * (1.0 - coreStrength);
                            SrcOverPixel(buf, rowOff + x * 4, cr, cg, cb, srcA);
                        }
                    }
                }
            }
        }

        private static void RenderBezelShadow(byte[] buf, int width, int height, int startX, int bezelH, double maxA)
        {
            int stride = width * 4;
            int bh = Math.Min(bezelH, height);
            for (int y = height - bh; y < height; y++)
            {
                double t = (y - (height - bh)) / (double)bh;
                double edgeA = t * t * maxA;
                int rowOff = y * stride;
                for (int x = Math.Max(0, startX); x < width; x++)
                {
                    SrcOverPixel(buf, rowOff + x * 4, 5.0, 7.0, 5.0, edgeA);
                }
            }
        }

        // 1 & 2: Subtle + Natural (classic green-line half-dead IPS LCD)
        private static void BuildSubtleOrNatural(byte[] buf, int width, int height, DamageMode mode, Random rng, Random fRng, int flickerVariant, int flickerSeed)
        {
            bool subtle = (mode == DamageMode.Subtle);
            int splitX = (int)Math.Round(width * (subtle ? 0.725 : 0.588));
            int secondCofX = splitX + (int)((width - splitX) * 0.48);

            var st = new PanelZoneStyle
            {
                SplitX = splitX,
                TransitionMarginW = 0,
                BaseAlpha = subtle ? 112.0 : 186.0,
                MinAlpha = subtle ? 70.0 : 138.0,
                MaxAlpha = subtle ? 185.0 : 234.0,
                BottomExtraAlpha = subtle ? 36.0 : 44.0,
                ScanlineStrength = subtle ? 10.0 : 12.0,
                BaseR = 8, BaseG = 10, BaseB = 10,
                VarR = 5, VarG = 6, VarB = 5,
                SeamTintR = 0, SeamTintG = 10, SeamTintB = 0,
                SecondCofStepA = subtle ? 10.0 : 14.0,
                MuraAmp = 26.0,
                OpaqueBacklight = false
            };

            RenderDeadPanelBase(buf, width, height, st, rng, fRng, flickerVariant, purpleFlicker: false);

            var lines = new List<VLine>
            {
                new VLine { X = splitX - 2, YStart = 0, YEnd = -1, R = 32, G = 240, B = 68, A = 24, TopFade = 0.85f, BottomFade = 1.0f },
                new VLine { X = splitX - 1, YStart = 0, YEnd = -1, R = 6,  G = 10,  B = 8,  A = 215, TopFade = 0.94f, BottomFade = 1.0f },
                new VLine { X = splitX,     YStart = 0, YEnd = -1, R = 32, G = 255, B = 58, A = 254, TopFade = 0.96f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 1, YStart = 0, YEnd = -1, R = 16, G = 225, B = 38, A = 218, TopFade = 0.92f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 2, YStart = 0, YEnd = -1, R = 5,  G = 9,   B = 7,  A = 242, TopFade = 1.0f,  BottomFade = 1.0f },
                new VLine { X = splitX + 4, YStart = 0, YEnd = -1, R = 42, G = 220, B = 135, A = 148, TopFade = 0.78f, BottomFade = 1.0f },
                new VLine { X = splitX + 7, YStart = 0, YEnd = -1, R = 24, G = 250, B = 52,  A = 200, TopFade = 0.88f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 8, YStart = 0, YEnd = -1, R = 10, G = 72,  B = 18,  A = 145, TopFade = 0.85f, BottomFade = 1.0f },
                new VLine { X = splitX + 13, YStart = 0, YEnd = -1, R = 6, G = 8,   B = 7,   A = 235, TopFade = 1.0f,  BottomFade = 1.0f },
                new VLine { X = splitX + 21, YStart = 0, YEnd = -1, R = 215, G = 95, B = 205, A = 128, TopFade = 0.72f, BottomFade = 0.98f },
                new VLine { X = splitX + 34, YStart = 0, YEnd = -1, R = 28, G = 235, B = 64,  A = 138, TopFade = 0.65f, BottomFade = 1.0f },
            };

            if (secondCofX + 5 < width)
            {
                lines.Add(new VLine { X = secondCofX,     YStart = 0, YEnd = -1, R = 26,  G = 242, B = 58,  A = (byte)(subtle ? 115 : 185), TopFade = 0.78f, BottomFade = 1.0f, Shimmer = true });
                lines.Add(new VLine { X = secondCofX + 1, YStart = 0, YEnd = -1, R = 6,   G = 9,   B = 8,   A = 225, TopFade = 1.0f,  BottomFade = 1.0f });
                lines.Add(new VLine { X = secondCofX + 4, YStart = 0, YEnd = -1, R = 150, G = 240, B = 180, A = 88,  TopFade = 0.58f, BottomFade = 0.92f });
            }

            int extraStatic = subtle ? 2 : 3;
            for (int i = 0; i < extraStatic; i++)
            {
                int lx = splitX + rng.Next(65, Math.Max(80, width - splitX - 20));
                bool isG = rng.NextDouble() < 0.65;
                lines.Add(new VLine
                {
                    X = lx, YStart = 0, YEnd = -1,
                    R = isG ? (byte)28 : (byte)190, G = isG ? (byte)230 : (byte)205, B = isG ? (byte)65 : (byte)210,
                    A = (byte)rng.Next(65, 118),
                    TopFade = 0.58f + (float)rng.NextDouble() * 0.35f,
                    BottomFade = 0.88f + (float)rng.NextDouble() * 0.12f
                });
            }

            if (flickerVariant == 3)
            {
                lines.Add(new VLine { X = splitX + fRng.Next(18, Math.Max(40, (width - splitX) / 2)), YStart = 0, YEnd = -1, R = 40, G = 255, B = 75, A = 195, TopFade = 0.85f, BottomFade = 1.0f });
                lines.Add(new VLine { X = splitX + fRng.Next(4, 28), YStart = 0, YEnd = -1, R = 210, G = 255, B = 225, A = 145, TopFade = 0.8f, BottomFade = 1.0f });
            }

            DrawVerticalLines(buf, width, height, lines, flickerVariant, flickerSeed);

            double bs = subtle ? 0.75 : 1.05;
            RenderOrganicInkBleed(buf, width, height, splitX + 18.0 * bs, height - 1.0, 72.0 * bs, 68.0 * bs,
                3, 3, 6, 18, 26, 22, 0.62, 0.74, 1.32, 331, 0.032f, 0.78);
            RenderBezelShadow(buf, width, height, splitX, 18, 0.45);
        }

        // 3: Purple — OLED / T-CON Green-Channel Failure & Violet Bleed
        private static void BuildPurpleMode(byte[] buf, int width, int height, Random rng, Random fRng, int flickerVariant, int flickerSeed)
        {
            int splitX = (int)Math.Round(width * 0.56);
            int secondCofX = splitX + (int)((width - splitX) * 0.48);

            var st = new PanelZoneStyle
            {
                SplitX = splitX,
                TransitionMarginW = 4,
                BaseAlpha = 186.0,
                MinAlpha = 132.0,
                MaxAlpha = 242.0,
                BottomExtraAlpha = 52.0,
                ScanlineStrength = 13.0,
                BaseR = 26, BaseG = 6, BaseB = 42,
                VarR = 14, VarG = 5, VarB = 22,
                SeamTintR = 26, SeamTintG = 0, SeamTintB = 34,
                SecondCofStepA = 16.0,
                MuraAmp = 34.0,
                OpaqueBacklight = false
            };

            RenderDeadPanelBase(buf, width, height, st, rng, fRng, flickerVariant, purpleFlicker: true);

            // Spreading OLED oxidation / bruised purple-violet cloud rising from lower-right seam
            RenderOrganicInkBleed(buf, width, height, splitX + 120.0, height - 25.0, 210.0, 190.0,
                16, 4, 28, 86, 18, 128, 0.78, 0.62, 1.55, 521, 0.020f, 0.68);
            // Deeper opaque indigo-black oxidation core right near the bottom seam
            RenderOrganicInkBleed(buf, width, height, splitX + 42.0, height - 4.0, 105.0, 95.0,
                5, 1, 10, 56, 10, 88, 0.82, 0.72, 1.38, 743, 0.028f, 0.75);
            // Secondary subtle purple bleed creeping inward from upper-right bezel
            RenderOrganicInkBleed(buf, width, height, width - 10.0, height * 0.28, 130.0, 170.0,
                22, 5, 38, 78, 16, 118, 0.58, 0.48, 1.45, 919, 0.022f, 1.0);

            var lines = new List<VLine>
            {
                // Soft violet diffuser glow + dark column
                new VLine { X = splitX - 2, YStart = 0, YEnd = -1, R = 215, G = 35, B = 245, A = 34, TopFade = 0.85f, BottomFade = 1.0f },
                new VLine { X = splitX - 1, YStart = 0, YEnd = -1, R = 10,  G = 4,  B = 14,  A = 225, TopFade = 0.94f, BottomFade = 1.0f },

                // PRIMARY BLAZING MAGENTA / VIOLET VERTICAL LINE (2px core)
                new VLine { X = splitX,     YStart = 0, YEnd = -1, R = 250, G = 34, B = 235, A = 254, TopFade = 0.96f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 1, YStart = 0, YEnd = -1, R = 205, G = 20, B = 245, A = 222, TopFade = 0.92f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 2, YStart = 0, YEnd = -1, R = 8,   G = 3,  B = 12,  A = 242, TopFade = 1.0f,  BottomFade = 1.0f },

                // Tight magenta / pink / contrasting green subpixel fault cluster
                new VLine { X = splitX + 5,  YStart = 0, YEnd = -1, R = 255, G = 120, B = 240, A = 175, TopFade = 0.82f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 9,  YStart = 0, YEnd = -1, R = 155, G = 30,  B = 255, A = 195, TopFade = 0.86f, BottomFade = 1.0f },
                new VLine { X = splitX + 14, YStart = 0, YEnd = -1, R = 30,  G = 245, B = 68,  A = 198, TopFade = 0.78f, BottomFade = 1.0f, Shimmer = true }, // Stray green subpixel!
                new VLine { X = splitX + 15, YStart = 0, YEnd = -1, R = 6,   G = 4,   B = 9,   A = 235, TopFade = 1.0f,  BottomFade = 1.0f },
                new VLine { X = splitX + 26, YStart = 0, YEnd = -1, R = 240, G = 60,  B = 215, A = 148, TopFade = 0.70f, BottomFade = 1.0f },
                new VLine { X = splitX + 41, YStart = 0, YEnd = -1, R = 195, G = 95,  B = 255, A = 118, TopFade = 0.62f, BottomFade = 0.96f },
            };

            if (secondCofX + 5 < width)
            {
                lines.Add(new VLine { X = secondCofX,     YStart = 0, YEnd = -1, R = 242, G = 42,  B = 228, A = 200, TopFade = 0.82f, BottomFade = 1.0f, Shimmer = true });
                lines.Add(new VLine { X = secondCofX + 1, YStart = 0, YEnd = -1, R = 10,  G = 4,   B = 14,  A = 230, TopFade = 1.0f,  BottomFade = 1.0f });
                lines.Add(new VLine { X = secondCofX + 4, YStart = 0, YEnd = -1, R = 245, G = 165, B = 255, A = 110, TopFade = 0.58f, BottomFade = 0.94f });
            }

            for (int i = 0; i < 4; i++)
            {
                int lx = splitX + rng.Next(60, Math.Max(80, width - splitX - 20));
                bool isPink = rng.NextDouble() < 0.75;
                lines.Add(new VLine
                {
                    X = lx, YStart = 0, YEnd = -1,
                    R = isPink ? (byte)230 : (byte)165, G = isPink ? (byte)45 : (byte)75, B = (byte)245,
                    A = (byte)rng.Next(70, 138),
                    TopFade = 0.55f + (float)rng.NextDouble() * 0.35f,
                    BottomFade = 0.90f + (float)rng.NextDouble() * 0.10f
                });
            }

            if (flickerVariant == 3)
            {
                lines.Add(new VLine { X = splitX + fRng.Next(18, Math.Max(40, (width - splitX) / 2)), YStart = 0, YEnd = -1, R = 255, G = 55, B = 245, A = 215, TopFade = 0.85f, BottomFade = 1.0f });
                lines.Add(new VLine { X = splitX + fRng.Next(4, 30), YStart = 0, YEnd = -1, R = 255, G = 190, B = 255, A = 165, TopFade = 0.8f, BottomFade = 1.0f });
            }

            DrawVerticalLines(buf, width, height, lines, flickerVariant, flickerSeed);
            RenderBezelShadow(buf, width, height, splitX, 20, 0.50);
        }

        // 4: Severe — Opaque Half-Blackout (literally ~50% powered-on dead LCD!)
        private static void BuildSevereOpaqueMode(byte[] buf, int width, int height, Random rng, Random fRng, int flickerVariant, int flickerSeed)
        {
            int splitX = (int)Math.Round(width * 0.505); // Right ~49.5% — nearly exact half!
            int secondCofX = splitX + (int)((width - splitX) * 0.36);
            int thirdCofX = splitX + (int)((width - splitX) * 0.71);

            var st = new PanelZoneStyle
            {
                SplitX = splitX,
                TransitionMarginW = 4, // Crisp pixel-column edge right left of the dead half
                BaseAlpha = 252.0,
                MinAlpha = 248.0, // Opaque powered-on dead panel!
                MaxAlpha = 255.0,
                BottomExtraAlpha = 6.0,
                ScanlineStrength = 4.0,
                BaseR = 9, BaseG = 11, BaseB = 10,
                VarR = 3, VarG = 3.5, VarB = 3,
                SeamTintR = 2, SeamTintG = 8, SeamTintB = 2,
                SecondCofStepA = 3.0,
                MuraAmp = 8.0,
                OpaqueBacklight = true
            };

            RenderDeadPanelBase(buf, width, height, st, rng, fRng, flickerVariant, purpleFlicker: false);

            var lines = new List<VLine>
            {
                // Dying margin hairlines just left of splitX
                new VLine { X = splitX - 11, YStart = 0, YEnd = -1, R = 28, G = 215, B = 58, A = 78, TopFade = 0.60f, BottomFade = 0.95f },
                new VLine { X = splitX - 4,  YStart = 0, YEnd = -1, R = 10, G = 14,  B = 12, A = 185, TopFade = 0.85f, BottomFade = 1.0f },
                new VLine { X = splitX - 2,  YStart = 0, YEnd = -1, R = 42, G = 245, B = 72, A = 45, TopFade = 0.88f, BottomFade = 1.0f },
                new VLine { X = splitX - 1,  YStart = 0, YEnd = -1, R = 5,  G = 7,   B = 6,  A = 242, TopFade = 0.96f, BottomFade = 1.0f },

                // BLAZING CENTER FAULT SEAM: bright green + white + dead + secondary green + magenta
                new VLine { X = splitX,      YStart = 0, YEnd = -1, R = 36,  G = 255, B = 64,  A = 255, TopFade = 0.97f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 1,  YStart = 0, YEnd = -1, R = 20,  G = 235, B = 45,  A = 238, TopFade = 0.94f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 2,  YStart = 0, YEnd = -1, R = 4,   G = 6,   B = 5,   A = 255, TopFade = 1.0f,  BottomFade = 1.0f },
                new VLine { X = splitX + 4,  YStart = 0, YEnd = -1, R = 232, G = 248, B = 238, A = 210, TopFade = 0.86f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 5,  YStart = 0, YEnd = -1, R = 5,   G = 8,   B = 6,   A = 252, TopFade = 1.0f,  BottomFade = 1.0f },
                new VLine { X = splitX + 8,  YStart = 0, YEnd = -1, R = 32,  G = 250, B = 60,  A = 225, TopFade = 0.90f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 11, YStart = 0, YEnd = -1, R = 235, G = 68,  B = 220, A = 178, TopFade = 0.78f, BottomFade = 1.0f },
                new VLine { X = splitX + 18, YStart = 0, YEnd = -1, R = 38,  G = 225, B = 148, A = 132, TopFade = 0.70f, BottomFade = 0.96f },
                new VLine { X = splitX + 29, YStart = 0, YEnd = -1, R = 28,  G = 235, B = 58,  A = 112, TopFade = 0.62f, BottomFade = 0.96f },
            };

            // Faint COF seam hairlines inside the opaque dead half (makes the dead half look physically segmented, not flat black!)
            if (secondCofX + 2 < width)
            {
                lines.Add(new VLine { X = secondCofX,     YStart = 0, YEnd = -1, R = 28, G = 220, B = 55, A = 152, TopFade = 0.72f, BottomFade = 1.0f, Shimmer = true });
                lines.Add(new VLine { X = secondCofX + 1, YStart = 0, YEnd = -1, R = 4,  G = 5,   B = 5,  A = 250, TopFade = 1.0f,  BottomFade = 1.0f });
            }
            if (thirdCofX + 2 < width)
            {
                lines.Add(new VLine { X = thirdCofX, YStart = 0, YEnd = -1, R = 52, G = 165, B = 80, A = 72, TopFade = 0.55f, BottomFade = 0.90f });
            }

            if (flickerVariant == 3)
            {
                lines.Add(new VLine { X = splitX + fRng.Next(22, Math.Max(45, (width - splitX) / 2)), YStart = 0, YEnd = -1, R = 36, G = 250, B = 70, A = 185, TopFade = 0.85f, BottomFade = 1.0f });
                lines.Add(new VLine { X = splitX + fRng.Next(6, 24), YStart = 0, YEnd = -1, R = 235, G = 255, B = 240, A = 175, TopFade = 0.82f, BottomFade = 1.0f });
            }

            DrawVerticalLines(buf, width, height, lines, flickerVariant, flickerSeed);

            // Pitch-black organic bottom-bezel COF crush point right under the center split
            RenderOrganicInkBleed(buf, width, height, splitX + 16.0, height - 1.0, 96.0, 88.0,
                2, 2, 4, 16, 22, 18, 0.72, 0.76, 1.38, 331, 0.028f, 0.76);
            RenderBezelShadow(buf, width, height, splitX - 18, 22, 0.55);
        }

        // 5: Crushed Corner — Organic Black/Purple Liquid-Crystal Ink Pool + Crosshair Row/Column Fault Lines
        private static void BuildCrushedCornerMode(byte[] buf, int width, int height, Random rng, Random fRng, int flickerVariant, int flickerSeed)
        {
            int splitX = (int)Math.Round(width * 0.565);
            int impactX = (int)Math.Round(width * 0.755);
            int impactY = (int)Math.Round(height * 0.845);

            var st = new PanelZoneStyle
            {
                SplitX = splitX,
                TransitionMarginW = 3,
                BaseAlpha = 188.0,
                MinAlpha = 140.0,
                MaxAlpha = 242.0,
                BottomExtraAlpha = 54.0,
                ScanlineStrength = 13.0,
                BaseR = 12, BaseG = 9, BaseB = 16,
                VarR = 6, VarG = 5, VarB = 8,
                SeamTintR = 12, SeamTintG = 8, SeamTintB = 16,
                SecondCofStepA = 16.0,
                MuraAmp = 30.0,
                OpaqueBacklight = false
            };

            RenderDeadPanelBase(buf, width, height, st, rng, fRng, flickerVariant, purpleFlicker: false);

            // Vertical column fault lines shooting straight UP from the impact zone + COF split seam
            var vLines = new List<VLine>
            {
                new VLine { X = splitX - 1, YStart = 0, YEnd = -1, R = 7,   G = 9,   B = 10,  A = 220, TopFade = 0.92f, BottomFade = 1.0f },
                new VLine { X = splitX,     YStart = 0, YEnd = -1, R = 32,  G = 252, B = 60,  A = 248, TopFade = 0.95f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 1, YStart = 0, YEnd = -1, R = 16,  G = 215, B = 40,  A = 205, TopFade = 0.90f, BottomFade = 1.0f },
                new VLine { X = splitX + 5, YStart = 0, YEnd = -1, R = 230, G = 58,  B = 220, A = 145, TopFade = 0.72f, BottomFade = 1.0f },
            };

            // Dense bundle of vertical lines shooting from the crushed impact zone up to the top bezel!
            int[] impactOffsets = { -88, -64, -52, -41, -39, -24, -15, -14, -6, -5, 0, 1, 2, 7, 13, 19, 28, 42, 58, 76 };
            for (int i = 0; i < impactOffsets.Length; i++)
            {
                int lx = impactX + impactOffsets[i];
                int kind = i % 5;
                byte r, g, b, a;
                if (kind == 0) { r = 34; g = 255; b = 62; a = 242; }        // Bright green
                else if (kind == 1) { r = 242; g = 46; b = 230; a = 218; }  // Bright magenta
                else if (kind == 2) { r = 235; g = 245; b = 242; a = 195; } // Stuck white
                else if (kind == 3) { r = 5; g = 5; b = 7; a = 250; }       // Dead black column
                else { r = 70; g = 235; b = 185; a = 158; }                 // Cyan-green

                vLines.Add(new VLine
                {
                    X = lx, YStart = 0, YEnd = impactY + 30,
                    R = r, G = g, B = b, A = a,
                    TopFade = 0.76f + (float)(rng.NextDouble() * 0.24),
                    BottomFade = 1.0f,
                    Shimmer = (kind == 0 || kind == 1 || kind == 2)
                });
            }

            if (flickerVariant == 3)
            {
                vLines.Add(new VLine { X = impactX + fRng.Next(-95, 95), YStart = 0, YEnd = impactY, R = 40, G = 255, B = 75, A = 220, TopFade = 0.85f, BottomFade = 1.0f });
                vLines.Add(new VLine { X = impactX + fRng.Next(-50, 50), YStart = 0, YEnd = impactY, R = 255, G = 65, B = 245, A = 205, TopFade = 0.85f, BottomFade = 1.0f });
            }

            DrawVerticalLines(buf, width, height, vLines, flickerVariant, flickerSeed);

            // Horizontal row/gate fault lines shooting RIGHT (and shorter ones LEFT) from the impact point!
            var hLines = new List<HLine>();
            int[] rowOffsets = { -68, -46, -34, -22, -14, -7, -6, 0, 1, 9, 18, 29, 44 };
            for (int i = 0; i < rowOffsets.Length; i++)
            {
                int ly = impactY + rowOffsets[i];
                int kind = i % 4;
                byte r, g, b, a;
                if (kind == 0) { r = 34; g = 250; b = 65; a = 225; }
                else if (kind == 1) { r = 240; g = 58; b = 225; a = 195; }
                else if (kind == 2) { r = 230; g = 240; b = 236; a = 175; }
                else { r = 4; g = 4; b = 6; a = 248; }

                int xStart = (i % 3 == 0) ? splitX : Math.Max(splitX, impactX - 140);
                hLines.Add(new HLine
                {
                    Y = ly, XStart = xStart, XEnd = -1,
                    R = r, G = g, B = b, A = a,
                    LeftFade = (xStart == splitX) ? 0.45f : 0.95f,
                    RightFade = 0.96f,
                    Shimmer = (kind != 3)
                });
            }
            DrawHorizontalLines(buf, width, height, hLines, flickerVariant, flickerSeed);

            // Multi-lobed organic OPAQUE liquid-crystal ink pool right at the impact point (drawn OVER line origins!)
            // Outer bruised purple-green pressure ring
            RenderOrganicInkBleed(buf, width, height, impactX + 18.0, impactY + 12.0, 225.0, 175.0,
                16, 6, 26, 66, 18, 92, 0.84, 0.68, 1.48, 607, 0.017f, 0.72);
            // Main pitch-black liquid crystal ink blot (opaque!)
            RenderOrganicInkBleed(buf, width, height, impactX, impactY, 168.0, 132.0,
                3, 2, 5, 28, 12, 42, 0.92, 0.82, 1.28, 331, 0.022f, 0.78);
            // Secondary lobe bleeding down into the bottom-right corner bezel
            RenderOrganicInkBleed(buf, width, height, impactX + 120.0, height - 10.0, 155.0, 115.0,
                3, 2, 5, 24, 34, 28, 0.85, 0.74, 1.32, 853, 0.025f, 0.70);

            RenderBezelShadow(buf, width, height, splitX, 20, 0.50);
        }

        // 6: Wrecked — Opaque ~52% Dead Right Half + Failing Horizontal Bottom Gate-Driver Strip
        private static void BuildWreckedMode(byte[] buf, int width, int height, Random rng, Random fRng, int flickerVariant, int flickerSeed)
        {
            int splitX = (int)Math.Round(width * 0.48); // Right 52% opaque dead!
            int secondCofX = splitX + (int)((width - splitX) * 0.38);
            int bottomStripH = Math.Max(68, (int)Math.Round(height * 0.076));
            int stripTopY = height - bottomStripH;

            var st = new PanelZoneStyle
            {
                SplitX = splitX,
                TransitionMarginW = 4,
                BaseAlpha = 252.0,
                MinAlpha = 246.0,
                MaxAlpha = 255.0,
                BottomExtraAlpha = 8.0,
                ScanlineStrength = 5.0,
                BaseR = 9, BaseG = 10, BaseB = 11,
                VarR = 3.5, VarG = 3.5, VarB = 4.0,
                SeamTintR = 10, SeamTintG = 8, SeamTintB = 12,
                SecondCofStepA = 3.0,
                MuraAmp = 9.0,
                OpaqueBacklight = true
            };

            RenderDeadPanelBase(buf, width, height, st, rng, fRng, flickerVariant, purpleFlicker: false);

            // Failing horizontal bottom gate-driver strip across the ENTIRE width (0 .. width - 1)
            int stride = width * 4;
            bool stripJitter = (flickerVariant == 1 || flickerVariant == 3);
            for (int y = stripTopY; y < height; y++)
            {
                double t = (y - stripTopY) / (double)bottomStripH; // 0 at strip top, 1 at bottom bezel
                bool odd = (y & 1) == 1;
                double rowNoise = (Hash2D(17, y, 401) - 0.5) * 32.0;
                double jitterA = stripJitter ? ((y % 3 == 0) ? 28.0 : -24.0) : 0.0;
                double jitterLum = stripJitter ? ((y % 2 == 0) ? 22.0 : -6.0) : 0.0;

                int rowOff = y * stride;
                for (int x = 0; x < splitX; x++)
                {
                    double mura = (SmoothNoise(x * 0.006f, y * 0.03f, 709) - 0.5) * 26.0;
                    double a = 178.0 + t * 56.0 + (odd ? 22.0 : -14.0) + rowNoise + mura + jitterA;
                    if (a < 115.0) a = 115.0;
                    if (a > 246.0) a = 246.0;

                    double r = 12.0 + (odd ? -2.0 : 5.0) + jitterLum * 0.6;
                    double g = 14.0 + (odd ? -2.0 : 6.0) + jitterLum * 0.8;
                    double b = 16.0 + (odd ? -2.0 : 5.0) + jitterLum * 0.7;
                    SrcOverPixel(buf, rowOff + x * 4, r, g, b, a / 255.0);
                }
            }

            // Crisp horizontal green/magenta/white gate-driver fault lines along the top of the bottom strip
            var hLines = new List<HLine>
            {
                new HLine { Y = stripTopY - 1, XStart = 0, XEnd = -1, R = 6,   G = 8,   B = 7,   A = 235, LeftFade = 0.90f, RightFade = 1.0f },
                new HLine { Y = stripTopY,     XStart = 0, XEnd = -1, R = 32,  G = 252, B = 60,  A = 248, LeftFade = 0.86f, RightFade = 1.0f, Shimmer = true },
                new HLine { Y = stripTopY + 1, XStart = 0, XEnd = -1, R = 18,  G = 218, B = 42,  A = 200, LeftFade = 0.82f, RightFade = 1.0f },
                new HLine { Y = stripTopY + 3, XStart = 0, XEnd = -1, R = 242, G = 52,  B = 228, A = 172, LeftFade = 0.72f, RightFade = 1.0f, Shimmer = true },
                new HLine { Y = stripTopY + 6, XStart = 0, XEnd = -1, R = 5,   G = 6,   B = 6,   A = 245, LeftFade = 0.95f, RightFade = 1.0f },
                new HLine { Y = stripTopY + 12, XStart = 0, XEnd = -1, R = 210, G = 248, B = 228, A = 118, LeftFade = 0.55f, RightFade = 0.95f },
                new HLine { Y = stripTopY + 26, XStart = 0, XEnd = -1, R = 36,  G = 235, B = 68,  A = 135, LeftFade = 0.45f, RightFade = 0.98f, Shimmer = true },
            };
            if (stripJitter)
            {
                hLines.Add(new HLine { Y = stripTopY + fRng.Next(10, bottomStripH - 6), XStart = 0, XEnd = -1, R = 245, G = 95, B = 240, A = 195, LeftFade = 0.75f, RightFade = 1.0f });
            }
            DrawHorizontalLines(buf, width, height, hLines, flickerVariant, flickerSeed);

            // Vertical center fault bundle (green + magenta + white + dark)
            var vLines = new List<VLine>
            {
                new VLine { X = splitX - 14, YStart = 0, YEnd = -1, R = 240, G = 58,  B = 225, A = 92,  TopFade = 0.62f, BottomFade = 0.98f },
                new VLine { X = splitX - 5,  YStart = 0, YEnd = -1, R = 28,  G = 240, B = 58,  A = 148, TopFade = 0.78f, BottomFade = 1.0f },
                new VLine { X = splitX - 1,  YStart = 0, YEnd = -1, R = 4,   G = 6,   B = 5,   A = 248, TopFade = 0.96f, BottomFade = 1.0f },

                new VLine { X = splitX,      YStart = 0, YEnd = -1, R = 34,  G = 255, B = 60,  A = 255, TopFade = 0.98f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 1,  YStart = 0, YEnd = -1, R = 18,  G = 232, B = 44,  A = 240, TopFade = 0.94f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 2,  YStart = 0, YEnd = -1, R = 4,   G = 5,   B = 5,   A = 255, TopFade = 1.0f,  BottomFade = 1.0f },
                new VLine { X = splitX + 4,  YStart = 0, YEnd = -1, R = 248, G = 44,  B = 232, A = 235, TopFade = 0.92f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 5,  YStart = 0, YEnd = -1, R = 205, G = 32,  B = 238, A = 195, TopFade = 0.88f, BottomFade = 1.0f },
                new VLine { X = splitX + 7,  YStart = 0, YEnd = -1, R = 236, G = 248, B = 240, A = 205, TopFade = 0.85f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 11, YStart = 0, YEnd = -1, R = 28,  G = 248, B = 58,  A = 212, TopFade = 0.86f, BottomFade = 1.0f, Shimmer = true },
                new VLine { X = splitX + 22, YStart = 0, YEnd = -1, R = 195, G = 52,  B = 242, A = 148, TopFade = 0.72f, BottomFade = 1.0f },
                new VLine { X = splitX + 35, YStart = 0, YEnd = -1, R = 36,  G = 225, B = 135, A = 115, TopFade = 0.65f, BottomFade = 0.96f },
            };

            if (secondCofX + 3 < width)
            {
                vLines.Add(new VLine { X = secondCofX,     YStart = 0, YEnd = -1, R = 238, G = 48, B = 225, A = 175, TopFade = 0.76f, BottomFade = 1.0f, Shimmer = true });
                vLines.Add(new VLine { X = secondCofX + 2, YStart = 0, YEnd = -1, R = 28,  G = 235, B = 60, A = 142, TopFade = 0.70f, BottomFade = 1.0f });
            }

            if (flickerVariant == 3)
            {
                vLines.Add(new VLine { X = splitX + fRng.Next(18, Math.Max(45, (width - splitX) / 2)), YStart = 0, YEnd = -1, R = 38, G = 255, B = 70, A = 195, TopFade = 0.85f, BottomFade = 1.0f });
                vLines.Add(new VLine { X = splitX + fRng.Next(5, 26), YStart = 0, YEnd = -1, R = 255, G = 60, B = 240, A = 185, TopFade = 0.82f, BottomFade = 1.0f });
            }

            DrawVerticalLines(buf, width, height, vLines, flickerVariant, flickerSeed);

            // Heavy organic pitch-black & dark-purple pinch bleed at the intersection of the center split & bottom strip
            RenderOrganicInkBleed(buf, width, height, splitX + 28.0, height - 4.0, 145.0, 125.0,
                3, 2, 5, 48, 12, 68, 0.86, 0.74, 1.42, 331, 0.024f, 0.72);
            RenderBezelShadow(buf, width, height, 0, 20, 0.52);
        }

        public static Bitmap RenderPanelDamage(int width, int height, DamageMode mode, int flickerVariant = 0, int flickerSeed = 0)
        {
            byte[] bytes = RenderPanelDamageBytes(width, height, mode, flickerVariant, flickerSeed);
            var bmp = new Bitmap(width, height, PixelFormat.Format32bppPArgb);
            BitmapData data = bmp.LockBits(new Rectangle(0, 0, width, height), ImageLockMode.WriteOnly, PixelFormat.Format32bppPArgb);
            try
            {
                Marshal.Copy(bytes, 0, data.Scan0, bytes.Length);
            }
            finally
            {
                bmp.UnlockBits(data);
            }
            return bmp;
        }
    }

    internal sealed class OverlayForm : Form
    {
        private const int HOTKEY_TOGGLE = 1001;
        private const int HOTKEY_MODE = 1002;
        private const int HOTKEY_QUIT = 1003;

        private readonly uint _ipcToggleMsg;
        private readonly uint _ipcStopMsg;

        private NotifyIcon _trayIcon;
        private ToolStripMenuItem _miToggle;
        private readonly Dictionary<DamageMode, ToolStripMenuItem> _modeMenuItems = new Dictionary<DamageMode, ToolStripMenuItem>();
        private ToolStripMenuItem _miFlicker;
        private ToolStripMenuItem _miCursorUnder;
        private ToolStripMenuItem _miStartup;

        private readonly System.Windows.Forms.Timer _flickerTimer;
        private readonly System.Windows.Forms.Timer _topmostTimer;
        private readonly System.Windows.Forms.Timer _cursorTimer;
        private readonly Random _rng = new Random();
        private readonly CursorSpriteExtractor _cursorExtractor = new CursorSpriteExtractor();

        private IntPtr _dibDc = IntPtr.Zero;
        private IntPtr _dibHbm = IntPtr.Zero;
        private IntPtr _dibOldHbm = IntPtr.Zero;
        private IntPtr _dibBitsPtr = IntPtr.Zero;
        private int _dibW = 0;
        private int _dibH = 0;

        private byte[] _baseDamageBytes;
        private byte[][] _flickerDamageBytes;
        private byte[] _activeDamageBytes;

        private Rectangle _currentBounds = Rectangle.Empty;
        private string _currentDeviceName = "";

        private bool _magInitialized = false;
        private bool _cursorHiddenByMag = false;
        private bool _cursorUnderEnabled = true;
        private Rectangle _lastCursorPatch = Rectangle.Empty;
        private Point _lastCursorPos = new Point(int.MinValue, int.MinValue);
        private IntPtr _lastCursorHandle = IntPtr.Zero;

        private bool _effectEnabled = true;
        private bool _flickerEnabled = true;
        private DamageMode _mode = DamageMode.Natural;
        private bool _inFlickerPulse = false;
        private int _flickerStepsRemaining = 0;

        public OverlayForm(uint ipcToggleMsg, uint ipcStopMsg)
        {
            _ipcToggleMsg = ipcToggleMsg;
            _ipcStopMsg = ipcStopMsg;

            var prefs = SettingsStore.Load();
            _mode = prefs.Mode;
            _flickerEnabled = prefs.FlickerEnabled;
            _cursorUnderEnabled = prefs.CursorUnderEnabled;

            FormBorderStyle = FormBorderStyle.None;
            ShowInTaskbar = false;
            StartPosition = FormStartPosition.Manual;
            TopMost = true;
            AutoScaleMode = AutoScaleMode.None;
            Bounds = new Rectangle(-32000, -32000, 1, 1);

            try
            {
                _magInitialized = NativeMethods.MagInitialize();
            }
            catch
            {
                _magInitialized = false;
            }

            SetupTrayIcon();

            _flickerTimer = new System.Windows.Forms.Timer();
            _flickerTimer.Tick += OnFlickerTick;

            _topmostTimer = new System.Windows.Forms.Timer { Interval = 2500 };
            _topmostTimer.Tick += (s, e) => AssertTopmost();

            _cursorTimer = new System.Windows.Forms.Timer { Interval = 16 };
            _cursorTimer.Tick += OnCursorTick;

            SystemEvents.DisplaySettingsChanged += OnDisplaySettingsChanged;
            SystemEvents.SessionSwitch += OnSessionSwitch;
        }

        protected override CreateParams CreateParams
        {
            get
            {
                CreateParams cp = base.CreateParams;
                cp.ExStyle |= NativeMethods.WS_EX_LAYERED
                            | NativeMethods.WS_EX_TRANSPARENT
                            | NativeMethods.WS_EX_TOPMOST
                            | NativeMethods.WS_EX_TOOLWINDOW
                            | NativeMethods.WS_EX_NOACTIVATE;
                return cp;
            }
        }

        protected override bool ShowWithoutActivation { get { return true; } }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);

            uint mods = NativeMethods.MOD_CONTROL | NativeMethods.MOD_ALT | NativeMethods.MOD_SHIFT | NativeMethods.MOD_NOREPEAT;
            NativeMethods.RegisterHotKey(Handle, HOTKEY_TOGGLE, mods, (uint)Keys.B);
            NativeMethods.RegisterHotKey(Handle, HOTKEY_MODE, mods, (uint)Keys.M);
            NativeMethods.RegisterHotKey(Handle, HOTKEY_QUIT, mods, (uint)Keys.Q);
        }

        protected override void OnShown(EventArgs e)
        {
            base.OnShown(e);
            RefreshLaptopDisplayAndRender(forceRebuild: true);
            ScheduleNextFlicker();
            _topmostTimer.Start();
            _cursorTimer.Start();
        }

        protected override void WndProc(ref Message m)
        {
            if (m.Msg == NativeMethods.WM_NCHITTEST)
            {
                m.Result = new IntPtr(NativeMethods.HTTRANSPARENT);
                return;
            }

            if (m.Msg == NativeMethods.WM_HOTKEY)
            {
                int id = m.WParam.ToInt32();
                if (id == HOTKEY_TOGGLE) ToggleEffect();
                else if (id == HOTKEY_MODE) CycleMode();
                else if (id == HOTKEY_QUIT) ExitApp();
                return;
            }

            if (m.Msg == NativeMethods.WM_DISPLAYCHANGE || m.Msg == NativeMethods.WM_DPICHANGED)
            {
                BeginInvoke((Action)(() => RefreshLaptopDisplayAndRender(forceRebuild: false)));
            }

            if (_ipcToggleMsg != 0 && m.Msg == (int)_ipcToggleMsg)
            {
                ToggleEffect();
                return;
            }

            if (_ipcStopMsg != 0 && m.Msg == (int)_ipcStopMsg)
            {
                ExitApp();
                return;
            }

            base.WndProc(ref m);
        }

        private void OnDisplaySettingsChanged(object sender, EventArgs e)
        {
            if (IsHandleCreated && !IsDisposed)
            {
                BeginInvoke((Action)(() => RefreshLaptopDisplayAndRender(forceRebuild: false)));
            }
        }

        private void OnSessionSwitch(object sender, SessionSwitchEventArgs e)
        {
            RestoreSystemCursor();
        }

        private void SetupTrayIcon()
        {
            var menu = new ContextMenuStrip();

            _miToggle = new ToolStripMenuItem("Busted Screen Active (Ctrl+Alt+Shift+B)")
            {
                Checked = true
            };
            _miToggle.Click += (s, e) => ToggleEffect();

            menu.Items.Add(_miToggle);
            menu.Items.Add(new ToolStripSeparator());

            foreach (DamageMode dm in Enum.GetValues(typeof(DamageMode)))
            {
                DamageMode captured = dm;
                var item = new ToolStripMenuItem(DamageRenderer.GetModeDisplayName(captured))
                {
                    Checked = (captured == _mode)
                };
                item.Click += (s, e) => SetMode(captured);
                _modeMenuItems[captured] = item;
                menu.Items.Add(item);
            }

            menu.Items.Add(new ToolStripSeparator());

            _miFlicker = new ToolStripMenuItem("Subtle Hardware Flicker") { Checked = _flickerEnabled };
            _miFlicker.Click += (s, e) =>
            {
                _flickerEnabled = !_flickerEnabled;
                _miFlicker.Checked = _flickerEnabled;
                SettingsStore.Save(_mode, _flickerEnabled, _cursorUnderEnabled);
                if (!_flickerEnabled && _effectEnabled && _baseDamageBytes != null)
                {
                    SetActiveDamageFrame(_baseDamageBytes);
                }
            };

            _miCursorUnder = new ToolStripMenuItem("Cursor Under Broken Screen")
            {
                Checked = _magInitialized && _cursorUnderEnabled,
                Enabled = _magInitialized
            };
            _miCursorUnder.Click += (s, e) =>
            {
                _cursorUnderEnabled = !_cursorUnderEnabled;
                _miCursorUnder.Checked = _cursorUnderEnabled;
                SettingsStore.Save(_mode, _flickerEnabled, _cursorUnderEnabled);
                if (!_cursorUnderEnabled)
                {
                    ClearCursorOverlayAndRestoreHardware();
                }
            };

            _miStartup = new ToolStripMenuItem("Run at Windows Startup")
            {
                Checked = StartupManager.IsEnabled()
            };
            _miStartup.Click += (s, e) =>
            {
                bool target = !StartupManager.IsEnabled();
                StartupManager.SetEnabled(target);
                _miStartup.Checked = StartupManager.IsEnabled();
            };

            var miRefresh = new ToolStripMenuItem("Re-detect Laptop Screen");
            miRefresh.Click += (s, e) => RefreshLaptopDisplayAndRender(forceRebuild: true);

            var miQuit = new ToolStripMenuItem("Exit (Ctrl+Alt+Shift+Q)");
            miQuit.Click += (s, e) => ExitApp();

            menu.Items.Add(_miFlicker);
            menu.Items.Add(_miCursorUnder);
            menu.Items.Add(_miStartup);
            menu.Items.Add(miRefresh);
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add(miQuit);

            _trayIcon = new NotifyIcon
            {
                Icon = CreateTrayIcon(_effectEnabled, _mode),
                ContextMenuStrip = menu,
                Visible = true
            };
            _trayIcon.DoubleClick += (s, e) => ToggleEffect();
            UpdateTrayTooltip();
        }

        private static Icon CreateTrayIcon(bool active, DamageMode mode)
        {
            using (var bmp = new Bitmap(16, 16, PixelFormat.Format32bppArgb))
            using (var g = Graphics.FromImage(bmp))
            {
                g.Clear(Color.Transparent);
                Color accent = (mode == DamageMode.Purple)
                    ? Color.FromArgb(255, 235, 55, 230)
                    : Color.FromArgb(255, 45, 245, 75);

                using (var bg = new SolidBrush(Color.FromArgb(240, 28, 32, 36)))
                using (var border = new Pen(active ? accent : Color.FromArgb(200, 130, 140, 150), 1f))
                {
                    g.FillRectangle(bg, 1, 2, 14, 11);
                    g.DrawRectangle(border, 1, 2, 13, 10);
                }
                if (active)
                {
                    using (var deadHalf = new SolidBrush(Color.FromArgb(220, 10, 14, 12)))
                        g.FillRectangle(deadHalf, 9, 3, 5, 9);
                    using (var line = new Pen(accent, 1f))
                        g.DrawLine(line, 9, 3, 9, 11);
                }
                else
                {
                    using (var ok = new SolidBrush(Color.FromArgb(180, 110, 120, 130)))
                        g.FillRectangle(ok, 3, 4, 10, 7);
                }

                IntPtr hIcon = bmp.GetHicon();
                try
                {
                    using (var tmp = Icon.FromHandle(hIcon))
                    {
                        return (Icon)tmp.Clone();
                    }
                }
                finally
                {
                    NativeMethods.DestroyIcon(hIcon);
                }
            }
        }

        private void RefreshTrayIcon()
        {
            var oldIcon = _trayIcon.Icon;
            _trayIcon.Icon = CreateTrayIcon(_effectEnabled, _mode);
            if (oldIcon != null) oldIcon.Dispose();
        }

        private void UpdateTrayTooltip()
        {
            string state = _effectEnabled ? "ON" : "OFF";
            string disp = string.IsNullOrEmpty(_currentDeviceName) ? "No internal panel" : _currentDeviceName;
            string txt = "ScreenCrag [" + state + " | " + _mode + "] " + disp;
            if (txt.Length > 63) txt = txt.Substring(0, 63);
            _trayIcon.Text = txt;
        }

        private void ToggleEffect()
        {
            _effectEnabled = !_effectEnabled;
            _miToggle.Checked = _effectEnabled;
            RefreshTrayIcon();
            UpdateTrayTooltip();

            if (_effectEnabled)
            {
                RefreshLaptopDisplayAndRender(forceRebuild: _baseDamageBytes == null);
                ScheduleNextFlicker();
                _cursorTimer.Start();
            }
            else
            {
                _flickerTimer.Stop();
                _cursorTimer.Stop();
                ClearCursorOverlayAndRestoreHardware();
                HideOverlay();
            }
        }

        private void CycleMode()
        {
            int count = Enum.GetValues(typeof(DamageMode)).Length;
            DamageMode next = (DamageMode)(((int)_mode + 1) % count);
            SetMode(next);
        }

        private void SetMode(DamageMode mode)
        {
            _mode = mode;
            foreach (var kv in _modeMenuItems)
            {
                kv.Value.Checked = (kv.Key == mode);
            }
            SettingsStore.Save(_mode, _flickerEnabled, _cursorUnderEnabled);
            RefreshTrayIcon();
            UpdateTrayTooltip();

            RefreshLaptopDisplayAndRender(forceRebuild: true);
        }

        private void EnsureBackingDib(int w, int h)
        {
            if (_dibDc != IntPtr.Zero && _dibW == w && _dibH == h) return;
            DisposeBackingDib();

            IntPtr screenDc = NativeMethods.GetDC(IntPtr.Zero);
            try
            {
                _dibDc = NativeMethods.CreateCompatibleDC(screenDc);
                var bmi = new NativeMethods.BITMAPINFO();
                bmi.bmiHeader.biSize = (uint)Marshal.SizeOf(typeof(NativeMethods.BITMAPINFOHEADER));
                bmi.bmiHeader.biWidth = w;
                bmi.bmiHeader.biHeight = -h;
                bmi.bmiHeader.biPlanes = 1;
                bmi.bmiHeader.biBitCount = 32;
                bmi.bmiHeader.biCompression = NativeMethods.BI_RGB;
                bmi.bmiColors = new uint[1];

                _dibHbm = NativeMethods.CreateDIBSection(_dibDc, ref bmi, NativeMethods.DIB_RGB_COLORS, out _dibBitsPtr, IntPtr.Zero, 0);
                _dibOldHbm = NativeMethods.SelectObject(_dibDc, _dibHbm);
                _dibW = w;
                _dibH = h;
            }
            finally
            {
                NativeMethods.ReleaseDC(IntPtr.Zero, screenDc);
            }
        }

        private void DisposeBackingDib()
        {
            if (_dibOldHbm != IntPtr.Zero && _dibDc != IntPtr.Zero) NativeMethods.SelectObject(_dibDc, _dibOldHbm);
            if (_dibHbm != IntPtr.Zero) NativeMethods.DeleteObject(_dibHbm);
            if (_dibDc != IntPtr.Zero) NativeMethods.DeleteDC(_dibDc);
            _dibDc = _dibHbm = _dibOldHbm = _dibBitsPtr = IntPtr.Zero;
            _dibW = _dibH = 0;
        }

        private void RefreshLaptopDisplayAndRender(bool forceRebuild)
        {
            var disp = DisplayDetector.FindInternalLaptopDisplay();
            if (!disp.Found || disp.Bounds.Width <= 0 || disp.Bounds.Height <= 0)
            {
                _currentDeviceName = "";
                _currentBounds = Rectangle.Empty;
                UpdateTrayTooltip();
                ClearCursorOverlayAndRestoreHardware();
                HideOverlay();
                return;
            }

            bool sizeChanged = (_currentBounds.Width != disp.Bounds.Width || _currentBounds.Height != disp.Bounds.Height);
            _currentBounds = disp.Bounds;
            _currentDeviceName = disp.DeviceName;
            UpdateTrayTooltip();

            if (forceRebuild || sizeChanged || _baseDamageBytes == null)
            {
                RebuildDamageFrames(_currentBounds.Width, _currentBounds.Height);
            }

            if (_effectEnabled && _baseDamageBytes != null)
            {
                ShowAndPositionOverlay();
                SetActiveDamageFrame(_baseDamageBytes);
            }
            else
            {
                ClearCursorOverlayAndRestoreHardware();
                HideOverlay();
            }
        }

        private void RebuildDamageFrames(int w, int h)
        {
            EnsureBackingDib(w, h);
            _baseDamageBytes = DamageRenderer.RenderPanelDamageBytes(w, h, _mode, flickerVariant: 0, flickerSeed: 0);

            _flickerDamageBytes = new byte[4][];
            _flickerDamageBytes[0] = DamageRenderer.RenderPanelDamageBytes(w, h, _mode, flickerVariant: 1, flickerSeed: 11);
            _flickerDamageBytes[1] = DamageRenderer.RenderPanelDamageBytes(w, h, _mode, flickerVariant: 2, flickerSeed: 23);
            _flickerDamageBytes[2] = DamageRenderer.RenderPanelDamageBytes(w, h, _mode, flickerVariant: 3, flickerSeed: 37);
            _flickerDamageBytes[3] = DamageRenderer.RenderPanelDamageBytes(w, h, _mode, flickerVariant: 1, flickerSeed: 59);

            _activeDamageBytes = _baseDamageBytes;
            _lastCursorPatch = Rectangle.Empty;
        }

        private void SetActiveDamageFrame(byte[] frameBytes)
        {
            if (frameBytes == null || _dibBitsPtr == IntPtr.Zero || _currentBounds.IsEmpty) return;

            _activeDamageBytes = frameBytes;
            Marshal.Copy(frameBytes, 0, _dibBitsPtr, frameBytes.Length);
            _lastCursorPatch = Rectangle.Empty;

            if (_cursorHiddenByMag)
            {
                CompositeCurrentCursorIntoDib();
            }

            PresentLayeredWindow(null);
        }

        private void RestoreSystemCursor()
        {
            if (_magInitialized && _cursorHiddenByMag)
            {
                try { NativeMethods.MagShowSystemCursor(true); } catch { }
                _cursorHiddenByMag = false;
            }
        }

        private void HideSystemCursor()
        {
            if (_magInitialized && !_cursorHiddenByMag)
            {
                try
                {
                    if (NativeMethods.MagShowSystemCursor(false))
                    {
                        _cursorHiddenByMag = true;
                    }
                }
                catch { }
            }
        }

        private void ClearCursorOverlayAndRestoreHardware()
        {
            RestoreSystemCursor();
            if (!_lastCursorPatch.IsEmpty && _activeDamageBytes != null && _dibBitsPtr != IntPtr.Zero)
            {
                Rectangle dirty = _lastCursorPatch;
                RestoreDibRectFromActiveDamage(dirty);
                _lastCursorPatch = Rectangle.Empty;
                if (_effectEnabled && !_currentBounds.IsEmpty)
                {
                    PresentLayeredWindow(dirty);
                }
            }
            _lastCursorPos = new Point(int.MinValue, int.MinValue);
            _lastCursorHandle = IntPtr.Zero;
            if (_cursorTimer != null) _cursorTimer.Interval = 16;
        }

        /// <summary>
        /// Pixel-accurate damage overlap check: works automatically for every preset shape
        /// (vertical splits, opaque margins, curved ink pools, AND bottom horizontal strips!).
        /// </summary>
        private bool CursorBoxOverlapsDamage(int drawX, int drawY, int w, int h)
        {
            int x0 = Math.Max(0, drawX);
            int y0 = Math.Max(0, drawY);
            int x1 = Math.Min(_dibW - 1, drawX + w - 1);
            int y1 = Math.Min(_dibH - 1, drawY + h - 1);
            if (x1 < x0 || y1 < y0) return false;

            int stride = _dibW * 4;
            byte[] dmg = _activeDamageBytes;

            // Fast corner & center check first
            if (dmg[y0 * stride + x0 * 4 + 3] > 0 ||
                dmg[y0 * stride + x1 * 4 + 3] > 0 ||
                dmg[y1 * stride + x0 * 4 + 3] > 0 ||
                dmg[y1 * stride + x1 * 4 + 3] > 0 ||
                dmg[((y0 + y1) >> 1) * stride + ((x0 + x1) >> 1) * 4 + 3] > 0)
            {
                return true;
            }

            // Coarse 4px grid scan inside cursor box
            for (int y = y0; y <= y1; y += 4)
            {
                int rowOff = y * stride;
                for (int x = x0; x <= x1; x += 4)
                {
                    if (dmg[rowOff + x * 4 + 3] > 0) return true;
                }
            }
            return false;
        }

        private void OnCursorTick(object sender, EventArgs e)
        {
            if (!_effectEnabled || !_cursorUnderEnabled || !_magInitialized || _currentBounds.IsEmpty || _activeDamageBytes == null || _dibBitsPtr == IntPtr.Zero)
            {
                if (_cursorHiddenByMag) ClearCursorOverlayAndRestoreHardware();
                return;
            }

            var ci = new NativeMethods.CURSORINFO { cbSize = Marshal.SizeOf(typeof(NativeMethods.CURSORINFO)) };
            if (!NativeMethods.GetCursorInfo(ref ci))
            {
                if (_cursorHiddenByMag) ClearCursorOverlayAndRestoreHardware();
                return;
            }

            bool cursorVisible = (ci.flags & NativeMethods.CURSOR_SHOWING) != 0 && ci.hCursor != IntPtr.Zero;
            int gx = ci.ptScreenPos.x;
            int gy = ci.ptScreenPos.y;

            bool onLaptop = cursorVisible &&
                            gx >= _currentBounds.Left && gx < _currentBounds.Right &&
                            gy >= _currentBounds.Top && gy < _currentBounds.Bottom;

            if (!onLaptop)
            {
                if (_cursorHiddenByMag || !_lastCursorPatch.IsEmpty)
                {
                    ClearCursorOverlayAndRestoreHardware();
                }
                return;
            }

            CursorSprite sprite = _cursorExtractor.GetSprite(ci.hCursor);
            if (sprite == null)
            {
                if (_cursorHiddenByMag) ClearCursorOverlayAndRestoreHardware();
                return;
            }

            int drawX = (gx - _currentBounds.Left) - sprite.HotX;
            int drawY = (gy - _currentBounds.Top) - sprite.HotY;

            if (!CursorBoxOverlapsDamage(drawX, drawY, sprite.Width, sprite.Height))
            {
                if (_cursorHiddenByMag || !_lastCursorPatch.IsEmpty)
                {
                    ClearCursorOverlayAndRestoreHardware();
                }
                return;
            }

            if (_cursorTimer.Interval != 8) _cursorTimer.Interval = 8;

            bool moved = (gx != _lastCursorPos.X || gy != _lastCursorPos.Y || ci.hCursor != _lastCursorHandle || !_cursorHiddenByMag);
            if (!moved) return;

            HideSystemCursor();
            if (!_cursorHiddenByMag) return;

            Rectangle prevPatch = _lastCursorPatch;
            if (!prevPatch.IsEmpty)
            {
                RestoreDibRectFromActiveDamage(prevPatch);
            }

            Rectangle newPatch = CompositeSpriteUnderDamage(sprite, drawX, drawY);
            _lastCursorPatch = newPatch;
            _lastCursorPos = new Point(gx, gy);
            _lastCursorHandle = ci.hCursor;

            Rectangle dirty;
            if (prevPatch.IsEmpty) dirty = newPatch;
            else if (newPatch.IsEmpty) dirty = prevPatch;
            else dirty = Rectangle.Union(prevPatch, newPatch);

            if (!dirty.IsEmpty)
            {
                PresentLayeredWindow(dirty);
            }
        }

        private void CompositeCurrentCursorIntoDib()
        {
            var ci = new NativeMethods.CURSORINFO { cbSize = Marshal.SizeOf(typeof(NativeMethods.CURSORINFO)) };
            if (!NativeMethods.GetCursorInfo(ref ci) || ci.hCursor == IntPtr.Zero) return;
            CursorSprite sprite = _cursorExtractor.GetSprite(ci.hCursor);
            if (sprite == null) return;
            int drawX = (ci.ptScreenPos.x - _currentBounds.Left) - sprite.HotX;
            int drawY = (ci.ptScreenPos.y - _currentBounds.Top) - sprite.HotY;
            _lastCursorPatch = CompositeSpriteUnderDamage(sprite, drawX, drawY);
        }

        private void RestoreDibRectFromActiveDamage(Rectangle r)
        {
            int x0 = Math.Max(0, r.Left);
            int y0 = Math.Max(0, r.Top);
            int x1 = Math.Min(_dibW, r.Right);
            int y1 = Math.Min(_dibH, r.Bottom);
            int copyBytes = (x1 - x0) * 4;
            if (copyBytes <= 0 || y1 <= y0) return;

            int stride = _dibW * 4;
            for (int y = y0; y < y1; y++)
            {
                int offset = y * stride + x0 * 4;
                Marshal.Copy(_activeDamageBytes, offset, IntPtr.Add(_dibBitsPtr, offset), copyBytes);
            }
        }

        private Rectangle CompositeSpriteUnderDamage(CursorSprite sprite, int drawX, int drawY)
        {
            int x0 = Math.Max(0, drawX);
            int y0 = Math.Max(0, drawY);
            int x1 = Math.Min(_dibW, drawX + sprite.Width);
            int y1 = Math.Min(_dibH, drawY + sprite.Height);
            if (x1 <= x0 || y1 <= y0) return Rectangle.Empty;

            int patchW = x1 - x0;
            int patchStride = patchW * 4;
            byte[] rowBuf = new byte[patchStride];
            int dibStride = _dibW * 4;
            int sprStride = sprite.Width * 4;
            byte[] dmg = _activeDamageBytes;
            byte[] cur = sprite.PremulBgra;

            for (int y = y0; y < y1; y++)
            {
                int sy = y - drawY;
                int dibRowOff = y * dibStride + x0 * 4;
                int sprRowOff = sy * sprStride + (x0 - drawX) * 4;

                for (int px = 0; px < patchW; px++)
                {
                    int ci = sprRowOff + px * 4;
                    int di = dibRowOff + px * 4;
                    int oi = px * 4;

                    byte curA = cur[ci + 3];
                    if (curA == 0)
                    {
                        rowBuf[oi + 0] = dmg[di + 0];
                        rowBuf[oi + 1] = dmg[di + 1];
                        rowBuf[oi + 2] = dmg[di + 2];
                        rowBuf[oi + 3] = dmg[di + 3];
                        continue;
                    }

                    int dmgA = dmg[di + 3];
                    int invDmgA = 255 - dmgA;

                    int outB = dmg[di + 0] + ((cur[ci + 0] * invDmgA + 127) / 255);
                    int outG = dmg[di + 1] + ((cur[ci + 1] * invDmgA + 127) / 255);
                    int outR = dmg[di + 2] + ((cur[ci + 2] * invDmgA + 127) / 255);
                    int outA = dmgA + ((curA * invDmgA + 127) / 255);

                    rowBuf[oi + 0] = (byte)(outB > 255 ? 255 : outB);
                    rowBuf[oi + 1] = (byte)(outG > 255 ? 255 : outG);
                    rowBuf[oi + 2] = (byte)(outR > 255 ? 255 : outR);
                    rowBuf[oi + 3] = (byte)(outA > 255 ? 255 : outA);
                }

                Marshal.Copy(rowBuf, 0, IntPtr.Add(_dibBitsPtr, dibRowOff), patchStride);
            }

            return new Rectangle(x0, y0, x1 - x0, y1 - y0);
        }

        private void PresentLayeredWindow(Rectangle? dirtyRect)
        {
            if (!IsHandleCreated || _dibDc == IntPtr.Zero || _currentBounds.IsEmpty) return;

            IntPtr screenDc = NativeMethods.GetDC(IntPtr.Zero);
            try
            {
                var size = new NativeMethods.SIZE(_currentBounds.Width, _currentBounds.Height);
                var ptSrc = new NativeMethods.POINT(0, 0);
                var ptDst = new NativeMethods.POINT(_currentBounds.Left, _currentBounds.Top);
                var blend = new NativeMethods.BLENDFUNCTION
                {
                    BlendOp = NativeMethods.AC_SRC_OVER,
                    BlendFlags = 0,
                    SourceConstantAlpha = 255,
                    AlphaFormat = NativeMethods.AC_SRC_ALPHA
                };

                if (dirtyRect.HasValue)
                {
                    Rectangle r = dirtyRect.Value;
                    var rcDirty = new NativeMethods.RECT(r.Left, r.Top, r.Right, r.Bottom);
                    GCHandle hDst = GCHandle.Alloc(ptDst, GCHandleType.Pinned);
                    GCHandle hSize = GCHandle.Alloc(size, GCHandleType.Pinned);
                    GCHandle hSrc = GCHandle.Alloc(ptSrc, GCHandleType.Pinned);
                    GCHandle hBlend = GCHandle.Alloc(blend, GCHandleType.Pinned);
                    GCHandle hDirty = GCHandle.Alloc(rcDirty, GCHandleType.Pinned);
                    try
                    {
                        var info = new NativeMethods.UPDATELAYEREDWINDOWINFO
                        {
                            cbSize = Marshal.SizeOf(typeof(NativeMethods.UPDATELAYEREDWINDOWINFO)),
                            hdcDst = screenDc,
                            pptDst = hDst.AddrOfPinnedObject(),
                            psize = hSize.AddrOfPinnedObject(),
                            hdcSrc = _dibDc,
                            pptSrc = hSrc.AddrOfPinnedObject(),
                            crKey = 0,
                            pblend = hBlend.AddrOfPinnedObject(),
                            dwFlags = NativeMethods.ULW_ALPHA,
                            prcDirty = hDirty.AddrOfPinnedObject()
                        };
                        if (!NativeMethods.UpdateLayeredWindowIndirect(Handle, ref info))
                        {
                            NativeMethods.UpdateLayeredWindow(Handle, screenDc, ref ptDst, ref size, _dibDc, ref ptSrc, 0, ref blend, NativeMethods.ULW_ALPHA);
                        }
                    }
                    finally
                    {
                        hDst.Free();
                        hSize.Free();
                        hSrc.Free();
                        hBlend.Free();
                        hDirty.Free();
                    }
                }
                else
                {
                    NativeMethods.UpdateLayeredWindow(Handle, screenDc, ref ptDst, ref size, _dibDc, ref ptSrc, 0, ref blend, NativeMethods.ULW_ALPHA);
                }
            }
            finally
            {
                NativeMethods.ReleaseDC(IntPtr.Zero, screenDc);
            }
        }

        private void ShowAndPositionOverlay()
        {
            if (!IsHandleCreated || _currentBounds.IsEmpty) return;
            NativeMethods.SetWindowPos(
                Handle, NativeMethods.HWND_TOPMOST,
                _currentBounds.Left, _currentBounds.Top, _currentBounds.Width, _currentBounds.Height,
                NativeMethods.SWP_NOACTIVATE | NativeMethods.SWP_SHOWWINDOW);
        }

        private void AssertTopmost()
        {
            if (!_effectEnabled || !IsHandleCreated || _currentBounds.IsEmpty) return;
            NativeMethods.SetWindowPos(
                Handle, NativeMethods.HWND_TOPMOST, 0, 0, 0, 0,
                NativeMethods.SWP_NOMOVE | NativeMethods.SWP_NOSIZE | NativeMethods.SWP_NOACTIVATE);
        }

        private void HideOverlay()
        {
            if (!IsHandleCreated) return;
            NativeMethods.SetWindowPos(
                Handle, IntPtr.Zero, 0, 0, 0, 0,
                NativeMethods.SWP_NOMOVE | NativeMethods.SWP_NOSIZE | NativeMethods.SWP_NOACTIVATE | NativeMethods.SWP_HIDEWINDOW);
        }

        private void ScheduleNextFlicker()
        {
            _inFlickerPulse = false;
            _flickerStepsRemaining = 0;
            _flickerTimer.Interval = _rng.Next(2800, 9500);
            _flickerTimer.Start();
        }

        private void OnFlickerTick(object sender, EventArgs e)
        {
            if (!_effectEnabled || !_flickerEnabled || _baseDamageBytes == null || _flickerDamageBytes == null || _currentBounds.IsEmpty)
            {
                return;
            }

            if (!_inFlickerPulse)
            {
                _inFlickerPulse = true;
                _flickerStepsRemaining = _rng.Next(1, 3);
                int pick = _rng.Next(0, _flickerDamageBytes.Length);
                SetActiveDamageFrame(_flickerDamageBytes[pick]);
                _flickerTimer.Interval = _rng.Next(45, 115);
            }
            else if (_flickerStepsRemaining > 1)
            {
                _flickerStepsRemaining--;
                if (_rng.NextDouble() < 0.45) SetActiveDamageFrame(_baseDamageBytes);
                else SetActiveDamageFrame(_flickerDamageBytes[_rng.Next(0, _flickerDamageBytes.Length)]);
                _flickerTimer.Interval = _rng.Next(40, 85);
            }
            else
            {
                SetActiveDamageFrame(_baseDamageBytes);
                ScheduleNextFlicker();
            }
        }

        private void ExitApp()
        {
            _flickerTimer.Stop();
            _topmostTimer.Stop();
            _cursorTimer.Stop();
            ClearCursorOverlayAndRestoreHardware();
            HideOverlay();
            Close();
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            SystemEvents.DisplaySettingsChanged -= OnDisplaySettingsChanged;
            SystemEvents.SessionSwitch -= OnSessionSwitch;

            RestoreSystemCursor();
            if (_magInitialized)
            {
                try { NativeMethods.MagUninitialize(); } catch { }
                _magInitialized = false;
            }

            if (IsHandleCreated)
            {
                NativeMethods.UnregisterHotKey(Handle, HOTKEY_TOGGLE);
                NativeMethods.UnregisterHotKey(Handle, HOTKEY_MODE);
                NativeMethods.UnregisterHotKey(Handle, HOTKEY_QUIT);
            }
            if (_trayIcon != null)
            {
                _trayIcon.Visible = false;
                _trayIcon.Dispose();
                _trayIcon = null;
            }
            _cursorExtractor.Dispose();
            DisposeBackingDib();
            base.OnFormClosing(e);
        }
    }

    internal static class StartupManager
    {
        private static string GetShortcutPath()
        {
            string startupDir = Environment.GetFolderPath(Environment.SpecialFolder.Startup);
            return Path.Combine(startupDir, "ScreenCrag.lnk");
        }

        public static bool IsEnabled() { return File.Exists(GetShortcutPath()); }

        public static void SetEnabled(bool enable)
        {
            string lnkPath = GetShortcutPath();
            if (!enable)
            {
                if (File.Exists(lnkPath)) File.Delete(lnkPath);
                return;
            }

            try
            {
                Type shellType = Type.GetTypeFromProgID("WScript.Shell");
                if (shellType == null) return;
                dynamic shell = Activator.CreateInstance(shellType);
                dynamic shortcut = shell.CreateShortcut(lnkPath);
                shortcut.TargetPath = Application.ExecutablePath;
                shortcut.WorkingDirectory = Path.GetDirectoryName(Application.ExecutablePath);
                shortcut.Description = "ScreenCrag Laptop Display Overlay";
                shortcut.Save();
            }
            catch { }
        }
    }

    internal static class Program
    {
        [STAThread]
        private static void Main(string[] args)
        {
            try { NativeMethods.SetProcessDpiAwarenessContext(NativeMethods.DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); }
            catch { try { NativeMethods.SetProcessDPIAware(); } catch { } }

            if (args.Length >= 2 && string.Equals(args[0], "--preview", StringComparison.OrdinalIgnoreCase))
            {
                string outPath = args[1];
                DamageMode mode = DamageMode.Natural;
                if (args.Length >= 3)
                {
                    DamageMode parsed;
                    if (Enum.TryParse(args[2], true, out parsed)) mode = parsed;
                }
                ExportPreviewComposite(outPath, mode);
                return;
            }

            uint ipcToggleMsg = NativeMethods.RegisterWindowMessage("ScreenCrag_IPC_Toggle_v1");
            uint ipcStopMsg = NativeMethods.RegisterWindowMessage("ScreenCrag_IPC_Stop_v1");

            bool argStop = args.Length > 0 && string.Equals(args[0], "--stop", StringComparison.OrdinalIgnoreCase);

            bool createdNew;
            using (var mutex = new Mutex(true, "Local\\ScreenCrag_SingleInstance_v1", out createdNew))
            {
                if (argStop)
                {
                    if (!createdNew) NativeMethods.PostMessage(NativeMethods.HWND_BROADCAST, ipcStopMsg, IntPtr.Zero, IntPtr.Zero);
                    return;
                }

                if (!createdNew)
                {
                    NativeMethods.PostMessage(NativeMethods.HWND_BROADCAST, ipcToggleMsg, IntPtr.Zero, IntPtr.Zero);
                    return;
                }

                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                Application.Run(new OverlayForm(ipcToggleMsg, ipcStopMsg));
            }
        }

        private static void ExportPreviewComposite(string outPath, DamageMode mode)
        {
            const int w = 1920, h = 1080;
            using (var scene = new Bitmap(w, h, PixelFormat.Format32bppArgb))
            using (var g = Graphics.FromImage(scene))
            {
                using (var bg = new LinearGradientBrush(new Rectangle(0, 0, w, h), Color.FromArgb(24, 48, 86), Color.FromArgb(14, 24, 44), 45f))
                    g.FillRectangle(bg, 0, 0, w, h);
                using (var winBg = new SolidBrush(Color.FromArgb(242, 244, 248)))
                    g.FillRectangle(winBg, 180, 90, 1560, 860);
                using (var titleBar = new SolidBrush(Color.FromArgb(224, 228, 236)))
                    g.FillRectangle(titleBar, 180, 90, 1560, 44);
                using (var accent = new SolidBrush(Color.FromArgb(46, 114, 210)))
                    g.FillRectangle(accent, 230, 175, 1460, 160);
                using (var card = new SolidBrush(Color.White))
                {
                    for (int i = 0; i < 3; i++)
                        g.FillRectangle(card, 230 + i * 500, 370, 460, 260);
                }
                using (var taskbar = new SolidBrush(Color.FromArgb(235, 22, 26, 34)))
                    g.FillRectangle(taskbar, 0, h - 48, w, 48);

                using (var overlay = DamageRenderer.RenderPanelDamage(w, h, mode, flickerVariant: 0, flickerSeed: 0))
                {
                    g.CompositingMode = CompositingMode.SourceOver;
                    g.DrawImage(overlay, 0, 0, w, h);
                }

                scene.Save(outPath, ImageFormat.Png);
            }
        }
    }
}
