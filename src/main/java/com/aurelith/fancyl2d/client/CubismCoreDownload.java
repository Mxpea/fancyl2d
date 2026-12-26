package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URI;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.FileAlreadyExistsException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.time.Duration;
import java.util.HexFormat;
import java.util.Optional;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

final class CubismCoreDownload {
    // Official Live2D Cubism SDK for Native release coordinates. Update together when upgrading Core.
    static final String SDK_VERSION = "5-r.6";
    static final URI SDK_URL = URI.create(
        "https://cubism.live2d.com/sdk-native/bin/CubismSdkForNative-" + SDK_VERSION + ".zip");
    static final String SDK_ZIP_SHA256 = "bfe9bf89cdced9b4a2dbc354441efdf5cf64e5a27504e303a91a1aef019b6423";

    private static final long MAX_ZIP_BYTES = 64L * 1024 * 1024;
    private static final int MAX_CORE_BYTES = 4 * 1024 * 1024;
    private static final long RETRY_DELAY = Duration.ofMinutes(1).toNanos();

    private enum State { IDLE, DOWNLOADING, FAILED }

    private static volatile State state = State.IDLE;
    private static long failedAt;

    static Optional<Path> findInstalled(Path configRoot, NativePlatform platform) {
        Path managed = Live2DPaths.managedCoreFile(configRoot, platform);
        if (Files.isRegularFile(managed)) return Optional.of(managed);
        Path manual = Live2DPaths.manualCoreFile(configRoot, platform);
        if (Files.isRegularFile(manual)) return Optional.of(manual);
        return Optional.empty();
    }

    static Optional<Path> installedCore() {
        return NativePlatform.detect().flatMap(platform -> findInstalled(Live2DPaths.configDir(), platform));
    }

    /** Called on the Minecraft client thread. A single download serves all elements. */
    static Live2DLoadStatus status() {
        var detected = NativePlatform.detect();
        if (detected.isEmpty()) return Live2DLoadStatus.PLATFORM_UNSUPPORTED;
        NativePlatform platform = detected.get();
        Path configRoot = Live2DPaths.configDir();
        if (findInstalled(configRoot, platform).isPresent()) return Live2DLoadStatus.READY;
        switch (state) {
            case DOWNLOADING -> { return Live2DLoadStatus.WAITING; }
            case FAILED -> {
                if (System.nanoTime() - failedAt < RETRY_DELAY) return Live2DLoadStatus.CORE_DOWNLOAD_FAILED;
            }
            case IDLE -> { }
        }
        state = State.DOWNLOADING;
        Path destination = Live2DPaths.managedCoreFile(configRoot, platform);
        Thread.ofVirtual().name("FancyL2D Core downloader").start(() -> download(platform, destination));
        return Live2DLoadStatus.WAITING;
    }

    private static void download(NativePlatform platform, Path destination) {
        try {
            install(platform, destination);
            FancyL2D.LOGGER.info("Installed native Cubism Core ({}) at {}", platform.id(), destination);
            state = State.IDLE;
        } catch (IOException | NoSuchAlgorithmException | RuntimeException failure) {
            FancyL2D.LOGGER.warn("Could not download native Cubism Core ({}) from {}",
                platform.id(), SDK_URL, failure);
            failedAt = System.nanoTime();
            state = State.FAILED;
        }
    }

    private static void install(NativePlatform platform, Path destination)
        throws IOException, NoSuchAlgorithmException {
        if (Files.isRegularFile(destination)) return;
        Path folder = Files.createDirectories(destination.getParent());
        Path tempZip = Files.createTempFile(folder, ".cubism-sdk-", ".zip.tmp");
        try {
            String zipHash = fetchToFile(tempZip);
            if (!SDK_ZIP_SHA256.equals(zipHash)) {
                throw new IOException("Official Cubism SDK zip SHA-256 mismatch: expected "
                    + SDK_ZIP_SHA256 + ", got " + zipHash);
            }
            extractVerifiedCore(tempZip, SDK_ZIP_SHA256, platform, destination);
        } finally {
            Files.deleteIfExists(tempZip);
        }
    }

