package com.aurelith.fancyl2d.client;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;

final class ContainedFile {
    static Path resolve(Path root, String relative) throws IOException {
        if (relative == null || relative.isBlank()) throw new IOException("Invalid relative path");
        // Reject Windows drive paths, alternate data streams, root-relative/UNC prefixes, and control chars.
        if (relative.indexOf(':') >= 0 || relative.startsWith("/") || relative.startsWith("\\")) {
            throw new IOException("Invalid relative path");
        }
        for (int i = 0; i < relative.length(); i++) {
            if (relative.charAt(i) < 0x20) throw new IOException("Invalid relative path");
        }
        String normalized = relative.replace('\\', '/');
        for (String segment : normalized.split("/", -1)) {
            if ("..".equals(segment)) throw new IOException("Parent traversal not allowed");
        }
        Path path = Path.of(normalized);
        if (path.isAbsolute() || path.getRoot() != null) throw new IOException("Absolute path");
        Path resolved = root.resolve(path).normalize();
        if (!resolved.startsWith(root)) throw new IOException("Outside resource directory");
        Path real = resolved.toRealPath();
        if (!real.startsWith(root) || !Files.isRegularFile(real)) throw new IOException("Not a contained resource file");
        return real;
    }

    private ContainedFile() {}
}
