package banditvault.oneclient;

import java.util.Locale;

public final class HardwareInfo {
    public static final String CPU = System.getProperty("bandit.oneclient.cpu",
            System.getProperty("os.arch", "unknown")).trim().replaceAll("\\s+", " ")
            + " / " + Runtime.getRuntime().availableProcessors() + " logical";

    // Called on the Minecraft render thread after Display has bound the game context.
    static String renderer() {
        try {
            var get = Class.forName("org.lwjgl.opengl.GL11").getMethod("glGetString", int.class);
            String renderer = (String) get.invoke(null, 0x1F01);
            System.out.println("[Bandit OneClient] CPU=" + CPU + " GL_VENDOR=" + get.invoke(null, 0x1F00)
                    + " GL_RENDERER=" + renderer + " GL_VERSION=" + get.invoke(null, 0x1F02));
            return rendererLabel(renderer);
        } catch (ReflectiveOperationException | LinkageError failure) {
            System.err.println("[Bandit OneClient] Cannot read OpenGL renderer: " + failure);
            return rendererLabel(null);
        }
    }

    static String rendererLabel(String renderer) {
        if (renderer == null || renderer.isBlank()) return "GL: unavailable";
        String value = renderer.toLowerCase(Locale.ROOT);
        boolean software = value.contains("llvmpipe") || value.contains("softpipe")
                || value.contains("microsoft basic render driver") || value.contains("swiftshader")
                || value.equals("gdi generic") || value.equals("warp");
        return (software ? "Software: " : "GL: ") + renderer;
    }

    // Display.update includes presentation and event processing, not just GPU work.
    private static long windowStart, updateNanos;
    private static boolean initialized;
    private static int frames;
    static String timings = "";

    public static void record(long start, long end) {
        if (!initialized) {
            initialized = true;
            windowStart = end;
            return;
        }
        frames++;
        updateNanos += end - start;
        long elapsed = end - windowStart;
        if (elapsed < 1_000_000_000L) return;
        timings = "Frame " + Math.round(elapsed / (frames * 1e6)) + " ms / Display "
                + Math.round(updateNanos / (frames * 1e6)) + " ms";
        windowStart = end;
        frames = 0;
        updateNanos = 0;
    }
}
