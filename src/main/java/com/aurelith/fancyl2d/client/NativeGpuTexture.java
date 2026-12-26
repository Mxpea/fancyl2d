package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import com.mojang.blaze3d.opengl.GlTexture;
import com.mojang.blaze3d.opengl.GlTextureView;
import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.blaze3d.textures.AddressMode;
import com.mojang.blaze3d.textures.FilterMode;
import com.mojang.blaze3d.textures.GpuTexture;
import com.mojang.blaze3d.textures.TextureFormat;
import java.util.concurrent.atomic.AtomicInteger;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.texture.AbstractTexture;
import net.minecraft.resources.Identifier;

/**
 * Wraps an OpenGL texture ID owned by the C++ native renderer so Blaze3D can
 * sample it via GuiGraphicsExtractor without ever deleting it.
 */
final class NativeGpuTexture extends AbstractTexture {
    private static final AtomicInteger NEXT_ID = new AtomicInteger(1);

    private final Identifier id;
    private int currentGlId;
    private int currentWidth;
    private int currentHeight;
    private boolean disposed;

    NativeGpuTexture() {
        this.id = Identifier.fromNamespaceAndPath(FancyL2D.MODID, "dynamic/live2d_" + NEXT_ID.getAndIncrement());
        this.sampler = RenderSystem.getSamplerCache().getSampler(
            AddressMode.CLAMP_TO_EDGE, AddressMode.CLAMP_TO_EDGE,
            FilterMode.LINEAR, FilterMode.LINEAR, false);
        Minecraft.getInstance().getTextureManager().register(this.id, this);
    }

    Identifier identifier() { return id; }
    int width() { return currentWidth; }
    int height() { return currentHeight; }
    boolean isReady() { return !disposed && textureView != null && !textureView.isClosed() && currentGlId != 0; }

    void wrap(int glTextureId, int width, int height) {
        if (disposed) return;
        if (currentGlId == glTextureId && currentWidth == width && currentHeight == height
            && textureView != null && !textureView.isClosed()) {
            return;
        }
        closeWrapped();
        ExternalGlTexture glTex = new ExternalGlTexture(glTextureId, width, height);
        this.texture = glTex;
        this.textureView = new ExternalGlTextureView(glTex);
        this.currentGlId = glTextureId;
        this.currentWidth = width;
        this.currentHeight = height;
    }

    void dispose() {
        if (disposed) return;
        disposed = true;
        Minecraft.getInstance().getTextureManager().release(this.id);
    }

    @Override
    public void close() {
        closeWrapped();
    }

    private void closeWrapped() {
        if (this.textureView != null) {
            this.textureView.close();
            this.textureView = null;
        }
        if (this.texture != null) {
            this.texture.close();
            this.texture = null;
        }
        this.currentGlId = 0;
        this.currentWidth = 0;
        this.currentHeight = 0;
    }

    private static final class ExternalGlTexture extends GlTexture {
        ExternalGlTexture(int glId, int width, int height) {
            super(GpuTexture.USAGE_TEXTURE_BINDING, "fancyl2d_fbo_" + glId,
                TextureFormat.RGBA8, width, height, 1, 1, glId);
        }

        @Override
        public void close() {
            // Ownership belongs to the native renderer; never call glDeleteTextures.
            this.closed = true;
        }

        @Override
        public void removeViews() {
            // Prevent GlTexture.removeViews() from calling destroyImmediately().
        }
    }

    private static final class ExternalGlTextureView extends GlTextureView {
        ExternalGlTextureView(GlTexture texture) {
            super(texture, 0, 1);
        }
    }
}
