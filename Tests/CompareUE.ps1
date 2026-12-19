param([string]$Directory = "$PSScriptRoot\..\TideLab\Saved\Screenshots\WindowsEditor")
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
if (-not ('TideReadback' -as [type])) {
    $libs = @([System.Drawing.Bitmap].Assembly.Location,[System.Drawing.Rectangle].Assembly.Location)
    $libs += @(Get-ChildItem "$PSHOME/System.Private.Windows*.dll" -ErrorAction SilentlyContinue | ForEach-Object FullName)
    Add-Type -ReferencedAssemblies $libs -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
public static class TideReadback {
    static byte[] Read(string path) {
        using (var image = new Bitmap(path)) {
            if (image.Width!=1280 || image.Height!=720) throw new Exception("Expected 1280x720");
            var bits=image.LockBits(new Rectangle(0,0,1280,720),ImageLockMode.ReadOnly,PixelFormat.Format32bppArgb);
            try {
                if (bits.Stride!=5120) throw new Exception("Unexpected stride");
                byte[] a=new byte[bits.Stride*720];
                Marshal.Copy(bits.Scan0,a,0,a.Length);
                return a;
            } finally { image.UnlockBits(bits); }
        }
    }
    public static int[] Compare(string first,string second) {
        byte[] a=Read(first),b=Read(second);
        int count=0,same=0;
        for (int k=0;k<a.Length;k+=4) {
            int delta=Math.Max(Math.Abs(a[k]-b[k]),Math.Max(Math.Abs(a[k+1]-b[k+1]),Math.Abs(a[k+2]-b[k+2])));
            if (delta>=8) count++;
            if (delta==0) same++;
        }
        return new int[]{count,same};
    }
}
'@
}
foreach ($id in 'overview_0','boat_0','dolphin_0','dolphin_1','dolphin_2','crate_0','swimmer_0'){
    $on = (Resolve-Path -LiteralPath (Join-Path $Directory "Tide_$id.png")).Path
    $off = (Resolve-Path -LiteralPath (Join-Path $Directory "Still_$id.png")).Path
    $diff = [TideReadback]::Compare($on,$off)
    if ($diff[0] -eq 0 -or $diff[1] -eq 0) {throw "Inspect the image pair $id"}
    [pscustomobject]@{Pair=$id;Changed=$diff[0];Identical=$diff[1];Total=921600;Percent=[math]::Round($diff[0]*100/921600,2)}
}
