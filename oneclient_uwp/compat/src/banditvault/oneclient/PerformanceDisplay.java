package banditvault.oneclient;

import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import java.util.StringJoiner;
import net.fabricmc.loader.api.FabricLoader;

public final class PerformanceDisplay {
    private static PerformanceDisplay display;
    private static boolean disabled;

    private final MethodHandle minecraft, font, drawText, fps;
    private final String activeMods;
    private int lastFps = -1;
    private String label = "";

    private PerformanceDisplay() throws ReflectiveOperationException {
        // Calamus 1.8.9 names. Resolve once, without bundling any game classes.
        var lookup = MethodHandles.publicLookup();
        var client = Class.forName("net.minecraft.client.Minecraft");
        var renderer = Class.forName("net.minecraft.unmapped.C_23014920");
        minecraft = lookup.findStatic(client, "m_20213497", MethodType.methodType(client));
        font = lookup.findGetter(client, "f_21497584", renderer);
        drawText = lookup.findVirtual(renderer, "m_27673420",
                MethodType.methodType(int.class, String.class, float.class, float.class, int.class));
        fps = lookup.findStatic(client, "m_10005242", MethodType.methodType(int.class));

        var names = new StringJoiner("  /  ");
        for (String id : new String[] {"sarcio", "starlight", "asynclogger", "exploint"}) {
            FabricLoader.getInstance().getModContainer(id).ifPresent(mod -> names.add(mod.getMetadata().getName()));
        }
        activeMods = names.toString();
    }

    public static void draw(boolean menu) {
        if (disabled) return;
        try {
            if (display == null) display = new PerformanceDisplay();
            display.render(menu);
        } catch (Throwable failure) {
            if (failure instanceof Error error && !(error instanceof LinkageError)) throw error;
            disabled = true;
            System.err.println("[Bandit OneClient] FPS display unavailable: " + failure);
        }
    }

    private void render(boolean menu) throws Throwable {
        Object renderer = font.invoke(minecraft.invoke());
        if (renderer == null) return;
        int current = (int) fps.invokeExact();
        if (current != lastFps) {
            lastFps = current;
            label = current + " FPS";
        }
        if (menu) {
            drawText.invoke(renderer, "OneClient  /  Xbox", 6f, 6f, 0x75F0AB);
            drawText.invoke(renderer, activeMods, 6f, 17f, 0xFFFFFF);
        } else {
            drawText.invoke(renderer, label, 5f, 5f, 0xFFFFFF);
        }
    }
}
