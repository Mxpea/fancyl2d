package com.aurelith.fancyl2d.client;

import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParseException;
import com.google.gson.JsonParser;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

final class ModelDisplayName {
    private static final int MAX_METADATA_BYTES = 2 * 1024 * 1024;

    static String read(Path model) {
        String filename = model.getFileName().toString();
        String stem = filename.substring(0, filename.length() - ".model3.json".length());
        String name = nameIn(readJson(model));
        if (name != null) return name;

        try {
            Path sidecar = ContainedFile.resolve(model.getParent(), stem + ".vtube.json");
            JsonObject metadata = readJson(sidecar);
            if (metadata.get("FileReferences") instanceof JsonObject references) {
                String target = string(references.get("Model"));
                if (target != null && !filename.equals(target) && !("./" + filename).equals(target)) return stem;
            }
            name = nameIn(metadata);
            if (name != null) return name;
        } catch (IOException ignored) {
            // The companion file is optional and may not exist.
        }
        return stem;
    }

    private static JsonObject readJson(Path file) {
        try (var input = Files.newInputStream(file)) {
            byte[] content = input.readNBytes(MAX_METADATA_BYTES + 1);
            if (content.length <= MAX_METADATA_BYTES) {
                JsonElement parsed = JsonParser.parseString(new String(content, StandardCharsets.UTF_8));
                if (parsed instanceof JsonObject object) return object;
            }
        } catch (IOException | JsonParseException ignored) {
            // Invalid metadata must not prevent the model from appearing in the picker.
        }
        return new JsonObject();
    }

    private static String nameIn(JsonObject metadata) {
        for (String key : new String[]{"Name", "ModelName"}) {
            String value = string(metadata.get(key));
            if (value == null) continue;
            String label = value.replaceAll("[\\p{Cntrl}§]+", " ").strip();
            if (!label.isEmpty()) return label;
        }
        return null;
    }

    private static String string(JsonElement value) {
        return value != null && value.isJsonPrimitive() && value.getAsJsonPrimitive().isString()
            ? value.getAsString() : null;
    }

    private ModelDisplayName() {}
}
