package com.aurelith.fancyl2d.client;

/** Pure-JDK 2D pan/zoom camera math for the interactive model preview viewport. */
final class PreviewCamera {
    static final double MIN_ZOOM = 0.35;
    static final double MAX_ZOOM = 5.0;
    static final double ZOOM_FACTOR = 1.15;

    record DrawRect(int x, int y, int width, int height) {}

    private double zoom = 1.0;
    private double panX;
    private double panY;

    void reset() {
        zoom = 1.0;
        panX = 0.0;
        panY = 0.0;
    }

    double zoom() {
        return zoom;
    }

    int zoomPercent() {
        return (int) Math.round(zoom * 100.0);
    }

    double panX() {
        return panX;
    }

    double panY() {
        return panY;
    }

    void panBy(double dx, double dy, int viewW, int viewH) {
        if (!Double.isFinite(dx) || !Double.isFinite(dy)) return;
        panX += dx;
        panY += dy;
        clampPan(viewW, viewH);
    }

    void zoomAt(double scrollY, double cursorX, double cursorY, int viewX, int viewY, int viewW, int viewH) {
        if (!Double.isFinite(scrollY) || scrollY == 0.0 || viewW <= 0 || viewH <= 0) return;
        double oldZoom = zoom;
        double newZoom = Math.clamp(oldZoom * Math.pow(ZOOM_FACTOR, scrollY), MIN_ZOOM, MAX_ZOOM);
        if (newZoom == oldZoom) return;
        double centerX = viewX + viewW * 0.5;
        double centerY = viewY + viewH * 0.5;
        double ratio = newZoom / oldZoom;
        panX = (cursorX - centerX) - (cursorX - centerX - panX) * ratio;
        panY = (cursorY - centerY) - (cursorY - centerY - panY) * ratio;
        zoom = newZoom;
        clampPan(viewW, viewH);
    }

    DrawRect computeDrawRect(int viewX, int viewY, int viewW, int viewH) {
        int drawW = Math.max(1, (int) Math.round(viewW * zoom));
        int drawH = Math.max(1, (int) Math.round(viewH * zoom));
        int drawX = (int) Math.round(viewX + viewW * 0.5 + panX - drawW * 0.5);
        int drawY = (int) Math.round(viewY + viewH * 0.5 + panY - drawH * 0.5);
        return new DrawRect(drawX, drawY, drawW, drawH);
    }

    private void clampPan(int viewW, int viewH) {
        double maxPanX = Math.max(0.0, viewW * zoom * 0.45 + viewW * 0.20);
        double maxPanY = Math.max(0.0, viewH * zoom * 0.45 + viewH * 0.20);
        panX = Math.clamp(panX, -maxPanX, maxPanX);
        panY = Math.clamp(panY, -maxPanY, maxPanY);
    }
}