    static void extractVerifiedCore(Path zipFile, String expectedZipSha256, NativePlatform platform, Path destination)
        throws IOException, NoSuchAlgorithmException {
        String actualZipHash = sha256File(zipFile);
        if (!expectedZipSha256.equals(actualZipHash)) {
            throw new IOException("Cubism SDK zip SHA-256 mismatch: expected "
                + expectedZipSha256 + ", got " + actualZipHash);
        }

        byte[] coreBytes;
        try (ZipFile zip = new ZipFile(zipFile.toFile())) {
            ZipEntry entry = zip.getEntry(platform.sdkZipEntry());
            if (entry == null || entry.isDirectory()) {
                throw new IOException("Missing expected Core entry in SDK zip: " + platform.sdkZipEntry());
            }
            try (InputStream in = zip.getInputStream(entry)) {
                coreBytes = in.readNBytes(MAX_CORE_BYTES + 1);
                if (coreBytes.length > MAX_CORE_BYTES) {
                    throw new IOException("Cubism Core entry exceeds size limit: " + entry.getName());
                }
            }
        }

        String actualCoreHash = sha256Bytes(coreBytes);
        if (!platform.coreSha256().equals(actualCoreHash)) {
            throw new IOException("Extracted Cubism Core SHA-256 mismatch for " + platform.id()
                + ": expected " + platform.coreSha256() + ", got " + actualCoreHash);
        }

        Path folder = Files.createDirectories(destination.getParent());
        Path temporary = Files.createTempFile(folder, ".cubism-core-", ".tmp");
        try {
            Files.write(temporary, coreBytes);
            moveReplacingSafely(temporary, destination);
        } finally {
            Files.deleteIfExists(temporary);
        }
    }

    private static String fetchToFile(Path target) throws IOException, NoSuchAlgorithmException {
        var connection = (HttpURLConnection) SDK_URL.toURL().openConnection();
        connection.setInstanceFollowRedirects(false);
        connection.setConnectTimeout(15_000);
        connection.setReadTimeout(30_000);
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        long total = 0;
        byte[] buffer = new byte[64 * 1024];
        try {
            int status = connection.getResponseCode();
            if (status != HttpURLConnection.HTTP_OK) {
                throw new IOException("Unexpected HTTP status " + status);
            }
            try (InputStream input = connection.getInputStream();
                 OutputStream output = Files.newOutputStream(target)) {
                int read;
                while ((read = input.read(buffer)) >= 0) {
                    total += read;
                    if (total > MAX_ZIP_BYTES) {
                        throw new IOException("Cubism SDK zip exceeds size limit (" + MAX_ZIP_BYTES + " bytes)");
                    }
                    digest.update(buffer, 0, read);
                    output.write(buffer, 0, read);
                }
            }
            return HexFormat.of().formatHex(digest.digest());
        } finally {
            connection.disconnect();
        }
    }

    private static void moveReplacingSafely(Path source, Path destination) throws IOException {
        try {
            Files.move(source, destination, StandardCopyOption.ATOMIC_MOVE);
        } catch (AtomicMoveNotSupportedException unsupported) {
            try {
                Files.move(source, destination);
            } catch (FileAlreadyExistsException exists) {
                if (!Files.isRegularFile(destination)) throw exists;
            }
        } catch (FileAlreadyExistsException exists) {
            if (!Files.isRegularFile(destination)) throw exists;
        }
    }

    static String sha256Bytes(byte[] bytes) throws NoSuchAlgorithmException {
        return HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(bytes));
    }

    static String sha256File(Path path) throws IOException, NoSuchAlgorithmException {
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        byte[] buffer = new byte[64 * 1024];
        try (InputStream in = Files.newInputStream(path)) {
            int read;
            while ((read = in.read(buffer)) >= 0) {
                digest.update(buffer, 0, read);
            }
        }
        return HexFormat.of().formatHex(digest.digest());
    }

    private CubismCoreDownload() {}
}
