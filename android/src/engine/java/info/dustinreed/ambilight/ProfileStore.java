package info.dustinreed.ambilight;

import java.io.*;
import java.nio.channels.*;
import java.nio.file.*;
import java.nio.file.attribute.BasicFileAttributes;
import static java.nio.file.StandardCopyOption.ATOMIC_MOVE;

/** Private, offline snapshot of the complete Sony profile including the SQLite sidecars and LUTs.
 * The runtime holds the same OS lock until exit. A stopped dashboard cannot copy a live database. */
final class ProfileStore implements Closeable {
    private final FileChannel channel;
    final Path live, saved;
    private final Path swap, staging, retired;

    ProfileStore(File root) throws IOException {
        Path base=root.toPath();
        live=base.resolve("sony-x90k");
        saved=base.resolve("sony-snapshot");
        staging=base.resolve("sony-staging");
        retired=base.resolve("sony-retired");
        swap=base.resolve("sony-swap");
        channel=FileChannel.open(base.resolve(".profile.lock"), StandardOpenOption.CREATE,StandardOpenOption.WRITE);
        try {
            if (channel.tryLock()==null) throw new IOException("Stop the controller and wait for shutdown first.");
            recover();
        } catch (IOException | RuntimeException e) {
            channel.close();
            throw e;
        }
    }

    // If interrupted between renames, keep the pair of complete profiles on the same filesystem.
    private void recover() throws IOException {
        if (Files.exists(swap)) Files.move(swap,Files.exists(live) ? saved : live,ATOMIC_MOVE);
        if (Files.exists(retired) && !Files.exists(saved)) Files.move(retired,saved,ATOMIC_MOVE);
    }

    static void erase(Path path) throws IOException {
        if (!Files.exists(path,LinkOption.NOFOLLOW_LINKS)) return;
        Files.walkFileTree(path,new SimpleFileVisitor<Path>() {
            @Override public FileVisitResult visitFile(Path file,BasicFileAttributes a) throws IOException {
                Files.delete(file);
                return FileVisitResult.CONTINUE;
            }
            @Override public FileVisitResult postVisitDirectory(Path dir, IOException error) throws IOException {
                if (error!=null) throw error;
                Files.delete(dir);
                return FileVisitResult.CONTINUE;
            }
        });
    }

    private static void check(Path folder) throws IOException {
        Path db=folder.resolve("db/hyperhdr.db");
        if (!Files.isRegularFile(db,LinkOption.NOFOLLOW_LINKS) || Files.size(db)==0)
            throw new IOException("No complete local profile found.");
    }

    void save() throws IOException {
        check(live);
        erase(staging);
        erase(retired);
        Files.walkFileTree(live,new SimpleFileVisitor<Path>() {
            @Override public FileVisitResult preVisitDirectory(Path dir,BasicFileAttributes a) throws IOException {
                Files.createDirectory(staging.resolve(live.relativize(dir)));
                return FileVisitResult.CONTINUE;
            }
            @Override public FileVisitResult visitFile(Path file,BasicFileAttributes a) throws IOException {
                if (!a.isRegularFile()) throw new IOException("Unexpected item in profile.");
                Files.copy(file,staging.resolve(live.relativize(file)));
                return FileVisitResult.CONTINUE;
            }
        });
        check(staging);
        if (Files.exists(saved)) Files.move(saved,retired,ATOMIC_MOVE);
        Files.move(staging,saved,ATOMIC_MOVE);
        erase(retired);
    }

    void restore() throws IOException {
        check(live);
        check(saved);
        Files.move(live,swap,ATOMIC_MOVE);
        Files.move(saved,live,ATOMIC_MOVE);
        Files.move(swap,saved,ATOMIC_MOVE);
    }

    @Override public void close() throws IOException { channel.close(); }
}
