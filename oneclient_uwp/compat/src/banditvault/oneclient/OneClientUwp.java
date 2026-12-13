package banditvault.oneclient;

import net.fabricmc.api.ClientModInitializer;

public final class OneClientUwp implements ClientModInitializer {
    @Override
    public void onInitializeClient() {
        if (System.getenv("SDL_VIDEODRIVER") == null) {
            System.setProperty("sdl.videodriver", "bandit");
        }
        System.out.println("[Bandit OneClient] UWP host active. Pylon uses Bandit SDL3 on the GLFW CoreWindow.");
        System.out.println("[Bandit OneClient] Legacy LWJGL3 is not loaded as a Fabric mod; its LWJGL 3.4.1 natives back GLFW.");
    }
}
