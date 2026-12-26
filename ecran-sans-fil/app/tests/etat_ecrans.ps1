Add-Type -TypeDefinition @'
using System;using System.Runtime.InteropServices;using System.Text;
public static class E{[StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]public struct D{public int cb;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)]public string n;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)]public string s;public int f;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)]public string i;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)]public string k;}
[StructLayout(LayoutKind.Explicit,CharSet=CharSet.Unicode,Size=220)]public struct M{[FieldOffset(68)]public ushort sz;[FieldOffset(76)]public int x;[FieldOffset(80)]public int y;[FieldOffset(172)]public int w;[FieldOffset(176)]public int h;[FieldOffset(184)]public int hz;}
[DllImport("user32",CharSet=CharSet.Unicode)]public static extern bool EnumDisplayDevicesW(string a,int i,ref D d,int f);[DllImport("user32",CharSet=CharSet.Unicode)]public static extern bool EnumDisplaySettingsW(string a,int i,ref M m);
[StructLayout(LayoutKind.Sequential)]public struct L{public uint c;public uint t;}[DllImport("user32")]public static extern bool GetLastInputInfo(ref L l);
public static uint Idle(){L l=new L();l.c=8;GetLastInputInfo(ref l);return ((uint)Environment.TickCount-l.t)/1000;}
public static string All(){var s=new StringBuilder();for(int i=0;;i++){D d=new D();d.cb=Marshal.SizeOf(typeof(D));if(!EnumDisplayDevicesW(null,i,ref d,0))break;if((d.f&1)==0)continue;M m=new M();m.sz=220;EnumDisplaySettingsW(d.n,-1,ref m);s.AppendLine(d.n+" "+d.s+" "+m.w+"x"+m.h+"@"+m.hz+" pos "+m.x+","+m.y+" principal="+((d.f&4)!=0));}return s.ToString();}}
'@
[E]::All().Trim(); "inactif depuis $([E]::Idle()) s"
