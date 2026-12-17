package banditvault.oneclient;

import java.io.IOException;
import java.nio.file.Files;
import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.loader.api.FabricLoader;

public final class OneClientUwp implements ClientModInitializer {
    public static final boolean ORIGINAL = Boolean.getBoolean("bandit.oneclient.original");
    private static int frames;
    private static volatile boolean menuLogged;
    private static boolean composeLogged;

    public static void composeDrawn() {
        if (composeLogged) return;
        composeLogged = true;
        menuLogged = true;
        stage("OC menu");
    }

    // Sample only the client thread during a slow launch. No stack arguments,
    // paths, URLs or player data are recorded. Never interrupt the game.
    public static void watchStartup() {
        stage("Prelaunch");
        Thread client = Thread.currentThread();
        var report = FabricLoader.getInstance().getGameDir().resolve("config/bandit-original-startup.txt");
        Thread watcher = new Thread(() -> {
            try {
                Files.deleteIfExists(report);
                for (int i = 1; i <= 6; i++) {
                    Thread.sleep(20000);
                    if (menuLogged || !client.isAlive()) return;
                    StringBuilder trace = new StringBuilder("Startup +").append(i * 20).append("s\n");
                    var stack = client.getStackTrace();
                    for (int n = 0; n < Math.min(24, stack.length); n++) {
                        trace.append(stack[n].getClassName()).append('.').append(stack[n].getMethodName()).append('\n');
                    }
                    Files.writeString(report, trace, java.nio.file.StandardOpenOption.CREATE,
                            java.nio.file.StandardOpenOption.APPEND);
                }
            } catch (InterruptedException ex) {
                Thread.currentThread().interrupt();
            } catch (IOException | SecurityException ex) {
                System.err.println("[Bandit] Cannot capture startup trace: " + ex.getClass().getSimpleName());
            }
        }, "Bandit startup diagnostics");
        watcher.setDaemon(true);
        watcher.start();
    }

    public static void stage(String label) {
        if (!ORIGINAL || frames >= 30) return;
        try {
            Files.writeString(FabricLoader.getInstance().getGameDir().resolve("config/bandit-original-stage"), label);
        } catch (IOException e) {
            System.err.println("[Bandit] Cannot save launch step: " + e);
        }
    }

    @Override public void onInitializeClient() {
        stage("Client mods");
        System.out.println(ORIGINAL ? "[Bandit] Original OneClient: Pylon / SDL3 / PolyPlus"
                : "[Bandit] Compatibility mode: LWJGL2 CoreWindow");
    }

    public static void menuDrawn() {
        if (menuLogged) return;
        menuLogged = true;
        stage("Menu");
        System.out.println("[Bandit] OneClient menu draw reached, awaiting in-world HUD");
    }

    // Menu draw callbacks can run even if the player sees a black screen.
    public static void confirmWorldFrame() {
        if (!ORIGINAL || frames >= 30 || ++frames < 30) return;
        try {
            var config = FabricLoader.getInstance().getGameDir().resolve("config");
            Files.deleteIfExists(config.resolve("bandit-original-pending"));
            Files.deleteIfExists(config.resolve("bandit-original-stage"));
            System.out.println("[Bandit] OneClient in-world HUD rendered 30 frames");
        } catch (IOException e) {
            System.err.println("[Bandit] Failed to confirm original startup: " + e);
        }
    }
}
