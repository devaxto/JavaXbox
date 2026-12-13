package banditvault.oneclient;

import net.fabricmc.api.ClientModInitializer;

public final class OneClientUwp implements ClientModInitializer {
    @Override
    public void onInitializeClient() {
        if (System.getenv("SDL_VIDEODRIVER") == null) {
            System.setProperty("sdl.videodriver", "bandit");
        }
        System.out.println("[Bandit OneClient] UWP host active. 1.8.9 Display uses the LWJGL2 CoreWindow shim.");
        System.out.println("[Bandit OneClient] Pylon/SDL3 and overlay mods are not loaded on Xbox.");
    }
}
