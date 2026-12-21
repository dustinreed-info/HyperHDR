package info.dustinreed.ambilight;

import org.junit.*;
import org.junit.rules.TemporaryFolder;
import java.io.*;
import java.nio.file.*;
import java.nio.channels.OverlappingFileLockException;
import static org.junit.Assert.*;

public class ProfileStoreTest {
    @Rule public TemporaryFolder dir=new TemporaryFolder();
    private ProfileStore open() throws IOException { return new ProfileStore(dir.getRoot()); }

    @Test public void restoreIsReversible() throws IOException {
        try (ProfileStore s=open()) {
            assertThrows(IOException.class,s::save);
            Files.createDirectories(s.live.resolve("db"));
            Path db=s.live.resolve("db/hyperhdr.db");
            Files.write(db,new byte[]{1});
            Files.write(s.live.resolve("lut"),new byte[]{42});
            s.save();
            Files.write(db,new byte[]{2});
            Files.delete(s.live.resolve("lut"));
            s.restore();
            assertArrayEquals(new byte[]{1},Files.readAllBytes(db));
            assertTrue(Files.exists(s.live.resolve("lut")));
            s.restore();
            assertArrayEquals(new byte[]{2},Files.readAllBytes(db));
            assertFalse(Files.exists(s.live.resolve("lut")));
            s.save();
            assertArrayEquals(new byte[]{2},Files.readAllBytes(s.saved.resolve("db/hyperhdr.db")));
        }
    }

    @Test public void refusesConcurrentWriterAndRecoversInterruptedSwap() throws IOException {
        try (ProfileStore s=open()) {
            assertThrows(OverlappingFileLockException.class,this::open);
            Files.createDirectories(s.live.resolve("db"));
            Files.write(s.live.resolve("db/hyperhdr.db"),new byte[]{1});
            s.save();
            Files.move(s.live,s.live.resolveSibling("sony-swap"));
        }
        try (ProfileStore s=open()) {
            assertTrue(Files.exists(s.live));
            assertTrue(Files.exists(s.saved));
            Files.move(s.live,s.live.resolveSibling("sony-swap"));
            Files.move(s.saved,s.live);
        }
        try (ProfileStore s=open()) { assertTrue(Files.exists(s.saved)); }
    }
}
