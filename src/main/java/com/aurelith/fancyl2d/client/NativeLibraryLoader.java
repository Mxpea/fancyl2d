package com.aurelith.fancyl2d.client;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.FileAlreadyExistsException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.NoSuchAlgorithmException;
import java.util.Comparator;
import java.util.stream.Stream;

final class NativeLibraryLoader {
    static final String OVERRIDE_PROPERTY = "fancyl2d.native.path";
    private static final int MAX_WRAPPER_BYTES = 32 * 1024 * 1024;

    static Path resolveWrapper(NativePlatform platform, Path cacheRoot) throws IOException {
        String override = System.getProperty(OVERRIDE_PROPERTY);
        if (override != null && !override.isBlank()) {
            Path overridden = Path.of(override).toAbsolutePath().normalize();
            if (Files.isRegularFile(overridden)) {
                return overridden;
            }
            throw new IOException("Configured " + OVERRIDE_PROPERTY + " does not exist: " + overridden);
        }
        return extractWrapper(platform, cacheRoot);
    }

    static Path extractWrapper(NativePlatform platform, Path cacheRoot) throws IOException {
        String resource = platform.wrapperResourcePath();
        byte[] bytes;
        try (InputStream in = NativeLibraryLoader.class.getResourceAsStream(resource)) {
            if (in == null) {
                throw new IOException("Bundled native wrapper library missing: " + resource);
            }
            bytes = in.readNBytes(MAX_WRAPPER_BYTES + 1);
            if (bytes.length > MAX_WRAPPER_BYTES) {
                throw new IOException("Bundled native wrapper exceeds size limit: " + resource);
            }
        }

        String hash;
        try {
            hash = CubismCoreDownload.sha256Bytes(bytes);
        } catch (NoSuchAlgorithmException ex) {
            throw new IOException("SHA-256 unavailable", ex);
        }
        String hashPrefix = hash.substring(0, 16);
        Path platformDir = cacheRoot.resolve("wrapper").resolve(platform.id());
        Path targetDir = platformDir.resolve(hashPrefix);
        Path targetFile = targetDir.resolve(platform.wrapperFileName());

        if (Files.isRegularFile(targetFile)) {
            try {
                if (hash.equals(CubismCoreDownload.sha256File(targetFile))) {
                    return targetFile;
                }
            } catch (IOException | NoSuchAlgorithmException ignored) {
                // Re-extract below if unreadable.
            }
        }

        Files.createDirectories(targetDir);
        Path temp = Files.createTempFile(targetDir, ".fl2d-native-", ".tmp");
        try {
            Files.write(temp, bytes);
            try {
                Files.move(temp, targetFile, StandardCopyOption.ATOMIC_MOVE);
            } catch (AtomicMoveNotSupportedException unsupported) {
                try {
                    Files.move(temp, targetFile);
                } catch (FileAlreadyExistsException exists) {
                    if (!Files.isRegularFile(targetFile)) throw exists;
                }
            } catch (FileAlreadyExistsException exists) {
                if (!Files.isRegularFile(targetFile)) throw exists;
            }
        } finally {
            Files.deleteIfExists(temp);
        }

        cleanupStaleVersions(platformDir, targetDir);
        return targetFile;
    }

    private static void cleanupStaleVersions(Path platformDir, Path keepDir) {
        try (Stream<Path> entries = Files.list(platformDir)) {
            entries.filter(Files::isDirectory)
                .filter(dir -> !dir.equals(keepDir))
                .forEach(NativeLibraryLoader::deleteTreeQuietly);
        } catch (IOException ignored) {
            // Best-effort cleanup only.
        }
    }

    private static void deleteTreeQuietly(Path root) {
        try (Stream<Path> walk = Files.walk(root)) {
            walk.sorted(Comparator.reverseOrder()).forEach(path -> {
                try {
                    Files.deleteIfExists(path);
                } catch (IOException ignored) {
                    // Older DLLs may still be loaded by another running instance.
                }
            });
        } catch (IOException ignored) {
            // Best-effort cleanup only.
        }
    }

    private NativeLibraryLoader() {}
}
