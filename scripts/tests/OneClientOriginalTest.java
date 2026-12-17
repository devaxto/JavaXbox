import net.fabricmc.api.EnvType;
import net.fabricmc.loader.api.FabricLoader;
import net.fabricmc.loader.impl.launch.knot.Knot;

public class OneClientOriginalTest {
    public static void main(String[] args) throws Exception {
        var loader = new Knot(EnvType.CLIENT).init(new String[]{});
        for (String id : args) {
            if (!FabricLoader.getInstance().isModLoaded(id)) throw new AssertionError("Missing locked mod " + id);
        }
        for (String id : new String[]{"oneconfig", "polycompose", "polyplus", "pylon", "argentum", "polydium",
                "polyzoom", "polysprint", "evergreenhud", "polycrosshair"}) {
            if (!FabricLoader.getInstance().isModLoaded(id)) throw new AssertionError("Missing " + id);
        }
        for (String name : new String[]{"net.minecraft.client.Minecraft", "net.minecraft.unmapped.C_95462098",
                "net.minecraft.unmapped.C_97866173", "net.minecraft.unmapped.C_03140863",
                "net.minecraft.unmapped.C_24384787", "net.minecraft.unmapped.C_37925375",
                "org.polyfrost.polyplus.client.gui.PolyPlusMainMenuScreen", "org.lwjgl.opengl.Display",
                "org.lwjgl.opengl.GL11", "org.lwjgl.sdl.SDLVideo"}) {
            Class.forName(name, false, loader).getDeclaredMethods();
        }
        assertHandler(loader, "net.minecraft.unmapped.C_82860087", "banditServerKeyboard");
        assertHandler(loader, "net.minecraft.unmapped.C_10350466", "banditServerKeyboard");
        assertHandler(loader, "org.polyfrost.polyplus.client.gui.serveredit.ServerEditForm", "banditOpenForm");
        assertHandler(loader, "org.polyfrost.polyplus.client.gui.lobbyshell.LobbyShell", "banditCloseForm");
        Class.forName("org.polyfrost.polyplus.client.gui.serveredit.ServerEditDialogKt", false, loader).getDeclaredMethod("fieldValue", String.class);
        assertHandler(loader, "pl.tomgirl.pylon.window.DisplaySdl", "banditKeepNativeAllocator");
        assertHandler(loader, "net.minecraft.unmapped.C_16155876", "banditOriginalFramebuffer");
        assertHandler(loader, "net.minecraft.unmapped.C_95462098", "polyplus$replaceMainMenu");
        for (String screen : new String[]{"PolyPlusMainMenuScreen", "PolyPlusLobbyScreen"}) {
            assertHandler(loader, "org.polyfrost.polyplus.client.gui." + screen, "banditOriginalFrame");
        }
        if (!Class.forName("org.lwjgl.opengl.Display", false, loader).getDeclaredField("SDL")
                .getType().getName().equals("pl.tomgirl.pylon.window.DisplaySdl")) throw new AssertionError("Wrong Display");
        var replacement = Class.forName("org.polyfrost.polyplus.client.gui.MainMenuReplacement", true, loader);
        var overlay = Class.forName("org.polyfrost.polyplus.client.lobby.StartupOverlay", true, loader);
        if ((boolean)replacement.getMethod("enabled").invoke(null)
                || (boolean)replacement.getMethod("replacesTitleScreen").invoke(null)
                || (boolean)overlay.getMethod("enabled").invoke(null)) {
            throw new AssertionError("PolyPlus started before OC button");
        }
        assertHandler(loader, replacement.getName(), "banditOpenOC");
        var buttons = Class.forName("org.polyfrost.polyplus.client.gui.VanillaMenuButton", true, loader);
        var entries = (java.util.List<?>)buttons.getMethod("legacyButtons", int.class).invoke(null, 640);
        if (entries.size() != 1) throw new AssertionError("Missing OC button");
        var pending = FabricLoader.getInstance().getGameDir().resolve("config/bandit-original-pending");
        java.nio.file.Files.createDirectories(pending.getParent());
        java.nio.file.Files.createFile(pending);
        try {
            var compat = Class.forName("banditvault.oneclient.OneClientUwp", true, loader);
            var menu = compat.getMethod("menuDrawn");
            var hud = compat.getMethod("confirmWorldFrame");
            for (int i = 0; i < 120; i++) menu.invoke(null);
            var stage = pending.resolveSibling("bandit-original-stage");
            if (!java.nio.file.Files.readString(stage).equals("Menu")) throw new AssertionError("No menu step");
            for (int i = 0; i < 29; i++) hud.invoke(null);
            if (!java.nio.file.Files.exists(pending)) throw new AssertionError("Premature recovery confirmation");
            hud.invoke(null);
            if (java.nio.file.Files.exists(stage) || java.nio.file.Files.exists(pending)) throw new AssertionError("In-world HUD not confirmed");
        } finally {
            java.nio.file.Files.deleteIfExists(pending);
        }
        System.out.println("Original OneClient transformations passed");
    }

    private static void assertHandler(ClassLoader loader, String type, String handler) throws Exception {
        for (var method : Class.forName(type, false, loader).getDeclaredMethods()) {
            if (method.getName().contains(handler)) return;
        }
        throw new AssertionError("Missing " + handler + " on " + type);
    }
}
