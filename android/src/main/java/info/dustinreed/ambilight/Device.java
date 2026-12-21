package info.dustinreed.ambilight;

import android.app.*;
import android.os.*;
import android.view.Display;
import java.util.Arrays;

final class Device {
    // Do not collect serial numbers, identifiers, SSIDs or screen pixels.
    static String report(Activity a) {
        ActivityManager am=a.getSystemService(ActivityManager.class);
        ActivityManager.MemoryInfo mem=new ActivityManager.MemoryInfo();
        am.getMemoryInfo(mem);
        Display d=a.getWindowManager().getDefaultDisplay();
        StringBuilder modes=new StringBuilder();
        for (Display.Mode m : d.getSupportedModes())
            modes.append(m.getPhysicalWidth()).append('×').append(m.getPhysicalHeight()).append(" @ ").append(m.getRefreshRate()).append(" Hz\n");
        return Build.MANUFACTURER+" "+Build.MODEL+"\nAndroid "+Build.VERSION.RELEASE+" • API "+Build.VERSION.SDK_INT+
            "\nBuild "+Build.DISPLAY+"\nPatch "+Build.VERSION.SECURITY_PATCH+"\nBoard "+Build.BOARD+" / "+Build.HARDWARE+
            (Build.VERSION.SDK_INT>=31?"\nSoC "+Build.SOC_MANUFACTURER+" "+Build.SOC_MODEL:"")+
            "\n"+Arrays.toString(Build.SUPPORTED_ABIS)+" • "+Runtime.getRuntime().availableProcessors()+" logical cores"+
            "\nRAM "+(mem.availMem>>20)+" MiB available / "+(mem.totalMem>>20)+" MiB • app class "+am.getMemoryClass()+" MiB"+
            "\nFree storage "+(a.getFilesDir().getUsableSpace()>>20)+" MiB\nGLES "+am.getDeviceConfigurationInfo().getGlEsVersion()+
            "\nPlayer zones • Auto accepts 32×18 colors from a compatible signed player"+
            "\nSystem zones • "+(Build.VERSION.SDK_INT<36 ? "Requires Android 16 and vendor support" : "Trial available. Check for changing video colors.")+
            "\nHDR type IDs "+Arrays.toString(d.getHdrCapabilities().getSupportedHdrTypes())+
            "\nCurrent "+d.getRefreshRate()+" Hz\n"+modes;
    }
}
