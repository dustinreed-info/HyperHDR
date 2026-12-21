package org.qtproject.qt.android.network;

import android.app.Service;

// Qt Network binds its proxy receiver to the service Context. Release before Android checks for leaks.
public final class Shutdown {
    public static void detach(Service service) { QtNetwork.unregisterReceiver(service); }
}
