package com.aurelith.fancyl2d.client;

import de.keksuccino.fancymenu.customization.element.ElementRegistry;
import de.keksuccino.fancymenu.customization.layout.editor.LayoutEditorScreen;
import net.neoforged.bus.api.IEventBus;
import net.neoforged.fml.event.lifecycle.FMLClientSetupEvent;
import net.neoforged.neoforge.client.event.ClientTickEvent;
import net.neoforged.neoforge.client.event.ScreenEvent;
import net.neoforged.neoforge.common.NeoForge;
import net.neoforged.neoforge.event.GameShuttingDownEvent;
import org.lwjgl.glfw.GLFW;

public final class ClientIntegration {
    public static void register(IEventBus bus) {
        bus.addListener(ClientIntegration::setup);
        NeoForge.EVENT_BUS.addListener(ClientIntegration::shutdown);
        NeoForge.EVENT_BUS.addListener(ClientIntegration::tick);
        NeoForge.EVENT_BUS.addListener(ClientIntegration::onMousePressed);
    }

    private static void setup(FMLClientSetupEvent event) {
        event.enqueueWork(() -> ElementRegistry.register(new Live2DElementBuilder()));
    }

    private static void shutdown(GameShuttingDownEvent event) {
        ModelPickerScreen.closeActivePreview();
        Live2DEditorPreview.clear();
        Live2DSessions.clear();
        NativeRuntime.shutdown();
    }

    private static void tick(ClientTickEvent.Post event) {
        Live2DSessions.tick();
        Live2DEditorPreview.tick();
    }

    private static void onMousePressed(ScreenEvent.MouseButtonPressed.Pre event) {
        if (event.getButton() == GLFW.GLFW_MOUSE_BUTTON_LEFT) {
            if (event.getScreen() instanceof LayoutEditorScreen editor) {
                Live2DEditorPreview.reactToClick(editor, event.getMouseX(), event.getMouseY());
            } else {
                Live2DSessions.reactToClick(event.getScreen(), event.getMouseX(), event.getMouseY());
            }
        } else if (event.getButton() == GLFW.GLFW_MOUSE_BUTTON_RIGHT) {
            if (!(event.getScreen() instanceof LayoutEditorScreen)) {
                Live2DSessions.reactToRightClick(event.getScreen(), event.getMouseX(), event.getMouseY());
            }
        }
    }

    private ClientIntegration() {}
}
