package com.aurelith.fancyl2d.client;

import com.aurelith.fancyl2d.FancyL2D;
import de.keksuccino.fancymenu.customization.layout.editor.LayoutEditorScreen;
import java.io.IOException;
import java.util.HashMap;
import java.util.Map;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.screens.Screen;

/** Client-thread cache. Before joining a world, detaching is not destruction. */
final class Live2DSessions {
    record Key(String layout, String element) {}

    private static final Map<Key, Live2DSession> SESSIONS = new HashMap<>();
    private static boolean inWorld;

    static Live2DSession acquire(Key key, Live2DElement owner, Live2DSettings settings) throws IOException {
        syncWorld();
        var session = SESSIONS.get(key);
        if (session != null) {
            if (session.matchesModel(settings)) {
                session.updateSettings(settings);
            } else {
                discard(key, session);
                session = null;
            }
        }
        if (session == null) {
            session = new Live2DSession(settings);
            SESSIONS.put(key, session);
            FancyL2D.LOGGER.debug("Cached native Live2D session for layout {}, element {}", key.layout(), key.element());
        } else if (!session.isOwnedBy(owner)) {
            FancyL2D.LOGGER.debug("Reused native Live2D session for {} (layout {}, element {})", settings.model(), key.layout(), key.element());
        }
        if (!session.isOwnedBy(owner)) session.attach(owner);
        return session;
    }

    static void detach(Key key, Live2DSession session, Live2DElement owner) {
        if (session == null || !session.isOwnedBy(owner)) return;
        session.detach(owner);
        if (inWorld) discard(key, session);
    }

    static void discard(Key key, Live2DSession session) {
        if (session != null && SESSIONS.remove(key, session)) session.close();
    }

    static void discard(Key key) { discard(key, SESSIONS.get(key)); }

    static void reactToClick(Screen screen, double mouseX, double mouseY) {
        for (var session : SESSIONS.values()) session.reactToClick(screen, mouseX, mouseY);
    }

    static void reactToRightClick(Screen screen, double mouseX, double mouseY) {
        for (var session : SESSIONS.values()) session.reactToRightClick(screen, mouseX, mouseY);
    }

    static void tick() {
        syncWorld();
        boolean editorOpen = LayoutEditorScreen.getCurrentInstance() != null;
        var it = SESSIONS.values().iterator();
        while (it.hasNext()) {
            var session = it.next();
            try {
                session.updateAnimation(editorOpen);
            } catch (RuntimeException | LinkageError failure) {
                it.remove();
                session.close();
                FancyL2D.LOGGER.warn("Could not update native Live2D session visibility", failure);
            }
        }
    }

    private static void syncWorld() {
        boolean hasWorld = Minecraft.getInstance().level != null;
        if (inWorld != hasWorld) {
            inWorld = hasWorld;
            FancyL2D.LOGGER.debug("Clearing {} Live2D sessions: {} world", SESSIONS.size(), hasWorld ? "entered" : "left");
            clear();
        }
    }

    static void clear() {
        for (var session : SESSIONS.values()) session.close();
        SESSIONS.clear();
    }

    private Live2DSessions() {}
}
