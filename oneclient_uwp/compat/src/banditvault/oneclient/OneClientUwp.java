package banditvault.oneclient;

import net.fabricmc.api.ClientModInitializer;

public final class OneClientUwp implements ClientModInitializer {
    @Override
    public void onInitializeClient() {
        if (System.getenv("SDL_VIDEODRIVER") == null) {
            System.setProperty("sdl.videodriver", "bandit");
        }
        System.out.println("[Bandit OneClient] UWP host active. Pylon uses Bandit SDL3 on the GLFW CoreWindow.");
        System.out.println("[Bandit OneClient] Desktop natives skipped: OneConfig/PolyCompose/PolyPlus/Spark/blur/Polydium.");
    }
}
