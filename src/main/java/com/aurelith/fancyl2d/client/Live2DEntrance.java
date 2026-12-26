package com.aurelith.fancyl2d.client;

enum Live2DEntrance {
    NONE("none", 0, 0),
    FADE("fade", 0, 0),
    TOP("top", 0, -1),
    BOTTOM("bottom", 0, 1),
    LEFT("left", -1, 0),
    RIGHT("right", 1, 0);

    static final Live2DEntrance DEFAULT = FADE;
    static final int DEFAULT_SLIDE_MS = 1000;

    final String id;
    private final int xDirection;
    private final int yDirection;

    Live2DEntrance(String id, int xDirection, int yDirection) {
        this.id = id;
        this.xDirection = xDirection;
        this.yDirection = yDirection;
    }

    static Live2DEntrance fromId(String id) {
        for (var entrance : values()) if (entrance.id.equals(id)) return entrance;
        return DEFAULT;
    }

    static int slideDuration(String input, int fallback) {
        return (int) Math.round(Live2DSettings.number(input, fallback, 150, 5000));
    }

    void startPose(NativeLive2DInstance instance, int slideDurationMs) {
        instance.startEntrance(xDirection, yDirection, slideDurationMs);
    }

    Frame frame(long elapsedNanos, int width, int height, int slideDurationMs) {
        if (this == NONE) return Frame.REST;
        double duration = this == FADE ? 280_000_000.0 : slideDurationMs * 1_000_000.0;
        double t = Math.clamp(elapsedNanos / duration, 0, 1);
        if (t >= 1) return Frame.REST;
        if (this == FADE) return new Frame(0, 0, (float) (1 - (1 - t) * (1 - t)));

        double remaining = 1 - t;
        double motion = remaining * remaining * remaining;
        double distance = Math.clamp((xDirection == 0 ? height : width) * 0.65, 18, 120);
        return new Frame((int) Math.round(xDirection * distance * motion),
            (int) Math.round(yDirection * distance * motion), (float) Math.min(1, 5 * t));
    }

    record Frame(int x, int y, float alpha) {
        private static final Frame REST = new Frame(0, 0, 1);
    }
}
