package info.dustinreed.ambilight;

import android.content.Context;
import android.security.keystore.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.*;
import java.util.Arrays;
import javax.crypto.*;
import javax.crypto.spec.GCMParameterSpec;

/** Keep the opt-in separate from HyperHDR profiles, backup archives and web configuration.
 * https://developer.android.com/privacy-and-security/keystore */
final class SonyKey {
    private static final String ALIAS="info.dustinreed.ambilight.hdmi2.v1";
    private static final String PROVIDER="AndroidKeyStore";
    private static final byte[] PURPOSE=ALIAS.getBytes(StandardCharsets.US_ASCII);
    private static final int NONCE=12, TAG=16;

    private static Path path(Context c) { return c.getNoBackupFilesDir().toPath().resolve("hdmi2.gcm"); }
    static boolean enabled(Context c) { return Files.isRegularFile(path(c)); }

    private static KeyStore store() throws GeneralSecurityException,IOException {
        KeyStore store=KeyStore.getInstance(PROVIDER);
        store.load(null);
        return store;
    }

    static synchronized void save(Context c,String key) throws GeneralSecurityException,IOException {
        if (!SonyApi.validKey(key)) throw new IOException("Invalid pre-shared key");
        KeyStore ks=store();
        Key secret=ks.getKey(ALIAS,null);
        if (secret==null) {
            KeyGenerator gen=KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,PROVIDER);
            gen.init(new KeyGenParameterSpec.Builder(ALIAS,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setKeySize(256)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build());
            secret=gen.generateKey();
        }
        Cipher cipher=Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.ENCRYPT_MODE,secret);
        cipher.updateAAD(PURPOSE);
        byte[] nonce=cipher.getIV(), raw=key.getBytes(StandardCharsets.US_ASCII);
        if (nonce.length!=NONCE) throw new GeneralSecurityException("Unexpected nonce size");
        Path file=path(c), staging=file.resolveSibling("hdmi2.pending");
        try {
            byte[] encrypted=cipher.doFinal(raw);
            try (FileOutputStream out=new FileOutputStream(staging.toFile())) {
                out.write(nonce);
                out.write(encrypted);
                out.getFD().sync();
            }
            Files.move(staging,file,StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING);
        } finally {
            Arrays.fill(raw,(byte)0);
            Files.deleteIfExists(staging);
        }
    }

    static synchronized String read(Context c) throws GeneralSecurityException,IOException {
        Path file=path(c);
        if (Files.size(file)>NONCE+TAG+128) throw new IOException("Bad size");
        byte[] bytes=Files.readAllBytes(file);
        if (bytes.length<=NONCE+TAG) throw new IOException("Bad size");
        Cipher cipher=Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.DECRYPT_MODE,store().getKey(ALIAS,null),new GCMParameterSpec(8*TAG,bytes,0,NONCE));
        cipher.updateAAD(PURPOSE);
        byte[] raw=cipher.doFinal(bytes,NONCE,bytes.length-NONCE);
        try {
            String value=new String(raw,StandardCharsets.US_ASCII);
            if (!SonyApi.validKey(value)) throw new IOException("Invalid stored key");
            return value;
        } finally { Arrays.fill(raw,(byte)0); }
    }

    static synchronized void forget(Context c) throws GeneralSecurityException,IOException {
        Files.deleteIfExists(path(c));
        store().deleteEntry(ALIAS);
    }
}
