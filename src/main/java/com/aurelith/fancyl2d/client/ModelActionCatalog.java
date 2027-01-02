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
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** Pure-JDK catalog of motions and expressions declared in a Cubism .model3.json file. */
record ModelActionCatalog(List<MotionGroup> motionGroups, List<String> expressions) {
    private static final int MAX_JSON_BYTES = 4 * 1024 * 1024;
    static final ModelActionCatalog EMPTY = new ModelActionCatalog(List.of(), List.of());

    record MotionItem(int index, String label, String file) {}

    record MotionGroup(String name, List<MotionItem> items) {}

    boolean hasMotions() {
        return !motionGroups.isEmpty();
    }

    boolean hasExpressions() {
        return !expressions.isEmpty();
    }

    String motionLabel(String group, int index) {
        if (group == null) {
            return null;
        }
        for (MotionGroup mg : motionGroups) {
            if (!mg.name().equals(group)) {
                continue;
            }
            for (MotionItem item : mg.items()) {
                if (item.index() == index) {
                    return item.label();
                }
            }
        }
        return null;
    }

    static ModelActionCatalog load(Path modelsDir, String modelId) {
        if (modelId == null || modelId.isBlank()) {
            return EMPTY;
        }
        String normalized = ModelSource.normalizeId(modelId);
        if (ModelSource.DEFAULT_ID.equals(normalized)) {
            try (InputStream in = ModelSource.openBuiltinModelJson()) {
                return in == null ? EMPTY : read(in);
            } catch (IOException ignored) {
                return EMPTY;
            }
        }
        try {
            ModelSource source = ModelSource.resolve(modelsDir, normalized);
            Path base = source.directory();
            if (base == null) {
                return EMPTY;
            }
            return read(base.resolve(source.fileName()));
        } catch (IOException ignored) {
            return EMPTY;
        }
    }

    static ModelActionCatalog read(Path modelJsonPath) {
        try (InputStream in = Files.newInputStream(modelJsonPath)) {
            return read(in);
        } catch (IOException ignored) {
            return EMPTY;
        }
    }

    static ModelActionCatalog read(InputStream in) throws IOException {
        byte[] content = in.readNBytes(MAX_JSON_BYTES + 1);
        if (content.length > MAX_JSON_BYTES) {
            return EMPTY;
        }
        JsonObject json;
        try {
            JsonElement parsed = JsonParser.parseString(decodeUtf8(content));
            if (!(parsed instanceof JsonObject obj)) {
                return EMPTY;
            }
            json = obj;
        } catch (JsonParseException ignored) {
            return EMPTY;
        }
        JsonObject refs = json.get("FileReferences") instanceof JsonObject obj ? obj : null;
        if (refs == null) {
            return EMPTY;
        }

        List<MotionGroup> groups = new ArrayList<>();
        if (refs.get("Motions") instanceof JsonObject motions) {
            for (Map.Entry<String, JsonElement> entry : motions.entrySet()) {
                if (!(entry.getValue() instanceof JsonArray arr)) {
                    continue;
                }
                List<MotionItem> items = new ArrayList<>();
                for (int i = 0; i < arr.size(); i++) {
                    if (!(arr.get(i) instanceof JsonObject item)) {
                        continue;
                    }
                    String file = string(item.get("File"));
                    if (file == null || file.isBlank()) {
                        continue;
                    }
                    String name = string(item.get("Name"));
                    String label = (name != null && !name.isBlank()) ? name.strip() : stemFromFile(file);
                    items.add(new MotionItem(i, label, file));
                }
                if (!items.isEmpty()) {
                    groups.add(new MotionGroup(entry.getKey(), List.copyOf(items)));
                }
            }
        }

        LinkedHashSet<String> expressionNames = new LinkedHashSet<>();
        if (refs.get("Expressions") instanceof JsonArray expressions) {
            for (JsonElement element : expressions) {
                if (!(element instanceof JsonObject expr)) {
                    continue;
                }
                String name = string(expr.get("Name"));
                String file = string(expr.get("File"));
                if (name != null && !name.isBlank() && file != null && !file.isBlank()) {
                    expressionNames.add(name);
                }
            }
        }

        if (groups.isEmpty() && expressionNames.isEmpty()) {
            return EMPTY;
        }
        return new ModelActionCatalog(List.copyOf(groups), List.copyOf(expressionNames));
    }

    static String decodeUtf8(byte[] content) {
        int offset = (content.length >= 3
            && (content[0] & 0xFF) == 0xEF
            && (content[1] & 0xFF) == 0xBB
            && (content[2] & 0xFF) == 0xBF) ? 3 : 0;
        return new String(content, offset, content.length - offset, StandardCharsets.UTF_8);
    }

    private static String stemFromFile(String file) {
        int slash = Math.max(file.lastIndexOf('/'), file.lastIndexOf('\\'));
        String base = slash >= 0 ? file.substring(slash + 1) : file;
        String lower = base.toLowerCase(Locale.ROOT);
        if (lower.endsWith(".motion3.json")) {
            return base.substring(0, base.length() - ".motion3.json".length());
        }
        if (lower.endsWith(".json")) {
            return base.substring(0, base.length() - ".json".length());
        }
        return base;
    }

    private static String string(JsonElement value) {
        return value != null && value.isJsonPrimitive() && value.getAsJsonPrimitive().isString()
            ? value.getAsString() : null;
    }
}
