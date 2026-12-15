package banditvault.oneclient;

import java.io.IOException;
import java.nio.file.Files;
import net.fabricmc.api.ClientModInitializer;
import net.fabricmc.loader.api.FabricLoader;

public final class OneClientUwp implements ClientModInitializer {
    public static final boolean ORIGINAL = Boolean.getBoolean("bandit.oneclient.original");
    private static int frames;

    @Override public void onInitializeClient() {
        System.out.println(ORIGINAL ? "[Bandit] Original OneClient: Pylon / SDL3 / PolyPlus"
                : "[Bandit] Compatibility mode: LWJGL2 CoreWindow");
    }

    // Only clear recovery after the menu or game has actually rendered repeatedly.
    public static void confirmFrame() {
        if (!ORIGINAL || frames >= 30 || ++frames < 30) return;
        try {
            var config = FabricLoader.getInstance().getGameDir().resolve("config");
            Files.deleteIfExists(config.resolve("bandit-original-pending"));
            System.out.println("[Bandit] OneClient menu or world rendered 30 frames");
        } catch (IOException e) {
            System.err.println("[Bandit] Failed to confirm original startup: " + e);
        }
    }
}
