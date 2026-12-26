package com.aurelith.fancyl2d.client;

import java.nio.file.Path;
import net.neoforged.fml.loading.FMLPaths;

final class Live2DPaths {
    static Path configDir() {
        return FMLPaths.CONFIGDIR.get().resolve("fancyl2d");
    }

    static Path modelsDir() {
        return configDir().resolve("models");
    }

    static Path nativesDir() {
        return configDir().resolve("natives");
    }

    static Path coreDir(Path configRoot, NativePlatform platform) {
        return configRoot.resolve("natives").resolve("core").resolve(platform.id());
    }

    static Path managedCoreFile(Path configRoot, NativePlatform platform) {
        return coreDir(configRoot, platform).resolve(platform.coreFileName());
    }

    static Path manualCoreFile(Path configRoot, NativePlatform platform) {
        return configRoot.resolve(platform.coreFileName());
    }

    static Path builtinModelDir() {
        return configDir().resolve("cache").resolve("builtin-aurelith");
    }

    private Live2DPaths() {}
}
