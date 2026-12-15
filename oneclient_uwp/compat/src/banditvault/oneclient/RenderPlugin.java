package banditvault.oneclient;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.HexFormat;
import java.util.List;
import java.util.zip.ZipFile;
import net.fabricmc.loader.api.FabricLoader;
import net.fabricmc.loader.impl.launch.FabricLauncherBase;
import org.spongepowered.asm.mixin.extensibility.IMixinConfigPlugin;

/** Load only independent mixins from the player's verified pack, before Minecraft is transformed. */
public final class RenderPlugin implements IMixinConfigPlugin {
    private static final String ARGENTUM = "dev.rdh.argentum.mixin";
    private static final String POLYDIUM = "org.polyfrost.polydium.mixin";
    private static final String JOML = "joml-1.10.8.jar";
    private static final String JOML_HASH = "717a9f4597210a6aae974d610f90bb187f9478ec5e265f121dac06cd50dd7985";
    private static boolean attempted, ready;
    private static RenderMode mode;
    private String group;

    @Override public void onLoad(String name) {
        group = name;
        if (attempted) return;
        attempted = true;
        Path config = FabricLoader.getInstance().getGameDir().resolve("config");
        String directory = System.getProperty("bandit.oneclient.pack");
        if (directory == null) return;
        try {
            mode = RenderMode.begin(config);
            if (mode == RenderMode.BASE) return;
            Path pack = Path.of(directory);
            Path argentum = pack.resolve("argentum-1.2.0.jar");
            Path polydium = pack.resolve("Polydium-1.4.30.jar");
            check(argentum, "c3cb1ba1b107e4b5a88b8bc8e002a7bad1b2cb19bea915a467786522769c4d7e");
            check(polydium, "97be25be10d0ac38caaeb6af9f8a0d299e6eb40458fd62fb989063eca9149bb2");
            Path math = config.resolve(JOML);
            try (var jar = new ZipFile(argentum.toFile());
                 var source = jar.getInputStream(jar.getEntry("META-INF/jars/" + JOML))) {
                Files.copy(source, math, StandardCopyOption.REPLACE_EXISTING);
            }
            check(math, JOML_HASH);
            var launcher = FabricLauncherBase.getLauncher();
            launcher.addToClassPath(math, "org.joml.");
            launcher.addToClassPath(argentum, "dev.rdh.argentum.mixin.", "dev.rdh.argentum.impl.render.gui.hud.GradientBatch");
            launcher.addToClassPath(polydium, "org.polyfrost.polydium.");
            ready = true;
            System.setProperty("bandit.oneclient.renderActive", mode.name());
            System.out.println("[Bandit] Selected Argentum and Polydium mixins registered");
        } catch (IOException | RuntimeException e) {
            System.err.println("[Bandit] Cannot prepare render libraries: " + e);
        }
    }

    private static void check(Path file, String hash) throws IOException {
        try {
            byte[] digest = MessageDigest.getInstance("SHA-256").digest(Files.readAllBytes(file));
            if (!HexFormat.of().formatHex(digest).equals(hash)) throw new IOException("Unexpected hash: " + file);
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }

    @Override public List<String> getMixins() {
        if (!ready) return List.of();
        return switch (group) {
            case ARGENTUM -> List.of("core.render.GameRendererMixin", "core.collections.TypeInstanceMultimapMixin",
                    "features.model.BufferBuilderAccessor", "features.model.PolygonMixin",
                    "features.hud.GuiElementMixin", "features.hud.ScreenMixin");
            case POLYDIUM -> {
                var mixins = new ArrayList<>(List.of("border.WorldRendererMixin", "world.ClientChunkCacheMixin",
                        "world.WorldChunkMixin", "entity.EntityMixin", "particle.ParticleMixin",
                        "hologram.LivingEntityRendererMixin", "glmirror.CameraMixin",
                        "glmirror.GameRendererMixin", "glmirror.GlStateManagerMixin"));
                if (mode == RenderMode.HUD) {
                    mixins.addAll(List.of("hud.ChatGuiMixin", "hud.GameGuiMixin", "hud.GameGuiCrosshairMixin",
                            "hud.GameGuiDebugMixin", "hud.GameRendererMixin", "hud.GlStateManagerMixin", "hud.GLXMixin"));
                }
                yield mixins;
            }
            case "banditvault.oneclient.render" -> mode == RenderMode.HUD
                    ? List.of("FrustumMixin", "ModelBatchMixin", "HudFramebufferMixin")
                    : List.of("FrustumMixin", "ModelBatchMixin");
            default -> List.of();
        };
    }
}
