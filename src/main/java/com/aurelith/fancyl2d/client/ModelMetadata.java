package com.aurelith.fancyl2d.client;

import com.google.gson.JsonArray;
import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParseException;
import com.google.gson.JsonParser;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashSet;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/** Pure-JDK lightweight metadata reader for Cubism .model3.json models (zero pixel decoding). */
record ModelMetadata(
    String displayName,
    String modelId,
    boolean builtin,
    String cubismVersion,
    int textureCount,
    int maxTextureWidth,
    int maxTextureHeight,
    int motionGroupCount,
    int motionCount,
    int expressionCount,
    int hitAreaCount,
    boolean hasPhysics,
    boolean hasPose,
    boolean hasEyeBlink,
    boolean hasLipSync,
    long totalBytes
) {
    private static final int MAX_JSON_BYTES = 4 * 1024 * 1024;
    private static final int MAX_IMAGE_HEADER_SCAN_BYTES = 256 * 1024;

    static ModelMetadata read(Path modelJsonPath, String modelId, boolean builtin) {
        String displayName = ModelDisplayName.read(modelJsonPath);
        Path root;
        try {
            root = modelJsonPath.toRealPath().getParent();
        } catch (IOException ignored) {
            return empty(displayName, modelId, builtin);
        }
        if (root == null) {
            return empty(displayName, modelId, builtin);
        }

        Set<Path> countedFiles = new HashSet<>();
        long totalBytes = addFileSize(countedFiles, modelJsonPath);

        JsonObject json = readJson(modelJsonPath);
        JsonObject refs = json.get("FileReferences") instanceof JsonObject obj ? obj : new JsonObject();

        String cubismVersion = "";
        String mocRef = string(refs.get("Moc"));
        if (mocRef != null) {
            Path mocPath = resolveOptional(root, mocRef);
            if (mocPath != null) {
                totalBytes += addFileSize(countedFiles, mocPath);
                cubismVersion = readMocVersion(mocPath);
            }
        }

        int textureCount = 0;
        int maxTexW = 0;
        int maxTexH = 0;
        if (refs.get("Textures") instanceof JsonArray textures) {
            for (JsonElement element : textures) {
                String texRef = string(element);
                if (texRef == null || texRef.isBlank()) continue;
                textureCount++;
                Path texPath = resolveOptional(root, texRef);
                if (texPath != null) {
                    totalBytes += addFileSize(countedFiles, texPath);
                    int[] dims = readImageDimensions(texPath);
                    if (dims != null) {
                        maxTexW = Math.max(maxTexW, dims[0]);
                        maxTexH = Math.max(maxTexH, dims[1]);
                    }
                }
            }
        }

        boolean hasPhysics = false;
        String physicsRef = string(refs.get("Physics"));
        if (physicsRef != null && !physicsRef.isBlank()) {
            Path physicsPath = resolveOptional(root, physicsRef);
            if (physicsPath != null) {
                hasPhysics = true;
                totalBytes += addFileSize(countedFiles, physicsPath);
            }
        }

        boolean hasPose = false;
        String poseRef = string(refs.get("Pose"));
        if (poseRef != null && !poseRef.isBlank()) {
            Path posePath = resolveOptional(root, poseRef);
            if (posePath != null) {
                hasPose = true;
                totalBytes += addFileSize(countedFiles, posePath);
            }
        }

        for (String optionalKey : new String[]{"DisplayInfo", "UserData"}) {
            String ref = string(refs.get(optionalKey));
            if (ref != null && !ref.isBlank()) {
                Path resolved = resolveOptional(root, ref);
                if (resolved != null) {
                    totalBytes += addFileSize(countedFiles, resolved);
                }
            }
        }

        int expressionCount = 0;
        if (refs.get("Expressions") instanceof JsonArray expressions) {
            for (JsonElement element : expressions) {
                if (!(element instanceof JsonObject expr)) continue;
                String fileRef = string(expr.get("File"));
                if (fileRef == null || fileRef.isBlank()) continue;
                expressionCount++;
                Path exprPath = resolveOptional(root, fileRef);
                if (exprPath != null) {
                    totalBytes += addFileSize(countedFiles, exprPath);
                }
            }
        }

        int motionGroupCount = 0;
        int motionCount = 0;
        if (refs.get("Motions") instanceof JsonObject motions) {
            for (Map.Entry<String, JsonElement> entry : motions.entrySet()) {
                if (!(entry.getValue() instanceof JsonArray group)) continue;
                int groupItems = 0;
                for (JsonElement item : group) {
                    if (!(item instanceof JsonObject motion)) continue;
                    String fileRef = string(motion.get("File"));
                    if (fileRef == null || fileRef.isBlank()) continue;
                    groupItems++;
                    motionCount++;
                    Path motionPath = resolveOptional(root, fileRef);
                    if (motionPath != null) {
                        totalBytes += addFileSize(countedFiles, motionPath);
                    }
                }
                if (groupItems > 0) {
                    motionGroupCount++;
                }
            }
        }

        int hitAreaCount = 0;
        if (json.get("HitAreas") instanceof JsonArray hitAreas) {
            for (JsonElement element : hitAreas) {
                if (element instanceof JsonObject area && string(area.get("Id")) != null) {
                    hitAreaCount++;
                }
            }
        }

        boolean hasEyeBlink = false;
        boolean hasLipSync = false;
        if (json.get("Groups") instanceof JsonArray groups) {
            for (JsonElement element : groups) {
                if (!(element instanceof JsonObject group)) continue;
                String name = string(group.get("Name"));
                if (name == null) continue;
                boolean hasIds = group.get("Ids") instanceof JsonArray ids && !ids.isEmpty();
                if (!hasIds) continue;
                if ("EyeBlink".equals(name)) hasEyeBlink = true;
                else if ("LipSync".equals(name)) hasLipSync = true;
            }
        }

        return new ModelMetadata(
            displayName,
            modelId,
            builtin,
            cubismVersion,
            textureCount,
            maxTexW,
            maxTexH,
            motionGroupCount,
            motionCount,
            expressionCount,
            hitAreaCount,
            hasPhysics,
            hasPose,
            hasEyeBlink,
            hasLipSync,
            totalBytes
        );
    }

    static String formatBytes(long bytes) {
        if (bytes < 0) return "0 B";
        if (bytes < 1024L) return bytes + " B";
        if (bytes < 1024L * 1024L) return String.format(Locale.ROOT, "%.1f KB", bytes / 1024.0);
        return String.format(Locale.ROOT, "%.1f MB", bytes / (1024.0 * 1024.0));
    }

    static int[] readImageDimensions(Path imagePath) {
        try (InputStream in = Files.newInputStream(imagePath)) {
            byte[] header = in.readNBytes(26);
            if (header.length >= 24 && isPng(header)) {
                int w = readIntBE(header, 16);
                int h = readIntBE(header, 20);
                return (w > 0 && h > 0) ? new int[]{w, h} : null;
            }
            if (header.length >= 26 && header[0] == 'B' && header[1] == 'M') {
                int w = readIntLE(header, 18);
                int h = Math.abs(readIntLE(header, 22));
                return (w > 0 && h > 0) ? new int[]{w, h} : null;
            }
            if (header.length >= 4 && (header[0] & 0xFF) == 0xFF && (header[1] & 0xFF) == 0xD8) {
                return readJpegDimensions(imagePath);
            }
            if (header.length >= 18
                && imagePath.getFileName().toString().toLowerCase(Locale.ROOT).endsWith(".tga")) {
                int colorMapType = header[1] & 0xFF;
                int imageType = header[2] & 0xFF;
                if ((colorMapType == 0 || colorMapType == 1) && isTgaImageType(imageType)) {
                    int w = readUShortLE(header, 12);
                    int h = readUShortLE(header, 14);
                    return (w > 0 && h > 0) ? new int[]{w, h} : null;
                }
            }
        } catch (IOException ignored) {
            return null;
        }
        return null;
    }

    private static int[] readJpegDimensions(Path imagePath) {
        try (InputStream in = Files.newInputStream(imagePath)) {
            int b0 = in.read();
            int b1 = in.read();
            if (b0 != 0xFF || b1 != 0xD8) return null;
            int readTotal = 2;
            while (readTotal < MAX_IMAGE_HEADER_SCAN_BYTES) {
                int prefix = in.read();
                readTotal++;
                if (prefix < 0) return null;
                if (prefix != 0xFF) continue;
                int marker;
                do {
                    marker = in.read();
                    readTotal++;
                    if (marker < 0) return null;
                } while (marker == 0xFF);
                if (marker == 0xD9 || marker == 0xDA) {
                    return null;
                }
                if (marker == 0x00 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) {
                    continue;
                }
                int lenHi = in.read();
                int lenLo = in.read();
                readTotal += 2;
                if (lenHi < 0 || lenLo < 0) return null;
                int segLen = (lenHi << 8) | lenLo;
                if (segLen < 2) return null;
                if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
                    if (segLen < 7) return null;
                    byte[] payload = in.readNBytes(5);
                    if (payload.length < 5) return null;
                    int h = ((payload[1] & 0xFF) << 8) | (payload[2] & 0xFF);
                    int w = ((payload[3] & 0xFF) << 8) | (payload[4] & 0xFF);
                    return (w > 0 && h > 0) ? new int[]{w, h} : null;
                }
                long toSkip = segLen - 2L;
                while (toSkip > 0) {
                    long skipped = in.skip(toSkip);
                    if (skipped <= 0) {
                        if (in.read() < 0) return null;
                        skipped = 1;
                    }
                    toSkip -= skipped;
                    readTotal += (int) skipped;
                }
            }
        } catch (IOException ignored) {
            return null;
        }
        return null;
    }

    private static String readMocVersion(Path mocPath) {
        try (InputStream in = Files.newInputStream(mocPath)) {
            byte[] header = in.readNBytes(8);
            if (header.length < 5
                || header[0] != 'M' || header[1] != 'O' || header[2] != 'C' || header[3] != '3') {
                return "";
            }
            int version = header[4] & 0xFF;
            return switch (version) {
                case 1 -> "Cubism 3.0";
                case 2 -> "Cubism 3.3";
                case 3 -> "Cubism 4.0";
                case 4 -> "Cubism 4.2";
                case 5 -> "Cubism 5.0";
                case 6 -> "Cubism 5.3";
                default -> "MOC3 v" + version;
            };
        } catch (IOException ignored) {
            return "";
        }
    }

    private static boolean isPng(byte[] b) {
        return (b[0] & 0xFF) == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G'
            && b[4] == 0x0D && b[5] == 0x0A && b[6] == 0x1A && b[7] == 0x0A;
    }

    private static boolean isTgaImageType(int type) {
        return type == 1 || type == 2 || type == 3 || type == 9 || type == 10 || type == 11;
    }

    private static int readIntBE(byte[] b, int off) {
        return ((b[off] & 0xFF) << 24) | ((b[off + 1] & 0xFF) << 16)
            | ((b[off + 2] & 0xFF) << 8) | (b[off + 3] & 0xFF);
    }

    private static int readIntLE(byte[] b, int off) {
        return (b[off] & 0xFF) | ((b[off + 1] & 0xFF) << 8)
            | ((b[off + 2] & 0xFF) << 16) | ((b[off + 3] & 0xFF) << 24);
    }

    private static int readUShortLE(byte[] b, int off) {
        return (b[off] & 0xFF) | ((b[off + 1] & 0xFF) << 8);
    }

    private static ModelMetadata empty(String displayName, String modelId, boolean builtin) {
        return new ModelMetadata(displayName, modelId, builtin, "", 0, 0, 0, 0, 0, 0, 0,
            false, false, false, false, 0L);
    }

    private static Path resolveOptional(Path root, String relative) {
        try {
            return ContainedFile.resolve(root, relative);
        } catch (IOException ignored) {
            return null;
        }
    }

    private static long addFileSize(Set<Path> seen, Path file) {
        try {
            Path real = file.toRealPath();
            if (seen.add(real)) {
                return Files.size(real);
            }
        } catch (IOException ignored) {
            // Skip unreadable optional files.
        }
        return 0L;
    }

    private static JsonObject readJson(Path file) {
        try (InputStream input = Files.newInputStream(file)) {
            byte[] content = input.readNBytes(MAX_JSON_BYTES + 1);
            if (content.length <= MAX_JSON_BYTES) {
                JsonElement parsed = JsonParser.parseString(new String(content, StandardCharsets.UTF_8));
                if (parsed instanceof JsonObject obj) return obj;
            }
        } catch (IOException | JsonParseException ignored) {
            // Return empty object for malformed metadata.
        }
        return new JsonObject();
    }

    private static String string(JsonElement value) {
        return value != null && value.isJsonPrimitive() && value.getAsJsonPrimitive().isString()
            ? value.getAsString() : null;
    }
}
