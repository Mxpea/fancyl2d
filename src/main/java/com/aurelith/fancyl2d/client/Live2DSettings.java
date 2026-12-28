package com.aurelith.fancyl2d.client;

import java.lang.foreign.MemorySegment;

record Live2DSettings(String model, double scale, double follow, boolean idle, double sway, int fps,
                      double blinksPerMinute, boolean interactive, boolean autoCrop) {
    static final int UNLIMITED_FPS = 0;
    static final Live2DSettings DEFAULT = new Live2DSettings(ModelSource.DEFAULT_ID, 1, 0.65, true, 0, 60, 15, false, false);

    void writeToNativeConfig(MemorySegment segment) {
        Fl2dNative.writeConfig(segment, (float) scale, (float) follow, (float) sway,
            (float) blinksPerMinute, idle, interactive, autoCrop);
    }

    static double number(String input, double fallback, double min, double max) {
        if (input == null) return fallback;
        try {
            double value = Double.parseDouble(input);
            return Double.isFinite(value) ? Math.clamp(value, min, max) : fallback;
        } catch (NumberFormatException ex) {
            return fallback;
        }
    }

    static int frameRate(String input, int fallback) {
        if (input == null) return fallback;
        try {
            int parsed = Integer.parseInt(input.trim());
            return parsed == UNLIMITED_FPS ? UNLIMITED_FPS : Math.clamp(parsed, 15, 120);
        } catch (NumberFormatException ex) {
            return fallback;
        }
    }
}
