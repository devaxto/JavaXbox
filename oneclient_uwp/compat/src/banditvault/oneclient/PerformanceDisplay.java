package banditvault.oneclient;

import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import net.fabricmc.loader.api.FabricLoader;

public final class PerformanceDisplay implements ModPanel.Painter {
    private static PerformanceDisplay display;
    private static boolean disabled;

    private final MethodHandle minecraft, font, drawText, fps;
    private final MethodHandle rectangle;
    private final ModPanel panel;
    private final String cpu = "CPU: " + HardwareInfo.CPU;
    private final String adapter = System.getenv("MC_HOST_DXGI_ADAPTER");
    private final String adapterLabel = adapter == null ? null : "Host DXGI: " + adapter;
    private final String rendererName = HardwareInfo.renderer();
    private Object menuFont;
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

        rectangle = lookup.findStatic(Class.forName("net.minecraft.unmapped.C_29058632"), "m_57734177",
                MethodType.methodType(void.class, int.class, int.class, int.class, int.class, int.class));
        var loader = FabricLoader.getInstance();
        panel = new ModPanel(loader.getGameDir().resolve("config"), loader::isModLoaded);
    }

    public void box(int top, int bottom, int color) throws Throwable {
        rectangle.invokeExact(4, top, 166, bottom, color);
    }

    public void text(String label, int x, int y, int color) throws Throwable {
        drawText.invoke(menuFont, label, (float) x, (float) y, color);
    }

    public static boolean click(int x, int y, int button) {
        return !disabled && display != null && display.panel.click(x, y, button);
    }

    public static void draw(boolean menu, int x, int y) {
        if (disabled) return;
        try {
            if (display == null) display = new PerformanceDisplay();
            display.render(menu, x, y);
        } catch (Throwable failure) {
            if (failure instanceof Error error && !(error instanceof LinkageError)) throw error;
            disabled = true;
            System.err.println("[Bandit OneClient] FPS display unavailable: " + failure);
        }
    }

    private void render(boolean menu, int x, int y) throws Throwable {
        Object renderer = font.invoke(minecraft.invoke());
        if (renderer == null) return;
        if (menu) {
            menuFont = renderer;
            panel.draw(this, x, y);
            return;
        }
        int current = (int) fps.invokeExact();
        if (current != lastFps) {
            lastFps = current;
            label = current + " FPS";
        }
        drawText.invoke(renderer, label, 5f, 5f, 0xFFFFFF);
        if (panel.hardware) {
            drawText.invoke(renderer, cpu, 5f, 16f, 0xFFFFFF);
            drawText.invoke(renderer, rendererName, 5f, 27f,
                    rendererName.startsWith("Software:") ? 0xFF9966 : 0x75F0AB);
            drawText.invoke(renderer, HardwareInfo.timings, 5f, 38f, 0xFFFFFF);
            if (adapterLabel != null) drawText.invoke(renderer, adapterLabel, 5f, 49f, 0xFFFFFF);
        }
    }
}
