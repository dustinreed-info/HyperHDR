package info.dustinreed.ambilight;

import android.content.Context;
import android.security.keystore.*;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.*;
import java.security.cert.*;
import java.security.spec.ECGenParameterSpec;
import java.util.*;
import javax.net.ssl.*;
import javax.security.auth.x500.X500Principal;

/** Both ends own a distinct non-exportable key. Only public certificates are exchanged by the owner.
 * https://developer.android.com/privacy-and-security/keystore
 * https://developer.android.com/reference/javax/net/ssl/SSLServerSocket */
final class RouteIdentity {
    private static final String ALIAS="hyperhdr.route.tls.v1";
    private static final String PROVIDER="AndroidKeyStore";
    private static final int MAX_CERT=4096;
    final InetAddress peer;
    final SSLContext tls;
    private final X509Certificate expected;

    static Path path(Context c,String name) { return c.getNoBackupFilesDir().toPath().resolve("route."+name); }
    static boolean paired(Context c) { return Files.exists(path(c,"peer")); }

    // Prepare a public identity on request. Never enumerate or export other Android credentials.
    static synchronized void prepare(Context c) throws Exception {
        KeyStore store=KeyStore.getInstance(PROVIDER);
        store.load(null);
        if (!store.containsAlias(ALIAS)) {
            KeyPairGenerator generator=KeyPairGenerator.getInstance("EC",PROVIDER);
            generator.initialize(new KeyGenParameterSpec.Builder(ALIAS,KeyProperties.PURPOSE_SIGN|KeyProperties.PURPOSE_VERIFY)
                .setAlgorithmParameterSpec(new ECGenParameterSpec("secp256r1"))
                .setCertificateSubject(new X500Principal("CN=Ambilight-"+UUID.randomUUID()))
                // Conscrypt signs an already hashed handshake. SHA256 is also needed to self-sign.
                // https://developer.android.com/reference/android/security/keystore/KeyGenParameterSpec.Builder#setDigests(java.lang.String...)
                .setDigests(KeyProperties.DIGEST_NONE,KeyProperties.DIGEST_SHA256).build());
            generator.generateKeyPair();
        }
        Path tmp=path(c,"tmp");
        Files.write(tmp,store.getCertificate(ALIAS).getEncoded());
        Files.move(tmp,path(c,"der"),StandardCopyOption.REPLACE_EXISTING,StandardCopyOption.ATOMIC_MOVE);
    }

    // Pair file format is IPv4, newline, a single base64 DER certificate, newline.
    RouteIdentity(Context c) throws Exception {
        Path file=path(c,"peer");
        if (Files.size(file)>MAX_CERT*2) throw new IOException();
        List<String> fields=Files.readAllLines(file,StandardCharsets.US_ASCII);
        if (fields.size()!=2 || !fields.get(0).matches("[0-9]{1,3}(\\.[0-9]{1,3}){3}")) throw new IOException();
        String[] words=fields.get(0).split("\\.");
        byte[] address=new byte[4];
        for (int i=0;i<4;i++) {
            int v=Integer.parseInt(words[i]);
            if (v>255) throw new IOException();
            address[i]=(byte)v;
        }
        peer=InetAddress.getByAddress(address);
        if (!peer.isSiteLocalAddress()) throw new IOException();
        byte[] der=Base64.getDecoder().decode(fields.get(1));
        if (der.length>MAX_CERT) throw new IOException();
        expected=(X509Certificate)CertificateFactory.getInstance("X.509").generateCertificate(new ByteArrayInputStream(der));
        expected.checkValidity();
        expected.verify(expected.getPublicKey());
        KeyStore store=KeyStore.getInstance(PROVIDER);
        store.load(null);
        X509Certificate self=(X509Certificate)store.getCertificate(ALIAS);
        if (self==null || self.equals(expected)) throw new KeyStoreException();
        PrivateKey key=(PrivateKey)store.getKey(ALIAS,null);
        if (key==null) throw new KeyStoreException();
        KeyStore pins=KeyStore.getInstance(KeyStore.getDefaultType());
        pins.load(null);
        pins.setCertificateEntry("peer",expected);
        TrustManagerFactory trust=TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
        trust.init(pins);
        tls=SSLContext.getInstance("TLS");
        tls.init(new KeyManager[]{new LocalKey(self,key)},trust.getTrustManagers(),null);
    }

    void handshake(SSLSocket socket,boolean server) throws Exception {
        if (!socket.getInetAddress().equals(peer)) throw new IOException();
        socket.setUseClientMode(!server);
        if (server) socket.setNeedClientAuth(true);
        socket.setEnabledProtocols(new String[]{"TLSv1.2"});
        socket.setEnabledCipherSuites(new String[]{"TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256"});
        socket.setSoTimeout(2500);
        socket.setTcpNoDelay(true);
        socket.startHandshake();
        if (!expected.equals(socket.getSession().getPeerCertificates()[0])) throw new SSLPeerUnverifiedException("Peer changed");
        socket.setSoTimeout(1500);
    }

    // Select only the pairing key even when this app has a Sony credential in the same keystore.
    private static final class LocalKey extends X509ExtendedKeyManager {
        final X509Certificate cert;
        final PrivateKey key;
        LocalKey(X509Certificate cert,PrivateKey key) { this.cert=cert; this.key=key; }
        public String[] getClientAliases(String type,Principal[] issuers) { return getServerAliases(type,issuers); }
        public String[] getServerAliases(String type,Principal[] issuers) { return "EC".equals(type)?new String[]{ALIAS}:null; }
        public String chooseClientAlias(String[] types,Principal[] issuers,Socket socket) {
            return Arrays.asList(types).contains("EC")?ALIAS:null;
        }
        public String chooseServerAlias(String type,Principal[] issuers,Socket socket) { return "EC".equals(type)?ALIAS:null; }
        public X509Certificate[] getCertificateChain(String alias) { return ALIAS.equals(alias)?new X509Certificate[]{cert}:null; }
        public PrivateKey getPrivateKey(String alias) { return ALIAS.equals(alias)?key:null; }
    }
}
