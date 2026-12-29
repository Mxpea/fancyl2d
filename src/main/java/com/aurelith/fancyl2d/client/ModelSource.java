package com.aurelith.fancyl2d.client;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

/** An already resolved model and the scope in which its companion files may be read. */
record ModelSource(String fileName, Path directory) {
    static final String DEFAULT_ID = "builtin:aurelith";
    private static final String LEGACY_ID = "builtin:dragon_balanced";
    static final String DEFAULT_FILE = "Aurelith.model3.json";
    private static final String BUILTIN_ROOT = "/fancyl2d/models/Aurelith/";
    private static final List<String> BUILTIN_ASSETS = List.of(
        "Aurelith.model3.json",
        "Aurelith.moc3",
        "Aurelith.physics3.json",
        "Aurelith.cdi3.json",
        "Aurelith.angry.exp3.json",
        "Aurelith.chibi.exp3.json",
        "Aurelith.sad.exp3.json",
        "Aurelith.smile.exp3.json",
        "Aurelith.surprised.exp3.json",
        "Aurelith.blink.motion3.json",
        "Aurelith.nod.motion3.json",
        "Aurelith.shake.motion3.json",
        "Aurelith.tailIdle.motion3.json",
        "Aurelith.4096/texture_00.png"
    );
    private static final Object BUILTIN_EXTRACT_LOCK = new Object();

    static String normalizeId(String id) {
        return LEGACY_ID.equals(id) ? DEFAULT_ID : id;
    }

    static ModelSource resolve(Path localRoot, String id) throws IOException {
        if (DEFAULT_ID.equals(normalizeId(id))) return new ModelSource(DEFAULT_FILE, null);
        if (!id.toLowerCase(Locale.ROOT).endsWith(".model3.json")) {
            throw new IOException("Expected the built-in model ID or a relative .model3.json path");
        }
        Path model = ContainedFile.resolve(localRoot.toRealPath(), id);
        return new ModelSource(model.getFileName().toString(), model.getParent());
    }

    Path resolveDirectoryForNative() throws IOException {
        return directory != null ? directory : extractBuiltinModel(Live2DPaths.builtinModelDir());
    }

    static Path extractBuiltinModel(Path targetDir) throws IOException {
        synchronized (BUILTIN_EXTRACT_LOCK) {
            Files.createDirectories(targetDir);
            for (String asset : BUILTIN_ASSETS) {
                Path dest = targetDir.resolve(asset);
                byte[] data;
                try (InputStream in = ModelSource.class.getResourceAsStream(BUILTIN_ROOT + asset)) {
                    if (in == null) {
                        throw new IOException("Missing built-in model resource: " + BUILTIN_ROOT + asset);
                    }
                    data = in.readAllBytes();
                }
                if (Files.isRegularFile(dest) && Files.size(dest) == data.length
                    && Arrays.equals(Files.readAllBytes(dest), data)) {
                    continue;
                }
                Files.createDirectories(dest.getParent());
                Path temp = Files.createTempFile(dest.getParent(), ".fl2d-asset-", ".tmp");
                try {
                    Files.write(temp, data);
                    try {
                        Files.move(temp, dest, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
                    } catch (AtomicMoveNotSupportedException unsupported) {
                        Files.move(temp, dest, StandardCopyOption.REPLACE_EXISTING);
                    }
                } finally {
                    Files.deleteIfExists(temp);
                }
            }
            return targetDir;
        }
    }
}
