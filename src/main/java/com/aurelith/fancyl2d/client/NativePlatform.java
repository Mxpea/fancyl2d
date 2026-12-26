package com.aurelith.fancyl2d.client;

import java.util.Locale;
import java.util.Optional;

enum NativePlatform {
    WINDOWS_X64(
        "windows-x64",
        "fancyl2d_native.dll",
        "Live2DCubismCore.dll",
        "CubismSdkForNative-5-r.6/Core/dll/windows/x86_64/Live2DCubismCore.dll",
        "d461700e6bd68e98a0083dc5051bf2cfead034ade0e789fb0240b8da2aa05fa3"
    ),
    LINUX_X64(
        "linux-x64",
        "libfancyl2d_native.so",
        "libLive2DCubismCore.so",
        "CubismSdkForNative-5-r.6/Core/dll/linux/x86_64/libLive2DCubismCore.so",
        "f741b043ae01a2821824412e3aa498b96564904fbf38cb40a9036f8372f3d77f"
    ),
    MACOS_UNIVERSAL(
        "macos-universal",
        "libfancyl2d_native.dylib",
        "libLive2DCubismCore.dylib",
        "CubismSdkForNative-5-r.6/Core/dll/macos/libLive2DCubismCore.dylib",
        "e8056d4c2f082127d0383a89e8e69de40f6df4102c82d35ce50a77aec6db47f9"
    );

    private final String id;
    private final String wrapperFileName;
    private final String coreFileName;
    private final String sdkZipEntry;
    private final String coreSha256;

    NativePlatform(String id, String wrapperFileName, String coreFileName, String sdkZipEntry, String coreSha256) {
        this.id = id;
        this.wrapperFileName = wrapperFileName;
        this.coreFileName = coreFileName;
        this.sdkZipEntry = sdkZipEntry;
        this.coreSha256 = coreSha256;
    }

    String id() { return id; }
    String wrapperFileName() { return wrapperFileName; }
    String coreFileName() { return coreFileName; }
    String sdkZipEntry() { return sdkZipEntry; }
    String coreSha256() { return coreSha256; }
    String wrapperResourcePath() { return "/META-INF/natives/" + id + "/" + wrapperFileName; }

    static Optional<NativePlatform> detect() {
        return detect(System.getProperty("os.name", ""), System.getProperty("os.arch", ""));
    }

    static Optional<NativePlatform> detect(String osName, String osArch) {
        String os = osName.toLowerCase(Locale.ROOT);
        String arch = osArch.toLowerCase(Locale.ROOT);
        boolean isX64 = arch.equals("amd64") || arch.equals("x86_64") || arch.equals("x64");
        boolean isArm64 = arch.equals("aarch64") || arch.equals("arm64");

        if (os.contains("mac") || os.contains("darwin")) {
            return (isX64 || isArm64) ? Optional.of(MACOS_UNIVERSAL) : Optional.empty();
        }
        if (os.contains("win")) {
            return isX64 ? Optional.of(WINDOWS_X64) : Optional.empty();
        }
        if (os.contains("linux")) {
            return isX64 ? Optional.of(LINUX_X64) : Optional.empty();
        }
        return Optional.empty();
    }
}
