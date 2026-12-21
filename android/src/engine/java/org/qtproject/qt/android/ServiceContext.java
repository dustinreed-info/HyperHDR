package org.qtproject.qt.android;

import android.app.Service;

// QtCore's JNI_OnLoad queries the service and class loader. No Qt GUI or QPA plugin is needed.
public final class ServiceContext {
    public static void load(Service service) {
        QtNative.setClassLoader(service.getClassLoader());
        QtNative.setService(service);
        System.loadLibrary("c++_shared");
        String abi = android.os.Process.is64Bit() ? android.os.Build.SUPPORTED_64_BIT_ABIS[0]
                                                : android.os.Build.SUPPORTED_32_BIT_ABIS[0];
        System.loadLibrary("Qt6Core_"+abi);
        System.loadLibrary("Qt6Network_"+abi);
        System.loadLibrary("hyperhdr");
    }
}
